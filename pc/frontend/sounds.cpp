// The newer games' music and sound effects (sounds.h).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "sounds.h"
#include "game_host.h"

#include "PC/Sounds.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <random>
#include <thread>
#include <unordered_map>
#include <vector>

namespace sounds
{
namespace
{
constexpr double kPictures = 33513982.0 / 560190.0;     // that a DS shows in a second
constexpr double kFarOff = 0.25;                        // seconds: when music isn't where the game says, it goes there
constexpr double kShort = 20.0;                         // seconds: music that is kept in memory
constexpr size_t kLongKept = 5;                         // pieces of longer music, the last ones
constexpr uint32_t kOverworld = 0x1A;                   // World 1-1's music,
constexpr uint32_t kDsOverworld = 0xFFFF;               // and the DS's own in a pack, only for the menu
constexpr float kOverworldVolume = 120 / 127.0f;        // what the game plays it with
// The menu's effect: the ticking while a switch's time runs out, a tick and one of the last ones. Few effects differ in all three games.
struct Tick { uint32_t group, index; double after; };
constexpr Tick kTicks[] = {{0, 16, 0}, {0, 17, 64 / kPictures}};         // seconds as in the game (Stage::updateEventTimers), at full volume
constexpr uint32_t kDsTicks = 0xFFFF;                   // the DS's own in a pack: this group, in the same order

// ---------------------------------------------------------------- the packs

struct Recording
{
    uint32_t at, size, rate, count;
    int32_t loop;
    uint16_t channels, kind;
    int16_t coefs[32];
};
static_assert(sizeof(Recording) == 88);

#pragma pack(push, 1)
struct Beats { float from, to; uint32_t first, count; };
struct Music
{
    uint16_t number;
    int16_t recording, fast;
    uint16_t none;
    float gain;
    Beats beats, fastBeats;
};
struct Effect
{
    uint16_t group, index, first, count, flags;
    float gain;
};
#pragma pack(pop)
static_assert(sizeof(Music) == 44 && sizeof(Effect) == 14);
enum { kChosen = 1, kOwnVoice = 2 };

struct Samples
{
    std::vector<int16_t> data;                          // one channel after the other
    std::atomic<bool> ready{false};
    uint32_t rate = 1, count = 0, channels = 1;
    int32_t loop = -1;
    double Seconds() const { return (double)count / rate; }
};
using Sound = std::shared_ptr<Samples>;

struct Pack
{
    std::string path;
    uint64_t start = 0;                                 // where it is in that file
    std::vector<Recording> recordings;
    std::vector<Music> music;
    std::vector<Effect> effects;
    std::vector<float> beats;
    std::unordered_map<uint32_t, int> effectAt;         // group << 16 | index
    std::mutex lock;                                    // of the ones below
    std::unordered_map<int, Sound> there;               // recordings in memory
    std::deque<int> longOnes;                           // the last one used comes last
    std::atomic<bool> closed{false};

    const Music* Find(uint32_t number) const
    {
        for (const Music& m : music)
            if (m.number == number) return &m;
        return nullptr;
    }
    // The character's file can have more than one for the same number: they are heard in turn.
    const Music* Find(uint32_t number, uint32_t turn) const
    {
        const auto is = [&](const Music& m) { return m.number == number; };
        const uint32_t all = (uint32_t)std::count_if(music.begin(), music.end(), is);
        uint32_t skip = all ? turn % all : 0;
        for (const Music& m : music)
            if (is(m) && skip-- == 0) return &m;
        return nullptr;
    }
    const Effect* FindEffect(uint32_t group, uint32_t index) const
    {
        const auto it = effectAt.find(group << 16 | index);
        return it == effectAt.end() ? nullptr : &effects[(size_t)it->second];
    }
};
using PackRef = std::shared_ptr<Pack>;

// The newer consoles' ADPCM: 14 samples in 8 bytes.
void Decode(const uint8_t* in, const int16_t* coefs, int16_t* out, uint32_t count)
{
    int y1 = 0, y2 = 0;
    for (uint32_t done = 0; done < count; in += 8)
    {
        const int shift = in[0] & 15, which = std::min(in[0] >> 4, 7), c1 = coefs[which * 2], c2 = coefs[which * 2 + 1];
        for (int i = 0; i < 14 && done < count; i++, done++)
        {
            int n = i & 1 ? in[1 + i / 2] & 15 : in[1 + i / 2] >> 4;
            if (n > 7) n -= 16;
            const int v = std::clamp((int)(((int64_t)(n * (1 << shift)) * 2048 + 1024 + (int64_t)c1 * y1 + (int64_t)c2 * y2) >> 11), -32768, 32767);
            y2 = y1;
            y1 = v;
            out[done] = (int16_t)v;
        }
    }
}

// Reads what is wanted, on a thread of its own: a piece of music is several megabytes.
struct Reader
{
    std::mutex lock;
    std::condition_variable wake;
    std::deque<std::pair<PackRef, std::pair<int, Sound>>> wanted;
    std::thread thread;
    bool stop = false;

