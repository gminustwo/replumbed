// Japanese, Korean and Chinese DS releases. All addresses below refer to revision 0.
// Only the working copy of the cartridge is changed.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "asia.h"
#include "game_host.h"
#include "PC/Values.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace asia
{
using namespace resources;

struct Layout
{
    const char* code;
    int column;
    u32 files, menu, messages, sprites, spriteTable;
    u32 logo, tiles, pictures, pause, widths, widthCount;
    u32 pauseTitle, pauseButtons, commonPictures;
};

namespace
{
constexpr Layout japan = {"A2DJ", 0, 2089, 0x2026590, 0x20325B4, 0x203CAD0, 0x2041CE8,
                          0x20DA204, 0x20B0510, 0x20A7CC8, 0x20FBA40, 0x203BA60, 388, 0x20FEC88, 0x20FE8B8, 0x20FE860};
constexpr Layout korea = {"A2DK", 1, 2075, 0x2026CF0, 0x203226C, 0x203EA34, 0x2043C8C,
                          0x20DB60C, 0x20A9864, 0x20A92C0, 0x2102CA4, 0x203DA70, 442, 0x2103084, 0x20FF63C, 0x2102C4C};
constexpr Layout china = {"A2DC", 2, 2077, 0x20266CC, 0x2031DB4, 0x203FBD0, 0x2044DE8,
                          0x20DF92C, 0x20ADBA4, 0x20AD5F0, 0x210645C, 0x203EC28, 437, 0x21067A4, 0x2102E1C, 0x2106404};
constexpr u32 kArchiveSpace = 0x14000;

void MapFiles(const Layout& region, Bytes& rom)
{
    const u32 offset = Get32(rom.data() + 0x48), names = Get32(rom.data() + 0x40);
    constexpr u32 count = 2088;
    const u32 banner = Get32(rom.data() + 0x68);
    // The Korean and Chinese FATs have enough padding before the cartridge banner
    // to restore unused file numbers. Root files and /ARCHIVE retain their IDs.
    if (Get32(rom.data() + 0x4C) != region.files * 8 || banner > rom.size() ||
        offset > banner || std::max(region.files, count) * 8 > banner - offset ||
        names > rom.size() - 13 * 8 || Get32(rom.data() + 0x44) < 13 * 8)
        throw std::runtime_error("unexpected regional file tables");
    u8* fat = rom.data() + offset;
    const Bytes old(fat, fat + region.files * 8);
    auto run = [&](int first, int last, int shift) {
        if (first + shift < 0 || last + shift >= int(region.files) || last >= int(count))
            throw std::runtime_error("invalid regional file range");
        memcpy(fat + first * 8, old.data() + (first + shift) * 8, (last - first + 1) * 8);
    };
    memset(fat + 180 * 8, 0, (count - 180) * 8);
    if (&region == &japan)
    {
        run(180, 849, 0);
        run(851, 1078, -1);
        run(1079, 2087, 1);
    }
    else
    {
        // Gaps are unused US files. China also has a localized pair of credit screens.
        run(180, 350, 0);
        run(352, 352, -1);
        run(354, 849, -2);
        run(851, 1078, -3);
        run(1079, 1316, -1);
        const int extra = &region == &china ? 2 : 0;
        run(1318, 1319, &region == &china ? -1 : -2);
        run(1320, 1383, -2 + extra);
        run(1385, 1487, -3 + extra);
        run(1489, 1547, -4 + extra);
        run(1548, 1632, extra);
        run(1635, 1779, -2 + extra);
        run(1781, 1830, -3 + extra);
        run(1832, 1840, -4 + extra);
        run(1843, 1846, -6 + extra);
        run(1848, 1855, -7 + extra);
        run(1858, 2015, -9 + extra);
        run(2017, 2045, -10 + extra);
        run(2047, 2052, -11 + extra);
        run(2054, 2062, -12 + extra);
        run(2064, 2087, -13 + extra);

        // Localized files moved to the end of their respective archives.
        // Rebuild them by index in unused cartridge space, aligned to card sectors.
        u32 space = 0x1400000;
        if (Get32(rom.data() + 0x80) > space) throw std::runtime_error("no space for regional archives");
        auto reorder = [&](int id, size_t count, auto adapt) {
            u8* entry = fat + id * 8;
            const u32 first = Get32(entry), end = Get32(entry + 4);
            if (end > space || first > end) throw std::runtime_error("invalid regional archive");
            Parts files = Split(rom.data() + first, end - first);
            if (files.size() != count) throw std::runtime_error("unexpected regional archive layout");
            adapt(files);
            const Bytes archive = Join(files);
            if (space > rom.size() || archive.size() > rom.size() - space)
                throw std::runtime_error("regional archives too large");
            memcpy(rom.data() + space, archive.data(), archive.size());
            Put(entry, space);
            Put(entry + 4, space + archive.size());
            space = (space + archive.size() + 511) & ~511u;
        };
        reorder(152, 40, [](Parts& title) { // menu_title has four unused US slots
            title.insert(title.begin(), 3, Bytes{});
            title.insert(title.begin() + 6, Bytes{});
        });
        reorder(154, 4, [](Parts& p) { std::rotate(p.begin() + 1, p.begin() + 3, p.end()); }); // mg_entry
        reorder(156, 9, [](Parts& p) { std::rotate(p.begin(), p.begin() + 8, p.end()); }); // mg_luigi
        reorder(157, 28, [](Parts& p) { std::rotate(p.begin() + 23, p.begin() + 26, p.begin() + 27); }); // mg_menu_common
        reorder(174, 6, [](Parts& p) { std::swap(p[4], p[5]); }); // vs_snowball
    }
    Put(rom.data() + 0x4C, count * 8);
    // The local multiplayer icon in /ipl is opened by path.
    const u16 ipl = 1692;
    memcpy(rom.data() + names + 12 * 8 + 4, &ipl, sizeof ipl);
}
} // namespace

const Layout* Identify(const u8* rom)
{
    for (const Layout* region : {&japan, &korea, &china})
        if (!memcmp(rom + 12, region->code, 4)) return region;
    return nullptr;
}

bool Relocate(const Layout& region, u32 kind, u32& address)
{
    if (address == 0x2026CE0 || address == 0x203267C || kind == 3 + 127 ||
        address == 0x20FE000 || address == 0x21391CC)
        return false;
    // Uncompressed addresses. Contiguous assets share a single relocation.
    struct Range { u32 first, last, source[3]; };
    constexpr Range ranges[] = {
        // US                    Japan      Korea      China
        {0x2080304, 0x2080304, {0x207F940, 0x2080F10, 0x2082AE4}}, // trigonometry
        {0x2084870, 0x20848E4, {0x2083EAC, 0x208547C, 0x2087050}},
        {0x2037450, 0x2037450, {0x2036BC0, 0x2038D64, 0x2039F88}}, // sound
        {0x2039218, 0x2039218, {0x2038968, 0x203AB08, 0x203BD28}}, // error font
        {0x2039838, 0x2039838, {0x2038F88, 0x203B128, 0x203C348}},
        {0x203BD9C, 0x203BF9C, {0x203B4EC, 0x203D4FC, 0x203E6B4}}, // connection icons
        {0x204293C, 0x204293C, {0x2042094, 0x2044038, 0x2045194}}, // overlay digests
        {0x20CD144, 0x20CE86C, {0x20CBB04, 0x20CD1E4, 0x20D1548}}, // boot
        {0x20EA478, 0x20EA478, {0x20E88F0, 0x20EA1A8, 0x20EE3DC}}, // credits
        {0x20EAA10, 0x20EAA10, {0x20E8E40, 0x20EA780, 0x20EE93C}},
        {0x20FDFC0, 0x20FDFC0, {0x20FBA00, 0x20FCCC0, 0x21004A0}}, // minigames
        {0x21387C8, 0x21387C8, {0x2134CA8, 0x2135EA8, 0x2139708}},
        {0x20FE728, 0x20FE748, {0x20FC18C, 0x20FD070, 0x2100850}},
        {0x21151D0, 0x2115514, {0x2111B4C, 0x2112D64, 0x21165A8}},
        {0x21189DC, 0x21189FC, {0x211535C, 0x211653C, 0x2119D7C}},
    };
    for (const auto& range : ranges)
        if (address >= range.first && address <= range.last)
        {
            address = range.source[region.column] + (address - range.first);
            return true;
        }
    throw std::runtime_error("unmapped regional resource");
}

void Prepare(const Layout& region, Bytes& rom, const Bytes& arm9, const Program& program)
{
    if (rom.size() != 0x2000000) throw std::runtime_error("unexpected regional cartridge size");
    auto read = [&](u32 address) {
        const size_t offset = address - program.base;
        if (offset >= arm9.size()) throw std::runtime_error("invalid regional archive");
        return Split(arm9.data() + offset, arm9.size() - offset);
    };
    Parts menu = read(region.menu), messages = read(region.messages);
    if (menu.size() != 15 || messages.size() != 6) throw std::runtime_error("unexpected regional menu");
    if (&region != &japan) std::rotate(menu.begin() + 6, menu.begin() + 12, menu.begin() + 13);
    InstallCommon(program, Join(menu), Join(messages), kArchiveSpace);
    Sprites(program, arm9, region.sprites, region.spriteTable);
    // The width table covers the common glyphs and localized punctuation.
    // Remaining Hangul and Chinese characters are 12 pixels wide.
    const u32 widthSpace = program.archiveSpace + kArchiveSpace;
    const size_t offset = region.widths - program.base;
    if (offset > arm9.size() || region.widthCount > arm9.size() - offset)
        throw std::runtime_error("missing regional character widths");
    u8* widths = &game::At<u8>(widthSpace);
    memset(widths, 12, 1024);
    memcpy(widths, arm9.data() + offset, region.widthCount);
    game::SetValue(PC_TILE_WIDTHS, widthSpace);
    MapFiles(region, rom);
}

void Graphics(const Layout& region, const Program& program, Overlay title,
              Overlay banners, Overlay pause, Overlay buttons)
{
    // Keep the variable-size graphics outside the US arrays and mutable game memory.
    u32 next = program.archiveSpace + kArchiveSpace + 1024;
    auto store = [&](const u8* data, size_t length) {
        const u32 at = next;
        if (length > program.archiveSpace + kArchiveAndBannerSpace - at)
            throw std::runtime_error("regional graphics too large");
        memcpy(&game::At<u8>(at), data, length);
        next += (length + 31) & ~31u;
        return at;
    };
    auto picture = [&](const Overlay& source, u32 address) {
        for (size_t size = 8; size <= 128 * 8; size += 8)
        {
            const u8* data = source.At(address, size);
            if (data[size - 1] == 0xFF) return store(data, size);
        }
        throw std::runtime_error("unterminated regional sprite list");
    };
    auto table = [&](const char* name, int count) {
        return Destination(program, game::Symbol(name), count * 4);
    };
    u8* logo = table("_ZN11SpriteFiles17titleLogoPicturesE", 8);
    for (int i = 0; i < 8; ++i) Put(logo + 4 * i, picture(title, title.Read(region.logo + i * 4)));

    MinigamePictures(program, pause, region.commonPictures, pause, region.pauseButtons, region.pauseTitle);
    // The compressed pause sheet is 988 bytes in Japan and Korea, 836 in China.
    if (pause.Read(region.pause) != 0xEA010) throw std::runtime_error("invalid pause tiles");
    const size_t pauseSize = &region == &china ? 836 : 988;
    game::SetValue(PC_PAUSE_TILES, store(pause.At(region.pause, pauseSize), pauseSize));

    // The tile table follows Banner::Kind. Quit reuses the Play Again sheet.
    u8* tiles = table("_ZN8Minigame11bannerTilesE", 47);
    u8* pictures = table("_ZN8Minigame14bannerPicturesE", 47);
    const u32 button = banners.Read(region.tiles);
    if (buttons.Read(button) != 0x100010) throw std::runtime_error("invalid button tiles");
    const size_t buttonSize = buttons.data.size() - (button - buttons.base);
    Put(tiles, store(buttons.At(button, buttonSize), buttonSize));
    const u32 tileStart[] = {0x20A8020, 0x20ADE50, 0x20B2190};
    const u32 tileEnd[] = {0x20B0510, 0x20B5DFC, 0x20B983C};
    const u32 start = tileStart[region.column], end = tileEnd[region.column];
    const u32 base = store(banners.At(start, end - start), end - start);
    for (int i = 3; i < 47; ++i)
    {
        const u32 source = banners.Read(region.tiles + i * 4);
        const u32 header = banners.Read(source);
        if (source < start || source >= end || (header != 0x80010 && header != 0x100010))
            throw std::runtime_error("invalid regional banner tiles");
        Put(tiles + i * 4, base + (source - start));
    }

    // Overlay 127 builds the picture list from indirect references at startup.
    // The button, turn, round and winner groups have separate tables.
    auto list = [&](int index) { return banners.Read(region.pictures + 4 * index); };
    auto copy = [&](u8* target, u32 source, int count) {
        for (int i = 0; i < count; ++i)
            Put(target + 4 * i, picture(banners, banners.Read(source + i * 4)));
    };
    u8* buttonList = table("_ZN8Minigame14buttonPicturesE", 4);
    copy(buttonList, list(-1), 4);
    Put(pictures, Get32(buttonList));
    Put(pictures + 4, Get32(buttonList + 8));
    Put(pictures + 8, Get32(buttonList + 8));
    int index = 0;
    if (&region == &japan) copy(pictures + 8, list(index++), 1);
    for (int i = 3; i <= 45; ++i)
    {
        if (i >= 28 && i <= 38) continue;
        if (index == (&region == &china ? 8 : 3)) ++index; // destination table
        copy(pictures + i * 4, list(index++), 1);
    }
    copy(pictures + 28 * 4, list(-2), 4);
    copy(pictures + 32 * 4, list(-3), 7);
    memcpy(table("_ZN8Minigame12turnPicturesE", 4), pictures + 28 * 4, 16);
    copy(table("_ZN8Minigame17otherTurnPicturesE", 4), list(-2) + 16, 4);
    u8* winners = table("_ZN8Minigame14winnerPicturesE", 8);
    copy(winners, list(index), 6);
    Put(winners + 6 * 4, 0);
    Put(winners + 7 * 4, 0);
    Put(pictures + 46 * 4, Get32(winners));
}
} // namespace asia
