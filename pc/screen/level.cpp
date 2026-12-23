// The level's whole terrain, read from the game's memory (level.h, render/level_layer.h).
//
// Found 2026-11-28 in the stage's code (overlay 0): StageLayout::getChunkID (0x020B0308) finds a
// place's chunk in a 32x16 byte table at the layout's +0x64 (x masked by +0x470 first in a level
// that loops: bit 0x20 of the area's flags); getTileBehavior (0x020AF8F0) reads the tile number
// from the chunk (pointers at 0x020CAFE0, 16x16 u16 each); the column writer (0x020AFE68) turns
// the tile number into the four BG2 map entries at (table at *0x020CAD30) + tile * 8 and copies
// them into BG2's map (0x020B02BC: 512x512, wrapping). The tile number is written as it is but
// for some ranges and for tiles animated by other means (a stand-in in their place: 0x020AFF70,
// DrawnTile below).
//
// Addresses are from New Super Mario Bros. (USA, A2DE).
//
// Copyright (C) 2026 the nsmb-ds-recomp authors. GPL-3.0-or-later.
#include "level.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "ARM.h"
#include "NDS.h"
#include "level_layer.h"
#include "rc_host.h"

namespace nsmb
{
namespace
{
const uint32_t kStageLayout = 0x020CAD40;   // Stage::stageLayout
const uint32_t kChunkPointers = 0x020CAFE0; // u16 tile[256] for each chunk number
const uint32_t kTileEntries = 0x020CAD30;   // u16 entry[4] for each tile number
const uint32_t kAreaFlags = 0x0208B168;     // -> the area's header: +2 flags (0x20: the level loops)
const uint32_t kCameraX = 0x020CAE1C, kCameraY = 0x020CAD94;   // fx32, the camera's top left in the level
const uint32_t kMapTarget = 0x020CAC74;     // u8: 4 and up, the column writer writes elsewhere than BG2
const int kTerrainBG = 2;

bool InRam(uint32_t a, uint32_t size) { return a >= 0x02000000u && a + size <= 0x02400000u; }

// The tile the column writer draws for a tile number (0x020AFF70, its literals at 0x020B0250-0x020B02A8):
// the number itself, but for some number ranges in some tilesets, and for tiles the game animates by
// other means (a nonzero kind in its tables): a stand-in (*0x020C7EAC) in their place.
template <class R8, class R16>
uint16_t DrawnTile(uint16_t t, R8 rd8, R16 rd16)
{
    const uint16_t blank = rd16(0x020C7EAC);
    const uint16_t set = rd16(0x020CACBC);   // the tileset's kind
    uint8_t kind = 0;
    if (set == 1 || set == 0x3A || set == 0x2D || set == 0x29 || set == 0x2F || set == 0x31 || set == 0x27)
    {
        if (t >= 0x300 && t <= 0x30C) kind = rd8(0x020C75B8 + (t - 0x300));
        if (t >= 0x311 && t <= 0x314) t -= 4;
        if ((t >= 0x320 && t <= 0x323) || (t >= 0x32C && t <= 0x330)) t = blank;
        if (t >= 0x315 && t <= 0x31D) kind = rd8(0x020C754C + (t - 0x315));
        if (set == 0x2F && (uint16_t)(t - 0x1D9) <= 1) kind = rd8(0x020C7234 + (t - 0x1D9));
    }
    if ((set == 6 || set == 0x34 || set == 0x35 || set == 0x14 || set == 2) && (uint16_t)(t - 0x130) <= 1)
        kind = rd8(0x020C7234 + (t - 0x130));
    if ((t >= 0x5B0 && t <= 0x5BB) || (t >= 0x5F0 && t <= 0x5F8)) return t;
    if (kind == 0 && t >= 0x70 && t < 0x100 && rd8(0x020C7CEC + (t - 0x70))) kind = rd8(0x020C7CEC + (t - 0x70));
    if (kind == 0)
        for (uint32_t i = 0; i < 256; i++)
        {
            const uint16_t listed = rd16(0x020C74D4 + i * 2);
            if (listed == 0xFFFF) break;
            if (listed == t) return t;
        }
    return kind ? blank : t;
}
}

bool ReadLevelLayer(melonDS::NDS& nds, render::LevelLayer& out)
{
    out.bg = -1;
    const uint8_t* ram = nds.MainRAM;
    const uint32_t mask = nds.MainRAMMask;
    auto rd8 = [&](uint32_t a) { return ram[a & mask]; };
    auto rd16 = [&](uint32_t a) { return (uint16_t)(ram[a & mask] | (ram[(a + 1) & mask] << 8)); };
    auto rd32 = [&](uint32_t a) { return (uint32_t)rd16(a) | ((uint32_t)rd16(a + 2) << 16); };

    if (rd8(kMapTarget) >= 4) return false;
    const uint32_t layout = rd32(kStageLayout);
    if (!InRam(layout, 0x500)) return false;
    memcpy(out.chunkTable, &ram[(layout + 0x64) & mask], 512);
    int chunks = 0;
    for (int i = 0; i < 512; i++) chunks = std::max(chunks, out.chunkTable[i] + 1);
    out.chunks.resize((size_t)chunks * 256);
    uint16_t maxTile = 0;
    for (int c = 0; c < chunks; c++)
    {
        const uint32_t p = rd32(kChunkPointers + (uint32_t)c * 4);
        if (!InRam(p, 512)) return false;
        memcpy(&out.chunks[(size_t)c * 256], &ram[p & mask], 512);
        for (int k = 0; k < 256; k++) maxTile = std::max(maxTile, out.chunks[(size_t)c * 256 + k]);
    }
    if (maxTile >= 0x1000) return false;   // (not tile numbers: something else is there)
    // Each tile number's four entries: those of the tile the game draws for it.
    const uint32_t entries = rd32(kTileEntries);
    const uint32_t count = (uint32_t)maxTile + 1;
    out.entries.resize((size_t)count * 4);
    for (uint32_t t = 0; t < count; t++)
    {
        const uint16_t drawn = DrawnTile((uint16_t)t, rd8, rd16);
        const uint32_t at = entries + (uint32_t)drawn * 8;
        if (!InRam(at, 8)) return false;
        for (int k = 0; k < 4; k++) out.entries[t * 4 + k] = rd16(at + k * 2);
    }
    const uint32_t area = rd32(kAreaFlags);
    out.loopMask = InRam(area, 4) && (rd16(area + 2) & 0x20) ? rd16(layout + 0x470) : 0xFFFF;
    out.cameraX = (int32_t)rd32(kCameraX) >> 12;
    out.cameraY = (int32_t)rd32(kCameraY) >> 12;
    out.bg = kTerrainBG;
    return true;
}

namespace
{
int testWorld = -1, testLevel = -1;
// Game::loadLevel(scene, ?, world r2, level r3, area, ...) (0x0200696C): the world and level changed.
void LoadLevelHook(melonDS::ARMv5* cpu)
{
    cpu->R[2] = (uint32_t)testWorld;
    cpu->R[3] = (uint32_t)testLevel;
}
}

void SetTestLevel(int world, int level)
{
    if (world < 1 || level < 1) return;
    testWorld = world - 1;
    testLevel = level - 1;
    rc::AddHook({0x0200696C, false, {0xE92D43F0u, 0xE24DD004u, 0xE5DD8020u, 0xE59FE1B4u}, LoadLevelHook, "test level", true});
    fprintf(stderr, "test: every level loaded is %d-%d\n", world, level);
}
}
