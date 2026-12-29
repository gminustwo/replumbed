// What the player gives the start screen to add (added.h).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "added.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>

#include <zlib.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif !defined(__ANDROID__)
#include <csignal>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

#include "mods.h"
#include "patch.h"

namespace fs = std::filesystem;

namespace added
{
namespace
{
using patch::Bytes;

constexpr uint64_t kMostPatch = 256u << 20;             // bytes: of a patch
constexpr uint64_t kMostAll = 4ull << 30;               // of what is in an archive
constexpr uint32_t kMostFiles = 20000;
constexpr size_t kStart = 0x4200;                       // enough of a file to know a patch, the game's ROM or a save file

struct PackKind { const char* ending; const char* start; const char* folder; };
const PackKind kPacks[] = {{".nsmbhd", "NSMBHD01", "textures"}, {".nsmbhd", "NSMBHD02", "elements"}, {".nsmbhd", "NSMBHD03", "elements"}, {".nsmbhd", "NSMBHD04", "elements"},
                           {".nsmbmodels", "NSMBMODL", "models"}, {".nsmbscenes", "NSMBSCEN", "scenes"}, {".nsmbsounds", "NSMBSND1", "sounds"},
                           {".nsmbcharacter", "NSMBMODL", "characters"}};

std::string EndingOf(const std::string& name)
{
    const size_t dot = name.rfind('.');
    std::string s = dot == std::string::npos ? "" : name.substr(dot);
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
    return s;
}

uint32_t Get(const uint8_t* p, int bytes)
{
    uint32_t v = 0;
    while (bytes--) v = v << 8 | p[bytes];
    return v;
}

// Whether they are characters in UTF-8 (the older archives have letters of one country's Windows).
bool IsUtf8(const std::string& s)
{
    for (size_t i = 0; i < s.size(); i++)
    {
        const uint8_t c = (uint8_t)s[i];
        const int more = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -1;
        if (more < 0 || i + (size_t)more >= s.size()) return false;
        const uint8_t next = more ? (uint8_t)s[i + 1] : 0;
        if ((c == 0xE0 && next < 0xA0) || (c == 0xED && next > 0x9F) || (c == 0xF0 && next < 0x90) || (c == 0xF4 && next > 0x8F)) return false;
        for (int k = 0; k < more; k++) if (((uint8_t)s[++i] & 0xC0) != 0x80) return false;
    }
    return true;
}

// What an archive has, each folder of it as a numbered one in `to` (the files that belong to a model are beside it). Its names and lengths
// are somebody else's: nothing is taken from them unchecked.
bool Unzip(const fs::path& archive, const fs::path& to, const std::atomic<bool>& stop)
{
    std::error_code e;
    const uint64_t all = fs::file_size(archive, e);
    std::ifstream in(archive, std::ios::binary);
    if (e || !in || all < 22) return false;
    const auto read = [&](uint64_t from, void* out, size_t size) {
        if (from > all || size > all - from) return false;
        in.clear();
        in.seekg((std::streamoff)from);
        return (bool)in.read((char*)out, (std::streamsize)size);
    };
    Bytes tail((size_t)std::min<uint64_t>(all, 22 + 65535));
    if (!read(all - tail.size(), tail.data(), tail.size())) return false;
    size_t end = tail.size() - 22;
    while (Get(&tail[end], 4) != 0x06054B50) if (end-- == 0) return false;
    const uint32_t count = Get(&tail[end + 10], 2);
    Bytes list(std::min<uint64_t>(Get(&tail[end + 12], 4), all));
    if (count > kMostFiles || !read(Get(&tail[end + 16], 4), list.data(), list.size())) return false;
    std::map<std::string, int> folders;
    Bytes packed(1 << 18), data(1 << 18);
    uint64_t written = 0;
    size_t at = 0;
    for (uint32_t i = 0; i < count && !stop; i++)
    {
        if (at + 46 > list.size() || Get(&list[at], 4) != 0x02014B50) return false;
        const uint32_t flags = Get(&list[at + 8], 2), method = Get(&list[at + 10], 2), sum = Get(&list[at + 16], 4), size = Get(&list[at + 24], 4),
                       nameSize = Get(&list[at + 28], 2), more = Get(&list[at + 30], 2) + Get(&list[at + 32], 2), head = Get(&list[at + 42], 4);
        uint32_t left = Get(&list[at + 20], 4);
        if (at + 46 + nameSize > list.size()) return false;
        std::string name((const char*)&list[at + 46], nameSize), folder;
        at += 46 + (size_t)nameSize + more;
        if (const size_t slash = name.find_last_of("/\\"); slash != std::string::npos) folder = name.substr(0, slash), name = name.substr(slash + 1);
        // (a Mac's second file for each has the same ending)
        if (name.empty() || name.rfind("._", 0) == 0 || size < 17 || (flags & 1) || (method != 0 && method != 8)) continue;
        if (!IsUtf8(name)) for (char& c : name) if ((uint8_t)c >= 0x80) c = '_';
        const std::string ending = EndingOf(name);
        name = mods::Clean(name.substr(0, name.size() - ending.size())) + mods::Clean("x" + ending).substr(1);
        uint8_t local[30];
        if (!read(head, local, sizeof local) || Get(local, 4) != 0x04034B50) return false;
        uint64_t from = (uint64_t)head + 30 + Get(&local[26], 2) + Get(&local[28], 2);
        if (from > all || left > all - from) continue;
        if ((written += size) > kMostAll) return false;
        const fs::path in_ = to / std::to_string(folders.try_emplace(folder, (int)folders.size()).first->second), file = in_ / fs::u8path(name);
        fs::create_directories(in_, e);
        std::ofstream out(file, std::ios::binary);
        z_stream z{};
        if (method == 8 && inflateInit2(&z, -15) != Z_OK) return false;
        uint32_t crc = 0;
        uint64_t made = 0;
        bool good = (bool)out;
        while (good && left && !stop)
        {
            const uint32_t n = std::min<uint32_t>(left, (uint32_t)packed.size());
            if (!read(from, packed.data(), n)) { good = false; break; }
            from += n;
            left -= n;
            z.next_in = packed.data();
            z.avail_in = n;
            int r = Z_OK;
            do
            {
                z.next_out = data.data();
                z.avail_out = (uInt)data.size();
                if (method == 8) r = inflate(&z, Z_NO_FLUSH);
                const uint32_t had = method == 8 ? (uint32_t)data.size() - z.avail_out : n;
                const uint8_t* const from_ = method == 8 ? data.data() : packed.data();
                good = (r == Z_OK || r == Z_STREAM_END || r == Z_BUF_ERROR) && (made += had) <= size;
                if (!good) break;
                crc = (uint32_t)crc32(crc, from_, had);
                out.write((const char*)from_, had);
                good = (bool)out;
            } while (good && method == 8 && r == Z_OK && z.avail_out == 0);
            if (r == Z_STREAM_END) break;
        }
        if (method == 8) inflateEnd(&z);
        out.close();
        if (good && !out) return false;                 // (the disk is full)
        if (!good || made != size || crc != sum) fs::remove(file, e);
    }
    return !stop;
}

// A .rar's or a .7z's, with the system's own tool for them (Windows 11's and macOS's tar knows them, SteamOS has it as bsdtar).
bool UnpackWithTool(const fs::path& archive, const fs::path& to, const std::atomic<bool>& stop)
{
#if defined(_WIN32)
    wchar_t system[MAX_PATH];
    if (!GetSystemDirectoryW(system, MAX_PATH)) return false;
    const std::wstring tool = std::wstring(system) + L"\\tar.exe";
    std::wstring line = L"\"" + tool + L"\" -xf \"" + fs::absolute(archive).wstring() + L"\" -C \"" + fs::absolute(to).wstring() + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(tool.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return false;
    DWORD code = 1;
    while (WaitForSingleObject(pi.hProcess, 50) == WAIT_TIMEOUT) if (stop) TerminateProcess(pi.hProcess, 1);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
#elif !defined(__ANDROID__)
    const std::string from = fs::absolute(archive).string(), into = fs::absolute(to).string();
    const char* const args[] = {"bsdtar", "-xf", from.c_str(), "-C", into.c_str(), nullptr};
    pid_t child = 0, ended = 0;
    int how = 0;
    if (posix_spawnp(&child, "bsdtar", nullptr, nullptr, const_cast<char* const*>(args), environ) != 0) return false;
    while ((ended = waitpid(child, &how, WNOHANG)) == 0)
    {
        if (stop) kill(child, SIGKILL);
        usleep(50000);
    }
    return ended == child && WIFEXITED(how) && WEXITSTATUS(how) == 0;
#else
    (void)archive, (void)to, (void)stop;
    return false;
#endif
}

// Whether something can be done with it, and what it is then.
bool Know(const fs::path& path, File& f)
{
    std::error_code e;
    const uint64_t size = fs::file_size(path, e);
    if (e || size < 17) return false;
    std::ifstream in(path, std::ios::binary);
    Bytes start((size_t)std::min<uint64_t>(size, kStart));
    if (!in.read((char*)start.data(), (std::streamsize)start.size())) return false;
    f.path = path.u8string();
    f.name = path.filename().u8string();
    f.ending = EndingOf(f.name);
    for (const PackKind& p : kPacks)
        if (f.ending == p.ending && !memcmp(start.data(), p.start, 8))
        {
            f.kind = Kind::Pack;
            f.folder = p.folder;
            return true;
        }
    if (f.ending == ".wua" || (f.name == "1-1.szs" && path.parent_path().filename() == "course_res_pack"))
    {
        f.kind = Kind::Game;
        return true;
    }
    if (f.ending == ".glb" || f.ending == ".vrm")
    {
        f.kind = Kind::Model;
        return !memcmp(start.data(), "glTF", 4);
    }
    const char* const patch = mods::KindOf(start);
    if (!patch || size > kMostPatch) return false;
    f.kind = !strcmp(patch, ".sav") ? Kind::Save : Kind::Patch;
    f.ending = patch;
    return true;
}

// NAME_fire.glb beside NAME.glb is how that one looks at times, not a character of its own (hd.h).
bool IsLook(const fs::path& path)
{
    const std::string stem = path.stem().u8string();
    std::error_code e;
    for (const char* look : {"_fire", "_shell", "_star"})
        if (const size_t n = strlen(look); stem.size() > n && !stem.compare(stem.size() - n, n, look) &&
            fs::exists(path.parent_path() / fs::u8path(stem.substr(0, stem.size() - n) + path.extension().u8string()), e))
            return true;
    return false;
}
}

bool IsArchive(const std::string& path)
{
    const std::string ending = EndingOf(path);
    return ending == ".zip" || ending == ".7z" || ending == ".rar";
}

bool IsPack(const std::string& path)
{
    const std::string ending = EndingOf(path);
    return std::any_of(std::begin(kPacks), std::end(kPacks), [&](const PackKind& p) { return ending == p.ending; });
}

std::string Open(const std::string& path, const std::string& work, std::vector<File>& files, const std::atomic<bool>& stop)
{
    files.clear();
    const fs::path file = fs::u8path(path), to = fs::u8path(work);
    char start[4] = {};
    if (!std::ifstream(file, std::ios::binary).read(start, 4)) return "The file could not be read.";
    const bool zip = !memcmp(start, "PK\3\4", 4), other = !memcmp(start, "7z\xBC\xAF", 4) || !memcmp(start, "Rar!", 4);
    if (!zip && !other)
    {
        File f;
        if (Know(file, f)) return files.push_back(std::move(f)), "";
        return mods::IsSave(path) ? " is not a save file of the game." : IsPack(path) ? " is not a pack" : " is not a patch of the game.";
    }
    std::error_code e;
    fs::remove_all(to, e);
    fs::create_directories(to, e);
    if (e) return "The file could not be unpacked.";
    if (zip && !Unzip(file, to, stop)) return " could not be unpacked.";
    if (other && !UnpackWithTool(file, to, stop)) return ": unpack it first, then add what is in it.";
    for (auto f = fs::recursive_directory_iterator(to, e); !e && f != fs::recursive_directory_iterator(); f.increment(e))
    {
        std::error_code none;
        File found;
        if (!f->is_symlink(none) && f->is_regular_file(none) && f->path().filename().u8string().rfind("._", 0) != 0 && Know(f->path(), found) &&
            !(found.kind == Kind::Model && IsLook(f->path())))
            files.push_back(std::move(found));
    }
    std::sort(files.begin(), files.end(), [](const File& a, const File& b) { return a.name < b.name; });
    return files.empty() ? " has nothing for the game in it." : "";
}

std::string Place(const std::vector<File>& files, const std::string& work, const std::string& userDir)
{
    for (const File& f : files)
    {
        if (f.kind != Kind::Pack) continue;
        std::error_code e;
        const fs::path folder = fs::u8path(userDir) / f.folder, to = folder / fs::u8path(f.name + ".new");
        fs::create_directories(folder, e);
        fs::remove(to, e);
        if (f.path.rfind(fs::u8path(work).u8string(), 0) == 0) fs::rename(fs::u8path(f.path), to, e);
        else fs::copy_file(fs::u8path(f.path), to, e);
        if (!e) continue;
        fprintf(stderr, "start: error: %s could not be copied: %s\n", f.name.c_str(), e.message().c_str());
        for (const File& g : files) if (g.kind == Kind::Pack) fs::remove(fs::u8path(userDir) / g.folder / fs::u8path(g.name + ".new"), e);
        return "The file could not be copied.";
    }
    return "";
}
}
