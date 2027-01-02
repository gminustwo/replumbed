// The programs that draw the DS's 2D layers (gl_renderer.h). The lines of a screen that have the same registers are drawn together, and
// each setup of layers has a program made for it: which BGs there are and of what kind, what is in front of what, whether there are windows
// or blending. One program for all of them asks for all of that again at every pixel, and is so large that the graphics chips of phones
// keep its variables in memory: an Adreno 740 took 559 ms for a picture with a texture pack.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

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

    void Simplify();                            // looks that are drawn alike are made the same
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
        TopLines, HdBase, HdGroundAt, HdLod, ArtLayers, ArtFactor, ArtMap, kUniforms
    };
    // The texture unit of each sampler.
    enum Unit { BG, OBJ, Pal, OAM, Lines, List, SprPos, Layer3D, Layer3DHigh, LevelMap, HdMap, HdSpr, HdXf, HdTiles, BehindUnit, Artwork, kUnits };
    struct Program
    {
        unsigned id = 0;
        int at[kUniforms];
    };
    static std::string TextureDecoder();
    static void Locate(Program& p);
    // The one for a look, made now if there is none yet; nullptr if the graphics driver refuses it (why says what it said).
    const Program* For(const ScreenLook& look, std::string& why);

    // Those that the game is known to need are made ahead, so that no picture waits for one: with the pictures of a texture pack, with
    // Scenery's backgrounds. Called once a picture. On the thread, or without one the next of them now (idle: nobody would notice).
    void MakeAhead(bool pack, bool scenes, bool idle);
    // The thread for it, with an OpenGL context that shares this one's programs: current between enter() and leave().
    void UseThread(std::function<bool()> enter, std::function<void()> leave);
    // Where they are kept from one start to the next, for a system whose graphics drivers don't keep so many (Android). find: OpenGL's functions.
    void KeepIn(const std::string& file, void* (*find)(const char*));
    void Clear();
    ~ScreenPrograms() { Clear(); }

private:
    struct Binary
    {
        unsigned format = 0;
        std::vector<char> bytes;
    };
    Program Make(const ScreenLook& look, std::string& why);
    void Work();
    void Save();
    std::string KeptFor() const;

    std::unordered_map<uint64_t, Program> Made;         // (the drawing thread's)
    std::vector<uint64_t> Ahead;                        // what is still to make, without a thread: from AheadNext on
    size_t AheadNext = 0;
    int AheadSet = -1;
    std::chrono::steady_clock::time_point NextAhead;

    std::thread Thread;
    std::function<bool()> Enter;
    std::function<void()> Leave;
    std::mutex Lock;                                    // of what follows
    std::condition_variable Change;
    bool Works = false, Stop = false;
    std::deque<uint64_t> Wanted;
    uint64_t Making = ~0ull;
    std::unordered_map<uint64_t, Program> Finished;     // (until the drawing thread takes them)
    std::unordered_map<uint64_t, Binary> Kept;
    std::string KeptFile, KeptIs;                       // (KeptFor)
    bool KeptNew = false;
    void (*GetBinary)(unsigned, int, int*, unsigned*, void*) = nullptr;
    void (*SetBinary)(unsigned, unsigned, const void*, int) = nullptr;
};

// The windows of the top screen, for what is drawn over it (kHudFragment).
extern const char* const kScreenWindows;
// One triangle over the whole target.
extern const char* const kScreenVertex;
unsigned CompileProgram(const char* vs, const char* fs, std::string& why, const char* fs2 = "");
}
