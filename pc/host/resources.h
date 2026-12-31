// Shared helpers for adapting regional game data to the PC program.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace resources
{
using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using Bytes = std::vector<u8>;
using Parts = std::vector<Bytes>;

// The common archives grow when the language-specific resources are merged. Their contents
// are rebuilt at launch, outside the mutable memory saved in a snapshot.
constexpr uint32_t kArchiveAndBannerSpace = 0x43000;
constexpr uint32_t kMinigameSpriteSpace = 0x1000;
constexpr uint32_t kResourceSpace = kArchiveAndBannerSpace + kMinigameSpriteSpace;

struct Program
{
    std::vector<uint8_t>& image;
    uint32_t base;
    uint32_t archiveSpace;
};

struct Overlay
{
    u32 base;
    const Bytes& data;
    const u8* At(u32 address, size_t length) const;
    u32 Read(u32 address) const;
};

void MinigamePictures(const Program& program, Overlay common, u32 pictures, Overlay buttons, u32 table, u32 title);
u32 Get32(const u8* p);
void Put(u8* p, u32 v);
Parts Split(const u8* data, size_t limit);
Bytes Join(const Parts& items);
u8* Destination(const Program& program, u32 address, size_t length);
void InstallCommon(const Program& program, const Bytes& ui, const Bytes& msg, u32 capacity);
void Sprites(const Program& program, const Bytes& arm9, u32 first, u32 end);
}
