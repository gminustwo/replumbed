// Making the HD packs, and those of the sounds (hd.h).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "hd.h"
#include "child.h"
#include "place.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace hd
{
namespace
{
// Each game's packs: the folder in the user folder, and how their names end.
const std::pair<const char*, const char*> kPacks[] = {{"elements/", ".nsmbhd"}, {"models/", ".nsmbmodels"}, {"scenes/", ".nsmbscenes"}, {"sounds/", ".nsmbsounds"}};
std::vector<std::string> games;         // the names of those that are made

bool Has(const fs::path& folder)
{
    std::error_code e;
    for (const char* file : {"Pack/Layout.pack", "Pack/cobPack.pack", "Pack/jyotyuActorPack.pack", "Font/BmpFont_US.szs", "Unit/Pa0_jyotyu.szs"})
        if (!fs::is_regular_file(folder / file, e)) return false;
    return true;
}

fs::path Maker(const std::string& programDir)
{
#ifdef _WIN32
    return fs::u8path(programDir) / "hd" / "nsmb-hd.exe";
#elif defined(__ANDROID__)
    return {};                                          // (packs and characters are made on a PC or a Mac)
#elif defined(__APPLE__)
    std::error_code e;
    const fs::path own = fs::u8path(place::Program()).parent_path().parent_path() / "Resources" / "hd" / "nsmb-hd";
    return fs::exists(own, e) ? own : fs::u8path(programDir) / "hd" / "nsmb-hd";
#else
    // (in an AppImage the program is not in the AppImage's own folder)
    std::error_code e;
    const fs::path own = fs::read_symlink("/proc/self/exe", e).parent_path() / "hd" / "nsmb-hd";
    return !e && fs::exists(own, e) ? own : fs::u8path(programDir) / "hd" / "nsmb-hd";
#endif
}

// Steam's picture of the game's logo, if the player gave the program's shortcut one: the title's logo is made from it.
std::vector<fs::path> Logos(const std::string& userDir)
{
    std::vector<fs::path> out;
    std::error_code e;
    if (const fs::path own = fs::u8path(userDir) / "logo.png"; fs::exists(own, e)) out.push_back(own);
    const char* id = getenv("SteamGameId");
    const unsigned long long game = id ? strtoull(id, nullptr, 10) : 0;
    if (!(game >> 32)) return out;                      // (not from a shortcut of the player's)
    const std::string name = std::to_string(game >> 32) + "_logo.png";
    std::vector<fs::path> steam;
    if (const char* path = getenv("SteamPath")) steam.push_back(fs::u8path(path));
#ifdef _WIN32
    wchar_t path[1024];
    DWORD size = sizeof path;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, nullptr, path, &size) == ERROR_SUCCESS) steam.push_back(path);
#else
    if (const char* home = getenv("HOME"))
        for (const char* place : {".local/share/Steam", ".steam/steam", "Library/Application Support/Steam"}) steam.push_back(fs::path(home) / place);
#endif
    for (const fs::path& s : steam)
        for (const auto& user : fs::directory_iterator(s / "userdata", e))
            if (const fs::path logo = user.path() / "config" / "grid" / name; fs::exists(logo, e))
            {
                out.push_back(logo);
                return out;
            }
    return out;
}

// ---------------------------------------------------------------- the maker's process

Child maker;
std::atomic<bool> ended{false};
std::atomic<float> progress{0.0f};
std::string trouble, name;              // (of the maker's thread, until ended; the character's)
bool character = false, done = false;

void Line(std::string line)
{
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (line.compare(0, 9, "progress ") == 0)
    {
        progress = std::clamp((float)atof(line.c_str() + 9), 0.0f, 1.0f);
        return;
    }
    if (line == "done") done = true;
    else if (line.compare(0, 7, "error: ") == 0) trouble = line.substr(7);
    else if (line.compare(0, 5, "name ") == 0) name = line.substr(5);
    if (!line.empty()) fprintf(stderr, "hd: %s\n", line.c_str());
}

void End()
{
    if (!done && trouble.empty()) trouble = "It ended early (the log has more).";
    ended = true;
}
}

std::string GameFiles(const std::string& folder)
{
    const fs::path f = fs::u8path(folder);
    std::error_code e;
    for (const fs::path& at : {f, f / "romfs", f / "game" / "romfs"})
        if (Has(at)) return at.u8string();
    for (const fs::path& at : {f / "extracted", f})         // (extracted/reluxe/romfs)
        for (const auto& inside : fs::directory_iterator(at, fs::directory_options::skip_permission_denied, e))
            if (Has(inside.path() / "romfs")) return (inside.path() / "romfs").u8string();
    return {};
}

