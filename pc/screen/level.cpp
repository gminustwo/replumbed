// The level's whole terrain, read from the game's memory (level.h, render/level_layer.h).
//
// StageLayout::getChunkID finds a place's chunk in a 32x16 byte table of the layout (x masked first in a level that loops);
// getTile reads the tile number from the chunk (16x16 u16 each); drawTileColumn turns the tile number into four BG2 map
// entries from a table and copies them into BG2's map (512x512, wrapping). The tile number is drawn as it is but for some
// ranges and for tiles that are shown as models (StageLayout::showModelTile, DrawnTile below).
//
// Copyright (C) 2026 the nsmb-ds-recomp authors. GPL-3.0-or-later.
#include "level.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "PC/Values.hpp"
#include "game_host.h"
#include "level_layer.h"

namespace nsmb
{
namespace
{
struct Places
{
    uint32_t layout, chunks, cells, stageBlocks, cameraX, cameraY, turn, replacements, tileset, textures300, textures315,
        quicksand, water, modelTiles;
    bool Found() const
    {
        for (const uint32_t* p = &layout; p <= &modelTiles; p++) if (!*p) return false;
        return true;
    }
};
uint32_t TileKind(int index)            // the tables of src/Game/StageLayoutTileKinds.cpp
{
    const uint32_t tables = game::Symbol("PC_tileKinds");
    return tables ? game::At<uint32_t>(tables + index * 4) : 0;
}
const Places& Where()
{
    static const Places p = {
        game::Symbol("_ZN5Stage11stageLayoutE"), game::Symbol("_ZN11StageLayout6chunksE"), game::Symbol("_ZN11StageLayout9tileCellsE"),
        game::Symbol("_ZN5Stage11stageBlocksE"), game::Symbol("_ZN5Stage7cameraXE"), game::Symbol("_ZN5Stage7cameraYE"),
        game::Symbol("_ZN11StageLayout4turnE"), game::Symbol("_ZN11StageLayout12replacementsE"), game::Symbol("_ZN11StageLayout7tilesetE"),
        TileKind(0), TileKind(1), TileKind(2), TileKind(3), game::Symbol("_ZN11StageLayout17modelTileTexturesE") };
    return p;
}
const int kTerrainBG = 2;

bool InRam(uint32_t a, uint32_t size) { return a >= 0x02000000u && a + size <= 0x02400000u; }

// The tile drawTileColumn draws for a tile number:
// the number itself, but for some number ranges in some tilesets, and for tiles the game animates by
// other means (a nonzero kind in its tables): a stand-in (*w.replacements) in their place.
template <class R8, class R16>
uint16_t DrawnTile(uint16_t t, R8 rd8, R16 rd16)
{
    const Places& w = Where();
    const uint16_t blank = rd16(w.replacements);
    const uint16_t set = rd16(w.tileset);   // the tileset's kind
    uint8_t kind = 0;
    if (set == 1 || set == 0x3A || set == 0x2D || set == 0x29 || set == 0x2F || set == 0x31 || set == 0x27)
    {
        if (t >= 0x300 && t <= 0x30C) kind = rd8(w.textures300 + (t - 0x300));
        if (t >= 0x311 && t <= 0x314) t -= 4;
        if ((t >= 0x320 && t <= 0x323) || (t >= 0x32C && t <= 0x330)) t = blank;
        if (t >= 0x315 && t <= 0x31D) kind = rd8(w.textures315 + (t - 0x315));
        if (set == 0x2F && (uint16_t)(t - 0x1D9) <= 1) kind = rd8(w.quicksand + (t - 0x1D9));
    }
    if ((set == 6 || set == 0x34 || set == 0x35 || set == 0x14 || set == 2) && (uint16_t)(t - 0x130) <= 1)
        kind = rd8(w.quicksand + (t - 0x130));
    if ((t >= 0x5B0 && t <= 0x5BB) || (t >= 0x5F0 && t <= 0x5F8)) return t;
    if (kind == 0 && t >= 0x70 && t < 0x100 && rd8(w.modelTiles + (t - 0x70))) kind = rd8(w.modelTiles + (t - 0x70));
    if (kind == 0)
        for (uint32_t i = 0; i < 256; i++)
        {
            const uint16_t listed = rd16(w.water + i * 2);
            if (listed == 0xFFFF) break;
            if (listed == t) return t;
        }
    return kind ? blank : t;
}
}

bool ReadLevelLayer(render::LevelLayer& out)
{
    out.bg = -1;
    const Places& w = Where();
    if (!w.Found())
    {
        static bool told = false;
        if (!told) fprintf(stderr, "level: error: a variable of the level's layout is not in the program\n");
        told = true;
        return false;
    }
    auto rd8 = [](uint32_t a) { return game::At<uint8_t>(a); };
    auto rd16 = [](uint32_t a) { return game::At<uint16_t>(a); };
    auto rd32 = [](uint32_t a) { return game::At<uint32_t>(a); };

    if (rd8(w.turn) >= 4) return false;
    const uint32_t layout = rd32(w.layout);
    if (!InRam(layout, 0x500)) return false;
    memcpy(out.chunkTable, &game::At<uint8_t>(layout + 0x64), 512);
    int chunks = 0;
    for (int i = 0; i < 512; i++) chunks = std::max(chunks, out.chunkTable[i] + 1);
    out.chunks.resize((size_t)chunks * 256);
    uint16_t maxTile = 0;
    for (int c = 0; c < chunks; c++)
    {
        const uint32_t p = rd32(w.chunks + (uint32_t)c * 4);
        if (!InRam(p, 512)) return false;
        memcpy(&out.chunks[(size_t)c * 256], &game::At<uint8_t>(p), 512);
        for (int k = 0; k < 256; k++) maxTile = std::max(maxTile, out.chunks[(size_t)c * 256 + k]);
    }
    if (maxTile >= 0x1000) return false;   // (not tile numbers: something else is there)
    // Each tile number's four entries: those of the tile the game draws for it.
    const uint32_t entries = rd32(w.cells);
    const uint32_t count = (uint32_t)maxTile + 1;
    out.entries.resize((size_t)count * 4);
    for (uint32_t t = 0; t < count; t++)
    {
        const uint16_t drawn = DrawnTile((uint16_t)t, rd8, rd16);
        const uint32_t at = entries + (uint32_t)drawn * 8;
        if (!InRam(at, 8)) return false;
        for (int k = 0; k < 4; k++) out.entries[t * 4 + k] = rd16(at + k * 2);
    }
    const uint32_t area = rd32(w.stageBlocks);
    out.loopMask = InRam(area, 4) && (rd16(area + 2) & 0x20) ? rd16(layout + 0x470) : 0xFFFF;
    out.cameraX = (int32_t)rd32(w.cameraX) >> 12;
    out.cameraY = (int32_t)rd32(w.cameraY) >> 12;
    out.bg = kTerrainBG;
    return true;
}

void SetTestLevel(int world, int level, int area)
{
    if (world < 1 || level < 1) return;
    game::SetValue(PC_TEST_WORLD, world);
    game::SetValue(PC_TEST_LEVEL, level);
    game::SetValue(PC_TEST_AREA, area);
    fprintf(stderr, "test: every level loaded is %d-%d, area %d\n", world, level, area > 0 ? area : 1);
}
}
