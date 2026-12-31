// SPDX-License-Identifier: GPL-3.0-or-later
#include "resources.h"
#include "game_host.h"

#include <cstring>
#include <stdexcept>

namespace resources
{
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
    if (limit < 52 || memcmp(a, "NARC", 4) || memcmp(a + 16, "BTAF", 4)) throw std::runtime_error("invalid archive");
    const size_t size = Get32(a + 8), names = size_t(16) + Get32(a + 20), count = Get32(a + 24);
    if (size > limit || names + 8 > size || names < 28 + 8 * count || memcmp(a + names, "BTNF", 4))
        throw std::runtime_error("invalid file list");
    const size_t off = names + Get32(a + names + 4) + 8;
    if (off > size || memcmp(a + off - 8, "GMIF", 4)) throw std::runtime_error("invalid data block");
    Parts items;
    for (size_t i = 0; i < count; i++)
    {
        const size_t first = Get32(a + 28 + i * 8), last = Get32(a + 32 + i * 8);
        if (last < first || off + last > size) throw std::runtime_error("invalid file bounds");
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

// Translate an address in the PC program to its initial RAM image, before the console starts.
u8* Destination(const Program& program, u32 address, size_t length)
{
    const size_t offset = address - program.base;
    if (address < program.base || offset > program.image.size() || length > program.image.size() - offset)
        throw std::runtime_error("resource outside the game image");
    return program.image.data() + offset;
}

void InstallCommon(const Program& program, const Bytes& ui, const Bytes& msg, u32 capacity)
{
    const u32 menu = game::Symbol("_ZN2FS7Archive16menuCommonBinaryE");
    const u32 messages = game::Symbol("_ZN2FS7Archive19messageCommonBinaryE");
    const u32 table = game::Symbol("_ZN2FS7Archive8archivesE");
    const u32 delta = (ui.size() + 31) & ~31u;
    if (delta + msg.size() > capacity || capacity > kArchiveAndBannerSpace || !table || !menu || !messages) throw std::runtime_error("menu allocation mismatch");
    // FS::Archive::archives has 24-byte entries, with the binary pointer at byte 20.
    u8* menuSlot = Destination(program, table + 8 * 24 + 20, 4);
    u8* messageSlot = Destination(program, table + 10 * 24 + 20, 4);
    if (Get32(menuSlot) != menu || Get32(messageSlot) != messages) throw std::runtime_error("unexpected archive pointer");
    memcpy(&game::At<u8>(program.archiveSpace), ui.data(), ui.size());
    memcpy(&game::At<u8>(program.archiveSpace + delta), msg.data(), msg.size());
    Put(menuSlot, program.archiveSpace);
    Put(messageSlot, program.archiveSpace + delta);
}

// The PC menu indexes 230 arrays of DS sprite descriptors. Each regional sheet
// has different tile numbers and positions. Copy the matching descriptors
// into the now-unused old menu buffer and rebase its data pointers.
void Sprites(const Program& program, const Bytes& arm9, u32 first, u32 end)
{
    constexpr u32 count = 230;
    if (first >= end || end - first > 47516) throw std::runtime_error("invalid sprite data size"); // size of FS::Archive::menuCommonBinary
    const u32 menu = game::Symbol("_ZN2FS7Archive16menuCommonBinaryE");
    const u32 pointers = game::Symbol("_ZN8Minigame11menuSpritesE");
    if (first < program.base || arm9.size() < end - program.base + count * 4)
        throw std::runtime_error("missing minigame menu layout");
    memcpy(Destination(program, menu, end - first), arm9.data() + (first - program.base), end - first);
    u8* table = Destination(program, pointers, count * 4);
    for (unsigned i = 0; i < count; ++i)
    {
        const u32 address = Get32(arm9.data() + (end - program.base) + i * 4);
        if (address < first || address >= end || address % 4) throw std::runtime_error("invalid sprite list");
        Put(table + i * 4, menu + (address - first));
    }
}
const u8* Overlay::At(u32 address, size_t length) const
{
    const size_t offset = address - base;
    if (address < base || offset > data.size() || length > data.size() - offset)
        throw std::runtime_error("invalid regional graphics address");
    return data.data() + offset;
}

u32 Overlay::Read(u32 address) const
{
    return Get32(At(address, 4));
}

void MinigamePictures(const Program& program, Overlay common, u32 pictures, Overlay buttons, u32 table, u32 title)
{
    // The animation reads the letters directly. The title occupies at most five sprites.
    u8* word = Destination(program, game::Symbol("_ZN8Minigame17pauseTitlePictureE"), 5 * 8);
    for (int i = 0; i < 5; ++i)
    {
        const u8* sprite = common.At(title + i * 8, 8);
        memcpy(word + i * 8, sprite, 8);
        if (sprite[7] == 0xFF) break;
        if (i == 4) throw std::runtime_error("invalid pause title");
    }

    // Loading an older state replaces the contents of the game's RAM. Keep these
    // variable-length lists with the other regional graphics, outside that RAM.
    u32 next = program.archiveSpace + kArchiveAndBannerSpace;
    const u32 end = next + kMinigameSpriteSpace;
    const auto copy = [&](const char* symbol, Overlay overlay, u32 source, int count) {
        u8* list = Destination(program, game::Symbol(symbol), count * 4);
        for (int i = 0; i < count; ++i)
        {
            const u32 first = overlay.Read(source + i * 4);
            Put(list + i * 4, next);
            for (u32 j = 0; ; ++j)
            {
                if (next == end) throw std::runtime_error("minigame sprite lists too large");
                const u8* sprite = overlay.At(first + j * 8, 8);
                memcpy(&game::At<u8>(next), sprite, 8);
                next += 8;
                if (sprite[7] == 0xFF) break;
            }
        }
    };
    copy("_ZN8Minigame19pauseButtonPicturesE", buttons, table, 4);
    // OnePlayerGame::pictures includes both score labels, the touch cursor and the pause hint.
    copy("_ZN8Minigame13OnePlayerGame8picturesE", common, pictures, 22);
}
} // namespace resources
