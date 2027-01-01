// Runs the game without a window and writes pictures of both screens:
// boot_test game.elf|original rom out_dir frames [every] [keys...]
// Keys: "300:A", "400-420:RIGHT+B", of another player in co-op "2@300:A". "=5:123" sets the PCValue 5, "300=5:123" from
// frame 300 on. With COOP=1 what the
// game tells of the players is printed with each picture. DROP="3000:90:1:0x71:40:4000,..." puts player 1 40 pixels above the object
// 0x71 every 90 frames from 3000 to 4000, as if it fell on it; with a seventh number, the place of a word in the object, only while that
// is 0, and the player hangs high above it the rest of the time. SET="3000:_ZN4Game22playerInventoryPowerupE:5" writes a byte at
// a variable of the game's in frame 3000, POKE="3000:0x71:0x400:150" 16 bits at 0x400 in the object 0x71 (ITEM among the keys: who touches the stored item). WATCH="symbol+4,..." tells
// when a word of the game's variables changes. TURNS=1 tells of players who go against the direction that they hold, and how long
// each was in a bubble; TRACE=3000:3200 prints in these frames where the players and the picture are. HEAPS=1 prints what is left
// of the game's memory. With SOUND=file the sound goes there (16-bit stereo, 32768 Hz). For work on pc/host and
// pc/game.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <sstream>
#include <string>
#include <vector>

#include "NDS.h"
#include "NDSCart.h"
#include "game_host.h"
#include "host.h"
#include "PC/Values.hpp"

using namespace melonDS;

namespace host
{
std::string UserDir = ".";
std::atomic<bool> StopRequested{false}, SaveWritesBlocked{false}, Blowing{false};
bool CoreDebugLog = false;
void SaveWritten(const uint8_t*, uint32_t, uint32_t, uint32_t, void*) {}
}

// The program comes from a file here.
extern "C" { extern const unsigned char nsmb_game_elf[1] = { 0 }; extern const unsigned char nsmb_game_elf_end[1] = { 0 }; extern const unsigned nsmb_game_fits = 0;
             extern const unsigned char nsmb_coop_elf[1] = { 0 }; extern const unsigned char nsmb_coop_elf_end[1] = { 0 }; }

struct Input { long from, to; u32 keys; int player; };
struct Value { long from; int index; u32 value; };
struct Drop { long from, every; int player; u32 object; int above; long to; int guard, falls; };

// Of a class of the game's: its first one's address, 0: there is none. (Entity/Base.hpp, List.hpp, Actor.hpp)
static u32 Find(u32 objectID)
{
    static const u32 lists = game::Symbol("_ZN4Game17idLookupProcessesE");
    for (int i = 0; lists && i < 8; i++)
        for (u32 node = game::At<u32>(lists + 8 * i); node; node = game::At<u32>(node + 4))
            if (const u32 base = game::At<u32>(node + 8); base && game::At<u16>(base + 0xC) == objectID) return base;
    return 0;
}
// "symbol", "symbol+4" or "*symbol+4+0x60" (what the pointer there has at 0x60) or "#0x71+0x60" (of the object 0x71); 0: there is no such one.
static u32 Place(const std::string& text)
{
    const bool pointer = text[0] == '*';
    std::stringstream s(text.substr(pointer));
    std::string part;
    std::getline(s, part, '+');
    u32 at = part[0] == '#' ? Find((u32)strtoul(part.c_str() + 1, nullptr, 0)) : game::Symbol(part.c_str());
    for (bool first = true; at && std::getline(s, part, '+'); first = false)
    {
        if (pointer && !first && !(at = game::At<u32>(at))) return 0;
        at += (u32)strtoul(part.c_str(), nullptr, 0);
    }
    return at;
}
// What is left of the game's memory: all of a heap's free blocks, and the largest. (System/Heap.hpp, Nitro/FndInternal.hpp)
static void PrintHeaps(long frame)
{
    for (const char* name : { "_ZN6Memory11rootHeapPtrE", "_ZN6Memory11gameHeapPtrE" })
    {
        const u32 at = game::Symbol(name), heap = at ? game::At<u32>(at) : 0;
        if (!heap) continue;
        u32 all = 0, largest = 0;
        for (u32 block = game::At<u32>(game::At<u32>(heap + 0x14) + 0x24); block; block = game::At<u32>(block + 0xC))
        {
            const u32 size = game::At<u32>(block + 4);
            all += size, largest = std::max(largest, size);
        }
        printf("%ld: %s has %u of %u bytes left, the largest block %u\n", frame, strstr(name, "root") ? "root heap" : "game heap", all, game::At<u32>(heap + 8), largest);
    }
}
static bool DropOn(const Drop& d, int above)
{
    static const u32 players = game::Symbol("_ZN4Game7playersE");
    const u32 object = Find(d.object), player = players ? game::At<u32>(players + 4 * (d.player - 1)) : 0;
    if (!object || !player) return false;
    game::At<s32>(player + 0x60) = game::At<s32>(object + 0x60);
    game::At<s32>(player + 0x64) = game::At<s32>(object + 0x64) + (above << 12);
    game::At<s32>(player + 0xD0) = 0, game::At<s32>(player + 0xD4) = -(2 << 12);
    return true;
}

