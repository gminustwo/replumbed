// Mods of the game itself (mods.h).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "mods.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace mods
{
namespace
{
using patch::Bytes;

const char* const kEndings[] = {".xdelta", ".bps", ".ups", ".ips", ".ppf", ".nmp", ".nds"};
const char* const kSaves[] = {".sav", ".srm", ".dsv"};
constexpr size_t kSaveSize = 8192;                      // bytes: of the game's own; an emulator's or a card's can have more behind it
constexpr uint64_t kMost = 256u << 20;                  // bytes: of a file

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

uint32_t Get(const uint8_t* p, int bytes)
{
    uint32_t v = 0;
    while (bytes--) v = v << 8 | p[bytes];
    return v;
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
}

const char* KindOf(const Bytes& d)
{
    const auto starts = [&](const char* with) { return d.size() > 16 && !memcmp(d.data(), with, strlen(with)); };
    return patch::IsRom(d) ? ".nds" : starts("\xD6\xC3\xC4") ? ".xdelta" : starts("BPS1") ? ".bps" : starts("UPS1") ? ".ups"
        : starts("PATCH") ? ".ips" : starts("PPF") ? ".ppf" : starts("\x15NSMBe") ? ".nmp" : HasSave(d) ? ".sav" : nullptr;
}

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

namespace
{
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
    static const char* const more[] = {".vcdiff", ".delta"};
    const auto is = [&](const char* e) { return ending == e; };
    return std::any_of(std::begin(kEndings), std::end(kEndings), is) || std::any_of(std::begin(more), std::end(more), is) || added::IsArchive(path) || IsSave(path);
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

std::string Add(const std::vector<added::File>& files, const std::string& archive, const std::string& folder, const Bytes& rom, std::vector<std::string>& names)
{
    names.clear();
    std::string why;
    for (const added::File& f : files)
    {
        if (f.kind != added::Kind::Patch) continue;
        Bytes data, out;
        std::string problem;
        if (!Read(fs::u8path(f.path), data)) problem = "The file could not be read";
        if (!problem.empty() || !patch::Apply(rom, data, out, problem))
        {
            fprintf(stderr, "mods: %s: %s\n", f.name.c_str(), problem.c_str());
            if (why.empty()) why = problem + ".";
            continue;
        }
        const std::string own = NameOf(f.name, archive, rom, out);
        std::string name = own;
        // (several of one archive that would be called the same)
        for (int n = 2; std::find(names.begin(), names.end(), name) != names.end(); n++) name = own + " " + std::to_string(n);
        std::error_code e;
        fs::create_directories(fs::u8path(folder), e);
        const std::string old = FileOf(folder, name), to = folder + "/" + name + f.ending;
        std::ofstream made(fs::u8path(to + ".new"), std::ios::binary);
        made.write((const char*)data.data(), (std::streamsize)data.size());
        made.close();
        if (!made) { fs::remove(fs::u8path(to + ".new"), e); return "The mod could not be saved."; }
        if (!old.empty()) fs::remove(fs::u8path(old), e);
        fs::rename(fs::u8path(to + ".new"), fs::u8path(to), e);
        if (e) return "The mod could not be saved.";
        fprintf(stderr, "mods: added \"%s\" (%s, %zu KB)\n", name.c_str(), f.ending.c_str() + 1, data.size() >> 10);
        names.push_back(name);
    }
    return names.empty() ? why : "";
}

bool ReadSave(const std::string& path, Bytes& save)
{
    if (!Read(fs::u8path(path), save) || !HasSave(save)) return false;
    save.resize(kSaveSize);
    return true;
}
}
