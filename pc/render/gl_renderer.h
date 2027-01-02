// The program's own renderer for the DS picture, on the GPU (OpenGL 3.3): draws a captured frame
// (capture.h) at any scale, so the picture can be 4K, and with BG scroll and sprite positions
// between two frames, for frame rates above the game's 60. At scale 1 it draws what melonDS's
// software renderer draws, pixel for pixel; a frame that uses a feature it does not draw yet
// shows melonDS's own picture for that screen instead (Fallback).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "capture.h"
#include "gl3d.h"
#include "gpu_times.h"
#include "hdtex.h"
#include "models.h"
#include "scene3d.h"
#include "scenery.h"
#include "screen_programs.h"

namespace render
{
// A part of a level's HUD (Frame::hud) and where it goes on the top screen, in DS pixels: of a screen's picture, of the
// elements' sheet (HdTextures::HudSheet), or a box or an arrow of one color with an edge, or a bubble with somebody in it (co-op).
struct HudPiece
{
    enum Kind { Screen, Sheet, Box, Arrow, Bubble } kind = Screen;
    int screen = 1;                         // 0 the top one, 1 the bottom one
    float sx = 0, sy = 0, sw = 0, sh = 0;   // (of the sheet: in its pixels)
    float x = 0, y = 0, w = 0, h = 0;
    uint32_t layers = 0x10;                 // what of it: bits 0-3 the BGs, bit 4 the piece's sprites
    int piece = 0;                          // PCHudPiece
    float sprites = 1.0f, ground = 1.0f;    // how opaque its sprites (or the other kinds) and its BGs are
    float light = 0.0f;                     // of the sheet: how much whiter
    uint32_t color = 0, edge = 0;           // 0xRRGGBB
    float radius = 0.0f, border = 0.0f;     // of a box's corners; how wide the edge is, inside
    bool up = false;                        // an arrow that points up
    int look = 0;                           // of the sheet's kind: how its colors are changed (players.h)
    int who = 0;                            // and whose face it is
    float rim = 0.0f;                       // of a box: how wide its edge's own edge is, in the same width
    uint32_t rimColor = 0;
    enum { OwnHead = 1, OwnFlag };
    int face = 0;                           // of the sheet's kind: the picture is the character's (GLRenderer::Character), one of these
};

class GLRenderer
{
public:
    GLRenderer();
    ~GLRenderer();
    // Needs a current OpenGL 3.3 context with the functions loaded (gladLoadGLLoader).
    bool Init(std::string& why);

    // The frame to draw next (once per game frame); with the frame before it, the picture can be
    // drawn between the two (Draw's alpha). Both must stay valid until the next Upload.
    void Upload(const Frame& frame) { Upload(frame, frame); }
    void Upload(const Frame& prev, const Frame& cur);
    // Draws both screens at this scale: each screen round(256*scale) x round(192*scale) pixels.
    // alpha: where between the previous frame (0) and this one (1); scroll, sprites and 3D
    // vertices that moved a plausible distance are drawn there, everything else as this frame has it.
    // screens: the ones wanted (1 the top, 2 the bottom); the other one's texture stays as it was.
    void Draw(float scale, float alpha = 1.0f, int screens = 3);
    GpuTimes* Times = nullptr;              // (where it goes)
    // How many 3D polygons and sprites were paired with the previous frame's (the last Upload).
    int Paired3D() const { return Scene.Paired(); }
    int Unpaired3D() const { return Scene.Unpaired(); }
    // (tests) What each thing in the current frame's 3D scene was found as in the one before, into a file.
    void DumpPairs(const std::string& path) const { Scene.Dump(path); }
    // (tests) How many polygons Scene3D makes unlike melonDS's of the last frame uploaded.
    int DifferFromDS() { return Scene.DifferFromDS(); }

