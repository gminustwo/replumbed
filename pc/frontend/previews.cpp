// Pictures for the menu of what each pack looks like (previews.h).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "previews.h"
#include "gles.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>

#include <zstd.h>

#include "PC/Values.hpp"
#include "child.h"
#include "game_host.h"
#include "gl_renderer.h"
#include "frontend/glad/glad.h"
#include "place.h"

namespace fs = std::filesystem;

namespace previews
{
namespace
{
constexpr char kMagic[9] = "NSMBPIC1";
constexpr int kVersion = 2;             // of the pictures: another one has them made again
constexpr int kWide = 480, kHigh = 270; // at most

std::string FileOf(const std::string& folder) { return folder + "/previews.bin"; }

// What the pictures are of: the packs' names and sizes.
std::string KeyOf(const std::string& folder, const Packs& packs)
{
    std::string key = std::to_string(kVersion) + "\n";
    const std::tuple<const char*, const char*, const std::vector<std::string>*> kinds[] = {
        {"textures", ".nsmbhd", &packs.textures}, {"elements", ".nsmbhd", &packs.elements}, {"models", ".nsmbmodels", &packs.models}, {"scenes", ".nsmbscenes", &packs.scenes}};
    for (const auto& [kind, ending, names] : kinds)
        for (const std::string& name : *names)
        {
            std::error_code e;
            const auto size = fs::file_size(fs::u8path(folder + "/" + kind + "/" + name + ending), e);
            key += std::string(kind) + "/" + name + " " + std::to_string(e ? 0 : size) + "\n";
        }
    return key;
}

std::string NameOf(const std::string& part, const std::string& pack) { return part + "/" + pack; }

// The file: whose it is (the key; of one that isn't complete, "part SCENE LOOK COUNT" before it: what comes next, and how many of the
// pictures are new), then what is in it.
struct Listed { std::string name; uint32_t w, h, size; uint64_t at; };
bool ReadList(std::ifstream& f, std::string& key, std::vector<Listed>& list)
{
    char magic[8];
    uint32_t count = 0;
    const auto number = [&](auto& v) { return (bool)f.read((char*)&v, sizeof v); };
    const auto text = [&](std::string& s) {
        uint32_t size = 0;
        if (!number(size) || size > 1 << 20) return false;
        s.resize(size);
        return (bool)f.read(s.data(), size);
    };
    if (!f.read(magic, 8) || memcmp(magic, kMagic, 8) || !text(key) || !number(count) || count > 10000) return false;
    for (uint32_t i = 0; i < count; i++)
    {
        Listed l{};
        if (!text(l.name) || !number(l.w) || !number(l.h) || !number(l.at) || !number(l.size) || !l.w || !l.h || l.w > 4096 || l.h > 4096 || l.size > 1 << 26) return false;
        list.push_back(l);
    }
    return true;
}

// ---------------------------------------------------------------- the menu's

struct Entry { int w, h; uint64_t at; uint32_t size; Picture picture; bool tried = false; };
std::map<std::string, Entry> entries;
std::string dir, wanted, there;         // there: the key of the file that is open
bool havePacks = false, failed = false;
Child child;
std::atomic<bool> ended{false};
std::atomic<bool> done{false};
std::atomic<bool> more{false};          // there are some more in the file

void Drop()
{
    for (auto& [name, e] : entries)
        if (e.picture.texture) glDeleteTextures(1, &e.picture.texture);
    entries.clear();
    there.clear();
}

void Open()
{
    Drop();
    std::ifstream f(fs::u8path(FileOf(dir)), std::ios::binary);
    std::string key;
    std::vector<Listed> list;
    if (!ReadList(f, key, list)) return;
    for (const Listed& l : list)
    {
        Entry e{};
        e.w = (int)l.w, e.h = (int)l.h, e.at = l.at, e.size = l.size;
        entries[l.name] = e;
    }
    there = key;
}

void CleanUp()
{
    std::error_code e;
    if (!dir.empty()) fs::remove_all(fs::u8path(dir + "/previews.tmp"), e);
}
}

void SetPacks(const std::string& userDir, const Packs& packs)
{
    dir = userDir;
    havePacks = !packs.elements.empty() || !packs.models.empty() || !packs.scenes.empty() || !packs.textures.empty();
    const std::string key = KeyOf(userDir, packs);
    if (key == wanted) return;
    Stop();
    wanted = key;
    failed = false;
    Open();
}

void Forget()
{
    Stop();
    std::error_code e;
    fs::remove(fs::u8path(FileOf(dir)), e);
    wanted.clear();
    Drop();
}

bool Due()
{
#ifdef __ANDROID__
    return false;                       // (there can't be another one of the program)
#else
    return havePacks && !failed && there != wanted && !Making();
#endif
}

bool Making() { return child.Running() || ended; }
bool Any() { return havePacks && (!entries.empty() || Making() || Due()); }

void Start(const std::string& rom)
{
    if (Making()) return;
    CleanUp();
    done = false;
    const std::vector<fs::path> args = {fs::u8path(place::Program()), "--previews", fs::u8path(dir), "--user", fs::u8path(dir + "/previews.tmp"), fs::u8path(rom)};
    std::string why;
    fprintf(stderr, "previews: making them\n");
    // (its log is its own: only what is about the pictures, and what went wrong, is told here)
    const auto line = [](std::string l) {
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        if (l.compare(0, 10, "previews: ") == 0 || l.find("error") != std::string::npos) fprintf(stderr, "%s%s\n", l.compare(0, 10, "previews: ") ? "previews: " : "", l.c_str());
        if (l.compare(0, 14, "previews: done") == 0) done = true;
        else if (l.compare(0, 16, "previews: so far") == 0) more = true;
    };
    if (child.Start(args, line, [] { ended = true; }, why)) return;
    fprintf(stderr, "previews: error: the program that makes them did not start (%s)\n", why.c_str());
    failed = true;
}

void Stop()
{
    if (!Making()) return;
    if (child.Running()) fprintf(stderr, "previews: stopped\n");
    child.Stop();
    ended = false;
    CleanUp();
}

void Update()
{
    if (more.exchange(false)) Open();
    if (!ended) return;
    child.Join();
    ended = false;
    CleanUp();
    if (done) Open();
    failed = there != wanted;
    if (failed) fprintf(stderr, "previews: error: there are none\n");
}

Picture Get(const std::string& part, const std::string& pack)
{
    const auto it = entries.find(NameOf(part, pack));
    if (it == entries.end()) return {};
    Entry& e = it->second;
    if (e.tried) return e.picture;
    e.tried = true;
    std::ifstream f(fs::u8path(FileOf(dir)), std::ios::binary);
    std::vector<char> packed(std::min<uint32_t>(e.size, 1 << 26));
    std::vector<uint8_t> px((size_t)e.w * e.h * 4);
    if (!f.seekg((std::streamoff)e.at) || !f.read(packed.data(), (std::streamsize)packed.size()) || ZSTD_decompress(px.data(), px.size(), packed.data(), packed.size()) != px.size()) return {};
    e.picture.w = e.w, e.picture.h = e.h;
    glGenTextures(1, &e.picture.texture);
    glBindTexture(GL_TEXTURE_2D, e.picture.texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, e.w, e.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    return e.picture;
}

void Close()
{
    Stop();
    Drop();
    wanted.clear();
}

// ---------------------------------------------------------------- the other program

namespace
{
enum Kind { Textures, Elements, Models, People, Scenes };
// A part's place in the game's picture, 448 x 192 of the DS's pixels (21:9): 16:9, from its left upper corner.
struct Shot { const char* part; Kind kind; float x, y, w; bool hud = false; };
struct Take_ { long at; std::vector<Shot> shots; };         // frames after the level came
struct Scene
{
    int area, group, stage, act;        // (Stage::getAreaID; an area of -1: the title)
    int x, y;                           // where the player begins
    int character;
    std::vector<Take_> takes;
};
const Scene kScenes[] = {
    // the title screen, which begins with the logo in its place
    {-1, 0, 0, 0, 0, 0, 0, {{90, {{"Logo", Elements, 112, 0, 240}}}}},
    // 1-1, at its first blocks
    {0, 0, 0, 0, 310, 300, 0, {{143, {{"Textures", Textures, 0, 0, 341, true}, {"Ground", Elements, 340, 133, 104}, {"Coins", Elements, 227, 68, 158}, {"HUD", Elements, 2, 0, 100, true},
                                      {"Enemies", Models, 206, 144, 64}, {"Backgrounds", Scenes, 0, 12, 260}, {"Mario", People, 161, 143, 66}}}}},
    // the end of the last castle
    {175, 7, 11, 2, 858, 330, 1, {{605, {{"Luigi", People, 386, 125, 66}, {"Peach", People, 366, 6, 76}, {"Bowser Jr.", People, 269, 121, 70}}},
                                  {753, {{"Bowser", People, 270, 48, 176}}}}},
};
constexpr long kJump = 31, kJumpEnds = 35;      // frames after the title came: the scene after it can be another one
constexpr int kSettles = 5;                     // frames of each look: until the game's picture is that of the packs, then one with the HUD and one without
constexpr int kLooks = 4;                       // for which nothing moves out of the pictures: more of them are taken in the scene played again

template <class T> void Set(const char* name, T value, int at = 0)
{
    if (const uint32_t where = game::Symbol(name)) game::At<T>(where + (uint32_t)(at * sizeof(T))) = value;
}

// The picture smaller, each new pixel the mean of what it covers.
std::vector<uint8_t> Smaller(const std::vector<uint8_t>& from, int w, int h, int nw, int nh)
{
    std::vector<float> across((size_t)nw * h * 3);
    std::vector<uint8_t> out((size_t)nw * nh * 4, 255);
    const auto covers = [](int i, int n, int of, auto&& each) {
        const float a = (float)i * of / n, b = (float)(i + 1) * of / n;
        for (int s = (int)a; s < of && s < b; s++) each(s, (std::min(b, s + 1.0f) - std::max(a, (float)s)) / (b - a));
    };
    for (int y = 0; y < h; y++)
        for (int x = 0; x < nw; x++)
            covers(x, nw, w, [&](int s, float part) { for (int c = 0; c < 3; c++) across[((size_t)y * nw + x) * 3 + c] += from[((size_t)y * w + s) * 4 + c] * part; });
    for (int y = 0; y < nh; y++)
        for (int x = 0; x < nw; x++)
        {
            float sum[3] = {};
            covers(y, nh, h, [&](int s, float part) { for (int c = 0; c < 3; c++) sum[c] += across[((size_t)s * nw + x) * 3 + c] * part; });
            for (int c = 0; c < 3; c++) out[((size_t)y * nw + x) * 4 + c] = (uint8_t)std::clamp(std::lround(sum[c]), 0L, 255L);
        }
    return out;
}
}

Maker::Maker(std::string folder, const Packs& packs) : folder(std::move(folder)), key(KeyOf(this->folder, packs))
{
    // The game's own look, also with each of the texture packs, then all that there is of each game.
    looks.push_back({});
    for (const std::string& t : packs.textures) looks.push_back({t, "", "", "", false});
    const size_t most = std::max({packs.elements.size(), packs.models.size(), packs.scenes.size()});
    const auto nth = [](const std::vector<std::string>& of, size_t i) { return i < of.size() ? of[i] : std::string(); };
    for (size_t i = 0; i < most; i++)
    {
        const std::string models = nth(packs.models, i);
        looks.push_back({"", nth(packs.elements, i), models, nth(packs.scenes, i), std::find(packs.people.begin(), packs.people.end(), models) != packs.people.end()});
    }
    Load();
}

// What is in the file already: of these packs, if it wasn't complete, it goes on from there.
void Maker::Load()
{
    std::ifstream f(fs::u8path(FileOf(folder)), std::ios::binary);
    std::string whose;
    std::vector<Listed> list;
    if (!ReadList(f, whose, list)) return;
    for (const Listed& l : list)
    {
        Made m{l.name, (int)l.w, (int)l.h, std::vector<char>(l.size)};
        if (!f.seekg((std::streamoff)l.at) || !f.read(m.packed.data(), (std::streamsize)l.size)) { old.clear(); return; }
        old.push_back(std::move(m));
    }
    int s = 0, b = 0;
    unsigned n = 0;
    const size_t line = whose.find('\n');
    if (sscanf(whose.c_str(), "part %d %d %u", &s, &b, &n) != 3 || whose.compare(line + 1, std::string::npos, key)) return;
    if (s < 0 || s >= (int)std::size(kScenes) || b < 0 || b >= (int)looks.size() || n > old.size()) return;
    scene = s, begins = b;
    made.assign(std::make_move_iterator(old.begin()), std::make_move_iterator(old.begin() + n));
    old.erase(old.begin(), old.begin() + n);
    fprintf(stderr, "previews: %u were made before\n", n);
}

bool Maker::At(long frame, int& take, int& look, int& step) const
{
    const auto& takes = kScenes[scene].takes;
    for (size_t i = 0; i < takes.size(); i++)
    {
        const long since = level < 0 ? -1 : frame - level - takes[i].at;
        if (since < 0 || since >= std::min((long)looks.size() - begins, (long)kLooks) * kSettles) continue;
        take = (int)i, look = begins + (int)(since / kSettles), step = (int)(since % kSettles);
        return true;
    }
    return false;
}

bool Maker::Restart(long frame)
{
    if (!next) return false;
    next = false;
    first = frame, title = level = -1;
    return true;
}

void Maker::Direct(long frame)
{
    const Scene& s = kScenes[scene];
    if (frame == first) game::SetValue(PC_TEST_PLACE, (uint32_t)s.x << 16 | (uint32_t)s.y);
    const uint32_t now = game::Symbol("_ZN5Scene14currentSceneIDE");
    const uint16_t shown = now && frame > first ? game::At<uint16_t>(now) : 0;
    if (title < 0 && shown == 4) title = frame;                     // SCENE_TITLE_SCREEN
    if (s.area < 0) { level = title; return; }
    if (level < 0 && shown == 3) level = frame;                     // SCENE_STAGE
    if (title < 0 || frame - title < kJump || frame - title > kJumpEnds) return;
    // (as Game::loadLevel in decomp/src/Game/Game.cpp)
    Set<uint8_t>("_ZN5Stage10stageGroupE", (uint8_t)s.group);
    Set<uint8_t>("_ZN5Stage7stageIDE", (uint8_t)s.stage);
    Set<uint8_t>("_ZN5Stage5actIDE", (uint8_t)s.act);
    Set<uint8_t>("_ZN5Stage13levelStartingE", 1);
    Set<uint8_t>("_ZN5Stage6statusE", 1);
    Set<int32_t>("_ZN5Stage12loadedAreaIDE", -1);
    Set<uint32_t>("_ZN4Game6vsModeE", 0);
    Set<uint32_t>("_ZN4Game5flagsE", 0x10);                         // FLAG_SINGLE_PLAYER
    Set<uint32_t>("_ZN4Game13localPlayerIDE", 0);
    Set<int32_t>("_ZN4Game11playerCountE", 1);
    Set<uint32_t>("_ZN4Game15playerSpawnMaskE", 1);
    for (int i = 0; i < 2; i++) Set<uint8_t>("_ZN4Game15playerCharacterE", (uint8_t)s.character, i), Set<uint8_t>("_ZN4Game13playerPowerupE", 1, i);
    Set<uint32_t>("_ZN5Scene17nextSceneSettingsE", 0xFF00u | (uint32_t)s.area << 16);
    Set<uint16_t>("_ZN5Scene11nextSceneIDE", 13);                   // SCENE_STAGE_INTRO
}

bool Maker::Change(long frame, std::map<std::string, std::string>& settings)
{
    int take, look, step;
    if (!At(frame, take, look, step) || step) return false;
    const Look& l = looks[(size_t)look];
    const auto set = [&](const char* name, const std::string& pack) { settings[name] = pack.empty() ? "off" : pack; };
    set("display.textures", l.textures);
    for (const char* name : {"display.ground", "display.elements", "display.hud", "display.logo"}) set(name, l.elements);
    set("display.models", l.models);
    set("display.scenes", l.scenes);
    for (const char* name : {"display.hd_mario", "display.hd_luigi", "display.hd_peach", "display.hd_bowser", "display.hd_bowser_jr"}) settings[name] = l.people ? l.models : "0";
    return true;
}

bool Maker::Wants(long frame)
{
    int step;
    if (finished || !At(frame, take, look, step) || step < kSettles - 2) return false;
    hud = step == kSettles - 2;
    return true;
}

void Maker::Take(render::GLRenderer& gl)
{
    const Scene& s = kScenes[scene];
    const Look& l = looks[(size_t)look];
    const int w = gl.Width(0), h = gl.Height();
    const float dot = h / 192.0f;
    for (const Shot& shot : s.takes[(size_t)take].shots)
    {
        if (shot.hud != hud) continue;
        const std::string& pack = shot.kind == Textures ? l.textures : shot.kind == Elements ? l.elements : shot.kind == Scenes ? l.scenes : shot.kind == People && !l.people ? "" : l.models;
        // (a texture pack's: how the part looks in it as the game has it. The textures' own row has no pictures of the other packs.)
        const bool own = l.elements.empty() && l.models.empty() && l.scenes.empty();
        if (pack.empty() && !own) continue;
        const int cw = std::min(w, (int)std::lround(shot.w * dot)), ch = std::min(h, cw * 9 / 16);
        const int x = std::clamp((int)std::lround(shot.x * dot), 0, w - cw), y = std::clamp((int)std::lround(shot.y * dot), 0, h - ch);
        std::vector<uint8_t> px((size_t)cw * ch * 4), rows(px.size());
        glBindFramebuffer(GL_READ_FRAMEBUFFER, gl.ScreenFbo(0));
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glReadPixels(x, h - y - ch, cw, ch, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        for (int r = 0; r < ch; r++) memcpy(&rows[(size_t)r * cw * 4], &px[(size_t)(ch - 1 - r) * cw * 4], (size_t)cw * 4);
        const int nw = std::min(cw, kWide), nh = std::min(ch, kHigh);
        const std::vector<uint8_t> small = Smaller(rows, cw, ch, nw, nh);
        std::vector<char> packed(ZSTD_compressBound(small.size()));
        packed.resize(ZSTD_compress(packed.data(), packed.size(), small.data(), small.size(), 6));
        made.push_back({NameOf(shot.part, own && shot.kind != Textures && !l.textures.empty() ? "/" + l.textures : pack), nw, nh, std::move(packed)});
    }
    const int ends = std::min((int)looks.size(), begins + kLooks);
    if (hud || look + 1 < ends || take + 1 < (int)s.takes.size()) return;
    next = true;
    if (ends < (int)looks.size()) begins = ends;
    else if (scene + 1 < (int)std::size(kScenes)) scene++, begins = 0;
    else finished = true;
    Save(finished);
}

void Maker::Save(bool all)
{
    std::vector<const Made*> list;
    for (const Made& m : made) list.push_back(&m);
    if (!all)
        for (const Made& o : old)
            if (std::none_of(made.begin(), made.end(), [&](const Made& m) { return m.name == o.name; })) list.push_back(&o);
    std::string head(kMagic, 8);
    const auto number = [&](auto v) { head.append((const char*)&v, sizeof v); };
    const auto text = [&](const std::string& s) { number((uint32_t)s.size()), head += s; };
    text((all ? "" : "part " + std::to_string(scene) + " " + std::to_string(begins) + " " + std::to_string(made.size()) + "\n") + key);
    number((uint32_t)list.size());
    uint64_t at = head.size();
    for (const Made* m : list) at += 4 + m->name.size() + 4 + 4 + 8 + 4;
    for (const Made* m : list)
    {
        text(m->name);
        number((uint32_t)m->w), number((uint32_t)m->h), number(at), number((uint32_t)m->packed.size());
        at += m->packed.size();
    }
    const fs::path to = fs::u8path(FileOf(folder));
    fs::path part = to;
    part += ".new";
    {
        std::ofstream f(part, std::ios::binary);
        f.write(head.data(), (std::streamsize)head.size());
        for (const Made* m : list) f.write(m->packed.data(), (std::streamsize)m->packed.size());
        if (!f.flush()) { fprintf(stderr, "previews: error: they can't be saved\n"); return; }
    }
    std::error_code e;
    for (int i = 0; i < 40; i++)                // (the menu may be reading the one before)
    {
        fs::rename(part, to, e);
        if (!e) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    if (e) fprintf(stderr, "previews: error: they can't be saved: %s\n", e.message().c_str());
    else if (!all) fprintf(stderr, "previews: so far %zu pictures\n", made.size());
    else fprintf(stderr, "previews: done, %zu pictures, %.1f MB\n", made.size(), at / 1e6);
}
}
