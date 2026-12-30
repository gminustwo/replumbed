// Making the HD packs, and those of the sounds (hd.h).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "hd.h"
#include "child.h"
#include "droid.h"
#include "place.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__ANDROID__)
#include <dlfcn.h>
#include <unistd.h>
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

std::string Kind(const fs::path& file)
{
    std::string kind = file.extension().u8string();
    for (char& c : kind) c = (char)tolower((unsigned char)c);
    return kind;
}

fs::path Maker(const std::string& programDir)
{
#ifdef _WIN32
    return fs::u8path(programDir) / "hd" / "nsmb-hd.exe";
#elif defined(__ANDROID__)
    // (beside the program's own library: Android starts programs from nowhere else)
    Dl_info own{};
    if (!dladdr((const void*)&Has, &own) || !own.dli_fname) return {};
    return fs::path(own.dli_fname).parent_path() / "libnsmb-hd.so";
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
fs::path user, unpacked;                // the folder that the packs go into, and where the maker has a game out of its archive meanwhile (it is large)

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
#ifdef __ANDROID__
    droid::Working(false);
#endif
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

bool IsWiiUFile(const std::string& name)
{
    const std::string kind = Kind(fs::u8path(name));
    return kind == ".wua" || kind == ".zip" || kind == ".7z";
}

std::string WiiUFiles(const std::string& folder)
{
    const fs::path f = fs::u8path(folder);
    std::error_code e;
    if (fs::is_regular_file(f, e)) return IsWiiUFile(folder) ? folder : std::string();
    for (const fs::path& at : {f, f / "content", f / "game" / "content"})
        if (fs::is_regular_file(at / "Common" / "actor" / "cobPack.szs", e) && fs::is_regular_file(at / "Common" / "layout" / "Title.szs", e)
            && fs::is_regular_file(at / "Common" / "course_res_pack" / "1-1.szs", e)) return at.u8string();
    return {};
}

bool HasWiiU(const std::string& file)
{
    const std::string kind = Kind(fs::u8path(file));
    if (kind == ".wua") return true;
    std::error_code e;
    const uint64_t size = fs::file_size(fs::u8path(file), e);
    std::ifstream in(fs::u8path(file), std::ios::binary);
    if (kind != ".zip" || e || !in || size < 64 << 20) return false;
    // (the list of a .zip's files is at its end)
    std::string end((size_t)std::min<uint64_t>(size, 4 << 20), '\0');
    in.seekg((std::streamoff)(size - end.size()));
    return in.read(end.data(), (std::streamsize)end.size()) && (end.find(".wua") != std::string::npos || end.find("Common/course_res_pack/1-1.szs") != std::string::npos);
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

bool Start(const std::string& programDir, const std::string& rom, const Sources& from, const std::string& userDir)
{
    if (Running()) return false;
    user = fs::u8path(userDir);
    std::vector<fs::path> args = {Maker(programDir), fs::u8path(rom), user};
    games.clear();
    std::string all;
    for (const auto& [option, source, pack] : {std::tuple{"--deluxe", &from.deluxe, kDeluxeName}, {"--wiiu", &from.wiiu, kWiiUName}, {"--wii", &from.wii, kWiiName}})
        if (!source->empty())
        {
            args.push_back(option), args.push_back(fs::u8path(*source)), games.push_back(pack);
            all += (all.empty() ? "" : " and ") + *source;
        }
    if (!from.wiiTextures.empty()) args.push_back("--wii-textures"), args.push_back(fs::u8path(from.wiiTextures));
    const std::vector<fs::path> logos = Logos(userDir);
    for (const fs::path& logo : logos) args.push_back("--logo"), args.push_back(logo);
    fprintf(stderr, "hd: making the packs from %s%s%s%s\n", all.c_str(), from.wiiTextures.empty() ? "" : ", with the textures of ", from.wiiTextures.c_str(),
            logos.empty() ? "" : ", with a picture of the logo");
    unpacked = fs::u8path(userDir) / ".unpacked";
    character = false;
    return Run(args);
}

bool IsCharacter(const std::string& file)
{
    const std::string kind = Kind(fs::u8path(file));
    return kind == ".glb" || kind == ".vrm" || kind == ".cue" || kind == ".bin" || kind == ".iso";
}

bool StartCharacter(const std::string& programDir, const std::string& rom, const std::string& file, const std::string& userDir)
{
    if (Running()) return false;
    user = fs::u8path(userDir);
    fprintf(stderr, "hd: a character from %s\n", file.c_str());
    const fs::path from = fs::u8path(file);
    character = true;
    name.clear();
    return Run({Maker(programDir), "--character", fs::u8path(rom), from, fs::u8path(userDir)});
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
#ifdef __ANDROID__
    // (how many processes it works with beside its first: each takes some hundred MB, and Android ends what takes too much)
    const long long memory = (long long)sysconf(_SC_PHYS_PAGES) * sysconf(_SC_PAGE_SIZE) >> 20;
    long long unused = memory;                          // (what other apps leave)
    if (FILE* const f = fopen("/proc/meminfo", "r"))
    {
        char line[128];
        while (fgets(line, sizeof line, f))
            if (long long kb; sscanf(line, "MemAvailable: %lld", &kb) == 1) unused = kb >> 10;
        fclose(f);
    }
    const int workers = std::min(memory < 5000 ? 1 : memory < 6500 ? 2 : memory < 9000 ? 3 : 4, unused < 1200 ? 1 : unused < 1900 ? 2 : 4);
    fprintf(stderr, "hd: %lld MB of memory, %lld not in use: %d at a time\n", memory, unused, workers);
    setenv("NSMB_WORKERS", std::to_string(workers).c_str(), 1);
    droid::Working(true);                               // (before it: it may end at once)
#endif
    if (maker.Start(args, Line, End, why)) return true;
#ifdef __ANDROID__
    droid::Working(false);
#endif
    fprintf(stderr, "hd: error: the maker did not start (%s)\n", why.c_str());
    return false;
}

// (the maker does it too, if it is not stopped)
static void Clean()
{
    std::error_code e;
    if (!unpacked.empty()) fs::remove_all(unpacked, e);
    unpacked.clear();
}

// What it had begun: files with ".new" after a pack's name, up to 500 MB.
static void Drop()
{
    std::vector<std::pair<std::string, std::string>> begun = {{"characters/", ".nsmbcharacter"}};
    begun.insert(begun.end(), std::begin(kPacks), std::end(kPacks));
    for (int tries = 0; tries < 20; ++tries)
    {
        bool left = false;
        std::error_code e;
        for (const auto& [folder, ending] : begun)
            for (const auto& f : fs::directory_iterator(user / folder, e))
                if (f.path().filename().u8string().find(ending + ".new") != std::string::npos)
                {
                    std::error_code no;
                    if (!fs::remove(f.path(), no) && no) left = true;
                }
        if (!left) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));     // (one of its processes hasn't let go of it yet)
    }
    fprintf(stderr, "hd: some of what it had begun could not be deleted\n");
}

void Stop()
{
    const bool runs = maker.Running();
    if (maker.Running()) fprintf(stderr, "hd: stopped\n");
#ifdef __ANDROID__
    if (maker.Running()) droid::Working(false);
#endif
    maker.Stop();
    Clean();
    if (runs) Drop();
}

bool Running() { return maker.Running() || ended; }             // (until its end is taken)
float Progress() { return progress; }

bool Ended(std::string& problem)
{
    if (!ended.exchange(false)) return false;
    maker.Join();
    Clean();
    problem = trouble;
    if (!problem.empty()) Drop();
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
