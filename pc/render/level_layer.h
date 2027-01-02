// A BG layer drawn from a whole level's tile map, not from the DS's map in VRAM.
//
// The DS holds 512 pixels of a level's terrain in its BG map, and the game writes the columns
// in as its camera moves; a screen wider than the DS's shows the edge of that window (columns
// written for one side over ones still shown on the other). The game keeps the whole level's
// terrain in memory too (for its collisions): 256x256-pixel chunks of 16x16-pixel tiles, and for
// each tile number the four BG map entries the game writes for it. The renderer draws the layer
// from those, so every part of the level is there at once, whatever the screen's width; the
// tiles' pictures and palettes are the ones in VRAM, as the game animates them.
// screen/level.cpp reads them from the game's memory after each frame.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once
#include <cstdint>
#include <vector>

namespace render
{
// The values before the game's conversion to DS registers. Kept with the
// terrain, which reaches the screen one frame after the game prepares it.
struct LevelCamera
{
    float zoom = 0, x = 0, y = 0;
    float left = 0, right = 0;
    bool opening = false, ending = false;
    float farX[192] = {}, farY = 0, nearX = 0, nearY = 0;
    bool farRaster = false, nearRaster = false, nearZoom = false;
    float fineX = 0, fineY = 0;    // scroll fractions in level pixels, before rounding
};

struct LevelLayer
{
    LevelCamera camera;
    int bg = -1;                    // engine A's BG drawn from this one (-1: none, the BG's own map)
    int32_t cameraX = 0, cameraY = 0;   // where the game's camera is in the level (pixels)
    int32_t cornerX = 0, cornerY = 0;   // what the picture's corner shows, the same place unless the level is being turned: the BG's
                                        // reference point is there, possibly short of it by 512s
    int32_t from = -0x10000, to = 0x10000;  // beside these (pixels) the outermost tiles go on
    uint32_t pipes[2][8] = {};      // and in these rows of tiles a pipe, which is 3D: a bit each, at the left and the right
    uint32_t bare[2][8] = {};       // and in these nothing
    uint16_t loopMask = 0xFFFF;     // a level that loops: its x is masked so (0xFFFF: it does not)
    uint8_t chunkTable[512] = {};   // the chunk at each 256x256 place: [y / 256][x / 256], 32 a row
    std::vector<uint16_t> chunks;   // 256 tile numbers a chunk (16x16, rows), chunk 0 first
    std::vector<uint16_t> entries;  // 4 BG map entries a tile number (top left, top right, bottom left, right)
};
}
