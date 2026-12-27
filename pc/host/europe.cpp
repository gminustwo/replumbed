// European DS release (A2DP revision 0).
// Only used after checking the whole ROM against its SHA-1. All offsets are specific to this revision.
// The PC program uses US resource IDs. Keep its file readers and game code unchanged by adapting the
// in-memory cartridge and the data copied into the initial ARM9 image. Nothing is written to the ROM.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include "europe.h"
#include "game_host.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace europe
{
namespace
{
using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using Bytes = std::vector<u8>;
using Parts = std::vector<Bytes>;

constexpr int kFileCount = 2449;
constexpr int kExternalBase = 135; // The PC program opens external file N as file 135 + N.
constexpr int kFirstArchive = 139;
constexpr int kMenuArchive = 186;

u32 Get32(const u8* p)
{
    u32 value;
    memcpy(&value, p, sizeof value);
    return value;
}

void Put(u8* p, u32 v)
{
    memcpy(p, &v, 4);
}

void Append32(Bytes& data, u32 v)
{
    data.resize(data.size() + 4);
    Put(&data[data.size() - 4], v);
}

void Tag(Bytes& data, const char* s)
{
    data.insert(data.end(), s, s + 4);
}

Parts Split(const u8* a, size_t limit)
{
    if (limit < 52 || memcmp(a, "NARC", 4) || memcmp(a + 16, "BTAF", 4)) throw std::runtime_error("invalid EU archive");
    const size_t size = Get32(a + 8), names = size_t(16) + Get32(a + 20), count = Get32(a + 24);
    if (size > limit || names + 8 > size || names < 28 + 8 * count || memcmp(a + names, "BTNF", 4))
        throw std::runtime_error("invalid EU file list");
    const size_t off = names + Get32(a + names + 4) + 8;
    if (off > size || memcmp(a + off - 8, "GMIF", 4)) throw std::runtime_error("invalid EU data block");
    Parts items;
    for (size_t i = 0; i < count; i++)
    {
        const size_t first = Get32(a + 28 + i * 8), last = Get32(a + 32 + i * 8);
        if (last < first || off + last > size) throw std::runtime_error("invalid EU file bounds");
        items.emplace_back(a + off + first, a + off + last);
    }
    return items;
}

// These archives are accessed by index. Keep a single unnamed root directory.
Bytes Join(const Parts& items)
{
    Bytes result, data;
    Tag(result, "NARC");
    Append32(result, 0x0100FFFE); // Little endian, version 1.0
    Append32(result, 0);
    Append32(result, 0x30010); // 16-byte header, three sections
    Tag(result, "BTAF");
    Append32(result, 12 + 8 * items.size());
    Append32(result, items.size());
    for (const Bytes& part : items)
    {
        Append32(result, data.size());
        data.insert(data.end(), part.begin(), part.end());
        Append32(result, data.size());
        while (data.size() % 4) data.push_back(0xFF);
    }
    Tag(result, "BTNF");
    Append32(result, 20);
    Append32(result, 8);
    Append32(result, 0x10000);
    Append32(result, 0);
    Tag(result, "GMIF");
    Append32(result, 8 + data.size());
    result.insert(result.end(), data.begin(), data.end());
    Put(result.data() + 8, result.size());
    return result;
}

Parts Combine(Parts a, const Parts& b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

Bytes SelectLanguage(const Parts& a, std::initializer_list<int> starts, int lang)
{
    Parts out;
    for (int i = 0; i < int(a.size()); i++)
    {
        if (std::find(starts.begin(), starts.end(), i) != starts.end())
        {
            out.push_back(a.at(i + lang));
            i += 4;
        }
        else
            out.push_back(a[i]);
    }
    return Join(out);
}

// Read the original FAT even when another resource has already been remapped.
Parts ReadArchive(const Bytes& rom, const u8* fat, int index)
{
    if (index < 0 || index >= kFileCount) throw std::runtime_error("invalid EU file number");
    const u32 first = Get32(fat + index * 8), last = Get32(fat + index * 8 + 4);
    if (first > last || last > rom.size()) throw std::runtime_error("invalid EU archive range");
    return Split(rom.data() + first, last - first);
}

void MapArchives(Bytes& rom, int lang, const Bytes& old, u8* fat, u8* fnt)
{
    auto archive = [&](int id) { return ReadArchive(rom, old.data(), id); };
    // Reserve a separate range for /ARCHIVE, which the game opens by path.
    // Numbered IDs end at 135 + 0x7A4. NitroFS stores each directory's first ID at offset 4.
    constexpr int arc = 2200;
    constexpr int archiveCount = 259 - kFirstArchive;
    static_assert(arc > kExternalBase + 0x7A4 && arc + archiveCount <= kFileCount);
    memcpy(fat + 8 * arc, old.data() + 8 * kFirstArchive, 8 * archiveCount);
    u16 first = arc;
    memcpy(fnt + 12, &first, 2);
    // The local multiplayer icon is also opened by path, in /ipl.
    u16 ipl = kExternalBase + 0x619;
    memcpy(fnt + 13 * 8 + 4, &ipl, 2);
    // Padding after the last file (the occupied area ends at 0x17428C8). Align to card sectors.
    u32 space = 0x1800000;
    auto install = [&](int i, const Bytes& data) {
        if (space + data.size() > rom.size()) throw std::runtime_error("EU archives too large");
        memcpy(rom.data() + space, data.data(), data.size());
        u8* entry = fat + 8 * (arc + i - kFirstArchive);
        Put(entry, space);
        Put(entry + 4, space + data.size());
        space = (space + data.size() + 511) & ~511u;
    };
    // Dat_2D and Dat_Init interleave language variants. The other archives have
    // separate files for the shared part and for each of the five translations.
    install(148, SelectLanguage(archive(148), {9, 15, 20, 25, 30, 35}, lang));
    install(154, SelectLanguage(archive(154), {4, 9, 14, 20}, lang));
    for (int i : {141, 158, 166, 172, 178, kMenuArchive, 193, 199, 207, 215, 224, 232, 238, 244, 252})
    {
        Parts a = archive(i), b = archive(i + 1 + lang);
        // Match the indices used by the US minigames for the exceptional layouts.
        if (a.empty() || (i == 166 && a.size() < 3)) throw std::runtime_error("incomplete EU minigame archive");
        if (i == 166) // The US menu_title archive reserves four additional slots.
        {
            a.insert(a.begin(), 3, Bytes{});
            a.insert(a.begin() + 6, Bytes{});
        }
        if (i == 178) // mg_entry places its localized image second.
        {
            a.insert(a.begin() + 1, b.at(0));
            b.clear();
        }
        if (i == kMenuArchive) b.resize(2); // The third part belongs to the ARM9 menu archive.
        if (i == 238) std::swap(a.at(4), b.at(0)); // vs_snowball reverses these two images.
        install(i, Join(Combine(std::move(a), b)));
    }
}

// External IDs come from the PC game. Each run starts at a physical A2DP file number.
// Gaps in the external IDs are unused slots. A localized file has five consecutive entries.
void MapExternalFiles(u8* fat, const Bytes& old, int lang)
{
    auto map = [&](int id, int source) {
        memcpy(fat + (kExternalBase + id) * 8, &old.at(source * 8), 8);
    };
    auto run = [&](int firstId, int lastId, int source) {
        for (int i = firstId; i <= lastId; i++) map(i, source + (i - firstId));
    };
    auto local = [&](int id, int src) { map(id, src + lang); };
    // Backgrounds, courses, credits, actors, maps.
    run(0x31, 0xDB, 259);
    map(0xDD, 430);
    run(0xDF, 0x2CE, 431);
    run(0x2D0, 0x3B3, 927);
    run(0x3B4, 0x4A1, 1157);
    local(0x4A3, 1505);
    map(0x4A4, 1510);
    local(0x4A5, 1512);
    run(0x4A6, 0x4E4, 1517);
    run(0x4E6, 0x54D, 1580);
    run(0x54F, 0x588, 1684);
    run(0x589, 0x5DD, 1746);
    run(0x5E0, 0x670, 1831);
    run(0x672, 0x68D, 1976);
    local(0x68E, 2004);
    local(0x68F, 2009);
    map(0x690, 2014);
    local(0x691, 2015);
    local(0x692, 2020);
    local(0x693, 2025);
    run(0x694, 0x695, 2030);
    local(0x696, 2032);
    local(0x697, 2037);
    run(0x698, 0x6A3, 2042);
    run(0x6A5, 0x6AD, 2054);
    run(0x6B0, 0x6B3, 2063);
    run(0x6B5, 0x6BC, 2067);
    run(0x6BF, 0x736, 2075);
    // Messages and menus.
    local(0x737, 2195);
    local(0x738, 2200);
    local(0x739, 2205);
    run(0x73A, 0x75D, 2210);
    run(0x75F, 0x77A, 2246);
    int src = 2274;
    for (int id = 0x77C; id <= 0x7A4; id++)
    {
        if (id == 0x782 || id == 0x78C) continue;
        if (id == 0x780 || id == 0x787 || id == 0x78E || id == 0x799 || id == 0x7A3)
            map(id, src++);
        else
        {
            local(id, src);
            src += 5;
        }
    }
    if (src != kFileCount) throw std::runtime_error("EU menu table mismatch");
}

// Translate an address in the PC program to its initial RAM image, before the console starts.
u8* Destination(const Program& program, u32 address, size_t length)
{
    const size_t offset = address - program.base;
    if (address < program.base || offset > program.image.size() || length > program.image.size() - offset)
        throw std::runtime_error("European resource outside the game image");
    return program.image.data() + offset;
}

void Common(const Program& program, const Bytes& block, int lang, Parts menuFiles)
{
    auto get = [&](u32 address) {
        const size_t offset = address - kArchiveBase;
        if (offset >= block.size()) throw std::runtime_error("invalid EU archive address");
        return Split(block.data() + offset, block.size() - offset);
    };
    // ARM9 holds one common archive followed by five translated archives for each group.
    // These are RAM addresses in the fourth autoload block, in the same order as NitroFS.
    constexpr u32 menus[] = {0x2076008, 0x2079E5C, 0x207DD1C, 0x2081BD8, 0x2085A50};
    constexpr u32 messagesAt[] = {0x208C76C, 0x208EAC0, 0x2090E88, 0x20933DC, 0x20959B4};
    auto sharedMenu = get(kArchiveBase), localMenu = get(menus[lang]);
    if (sharedMenu.size() != 10 || localMenu.size() != 5) throw std::runtime_error("unexpected European menu archive");
    sharedMenu.insert(sharedMenu.begin() + 6, localMenu.at(2));
    localMenu.erase(localMenu.begin() + 2);
    // The small multicard banner in ARM9 has no menu buttons. The full
    // sprite sheet is in the language-specific mg_menu_common archive in NitroFS.
    localMenu.at(3) = std::move(menuFiles.at(2));
    const Bytes ui = Join(Combine(std::move(sharedMenu), localMenu));
    auto fonts = get(0x2089960), text = get(messagesAt[lang]);
    if (fonts.size() != 4 || text.size() != 2) throw std::runtime_error("unexpected European message archive");
    fonts.insert(fonts.begin() + 2, text.at(0));
    fonts.push_back(text.at(1));
    const Bytes msg = Join(fonts);
    const u32 menu = game::Symbol("_ZN2FS7Archive16menuCommonBinaryE");
    const u32 messages = game::Symbol("_ZN2FS7Archive19messageCommonBinaryE");
    const u32 table = game::Symbol("_ZN2FS7Archive8archivesE");
    const u32 delta = (ui.size() + 31) & ~31u;
    if (delta + msg.size() > kArchiveSpace || !table || !menu || !messages) throw std::runtime_error("EU menu allocation mismatch");
    // FS::Archive::archives has 24-byte entries, with the binary pointer at byte 20.
    u8* menuSlot = Destination(program, table + 8 * 24 + 20, 4);
    u8* messageSlot = Destination(program, table + 10 * 24 + 20, 4);
    if (Get32(menuSlot) != menu || Get32(messageSlot) != messages) throw std::runtime_error("unexpected archive pointer");
    memcpy(&game::At<u8>(program.archiveSpace), ui.data(), ui.size());
    memcpy(&game::At<u8>(program.archiveSpace + delta), msg.data(), msg.size());
    Put(menuSlot, program.archiveSpace);
    Put(messageSlot, program.archiveSpace + delta);
}

// Overlay 9 moves the file number and its shadow to fit the translated label.
// The first two OAM entries of each file picture hold their X coordinates in bits 16-24.
void FileNumbers(const Program& program, int language)
{
    constexpr u32 shift[] = {0, 10, 7, 0, 7}; // English, French, German, Italian, Spanish
    const u8* files = Destination(program, game::Symbol("_ZN13TitlePictures12filePicturesE"), 3 * 4);
    for (int i = 0; i < 3; ++i)
    {
        u8* number = Destination(program, Get32(files + 4 * i), 2 * 8);
        for (int j = 0; j < 2; ++j)
        {
            u8* sprite = number + 8 * j;
            Put(sprite, Get32(sprite) + (shift[language] << 16));
        }
    }
}

// The PC menu indexes 230 arrays of DS sprite descriptors. The EU sheet
// has different tile numbers and positions. Copy the matching descriptors
// into the now-unused old menu buffer and rebase its data pointers.
void Sprites(const Program& program, const Bytes& arm9)
{
    constexpr u32 first = 0x202D118, end = 0x2032370, count = 230;
    static_assert(end - first <= 47516); // size of FS::Archive::menuCommonBinary
    const u32 menu = game::Symbol("_ZN2FS7Archive16menuCommonBinaryE");
    const u32 pointers = game::Symbol("_ZN8Minigame11menuSpritesE");
    if (first < program.base || arm9.size() < end - program.base + count * 4)
        throw std::runtime_error("missing minigame menu layout");
    memcpy(Destination(program, menu, end - first), arm9.data() + (first - program.base), end - first);
    u8* table = Destination(program, pointers, count * 4);
    for (unsigned i = 0; i < count; ++i)
    {
        const u32 address = Get32(arm9.data() + (end - program.base) + i * 4);
        if (address < first || address >= end || address % 4) throw std::runtime_error("invalid EU sprite list");
        Put(table + i * 4, menu + (address - first));
    }
}
} // namespace

// The German sheet puts the longer "all spent" message before the coin. The coin,
// multiplication sign, item frame and everything after it have different tile numbers.
void GermanMap(const Program& program, const Bytes& overlay)
{
    constexpr u32 base = 0x020DE360, table = 0x020FBED0, count = 47;
    if (overlay.size() < table - base + count * 4) throw std::runtime_error("missing German map pictures");
    const u8* source = overlay.data() + (table - base);
    const u8* target = Destination(program, game::Symbol("_ZN16WorldMapPictures3allE"), count * 4);
    auto picture = [&](int index, size_t sprites) {
        const u32 offset = Get32(source + index * 4) - base;
        if (offset > overlay.size() || sprites * 8 > overlay.size() - offset)
            throw std::runtime_error("invalid German map picture");
        return overlay.data() + offset;
    };
    auto copy = [&](int index, size_t sprites) {
        const u8* data = picture(index, sprites);
        memcpy(Destination(program, Get32(target + index * 4), sprites * 8), data, sprites * 8);
    };

    // Keep the seven-slot layout for save states. The coin ends the list at
    // sprite six, so WorldMapScene can restore each word's shadow at draw time.
    const u8* spent = picture(32, 11);
    u8* out = Destination(program, Get32(target + 32 * 4), 6 * 8);
    for (int sprite : {0, 1, 2, 6, 7, 10})
    {
        memcpy(out, spent + sprite * 8, 8);
        out += 8;
    }
    copy(33, 8); // three digits, their shadows and the times sign with its shadow
    copy(34, 6); // two digits
    copy(35, 4); // item frame
    for (int i = 36; i < int(count); ++i) copy(i, 1);
}

// Overlay 127 has parallel tables for the compressed tiles and the sprite lists
// that place them. Each row points to five translations. Their sizes vary, so
// keep the data in place and redirect the PC game's pointers instead of copying
// translated text into buffers sized for the English version.
void Banners(const Program& program, int language, const Bytes& tables, const Bytes& graphics, const Bytes& buttons)
{
    constexpr u32 tableBase = 0x20AAF80, graphicsBase = 0x20C2020, buttonBase = 0x2174B00;
    constexpr u32 tiles = 0x20BB6EC, pictures = 0x20BB780;
    if (language < 0 || language >= 5 || graphics.size() + buttons.size() > kBannerSpace)
        throw std::runtime_error("invalid European banner data");
    const u32 base = program.archiveSpace + kArchiveSpace;
    memcpy(&game::At<u8>(base), graphics.data(), graphics.size());
    memcpy(&game::At<u8>(base + graphics.size()), buttons.data(), buttons.size());

    auto read = [](const Bytes& data, u32 offset) {
        if (offset % 4 || size_t(offset) + 4 > data.size()) throw std::runtime_error("invalid European banner pointer");
        return Get32(data.data() + offset);
    };
    auto localized = [&](u32 table, int row) {
        const u32 languages = read(tables, table - tableBase + row * 4);
        return read(tables, languages - tableBase + language * 4);
    };
    auto picture = [&](int row, int index) {
        const u32 list = localized(pictures, row);
        const u32 address = read(graphics, list - graphicsBase + index * 4);
        const u32 offset = address - graphicsBase;
        if (offset % 4 || size_t(offset) + 8 > graphics.size()) throw std::runtime_error("invalid European banner sprite");
        return base + offset;
    };
    auto pointers = [&](const char* symbol, int count) {
        return Destination(program, game::Symbol(symbol), count * 4);
    };
    u8* tileTable = pointers("_ZN8Minigame11bannerTilesE", 47);
    u8* pictureTable = pointers("_ZN8Minigame14bannerPicturesE", 47);
    // The PC enum has two additional Quit entries and expands the turn and
    // round groups. EU row 5 is unused. See Minigame/Banner.hpp.
    auto group = [&](int kind, int row, int count = 1) {
        const bool button = row == 0;
        const Bytes& data = button ? buttons : graphics;
        const u32 offset = localized(tiles, row) - (button ? buttonBase : graphicsBase);
        const u32 header = read(data, offset);
        // Each LZ10 stream expands to either 2 or 4 KiB.
        if (header != 0x80010 && header != 0x100010) throw std::runtime_error("invalid European banner tiles");
        for (int i = 0; i < count; ++i)
        {
            Put(tileTable + 4 * (kind + i), base + (button ? graphics.size() : 0) + offset);
            Put(pictureTable + 4 * (kind + i), picture(row, i));
        }
    };
    group(0, 0);
    Put(pictureTable + 4, picture(0, 2));
    Put(pictureTable + 8, picture(0, 2));
    for (int row = 1; row <= 4; ++row) group(row + 2, row);
    for (int row = 6; row <= 26; ++row) group(row + 1, row);
    group(28, 27, 4);
    group(32, 28, 7);
    for (int row = 29; row <= 36; ++row) group(row + 10, row);

    auto variants = [&](const char* symbol, int row, int first, int count) {
        u8* table = pointers(symbol, count);
        for (int i = 0; i < count; ++i) Put(table + i * 4, picture(row, first + i));
    };
    variants("_ZN8Minigame14buttonPicturesE", 0, 0, 4);
    variants("_ZN8Minigame12turnPicturesE", 27, 0, 4);
    variants("_ZN8Minigame17otherTurnPicturesE", 27, 4, 4);
    variants("_ZN8Minigame14winnerPicturesE", 36, 0, 8);
}

void Prepare(Bytes& rom, int language, const Bytes& arm9, const Bytes& archives, const Program& program)
{
    if (language < 0 || language >= 5 || rom.size() != 0x2000000 || memcmp(rom.data() + 12, "A2DP", 4))
        throw std::runtime_error("invalid European ROM or language");
    const u32 fatOffset = Get32(rom.data() + 0x48), fntOffset = Get32(rom.data() + 0x40);
    constexpr size_t fatSize = kFileCount * 8;
    if (Get32(rom.data() + 0x4C) != fatSize || Get32(rom.data() + 0x80) != 0x17428C8 ||
        fatOffset > rom.size() - fatSize || fntOffset > rom.size() - 14 * 8)
        throw std::runtime_error("unexpected European file tables");

    u8* fat = rom.data() + fatOffset;
    const Bytes original(fat, fat + fatSize);
    Common(program, archives, language, ReadArchive(rom, original.data(), kMenuArchive + 1 + language));
    FileNumbers(program, language);
    Sprites(program, arm9);
    MapArchives(rom, language, original, fat, rom.data() + fntOffset);
    MapExternalFiles(fat, original, language);
}

// The addresses on the left are from decomp/config/assets.txt. The right-hand addresses
// refer to the uncompressed A2DP ARM9 and overlays. Kinds 3 and above are overlay number + 3.
bool Relocate(u32& kind, u32& address)
{
    // Common menu and messages are assembled from separate archives in Prepare.
    if (address == 0x2026CE0 || address == 0x203267C) return false;
    // The translated minigame banners and replay buttons are selected together in Banners.
    if (kind == 3 + 127 || address == 0x21391CC) return false;

    struct Resource { u32 us, eu; int overlay; };
    constexpr Resource locations[] = {
        {0x2080304, 0x206F8C8, -1}, // sine and cosine
        {0x20848E4, 0x2073EA8, -1}, // arctangent
        {0x2084870, 0x2073E34, -1}, // default digest key
        {0x2037450, 0x2026D70, -1}, // sound archive
        {0x2039218, 0x2028B08, -1}, // error font
        {0x2039838, 0x2029128, -1}, // error palettes
        {0x204293C, 0x20329FC, -1}, // overlay digests
        {0x20EA478, 0x20FC92C, 8},  // credits
        {0x20EAA10, 0x20FCEEC, 8},
        {0x20FDFC0, 0x21366FC, 129}, // pause menu
        {0x20FE000, 0x213EEC8, 130},
        {0x21387C8, 0x21722A8, 133},
    };
    for (const auto& resource : locations)
    {
        if (address != resource.us) continue;
        address = resource.eu;
        if (resource.overlay >= 0) kind = 3 + resource.overlay;
        return true;
    }

    // Groups of files which retain their relative positions within the same overlay.
    if (address >= 0x203BD9C && address <= 0x203BF9C) // signal strength icons
        address += 0x202B744 - 0x203BD9C;
    else if (kind == 3 + 1) // boot scene
        address += 0x20DF1C4 - 0x20CD144;
    else if (kind == 3 + 128)
    {
        kind = 3 + 129;
        address += 0x2136AD4 - 0x20FE728;
    }
    else if (kind == 3 + 129)
    {
        kind = 3 + 131;
        address += address >= 0x21189DC ? 0x2150278 - 0x21189DC : 0x214C9B0 - 0x21151D0;
    }
    else
        throw std::runtime_error("unmapped European resource");
    return true;
}
} // namespace europe