    // The screens' textures (0 top, 1 bottom): RGBA8, 256*scale x 192*scale, row 0 at the bottom (GL).
    unsigned Screen(int screen) const { return ScreenByScreen[screen]; }
    int Width() const { return CurW[0] > CurW[1] ? CurW[0] : CurW[1]; }
    int Width(int screen) const { return CurW[E[0].screen == screen ? 0 : 1]; }
    int Height() const { return CurH; }
    // The top screen's width in DS pixels: 256, or more for a wide view (the game draws one, see
    // screen/widescreen.cpp): the layers are drawn 1:1 across it, the 3D layer (which the game
    // squeezes into 256 pixels) stretched back.
    // (each frame says its own: Frame::topWidth, set by Upload)
    float TopWidth() const { return TopWide; }
    // The screen the frame drawn wants shown (0 the top, 1 the bottom: a menu of the game's there).
    int Focus() const { return Current && Current->bottomFocus ? 1 : 0; }
    // It wants both, one above the other.
    bool Both() const { return Current && Current->bothScreens; }
    // The screen drawn wide (TopWidth): the top one, but for a 256-pixel picture moved to the
    // middle (Frame::topShift) while the bottom one is shown: then that one, its picture moved alike.
    int WideScreen() const { return Current && Current->bottomFocus && TopShift > 0.0f ? 1 : 0; }
    // The wide screen's picture moved right by this many DS pixels.
    float Shift() const { return TopShift; }
    // The part of the top screen available to the level and its HUD, in DS pixels.
    struct PlayArea
    {
        float left, right;
        float Width() const { return right - left; }
    };
    void SetPillarbox(bool on) { Pillarbox = on; }
    void SetSmoothCamera(bool on) { SmoothCamera = on; }
    PlayArea VisibleArea(float alpha) const;
    // Whether the bar beside a screen shown 4:3 (side 0 left, 1 right) can carry on its edge: that
    // edge is one color on every line (the white around the Nintendo logo, a fade to black), so the
    // bar takes each line's edge color instead of black.
    bool FillBar(int screen, int side) const
    {
        const bool wide = screen == WideScreen() && TopWide > 256.0f;
        return !wide && EdgeUniform[screen & 1][side & 1];
    }
    // The framebuffer holding a screen (to blit it to the window).
    unsigned ScreenFbo(int screen) const { return E[0].screen == screen ? E[0].fbo : E[1].fbo; }
    // The same as small as it can be got by halves for a place this high (one taken smaller at once would flicker): w and h become its size.
    unsigned ScreenFbo(int screen, int high, int& w, int& h);
    // A level's HUD in pieces (screen/hud.h), for the next Draw: the sprites of the game's HUD are left out of the top
    // screen where the game has them, and these are drawn on it, under the game's own fades and wipes. Off: as the game has it.
    void SetHud(bool on, std::vector<HudPiece> pieces)
    {
        HudOn = on;
        HudPieces = std::move(pieces);
    }
    // What of the HUD the frame drawn has, and how far it is out of the picture (0: not, 1: all of it).
    bool HudFrame() const { return Current && Current->hud && !E[0].fallback && !E[1].fallback; }
    float HudAway(float alpha) const;
    const Frame* Shown() const { return Current; }
    const Frame* ShownBefore() const { return Previous; }
    // Whether a screen shows melonDS's own picture this frame (a feature not drawn here yet).
    bool Fallback(int screen) const { return FallbackScreen[screen]; }
    // The 3D layer drawn by the GPU at the screens' size (on, the default), or melonDS's software 3D
    // picture (256x192) as the 2D renderer then sees exactly what melonDS's does (tests).
    void SetHigh3D(bool on) { High3D = on; }
    // (tests) terrain tiles the game stops drawing in 3D a frame early drawn that frame too (Scene3D::Pair: on)
    void SetHold3D(bool on, bool logAll = false) { Hold3DOn = on; Hold3DLogAll = logAll; }
    // The texture pack (hdtex.h): opened and closed through Textures(); drawn while one is open and this is on.
    HdTextures& Textures() { return Pack; }
    bool SetHd(bool on, std::string& why);
    bool PrepareHd(std::string& why);        // compiles its shader, which Backgrounds() needs as well
    // Models to draw in place of the DS's (models.h): opened and closed through this.
    static constexpr int kModelPacks = 4;
    Models& OtherModels(int i) { return Others[i]; }
    void CloseOtherModels() { for (Models& m : Others) m.Close(); }
    void ReportModels() const { for (const Models& m : Others) m.Report(); for (const Models& m : Players) m.Report(); }        // (tests)
    // The character that plays in Mario's place (a pack of its own, in both looks); in co-op each player's.
    Models& Character(int player = 0) { return Players[player]; }
    // Co-op: who has whose character's file, and whose colors are changed.
    void SetPlayers(const PlayerLooks& looks);
    const PlayerLooks& Looks() const { return NowLooks; }
    // The one that a player has (null: none).
    const Models* CharacterOf(int player) const { return NowLooks.pack[player] < 0 || !Players[NowLooks.pack[player]].IsOpen() ? nullptr : &Players[NowLooks.pack[player]]; }
    // What the game has to know of both (PC_MODELS).
    uint32_t ModelsForTheGame() const
    {
        uint32_t all = 0;
        for (const Models& m : Players) all |= m.ForTheGame();
        for (const Models& m : Others) all |= m.ForTheGame();
        return all;
    }
    // Backgrounds to draw in place of the DS's (scenery.h), when the textures or elements are the packs'.
    Scenery& Backgrounds() { return Behind; }
    bool HdActive() const { return HdOn && !Original && Pack.IsOpen(); }
    // The game's own look, both packs kept ready: the other look is there at once. (The frame shown has to be uploaded again, and
    // the game told ModelsForTheGame().)
    void SetOriginal(bool on)
    {
        Original = on;
        for (Models& m : Others) m.SetOriginal(on);
    }
    // The programs that the game will need are made ahead (ScreenPrograms::MakeAhead): with what is in use now, or what will be.
    void MakeAhead() { Programs.MakeAhead(HdActive(), HdReady && !Original && Behind.IsOpen(), LevelBG < 0); }
    void MakeAhead(bool pack, bool scenes) { Programs.MakeAhead(pack, scenes, true); }
    ScreenPrograms& Drawers() { return Programs; }
    // The elements' pictures are in use for the HUD.
    bool HasHudSheet() const { return HdActive() && Pack.HudSheet() != 0; }
    bool High3DActive() const { return High3D && Hi3D != nullptr; }
    // What the GPU drew for a screen, as melonDS's pictures are (BGRA, top row first); tests.
    void Read(int screen, std::vector<uint32_t>& bgra);

private:
    struct Engine
    {
        unsigned bgVram = 0, objVram = 0, pal = 0, oam = 0, sprList = 0, sprPos = 0, hudList = 0;
        unsigned bgVramTex = 0, objVramTex = 0, palTex = 0, oamTex = 0, sprListTex = 0, sprPosTex = 0, hudListTex = 0;
        unsigned fbo = 0;
        unsigned bgVramMask = 0, objVramMask = 0;
        size_t sprListRoom = 64 * 1024, hudListRoom = 64 * 1024;        // (bytes)
        int cellsLeft = 0, cellColumns = 8;     // the sprites' cells: where the first column begins, how many there are
        bool anySprites = false;
        int screen = 0;
        bool fallback = false;
    };
    void UploadEngine(int n, const Frame& f);
    void UploadLevel(const Frame& f);
    void FillMotion(int n, float alpha);
    void DrawHud(int top, float sx, float sy, int w, int h, bool hi3d, const float* wide);
    // Lines of an engine that are drawn together, as they have the same registers.
    struct LineRun
    {
        int first, last;
        ScreenLook look;
        bool empty = false;                 // one color: how white
        float white = 1.0f;
    };
    std::vector<LineRun> LineRuns;          // (FindLineRuns)
    void FindLineRuns(int n, uint32_t layers, bool hi3d);
    uint32_t NarrowLayers(int n) const;
    void BindEngine(int n, bool hud, bool hi3d);
    const ScreenPrograms::Program* UseProgram(int n, const LineRun& r, float scaleX, float scaleY, float wide, bool hi3d);
    ScreenPrograms Programs;
    Engine E[2];
    // (how much smaller than its 8 pixels to one of the DS's the pack is drawn, as a level of its smaller copies)
    static float HdLod(float scale) { return scale >= 8.0f ? 0.0f : scale <= 1.0f ? 3.0f : 3.0f - std::log2(scale); }
    HdTextures Pack;
    bool HdOn = false, Original = false;
    Models Others[kModelPacks], Players[kPlayers];
    PlayerLooks NowLooks;
    std::vector<char> HiddenByOthers;       // (which of the frame's polygons are not to be drawn)
    Scenery Behind;
    unsigned LinesBuf = 0, LinesTex = 0;    // both engines' registers, line by line
    uint32_t Lines[2][192 * 32] = {};
    float Scroll[2][192 * 12] = {};         // each line: the BGs' scroll, or how far their reference points moved; what the matrices of BG 2 and 3 changed
    unsigned BehindTex = 0;                 // (of the frame that is drawn; 0: none)
    bool HdReady = false;                   // (PrepareHd)
    unsigned Vao = 0, Tex3D = 0, SoftTex[2] = {0, 0};
    unsigned ScreenTex[2] = {0, 0};         // by engine (each engine's render target)
    struct Half { unsigned tex = 0, fbo = 0; int w = 0, h = 0; } Halves[2][4];      // (ScreenFbo: by screen)
    bool HudOn = false;                     // (SetHud)
    std::vector<HudPiece> HudPieces;
    unsigned HudProgram = 0, HudItems = 0, HudItemsTex = 0;
    size_t HudItemsRoom = 16 * 1024;        // (bytes, of 80 a piece)
    unsigned ScreenByScreen[2] = {0, 0};    // by screen (top, bottom)
    int CurW[2] = {0, 0}, CurH = 0;   // (CurW by engine)
    float TopWide = 256.0f;
    float TopShift = 0.0f;    // (Frame::topShift)
    bool SmoothCamera = false;
    struct CameraView
    {
        float shift, left, right;       // the visible room, in screen pixels
        float terrainX = 0, terrainY = 0;   // correction in level pixels
        float scale = 0;                   // fraction missing from the 8.8 affine matrix
        float modelX = 0, modelY = 0, tile = 0;
    };
    CameraView CameraAt(float alpha) const;
    CameraView View = {};
    float ZoomDelta[2] = {};    // BG2 (terrain) and BG3 (foreground)
    bool Pillarbox = false;
    bool Moved3D = false;     // a room in the middle: the 3D scene is drawn there
    bool EdgeUniform[2][2] = {{false, false}, {false, false}};   // (FillBar: by screen, side)
    // A level's terrain drawn from the whole level's map (Frame::level): chunk table, chunks, then the
    // tiles' BG entries, as u16; where the BG's own coordinates are in the level.
    unsigned LevelBuf = 0, LevelTex = 0;
    size_t LevelRoom = 128 * 1024;          // (bytes; 1-1 has 26 KB)
    int LevelBG = -1, LevelOriginX = 0, LevelOriginY = 0, LevelLoop = 0xFFFF;
    unsigned LevelEntries = 0, LevelChunkCount = 0, LevelTileCount = 0;
    std::vector<uint16_t> LevelStaging;
    bool FallbackScreen[2] = {false, false};
    const Frame* Current = nullptr;
    const Frame* Previous = nullptr;
    float ScrollX = 0.0f, ScrollY = 0.0f;  // how far a level's terrain moved on the screen since the previous frame (pixels)
    Scene3D Scene;
    long Held3DEvents = 0;
    std::vector<uint32_t> Staging;
    std::unique_ptr<GL3D> Hi3D;
    bool High3D = true;
    bool Hold3DOn = true, Hold3DLogAll = false;
};

// Features the GPU renderer draws (Frame::features); anything else falls back.
uint64_t SupportedFeatures();
}
