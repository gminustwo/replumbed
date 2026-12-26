// Mods of the game itself (mods.h).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "mods.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

#include <zlib.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif !defined(__ANDROID__)
#include <spawn.h>
#include <sys/wait.h>
extern char** environ;
#endif

namespace fs = std::filesystem;

namespace mods
{
namespace
{
using patch::Bytes;

const char* const kEndings[] = {".xdelta", ".bps", ".ups", ".ips", ".ppf", ".nmp", ".nds"};
const char* const kSaves[] = {".sav", ".srm", ".dsv"};
constexpr size_t kSaveSize = 8192;                      // bytes: of the game's own; an emulator's or a card's can have more behind it
constexpr uint64_t kMost = 256u << 20;                  // bytes: of a file, or of what is in an archive

std::string Lower(std::string s)
{
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
    return s;
}
std::string EndingOf(const std::string& name)
{
    const size_t dot = name.rfind('.');
    return dot == std::string::npos ? "" : Lower(name.substr(dot));
}
std::string StemOf(const std::string& name) { return name.substr(0, name.rfind('.')); }

bool Read(const fs::path& path, Bytes& out)
{
    std::error_code e;
    const uint64_t size = fs::file_size(path, e);
    if (e || size > kMost) return false;
    std::ifstream in(path, std::ios::binary);
    out.resize((size_t)size);
    return in && (size == 0 || in.read((char*)out.data(), (std::streamsize)size));
}

// The game's save file has everything twice, each with a checksum and this name in front.
bool HasSave(const Bytes& d)
{
    return d.size() >= kSaveSize && (!memcmp(&d[2], "Mario2d", 8) || !memcmp(&d[kSaveSize / 2 + 2], "Mario2d", 8));
}

// By what a file starts with (its name can end as anything: .vcdiff, .delta, .patch).
const char* KindOf(const Bytes& d)
{
    const auto starts = [&](const char* with) { return d.size() > 16 && !memcmp(d.data(), with, strlen(with)); };
    return patch::IsRom(d) ? ".nds" : starts("\xD6\xC3\xC4") ? ".xdelta" : starts("BPS1") ? ".bps" : starts("UPS1") ? ".ups"
        : starts("PATCH") ? ".ips" : starts("PPF") ? ".ppf" : starts("\x15NSMBe") ? ".nmp" : HasSave(d) ? ".sav" : nullptr;
}

uint32_t Get(const uint8_t* p, int bytes)
{
    uint32_t v = 0;
    while (bytes--) v = v << 8 | p[bytes];
    return v;
}

struct Entry { std::string name; Bytes data; };

// What an archive has that is a patch. Its lengths are somebody else's: nothing is taken from them unchecked.
bool Unzip(const Bytes& zip, std::vector<Entry>& out)
{
    size_t end = zip.size() < 22 ? 0 : zip.size() - 22;
    const size_t last = end > 65557 ? end - 65557 : 0;
    if (zip.size() < 22) return false;
    while (Get(&zip[end], 4) != 0x06054B50) if (end-- == last) return false;
    const uint32_t count = Get(&zip[end + 10], 2);
    size_t at = Get(&zip[end + 16], 4);
    uint64_t all = 0;
    for (uint32_t i = 0; i < count; i++)
    {
        if (at + 46 > zip.size() || Get(&zip[at], 4) != 0x02014B50) return false;
        const uint32_t flags = Get(&zip[at + 8], 2), method = Get(&zip[at + 10], 2), sum = Get(&zip[at + 16], 4), packed = Get(&zip[at + 20], 4),
                       size = Get(&zip[at + 24], 4), nameSize = Get(&zip[at + 28], 2), more = Get(&zip[at + 30], 2) + Get(&zip[at + 32], 2);
        const size_t head = Get(&zip[at + 42], 4);
        if (at + 46 + nameSize > zip.size()) return false;
        std::string name((const char*)&zip[at + 46], nameSize);
        at += 46 + (size_t)nameSize + more;
        const size_t slash = name.find_last_of("/\\");
        if (slash != std::string::npos) name = name.substr(slash + 1);
        // (a Mac's second file for each has the same ending)
        if (name.empty() || name.rfind("._", 0) == 0 || size < 17 || (flags & 1)) continue;
        if (head + 30 > zip.size() || Get(&zip[head], 4) != 0x04034B50) return false;
        const size_t from = head + 30 + Get(&zip[head + 26], 2) + Get(&zip[head + 28], 2);
        if (from > zip.size() || packed > zip.size() - from || (method != 0 && method != 8)) continue;
        if ((all += size) > kMost) return false;
        Bytes data(size);
        if (method == 0)
        {
            if (packed != size) continue;
            memcpy(data.data(), &zip[from], size);
        }
        else
        {
            z_stream z{};
            if (inflateInit2(&z, -15) != Z_OK) return false;
            z.next_in = const_cast<Bytef*>(&zip[from]);
            z.avail_in = packed;
            z.next_out = data.data();
            z.avail_out = size;
            const int r = inflate(&z, Z_FINISH);
            inflateEnd(&z);
            if (r != Z_STREAM_END || z.total_out != size) continue;
        }
        if ((uint32_t)crc32(0, data.data(), size) != sum) continue;
        if (KindOf(data)) out.push_back({std::move(name), std::move(data)});
    }
    return true;
}

// What is in a .rar or a .7z, with the system's own tool for them (Windows 11's and macOS's tar knows them, SteamOS has it as bsdtar).
bool UnpackWithTool(const fs::path& archive, const fs::path& to)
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
    if (WaitForSingleObject(pi.hProcess, 60000) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
    else TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
#elif !defined(__ANDROID__)
    const std::string from = fs::absolute(archive).string(), into = fs::absolute(to).string();
    const char* const args[] = {"bsdtar", "-xf", from.c_str(), "-C", into.c_str(), nullptr};
    pid_t child = 0;
    int how = 0;
    return posix_spawnp(&child, "bsdtar", nullptr, nullptr, const_cast<char* const*>(args), environ) == 0 && waitpid(child, &how, 0) == child &&
           WIFEXITED(how) && WEXITSTATUS(how) == 0;
#else
    (void)archive, (void)to;
    return false;
#endif
}

bool Unpack(const fs::path& archive, const fs::path& work, std::vector<Entry>& out)
{
    std::error_code e;
    fs::remove_all(work, e);
    fs::create_directories(work, e);
    const bool good = !e && UnpackWithTool(archive, work);
    if (good)
        for (auto f = fs::recursive_directory_iterator(work, e); !e && f != fs::recursive_directory_iterator(); f.increment(e))
        {
            const std::string name = f->path().filename().u8string();
            std::error_code none;
            Bytes data;
            if (!f->is_symlink(none) && f->is_regular_file(none) && name.rfind("._", 0) != 0 && Read(f->path(), data) && KindOf(data)) out.push_back({name, std::move(data)});
        }
    fs::remove_all(work, e);
    return good;
}

// The title that the DS's menu shows for a ROM, less its last line (who made it).
std::string TitleOf(const Bytes& rom)
{
    const size_t at = rom.size() > 0x200 ? (size_t)Get(&rom[0x68], 4) + 0x340 : 0;
    std::string s;
    if (!at || at + 256 > rom.size()) return s;
    size_t last = std::string::npos;
    for (int i = 0; i < 128; i++)
    {
        const uint32_t c = Get(&rom[at + i * 2], 2);
        if (!c) break;
        if (c == '\n') last = s.size(), s += ' ';
        else if (c < 0x80) s += (char)c;
        else if (c < 0x800) s += (char)(0xC0 | c >> 6), s += (char)(0x80 | (c & 63));
        else if (c < 0xD800 || c > 0xDFFF) s += (char)(0xE0 | c >> 12), s += (char)(0x80 | (c >> 6 & 63)), s += (char)(0x80 | (c & 63));
    }
    return last == std::string::npos ? s : s.substr(0, last);
}

// A name that is a file's on every system.
std::string Clean(const std::string& name)
{
    std::string s;
    for (char c : name) s += (unsigned char)c < 32 || strchr("<>:\"/\\|?*", c) ? ' ' : c;
    while (!s.empty() && (s.back() == ' ' || s.back() == '.')) s.pop_back();
    s.erase(0, s.find_first_not_of(" .") == std::string::npos ? s.size() : s.find_first_not_of(" ."));
    if (s.size() > 80)
    {
        size_t n = 80;
        while (n && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
        s.resize(n);
    }
    return s;
}

// The patch's own name, unless it says nothing ("US.xdelta", "patch.xdelta"): then the game's title, if the mod has changed it, or the
// archive's name.
std::string NameOf(const std::string& entry, const std::string& archive, const Bytes& before, const Bytes& after)
{
    static const char* const kNothing[] = {"us", "usa", "eu", "eur", "jp", "patch", "rom", "mod", "game", "nsmb", "new super mario bros"};
    const auto nothing = [](const std::string& s) {
        return s.empty() || std::any_of(std::begin(kNothing), std::end(kNothing), [low = Lower(s)](const char* n) { return low == n; });
    };
    const std::string own = Clean(StemOf(entry)), from = Clean(StemOf(archive)), title = Clean(TitleOf(after));
    return !nothing(own) ? own : !nothing(title) && title != Clean(TitleOf(before)) ? title : !nothing(from) ? from : own.empty() ? "Mod" : own;
}
}

bool IsMod(const std::string& path)
{
    const std::string ending = EndingOf(path);
    static const char* const more[] = {".vcdiff", ".delta", ".zip", ".7z", ".rar"};
    const auto is = [&](const char* e) { return ending == e; };
    return std::any_of(std::begin(kEndings), std::end(kEndings), is) || std::any_of(std::begin(more), std::end(more), is) || IsSave(path);
}
bool IsSave(const std::string& path)
{
    const std::string ending = EndingOf(path);
    return std::any_of(std::begin(kSaves), std::end(kSaves), [&](const char* e) { return ending == e; });
}

std::vector<std::string> Find(const std::string& folder)
{
    std::vector<std::string> names;
    std::error_code e;
    for (const auto& f : fs::directory_iterator(fs::u8path(folder), e))
    {
        const std::string name = f.path().filename().u8string(), ending = EndingOf(name);
        if (std::any_of(std::begin(kEndings), std::end(kEndings), [&](const char* k) { return ending == k; })) names.push_back(StemOf(name));
    }
    std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) { return Lower(a) < Lower(b); });
    names.erase(std::unique(names.begin(), names.end()), names.end());
    return names;
}