    void Want(const PackRef& pack, int number, const Sound& sound, bool first)
    {
        std::lock_guard<std::mutex> l(lock);
        if (first) wanted.push_front({pack, {number, sound}});
        else wanted.push_back({pack, {number, sound}});
        if (!thread.joinable()) thread = std::thread([this] { Run(); });
        wake.notify_one();
    }
    void Run()
    {
        FILE* f = nullptr;
        PackRef open;
        for (;;)
        {
            std::pair<PackRef, std::pair<int, Sound>> next;
            {
                std::unique_lock<std::mutex> l(lock);
                if (wanted.empty() && f)                // (the file can be replaced while nothing is read)
                {
                    fclose(f);
                    f = nullptr;
                    open.reset();
                }
                wake.wait(l, [this] { return stop || !wanted.empty(); });
                if (stop) break;
                next = std::move(wanted.front());
                wanted.pop_front();
            }
            const auto& [pack, what] = next;
            if (pack->closed) continue;
            if (open != pack)
            {
                if (f) fclose(f);
#ifdef _WIN32
                f = _wfopen(std::filesystem::u8path(pack->path).c_str(), L"rb");
#else
                f = fopen(pack->path.c_str(), "rb");
#endif
                open = pack;
            }
            const Recording& r = pack->recordings[(size_t)what.first];
            std::vector<uint8_t> raw(r.size);
            if (!f || fseek(f, (long)(pack->start + r.at), SEEK_SET) != 0 || fread(raw.data(), 1, raw.size(), f) != raw.size())
            {
                fprintf(stderr, "sounds: error: recording %d of %s could not be read\n", what.first, std::filesystem::u8path(pack->path).filename().u8string().c_str());
                continue;
            }
            Samples& s = *what.second;
            s.data.resize((size_t)r.count * r.channels);
            const size_t each = raw.size() / r.channels;
            for (int c = 0; c < r.channels; c++)
                if (r.kind == 1) Decode(raw.data() + each * (size_t)c, r.coefs + 16 * c, s.data.data() + (size_t)r.count * (size_t)c, r.count);
                else memcpy(s.data.data() + (size_t)r.count * (size_t)c, raw.data() + each * (size_t)c, (size_t)r.count * 2);
            s.ready = true;
        }
        if (f) fclose(f);
    }
    ~Reader()
    {
        {
            std::lock_guard<std::mutex> l(lock);
            stop = true;
            wake.notify_one();
        }
        if (thread.joinable()) thread.join();
    }
} reader;

// A recording, which may still be on its way.
Sound Get(const PackRef& pack, int number, bool first)
{
    std::lock_guard<std::mutex> l(pack->lock);
    const Recording& r = pack->recordings[(size_t)number];
    const bool isLong = (double)r.count / r.rate > kShort;
    if (isLong)
    {
        const auto old = std::find(pack->longOnes.begin(), pack->longOnes.end(), number);
        if (old != pack->longOnes.end()) pack->longOnes.erase(old);
        pack->longOnes.push_back(number);
        if (pack->longOnes.size() > kLongKept)
        {
            pack->there.erase(pack->longOnes.front());
            pack->longOnes.pop_front();
        }
    }
    Sound& s = pack->there[number];
    if (!s)
    {
        s = std::make_shared<Samples>();
        s->rate = r.rate, s->count = r.count, s->channels = r.channels, s->loop = r.loop;
        reader.Want(pack, number, s, first);
    }
    return s;
}

// part: how much of the file it is, from start on. 0: all.
PackRef Read(const std::string& path, std::string& why, uint64_t start = 0, uint64_t part = 0)
{
    auto pack = std::make_shared<Pack>();
    pack->path = path;
    pack->start = start;
#ifdef _WIN32
    FILE* f = _wfopen(std::filesystem::u8path(path).c_str(), L"rb");
#else
    FILE* f = fopen(path.c_str(), "rb");
#endif
    if (!f) { why = "it can't be opened"; return nullptr; }
    std::error_code e;
    const uint64_t size = part ? part : std::filesystem::file_size(std::filesystem::u8path(path), e);
    char sign[8];
    uint32_t counts[4];
    bool good = fseek(f, (long)start, SEEK_SET) == 0 && fread(sign, 8, 1, f) == 1 && memcmp(sign, "NSMBSND1", 8) == 0 && fread(counts, 16, 1, f) == 1 && counts[0] < 20000 && counts[1] < 1000 &&
                counts[2] < 10000 && counts[3] < 100000;
    const auto table = [&](auto& v, uint32_t n) {
        if (!good) return;
        v.resize(n);
        good = n == 0 || fread(v.data(), sizeof v[0], n, f) == n;
    };
    table(pack->recordings, good ? counts[0] : 0);
    table(pack->music, good ? counts[1] : 0);
    table(pack->effects, good ? counts[2] : 0);
    table(pack->beats, good ? counts[3] : 0);
    fclose(f);
    const int known = (int)pack->recordings.size();
    for (const Recording& r : pack->recordings)
        good = good && r.rate >= 4000 && r.rate <= 192000 && r.count > 0 && r.loop < (int32_t)r.count && (r.channels == 1 || r.channels == 2) && r.kind < 2 &&
               (uint64_t)r.at + r.size <= size && r.size / r.channels >= (r.kind == 1 ? ((uint64_t)r.count + 13) / 14 * 8 : (uint64_t)r.count * 2);
    for (const Music& m : pack->music)
        for (const Beats& b : {m.beats, m.fastBeats})
            good = good && m.recording >= 0 && m.recording < known && m.fast < known && (uint64_t)b.first + b.count <= pack->beats.size();
    for (const Effect& s : pack->effects) good = good && s.count > 0 && s.first + s.count <= known;
    if (!good) { why = "it is damaged, or of another version"; return nullptr; }
    for (size_t i = 0; i < pack->effects.size(); i++) pack->effectAt[(uint32_t)pack->effects[i].group << 16 | pack->effects[i].index] = (int)i;
    return pack;
}

// ---------------------------------------------------------------- what is heard

struct Voice
{
    Sound sound;
    int slot = -1;                      // PCSounds::of: the sequence that it is for; -1: that one is over, this goes on without it
    uint32_t start = 0;
    bool isMusic = false, isFast = false, isPaused = false;
    bool isOwn = false;                 // the character's music
    float gain = 1;                     // the pack's
    double at = 0;                      // samples from its start, without going back (less than 0: it comes later)
    float left = 0, right = 0;          // what it is heard with now ...
    float toLeft = 0, toRight = 0;      // ... and what it gets to
    float fade = 1, fades = 0;          // how much of it is left, and gets lost with each sample
    bool begins = true;
};

std::mutex lock;                        // of all below
PackRef music, effects;
PackRef own;                            // the character's music
uint32_t ownTurn = 0;                   // which of its pieces it is, where it has more than one
bool ownVoice = false;
std::vector<Voice> voices;
uint32_t seen[PC_SOUND_COUNT];          // the last start of each that was dealt with
std::vector<float> mix, one[2];
std::minstd_rand chance{1};
uint32_t table = 0;                     // where the game has it

// The pack that has this piece of music: the character's goes first.
const PackRef& MusicFor(uint32_t number) { return own && own->Find(number) ? own : music; }

const PCSounds* Table()
{
    if (!game::Plays()) return nullptr;
    if (!table) table = game::Symbol("PC_sounds");
    return table ? &game::At<PCSounds>(table) : nullptr;
}

// Between the samples: 16 around each place, for 256 places.
constexpr int kTaps = 16, kPhases = 256;
const float* Taps(int phase)
{
    static const auto all = [] {
        std::vector<float> t((kPhases + 1) * kTaps);
        for (int p = 0; p <= kPhases; p++)
        {
            double sum = 0;
            for (int i = 0; i < kTaps; i++)
            {
                const double x = i - (kTaps / 2 - 1) - (double)p / kPhases, w = x / (kTaps / 2), pi = 3.14159265358979323846;
                const double window = std::abs(w) >= 1 ? 0 : 0.42 + 0.5 * std::cos(pi * w) + 0.08 * std::cos(2 * pi * w);
                const double v = (std::abs(x) < 1e-9 ? 1 : std::sin(pi * x) / (pi * x)) * window;
                t[(size_t)(p * kTaps + i)] = (float)v;
                sum += v;
            }
            for (int i = 0; i < kTaps; i++) t[(size_t)(p * kTaps + i)] /= (float)sum;
        }
        return t;
    }();
    return all.data() + phase * kTaps;
}

// false: it is over.
bool Add(Voice& v, int count, double rate)
{
    if (!v.sound->ready)                                // (it begins from its start all the same, a moment later)
        return v.slot >= 0;
    const Samples& s = *v.sound;
    if (v.begins)
    {
        v.begins = false;
        v.left = v.toLeft, v.right = v.toRight;
        if (v.at > s.rate / 50) v.left = v.right = 0;
    }
    if (v.isPaused && v.left == 0 && v.right == 0) return v.fade > 0;
    const double step = s.rate / rate;
    const int64_t first = (int64_t)std::floor(v.at) - (kTaps / 2 - 1), last = (int64_t)std::floor(v.at + step * count) + kTaps / 2 + 1;
    const int64_t repeats = s.loop >= 0 ? (int64_t)s.count - s.loop : 0;
    for (uint32_t c = 0; c < s.channels; c++)
    {
        const int16_t* from = s.data.data() + (size_t)s.count * c;
        one[c].resize((size_t)(last - first + 1));
        for (int64_t i = first; i <= last; i++)
        {
            int64_t k = i;
            if (k >= s.count) k = repeats > 0 ? s.loop + (k - s.loop) % repeats : -1;
            one[c][(size_t)(i - first)] = k < 0 ? 0.0f : from[k];
        }
    }
    const float changeLeft = ((v.isPaused ? 0 : v.toLeft) - v.left) / (float)count, changeRight = ((v.isPaused ? 0 : v.toRight) - v.right) / (float)count;
    for (int i = 0; i < count; i++)
    {
        const double place = v.at + step * i - (double)first - (kTaps / 2 - 1);
        const int64_t whole = (int64_t)place;
        const float* taps = Taps((int)((place - (double)whole) * kPhases + 0.5));
        float a[2] = {0, 0};
        for (uint32_t c = 0; c < s.channels; c++)
        {
            const float* from = one[c].data() + whole;
            for (int t = 0; t < kTaps; t++) a[c] += from[t] * taps[t];
        }
        if (s.channels == 1) a[1] = a[0];
        v.left += changeLeft, v.right += changeRight;
        v.fade = std::max(v.fade - v.fades, 0.0f);
        mix[(size_t)i * 2] += a[0] * v.left * v.fade;
        mix[(size_t)i * 2 + 1] += a[1] * v.right * v.fade;
    }
    v.left = v.isPaused ? 0 : v.toLeft, v.right = v.isPaused ? 0 : v.toRight;
    v.at += step * count;
    return v.fade > 0 && (s.loop >= 0 || v.at < s.count);
}

void FadeOut(Voice& v, double seconds, double rate)
{
    v.slot = -1;
    v.isPaused = false;
    v.fades = std::max(v.fades, (float)(1 / (seconds * rate)));
}

// How much faster the music is that plays while the time runs out: it has the same notes.
double Ratio(const PackRef& pack, const Music& m)
{
    if (m.fast < 0) return 1;
    const Recording &a = pack->recordings[(size_t)m.recording], &b = pack->recordings[(size_t)m.fast];
    const double r = ((double)a.count - std::max(a.loop, 0)) / a.rate / (((double)b.count - std::max(b.loop, 0)) / b.rate);
    return r > 1 && r < 2 ? r : 1;
}

bool Close(const PackRef& pack)
{
    if (pack) pack->closed = true;
    return pack != nullptr;
}

// What is short is read right away, so that it is there when it is wanted. (all: what is longer too)
void GetShort(const PackRef& pack, bool all = false)
{
    for (const Music& m : pack->music)
        for (int r : {(int)m.recording, (int)m.fast})
            if (r >= 0 && (all || (double)pack->recordings[(size_t)r].count / pack->recordings[(size_t)r].rate <= kShort)) Get(pack, r, false);
}

bool Use(PackRef& which, const PackRef& other, const std::string& file, std::string& why)
{
    PackRef pack;
    {
        std::lock_guard<std::mutex> l(lock);
        if (which && which->path == file) return true;
        if (other && other->path == file) pack = other;
    }
    if (!pack && !file.empty()) pack = Read(file, why);
    std::lock_guard<std::mutex> l(lock);
    for (Voice& v : voices)
        if (v.isMusic == (&which == &music)) FadeOut(v, 0.03, 48000);
    // (what plays now is taken up by the new one, where it is)
    if (const PCSounds* t = Table())
        for (int i = 0; i < PC_SOUND_COUNT; i++)
            if ((t->of[i].kind == PC_SOUND_MUSIC) == (&which == &music)) seen[i] = 0;
    if (which != other) Close(which);
    which = pack;
    if (pack && &which == &effects)
        for (const Effect& e : pack->effects)
            for (int i = 0; i < e.count; i++) Get(pack, e.first + i, false);
    if (pack && &which == &music) GetShort(pack);
    return file.empty() || pack != nullptr;
}

void Into(int16_t* out, int count)
{
    for (int i = 0; i < count * 2; i++)
        if (mix[(size_t)i] != 0) out[i] = (int16_t)std::clamp((int)std::lround(out[i] + mix[(size_t)i]), -32768, 32767);
}

// The menu's: what plays there, and what fades out.
std::string menuPlays;
PackRef menuPack;
std::vector<Voice> menuVoices;
}

bool OpenMusic(const std::string& file, std::string& why) { return Use(music, effects, file, why); }
bool OpenEffects(const std::string& file, std::string& why) { return Use(effects, music, file, why); }
int MusicCount() { return music ? (int)music->music.size() - (music->Find(kDsOverworld) ? 1 : 0) : 0; }
int EffectCount() { return effects ? (int)std::count_if(effects->effects.begin(), effects->effects.end(), [](const Effect& e) { return e.group != kDsTicks; }) : 0; }

void SetOwnVoice(bool own)
{
    std::lock_guard<std::mutex> l(lock);
    ownVoice = own;
}

bool OpenOwnMusic(const std::string& file, uint64_t at, uint64_t size, std::string& why)
{
    const PackRef pack = file.empty() ? nullptr : Read(file, why, at, size);
    std::lock_guard<std::mutex> l(lock);
    for (Voice& v : voices)
        if (v.isOwn) FadeOut(v, 0.03, 48000);
    Close(own);
    own = pack;
    if (own) GetShort(own, true);
    ownTurn = (uint32_t)std::random_device()();         // (not the same one first every time the game starts)
    return file.empty() || own != nullptr;
}

uint32_t FromGame(uint32_t call, uint32_t a, uint32_t b, bool linked)
{
    std::lock_guard<std::mutex> l(lock);
    if (call == PC_SOUND_REPLACED)
    {
        if (a >> 16 == PC_SOUND_MUSIC)
        {
            const PackRef& pack = MusicFor(a & 0xFFFF);
            return pack && (a & 0xFFFF) != kDsOverworld && pack->Find(a & 0xFFFF);
        }
        const Effect* e = effects && a >> 16 == PC_SOUND_EFFECT && (a & 0xFFFF) != kDsTicks ? effects->FindEffect(a & 0xFFFF, b) : nullptr;
        return e && !(ownVoice && e->flags & kOwnVoice);
    }
    const PCSounds* t = Table();
    if (call != PC_SOUND_BEAT || linked || !t || a >= PC_SOUND_COUNT) return PC_SOUND_ASK_SEQUENCE;
    const PCSound& s = t->of[a];
    const PackRef& pack = MusicFor(s.number);
    const Music* m = pack ? pack->Find(s.number) : nullptr;
    if (!m) return PC_SOUND_ASK_SEQUENCE;
    const double ratio = Ratio(pack, *m), now = (s.time + s.fastTime * ratio) / kPictures, before = now - s.step * ratio / kPictures;
    const double repeats = (double)m->beats.to - m->beats.from;
    for (uint32_t i = 0; i < m->beats.count; i++)
    {
        double beat = pack->beats[m->beats.first + i];
        if (repeats > 0.1 && beat >= m->beats.from - 0.01 && now > beat) beat += std::floor((now - beat) / repeats) * repeats;
        if (beat > before && beat <= now) return PC_SOUND_ON_BEAT;
    }
    return PC_SOUND_NO_BEAT;
}

void Mix(int16_t* out, int count, double rate)
{
    std::lock_guard<std::mutex> l(lock);
    const PCSounds* t = Table();
    if (!t || count <= 0 || (!music && !effects && !own && voices.empty())) return;
    // What goes on without its sequence, and what ends with it.
    for (Voice& v : voices)
    {
        if (v.slot < 0) continue;
        const PCSound& s = t->of[v.slot];
        if (s.start == v.start && s.state == PC_SOUND_PLAYS && s.isReplaced) continue;
        if (s.start == v.start && s.state == PC_SOUND_ENDED && v.sound->loop < 0) v.slot = -1;
        else FadeOut(v, s.start == v.start && s.state == PC_SOUND_ENDED ? 0.1 : 0.03, rate);
    }
    for (int i = 0; i < PC_SOUND_COUNT; i++)
    {
        const PCSound& s = t->of[i];
        if (s.state != PC_SOUND_PLAYS) continue;
        const bool isMusic = s.kind == PC_SOUND_MUSIC;
        if (!s.isReplaced)
        {
            if (isMusic && s.decibel > -723)            // (the DS's own music comes after a tune that is longer than its sequence)
                for (Voice& v : voices)
                    if (v.isMusic && v.slot < 0 && s.start > v.start) FadeOut(v, 0.2, rate);
            continue;
        }
        const PackRef& pack = isMusic ? MusicFor(s.number) : effects;
        const Music* m = pack && isMusic ? pack == own ? pack->Find(s.number, ownTurn) : pack->Find(s.number) : nullptr;
        const Effect* e = pack && !isMusic ? pack->FindEffect(s.number, s.index) : nullptr;
        if (!m && !e) continue;
        const double ratio = m ? Ratio(pack, *m) : 1, time = (s.time + s.fastTime * ratio) / kPictures;      // (in the music that isn't fast)
        const bool fast = m && m->fast >= 0 && s.fastTime > 0;
        const double where = fast ? time / ratio : time;
        Voice* v = nullptr;
        for (Voice& other : voices)
            if (other.slot == i) v = &other;
        if (v && m && v->sound->ready && !v->begins && !s.isPaused && (v->isFast != fast || std::abs(v->at / v->sound->rate - where) > kFarOff))
        {
            FadeOut(*v, 0.08, rate);
            v = nullptr;
            seen[i] = 0;
        }
        if (!v)
        {
            if (seen[i] == s.start) continue;           // (it is over, but not its sequence)
            seen[i] = s.start;
            if (m && pack == own && where <= 0.1)       // (from its start: a state loaded in the middle goes on with the same one)
            {
                m = pack->Find(s.number, ++ownTurn);
                fprintf(stderr, "sounds: the character's music %d of %zu\n", m->recording + 1, pack->recordings.size());
            }
            Voice n;
            int which = m ? (fast ? m->fast : m->recording) : e->first;
            if (e && e->count > 1) which += e->flags & kChosen ? std::clamp((int)s.value, 0, e->count - 1) : (int)(chance() % e->count);
            n.sound = Get(pack, which, true);
            if (m && !fast && m->fast >= 0) Get(pack, m->fast, false);          // (in time for when it is wanted)
            n.slot = i;
            n.start = s.start;
            n.isMusic = isMusic;
            n.isFast = fast;
            n.isOwn = m && pack == own;
            n.gain = m ? m->gain : e->gain;
            if (where > 0.1) n.at = where * n.sound->rate;
            if (n.sound->loop < 0 && n.at >= n.sound->count) continue;
            if (isMusic)
                for (Voice& other : voices)             // (the end of a tune, after its sequence)
                    if (other.isMusic && other.slot < 0) FadeOut(other, 0.2, rate);
            voices.push_back(n);
            v = &voices.back();
        }
        else if (m && v->begins && v->sound->ready && std::abs(v->at / v->sound->rate - where) > kFarOff) v->at = where * v->sound->rate;
        const float loud = v->gain * std::pow(10.0f, (float)s.decibel / 200.0f) * (s.decibel <= -723 ? 0 : 1);
        v->toLeft = loud * (float)(64 - s.pan) / 64;
        v->toRight = loud * (float)(64 + s.pan) / 64;
        v->isPaused = s.isPaused != 0;
    }
    mix.assign((size_t)count * 2, 0.0f);
    voices.erase(std::remove_if(voices.begin(), voices.end(), [&](Voice& v) { return !Add(v, count, rate); }), voices.end());
    Into(out, count);
}

void Listen(const std::vector<std::string>& files, bool effect, bool own)
{
    std::string what;
    for (const std::string& f : files) what += std::string(effect ? "effect " : "") + (own ? "own " : "") + f + "\n";
    if (what == menuPlays) return;
    menuPlays = what;
    PackRef pack;
    struct Part { int recording; float gain; double after; };
    std::vector<Part> parts;
    std::string why = "it isn't in the pack";
    for (size_t i = 0; i < files.size() && parts.empty(); i++)
    {
        if (!(pack = Read(files[i], why))) continue;
        for (uint32_t t = 0; effect && t < std::size(kTicks); t++)
            if (const Effect* e = own ? pack->FindEffect(kDsTicks, t) : pack->FindEffect(kTicks[t].group, kTicks[t].index)) parts.push_back({e->first, e->gain, kTicks[t].after});
        if (const Music* m = effect ? nullptr : pack->Find(own ? kDsOverworld : kOverworld)) parts.push_back({m->recording, m->gain * kOverworldVolume, 0});
    }
    const std::string name = own ? "the DS's" : pack ? std::filesystem::u8path(pack->path).stem().u8string() : "a pack's";
    if (!files.empty()) fprintf(stderr, "sounds: the menu %s %s: %s%s%s\n", parts.empty() ? "can't play" : "plays", effect ? "a switch's ticking" : "World 1-1's music",
                                name.c_str(), parts.empty() ? ": " : "", parts.empty() ? why.c_str() : "");
    std::lock_guard<std::mutex> l(lock);
    for (Voice& v : menuVoices) FadeOut(v, v.isMusic ? 0.15 : 0.05, 48000);
    Close(menuPack);
    menuPack = parts.empty() ? nullptr : pack;
    for (const Part& p : parts)
    {
        Voice v;
        v.sound = Get(pack, p.recording, true);
        v.slot = 0;                                     // (until another one comes)
        v.isMusic = !effect;
        v.gain = v.toLeft = v.toRight = p.gain;
        v.at = -p.after * v.sound->rate;
        menuVoices.push_back(v);
    }
}

bool MixMenu(int16_t* out, int count, double rate)
{
    std::lock_guard<std::mutex> l(lock);
    if (menuVoices.empty() || count <= 0) return false;
    mix.assign((size_t)count * 2, 0.0f);
    menuVoices.erase(std::remove_if(menuVoices.begin(), menuVoices.end(), [&](Voice& v) { return !Add(v, count, rate); }), menuVoices.end());
    Into(out, count);
    return true;
}

void Reset()
{
    std::lock_guard<std::mutex> l(lock);
    for (Voice& v : voices) FadeOut(v, 0.02, 48000);
    memset(seen, 0, sizeof seen);
}

void Close()
{
    std::lock_guard<std::mutex> l(lock);
    voices.clear();
    Close(music);
    Close(effects);
    Close(own);
    own.reset();
    music.reset();
    effects.reset();
}
}