std::string WiiFiles(const std::string& folder)
{
    const fs::path f = fs::u8path(folder);
    std::error_code e;
    for (const fs::path& at : {f, f / "files", f / "game" / "files", f / "DATA" / "files"})
        if (fs::is_regular_file(at / "Object" / "crow.arc", e) && fs::is_regular_file(at / "Object" / "jump_step.arc", e)) return at.u8string();
    return {};
}

// Whether there is a file tex1_... in the folder or up to three further down; the folders of other games aren't looked into.
static bool HasTextures(const fs::path& folder)
{
    std::error_code e;
    std::deque<std::pair<fs::path, int>> todo = {{folder, 0}};
    for (int looked = 0; !todo.empty(); todo.pop_front())
        for (const auto& f : fs::directory_iterator(todo.front().first, fs::directory_options::skip_permission_denied, e))
        {
            if (++looked > 2000) return false;
            const std::string name = f.path().filename().u8string();
            if (f.is_directory(e))
            {
                const bool game = (name.size() == 3 || name.size() == 6) && name.compare(0, 3, "SMN") != 0
                               && std::all_of(name.begin(), name.end(), [](unsigned char c) { return isupper(c) || isdigit(c); });
                if (todo.front().second < 3 && !game) todo.push_back({f.path(), todo.front().second + 1});
            }
            else if (name.compare(0, 5, "tex1_") == 0) return true;
        }
    return false;
}

std::string WiiTextures(const std::string& folder)
{
    const fs::path f = fs::u8path(folder);
    std::error_code e;
    for (const auto& inside : fs::directory_iterator(f, fs::directory_options::skip_permission_denied, e))
        if (inside.path().filename().u8string().compare(0, 3, "SMN") == 0 && inside.is_directory(e) && HasTextures(inside.path())) return inside.path().u8string();
    return HasTextures(f) ? f.u8string() : std::string();
}

std::string DolphinsTextures()
{
    std::vector<fs::path> own;
#ifdef _WIN32
    wchar_t path[1024];
    DWORD size = sizeof path;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Dolphin Emulator", L"UserConfigPath", RRF_RT_REG_SZ, nullptr, path, &size) == ERROR_SUCCESS) own.push_back(path);
    size = sizeof path;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders", L"Personal", RRF_RT_REG_SZ, nullptr, path, &size) == ERROR_SUCCESS)
        own.push_back(fs::path(path) / "Dolphin Emulator");
    if (const wchar_t* data = _wgetenv(L"APPDATA")) own.push_back(fs::path(data) / "Dolphin Emulator");
#else
    if (const char* data = getenv("XDG_DATA_HOME")) own.push_back(fs::path(data) / "dolphin-emu");
    if (const char* home = getenv("HOME"))
        for (const char* place : {".local/share/dolphin-emu", ".var/app/org.DolphinEmu.dolphin-emu/data/dolphin-emu", ".dolphin-emu",
                                  "Library/Application Support/Dolphin"}) own.push_back(fs::path(home) / place);
#endif
    std::error_code e;
    for (const fs::path& at : own)
        for (const auto& pack : fs::directory_iterator(at / "Load" / "Textures", fs::directory_options::skip_permission_denied, e))
        {
            const std::string name = pack.path().filename().u8string();
            bool its = name.compare(0, 3, "SMN") == 0;
            if (!its)                                   // (any name, and in it a list of the games it is for)
                for (const auto& game : fs::directory_iterator(pack.path() / "gameids", e))
                    its = its || game.path().filename().u8string().compare(0, 3, "SMN") == 0;
            if (its && HasTextures(pack.path())) return pack.path().u8string();
        }
    return {};
}

std::string Nearby(const std::string& programDir, Finder files)
{
    std::error_code e;
    const fs::path own = fs::u8path(programDir);
    for (const fs::path& at : {own.parent_path(), own.parent_path().parent_path()})
        if (!at.empty() && at != at.root_path())
            for (const auto& f : fs::directory_iterator(at, fs::directory_options::skip_permission_denied, e))
                if (f.is_directory(e) && !files(f.path().u8string()).empty()) return f.path().u8string();
    return {};
}

