// The programs that draw the DS's 2D layers (gl_renderer.h). The lines of a screen that have the same registers are drawn together, and
// each setup of layers has a program made for it: which BGs there are and of what kind, what is in front of what, whether there are windows
// or blending. One program for all of them asks for all of that again at every pixel, and is so large that the graphics chips of phones
// keep its variables in memory: an Adreno 740 took 559 ms for a picture with a texture pack.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>

namespace render
{
// What a program is made for.
struct ScreenLook
{
    enum Kind : uint8_t { Off, Text16, Text256, Text256X, Affine, Tiles, TilesX, Level, LevelX, Bitmap256, Bitmap, Soft3D, High3D, Behind };
    uint8_t kind[4] = {Off, Off, Off, Off};     // of BG 0-3 (X: with an extended palette; Behind: Scenery's picture)
    uint8_t priority[4] = {0, 0, 0, 0};
    bool hd = false;                            // 8 bits a color and smooth edges (kHd)
    bool pack = false;                          // there are pictures of a texture pack
    bool engineB = false;
    bool piece = false;                         // a piece of the HUD, not the screen
    bool sprites = false, windows = false, blending = false;
    bool narrow = false;                        // Frame::narrowLayers
    uint8_t room = 0;                           // a level's room narrower than the screen: the BG of its terrain, or 1 if there is none

    uint64_t Number() const;
    static ScreenLook Of(uint64_t number);
};

class ScreenPrograms
{
public:
    enum Uniform
    {
        Run, RunScroll, RunLines, Cells, Wide, Wide3D, Narrow, Room, Pipes, Bare, Shift, LevelOrigin, LevelSides, LevelLoop, LevelEntries,
        LevelChunkCount, LevelTileCount, Shift3D, Scale3D, Scale, BGMask, OBJMask, PieceFrom, PieceTo, Piece, Opacity, TopScale, TopWide,
        TopLines, HdBase, HdGroundAt, HdLod, kUniforms
    };
    // The texture unit of each sampler.
    enum Unit { BG, OBJ, Pal, OAM, Lines, List, SprPos, Layer3D, Layer3DHigh, LevelMap, HdMap, HdSpr, HdXf, HdTiles, BehindUnit, kUnits };
    struct Program
    {
        unsigned id = 0;
        int at[kUniforms];
    };
    // The one for a look, made now if there is none yet; nullptr if the graphics driver refuses it (why says what it said).
    const Program* For(const ScreenLook& look, std::string& why);
    void Clear();
    ~ScreenPrograms() { Clear(); }

private:
    std::unordered_map<uint64_t, Program> Made;
};

// The windows of the top screen, for what is drawn over it (kHudFragment).
extern const char* const kScreenWindows;
// One triangle over the whole target.
extern const char* const kScreenVertex;
unsigned CompileProgram(const char* vs, const char* fs, std::string& why, const char* fs2 = "");
}