std::string FileOf(const std::string& folder, const std::string& name)
{
    std::error_code e;
    if (!name.empty())
        for (const auto& f : fs::directory_iterator(fs::u8path(folder), e))
        {
            const std::string is = f.path().filename().u8string(), ending = EndingOf(is);
            if (StemOf(is) == name && std::any_of(std::begin(kEndings), std::end(kEndings), [&](const char* k) { return ending == k; })) return f.path().u8string();
        }
    return {};
}

std::string Add(const std::string& path, const std::string& folder, const Bytes& rom, std::vector<std::string>& names, Bytes& save)
{
    names.clear();
    save.clear();
    const fs::path file = fs::u8path(path);
    const std::string called = file.filename().u8string();
    std::vector<Entry> found;
    {
        Bytes data;
        if (!Read(file, data)) return "The file could not be read.";
        const auto starts = [&](const char* with, size_t n) { return data.size() > n && !memcmp(data.data(), with, n); };
        const bool tool = starts("7z\xBC\xAF", 4) || starts("Rar!", 4);
        if (tool && !Unpack(file, fs::u8path(folder) / ".new", found)) return called + ": unpack it first, then add the patch in it.";
        if (tool || starts("PK\3\4", 4))
        {
            if (!tool && !Unzip(data, found)) return called + " could not be unpacked.";
            if (found.empty()) return "There is no patch of the game in " + called + ".";
        }
        else if (KindOf(data)) found.push_back({called, std::move(data)});
        else return called + (IsSave(path) ? " is not a save file of the game." : " is not a patch of the game.");
    }
    const auto isSave = [](const Entry& f) { return HasSave(f.data) && !strcmp(KindOf(f.data), ".sav"); };
    if (std::all_of(found.begin(), found.end(), isSave))
    {
        save.assign(found[0].data.begin(), found[0].data.begin() + kSaveSize);
        return "";
    }
    found.erase(std::remove_if(found.begin(), found.end(), isSave), found.end());
    std::string why;
    for (const Entry& f : found)
    {
        Bytes out;
        std::string problem;
        if (!patch::Apply(rom, f.data, out, problem))
        {
            fprintf(stderr, "mods: %s: %s\n", f.name.c_str(), problem.c_str());
            if (why.empty()) why = problem + ".";
            continue;
        }
        const std::string own = NameOf(f.name, called, rom, out);
        std::string name = own;
        // (several of one archive that would be called the same)
        for (int n = 2; std::find(names.begin(), names.end(), name) != names.end(); n++) name = own + " " + std::to_string(n);
        std::error_code e;
        fs::create_directories(fs::u8path(folder), e);
        const std::string old = FileOf(folder, name), to = folder + "/" + name + KindOf(f.data);
        std::ofstream made(fs::u8path(to + ".new"), std::ios::binary);
        made.write((const char*)f.data.data(), (std::streamsize)f.data.size());
        made.close();
        if (!made) { fs::remove(fs::u8path(to + ".new"), e); return "The mod could not be saved."; }
        if (!old.empty()) fs::remove(fs::u8path(old), e);
        fs::rename(fs::u8path(to + ".new"), fs::u8path(to), e);
        if (e) return "The mod could not be saved.";
        fprintf(stderr, "mods: added \"%s\" (%s, %zu KB)\n", name.c_str(), KindOf(f.data) + 1, f.data.size() >> 10);
        names.push_back(name);
    }
    return names.empty() ? why : "";
}
}