bool CanMake(const std::string& programDir)
{
    std::error_code e;
    return fs::is_regular_file(Maker(programDir), e);
}

static bool Run(const std::vector<fs::path>& args);

bool Start(const std::string& programDir, const std::string& rom, const std::string& deluxe, const std::string& wii, const std::string& wiiTextures,
           const std::string& userDir)
{
    if (Running()) return false;
    std::vector<fs::path> args = {Maker(programDir), fs::u8path(rom), fs::u8path(userDir)};
    games.clear();
    if (!deluxe.empty()) args.push_back("--deluxe"), args.push_back(fs::u8path(deluxe)), games.push_back(kDeluxeName);
    if (!wii.empty()) args.push_back("--wii"), args.push_back(fs::u8path(wii)), games.push_back(kWiiName);
    if (!wiiTextures.empty()) args.push_back("--wii-textures"), args.push_back(fs::u8path(wiiTextures));
    const std::vector<fs::path> logos = Logos(userDir);
    for (const fs::path& logo : logos) args.push_back("--logo"), args.push_back(logo);
    fprintf(stderr, "hd: making the packs from %s%s%s%s%s%s\n", deluxe.c_str(), wii.empty() || deluxe.empty() ? "" : " and ", wii.c_str(),
            wiiTextures.empty() ? "" : ", with the textures of ", wiiTextures.c_str(), logos.empty() ? "" : ", with a picture of the logo");
    character = false;
    return Run(args);
}

static std::string Kind(const fs::path& file)
{
    std::string kind = file.extension().u8string();
    for (char& c : kind) c = (char)tolower((unsigned char)c);
    return kind;
}

bool IsCharacter(const std::string& file)
{
    const std::string kind = Kind(fs::u8path(file));
    return kind == ".nsmbcharacter" || kind == ".glb" || kind == ".vrm" || kind == ".cue" || kind == ".bin" || kind == ".iso";
}

bool StartCharacter(const std::string& programDir, const std::string& rom, const std::string& file, const std::string& userDir)
{
    if (Running()) return false;
    fprintf(stderr, "hd: a character from %s\n", file.c_str());
    const fs::path from = fs::u8path(file);
    character = true;
    name.clear();
    if (Kind(from) != ".nsmbcharacter") return Run({Maker(programDir), "--character", fs::u8path(rom), from, fs::u8path(userDir)});
    maker.Join();
    name = from.stem().u8string();
    trouble.clear();
    std::error_code e;
    const fs::path folder = fs::u8path(userDir) / "characters";
    fs::create_directories(folder, e);
    if (!fs::copy_file(from, folder / fs::u8path(name + ".nsmbcharacter.new"), fs::copy_options::overwrite_existing, e)) trouble = "The file could not be copied.";
    ended = true;
    return true;
}

bool MakesCharacter() { return character; }
const std::string& Character() { return name; }

static bool Run(const std::vector<fs::path>& args)
{
    maker.Join();
    ended = done = false;
    progress = 0;
    trouble.clear();
    std::string why;
    if (maker.Start(args, Line, End, why)) return true;
    fprintf(stderr, "hd: error: the maker did not start (%s)\n", why.c_str());
    return false;
}

void Stop()
{
    if (maker.Running()) fprintf(stderr, "hd: stopped\n");
    maker.Stop();
}

bool Running() { return maker.Running() || ended; }             // (until its end is taken)
float Progress() { return progress; }

bool Ended(std::string& problem)
{
    if (!ended.exchange(false)) return false;
    maker.Join();
    problem = trouble;
    return true;
}

bool Take(const std::string& userDir)
{
    std::vector<std::string> packs;
    if (character) packs = {"characters/" + name + ".nsmbcharacter"};
    else
        for (const std::string& game : games)
            for (const auto& [folder, ending] : kPacks) packs.push_back(folder + game + ending);
    for (const std::string& pack : packs)
    {
        const fs::path to = fs::u8path(userDir) / fs::u8path(pack);
        fs::path from = to;
        from += ".new";
        std::error_code e;
        if (pack.compare(0, 7, "sounds/") == 0 && !fs::exists(from, e)) continue;       // (that game's folder has none)
        fs::rename(from, to, e);
        if (e)
        {
            fprintf(stderr, "hd: error: %s could not be put in its place: %s\n", pack.c_str(), e.message().c_str());
            return false;
        }
    }
    return true;
}
}