static u32 Keys(const std::string& text)
{
    static const char* names[] = { "A", "B", "SELECT", "START", "RIGHT", "LEFT", "UP", "DOWN", "R", "L", "X", "Y", "ITEM" };
    u32 keys = 0;
    std::stringstream s(text);
    for (std::string part; std::getline(s, part, '+');)
        for (int i = 0; i < 13; i++) if (part == names[i]) keys |= 1u << i;
    return keys;
}

static void WritePicture(NDS& nds, const std::string& path)
{
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return;
    fprintf(f, "P6\n512 192\n255\n");
    const int fb = nds.GPU.FrontBuffer;
    std::vector<u8> row(512 * 3);
    for (int y = 0; y < 192; y++)
    {
        for (int x = 0; x < 512; x++)
        {
            const u32 p = nds.GPU.Framebuffer[fb][x / 256][y * 256 + x % 256];
            row[x * 3] = p >> 16; row[x * 3 + 1] = p >> 8; row[x * 3 + 2] = p;
        }
        fwrite(row.data(), 1, row.size(), f);
    }
    fclose(f);
}

int main(int argc, char** argv)
{
    std::string why;
    if (!game::Reserve(why)) { fprintf(stderr, "%s\n", why.c_str()); return 1; }
    if (argc < 5) return 1;
    const std::string out = argv[3];
    setvbuf(stdout, nullptr, _IOLBF, 1 << 12);
    const long frames = atol(argv[4]), every = argc > 5 ? atol(argv[5]) : 60;
    std::vector<Input> inputs;
    std::vector<Value> values;
    for (int i = 6; i < argc; i++)
    {
        Input in{};
        const char* colon = strchr(argv[i], ':');
        if (!colon) continue;
        if (const char* sets = strchr(argv[i], '='))
        {
            values.push_back({ atol(argv[i]), atoi(sets + 1), (u32)strtoul(colon + 1, nullptr, 0) });
            continue;
        }
        const char* text = argv[i];
        if (const char* at = strchr(text, '@')) { in.player = atoi(text) - 1; text = at + 1; }
        in.from = in.to = atol(text);
        if (const char* dash = strchr(text, '-'); dash && dash < colon) in.to = atol(dash + 1);
        else in.to = in.from + 3;
        in.keys = Keys(colon + 1);
        inputs.push_back(in);
    }
    std::vector<u8> rom;
    if (FILE* f = fopen(argv[2], "rb"))
    {
        fseek(f, 0, SEEK_END);
        rom.resize(ftell(f));
        fseek(f, 0, SEEK_SET);
        if (fread(rom.data(), 1, rom.size(), f) != rom.size()) rom.clear();
        fclose(f);
    }
    // "original": the ROM's own program, in melonDS's interpreter, to compare with.
    const bool original = strcmp(argv[1], "original") == 0;
    if (!original && !game::Load(argv[1], rom, why)) { fprintf(stderr, "%s\n", why.c_str()); return 1; }
    NDSArgs args;
    args.JIT = std::nullopt;
    auto nds = std::make_unique<NDS>(std::move(args), nullptr);
    if (!original) game::Attach(*nds);
    NDSCart::NDSCartArgs cartArgs{};
    auto copy = std::make_unique<u8[]>(rom.size());
    memcpy(copy.get(), rom.data(), rom.size());
    auto cart = NDSCart::ParseROM(std::move(copy), (u32)rom.size(), nullptr, std::move(cartArgs));
    if (!cart) return 1;
    nds->SetNDSCart(std::move(cart));
    auto boot = [&](u32 parameter)
    {
        nds->Reset();
        nds->SetupDirectBoot("game.nds");
        if (!original) game::Start(parameter);
        nds->Start();
    };
    boot(0);
    struct Set { long at; std::string name; int value; };
    std::vector<Set> sets;
    if (const char* text = getenv("SET"))
    {
        std::stringstream s(text);
        for (std::string part; std::getline(s, part, ',');)
            if (const size_t a = part.find(':'), b = part.rfind(':'); a != std::string::npos && b > a) sets.push_back({ atol(part.c_str()), part.substr(a + 1, b - a - 1), atoi(part.c_str() + b + 1) });
    }
    struct Word { std::string name; u32 value; };
    std::vector<Word> watched;
    if (const char* text = getenv("WATCH"))
    {
        std::stringstream s(text);
        for (std::string part; std::getline(s, part, ',');)
        {
            watched.push_back({ part, 0 });
        }
    }
    struct Poke { long frame; u32 object; int at, value; };
    std::vector<Poke> pokes;
    if (const char* text = getenv("POKE"))
    {
        std::stringstream s(text);
        for (std::string part; std::getline(s, part, ',');)
            if (Poke p{}; sscanf(part.c_str(), "%ld:%i:%i:%i", &p.frame, (int*)&p.object, &p.at, &p.value) == 4) pokes.push_back(p);
    }
    std::vector<Drop> drops;
    if (const char* text = getenv("DROP"))
    {
        std::stringstream s(text);
        for (std::string part; std::getline(s, part, ',');)
        {
            Drop d{};
            if (sscanf(part.c_str(), "%ld:%ld:%d:%i:%d:%ld:%i", &d.from, &d.every, &d.player, (int*)&d.object, &d.above, &d.to, &d.guard) >= 6 && d.every > 0) drops.push_back(d);
        }
    }
    const bool turns = getenv("TURNS") && !original;
    long traceFrom = 0, traceTo = 0;
    if (getenv("TRACE") && !original) sscanf(getenv("TRACE"), "%ld:%ld", &traceFrom, &traceTo);
    FILE* sound = getenv("SOUND") ? fopen(getenv("SOUND"), "wb") : nullptr;
    const auto start = std::chrono::steady_clock::now();
    for (long frame = 0; frame < frames; frame++)
    {
        u32 keys[4] = {};
        for (const Input& in : inputs) if (frame >= in.from && frame <= in.to) keys[in.player & 3] |= in.keys;
        nds->SetKeyMask(~keys[0] & 0xFFF);
        if (!original)
        {
            for (const Value& v : values) if (frame >= v.from) game::SetValue(v.index, v.value);
            game::SetValue(PC_COOP_KEYS_01, keys[0] | keys[1] << 16);
            game::SetValue(PC_COOP_KEYS_23, keys[2] | keys[3] << 16);
        }
        for (const Set& one : sets)
            if (one.at == frame)
                if (const u32 at = Place(one.name)) game::At<u8>(at) = (u8)one.value;
        for (const Poke& p : pokes)
            if (p.frame == frame)
            {
                const u32 object = Find(p.object);
                printf("%ld: %d instead of %d at %X of object %X\n", frame, p.value, object ? game::At<u16>(object + p.at) : -1, p.at, p.object);
                if (object) game::At<u16>(object + p.at) = (u16)p.value;
            }
        for (Drop& d : drops)
        {
            if (frame < d.from || frame > d.to) continue;
            const bool now = (frame - d.from) % d.every == 0;
            const u32 object = d.guard ? Find(d.object) : 0;
            if (now && !(object && game::At<u32>(object + d.guard)))
            {
                const bool done = DropOn(d, d.above);
                if (d.every > 1) printf("%ld: player %d %s\n", frame, d.player, done ? "dropped" : "not dropped: no such object");
                d.falls = 45;
            }
            else if (d.falls > 0) d.falls--;
            else if (object) DropOn(d, 120);
        }
        nds->RunFrame();
        // (a game made with --bounds)
        static const u32 bounds = game::Symbol("PC_boundsCount"), places = game::Symbol("PC_boundsPlaces");
        static u32 told = 0;
        for (; bounds && told < game::At<u32>(bounds); told++) printf("%ld: an array's end is passed at %s\n", frame, game::Name(game::At<u32>(places + told * 4)).c_str());
        for (Word& w : watched)
            if (const u32 at = Place(w.name), now = at ? game::At<u32>(at) : 0; now != w.value) printf("%ld: %s %08X -> %08X\n", frame, w.name.c_str(), w.value, now), w.value = now;
        if (frame >= traceFrom && frame < traceTo)
        {
            static const u32 players = game::Symbol("_ZN4Game7playersE");
            static const u32 camera = game::Symbol("_ZN5Stage7cameraXE"), width = game::Symbol("_ZN5Stage11cameraWidthE"), focus = game::Symbol("_ZN5Stage11cameraFocusE");
            printf("%ld: picture %.1f to %.1f, focus %.1f", frame, game::At<s32>(camera) / 4096.0, (game::At<s32>(camera) + game::At<s32>(width)) / 4096.0, game::At<s32>(focus + 4) / 4096.0);
            for (int i = 0; i < 4; i++)
                if (const u32 at = game::At<u32>(players + 4 * i))
                    printf("  [%d] x %.2f y %.2f velH %.2f to %.2f dir %d keys %X phys %X sub %X constrained %u transit %u power %d state %s", i + 1, game::At<s32>(at + 0x60) / 4096.0, game::At<s32>(at + 0x64) / 4096.0, game::At<s32>(at + 180) / 4096.0,
                           game::At<s32>(at + 184) / 4096.0, game::At<u8>(at + 701), keys[i], game::At<u32>(at + 1920), game::At<u32>(at + 1916), game::At<u8>(at + 1961), game::At<u8>(at + 1968), game::At<s8>(at + 1963), game::Name(game::At<u32>(at + 2432)).substr(11, 12).c_str());
            printf("\n");
        }
        if (turns)
        {
            // (a player who has held one direction for 40 frames and goes the other way)
            static const u32 players = game::Symbol("_ZN4Game7playersE"), camera = game::Symbol("_ZN5Stage7cameraXE"), leads = game::Symbol("_ZN4Game13localPlayerIDE");
            static s32 was[4], held[4], wrong[4], way[4];
            const u32 phases = game::GetValue(PC_OUT_COOP_PHASES);
            for (int i = 0; i < 4; i++)
            {
                static long since[4];
                if (const bool bubble = (phases >> 4 * i & 15) == 2; bubble != (since[i] != 0))
                {
                    if (!bubble) printf("%ld: bubble: player %d was in it for %ld frames\n", frame, i + 1, frame - since[i]);
                    since[i] = bubble ? frame : 0;
                }
                const u32 at = game::At<u32>(players + 4 * i);
                const int want = at ? (int)(keys[i] >> 4 & 1) - (int)(keys[i] >> 5 & 1) : 0;
                held[i] = want && want == way[i] ? held[i] + 1 : 0, way[i] = want;
                const s32 x = at ? game::At<s32>(at + 0x60) : 0, step = x - was[i];
                was[i] = x;
                if (held[i] > 40 && step * want < -0x200 && step * want > -0x20000)
                {
                    if (++wrong[i] == 8)
                        printf("%ld: turned: player %d holds %s for %d and goes %.2f a frame: velH %.2f target %.2f external %.2f, direction %d, x %.0f, camera %.0f, leads %u, phases %07X, flags action %X sub %X physics %X collision %X environment %X, constrained %u transit %u lock %u, state %s\n",
                               frame, i + 1, want > 0 ? "right" : "left", held[i], step / 4096.0, game::At<s32>(at + 180) / 4096.0, game::At<s32>(at + 184) / 4096.0, game::At<s32>(at + 2832) / 4096.0,
                               game::At<u8>(at + 701), x / 4096.0, game::At<s32>(camera) / 4096.0, game::At<u32>(leads), phases, game::At<u32>(at + 1912), game::At<u32>(at + 1916), game::At<u32>(at + 1920),
                               game::At<u32>(at + 1928), game::At<u32>(at + 1936), game::At<u8>(at + 1961), game::At<u8>(at + 1968), game::At<u8>(at + 3006), game::Name(game::At<u32>(at + 2432)).c_str());
                }
                else
                {
                    if (wrong[i] >= 8) printf("%ld: turned: player %d went the wrong way for %d frames\n", frame, i + 1, wrong[i]);
                    wrong[i] = 0;
                }
            }
        }
        s16 samples[4096];
        for (int n; sound && (n = nds->SPU.ReadOutput(samples, 2048)) > 0;) fwrite(samples, 4, n, sound);
        if (frame % every == every - 1)
        {
            char name[64];
            snprintf(name, sizeof name, "/%05ld.ppm", frame + 1);
            WritePicture(*nds, out + name);
            if (getenv("HEAPS") && !original) PrintHeaps(frame + 1);
            if (getenv("COOP") && !original)
            {
                const u32 phases = game::GetValue(PC_OUT_COOP_PHASES);
                printf("%ld: phases %07X lives %08X sum %08X", frame + 1, phases, game::GetValue(PC_OUT_COOP_LIVES), game::GetValue(PC_OUT_COOP_SUM));
                for (int i = 0; i < 4; i++)
                {
                    const u32 place = game::GetValue(PC_OUT_COOP_PLACES + i);
                    printf("  %d,%d", (s32)(place << 8) >> 20, (s32)(place << 20) >> 20);
                }
                printf("\n");
            }
        }
        if (u32 parameter; game::ResetWanted(parameter)) boot(parameter);
        if (!game::Stopped().empty()) { fprintf(stderr, "stopped at frame %ld\n", frame); break; }
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    const game::Counters& c = game::GetCounters();
    fprintf(stderr, "%ld frames in %.2f s (%.0f a second); per frame: %.0f switches, %.0f reads, %.0f writes, %.0f copies, %.1f faults\n",
            frames, seconds, frames / seconds, c.switches / (double)frames, c.reads / (double)frames, c.writes / (double)frames,
            c.copies / (double)frames, c.faults / (double)frames);
    fprintf(stderr, "faults: %s\n", game::FaultPlaces(20).c_str());
    if (sound) fclose(sound);
    fflush(stderr);
    _Exit(0);
}
