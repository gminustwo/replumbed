// The program's own renderer for the DS picture, on the GPU (OpenGL 3.3): draws a captured frame
// (capture.h) at any scale, so the picture can be 4K, and with BG scroll and sprite positions
// between two frames, for frame rates above the game's 60. At scale 1 it draws what melonDS's
// software renderer draws, pixel for pixel; a frame that uses a feature it does not draw yet
// shows melonDS's own picture for that screen instead (Fallback).
//
// Copyright (C) 2026 the nsmb-ds-recomp authors. GPL-3.0-or-later.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "capture.h"
#include "gl3d.h"

namespace render
{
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
    void Draw(float scale, float alpha = 1.0f);
    // How many 3D polygons and sprites were paired with the previous frame's (the last Upload).
    int Paired3D() const { return Pairs3D; }
    int Unpaired3D() const { return Unpaired3DCount; }
    // (tests) Each 3D polygon of the current frame and its partner, one a line, into f.
    void DumpPairs(const std::string& path) const;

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
    // The screen drawn wide (TopWidth): the top one, but for a 256-pixel picture moved to the
    // middle (Frame::topShift) while the bottom one is shown: then that one, its picture moved alike.
    int WideScreen() const { return Current && Current->bottomFocus && TopShift > 0.0f ? 1 : 0; }
    // The wide screen's picture moved right by this many DS pixels.
    float Shift() const { return TopShift; }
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
    // The bottom screen's sprites alone, drawn by Draw while wanted (frontend/overlay: the star coins
    // and the stored item shown on the top screen): RGBA8 with alpha, the bottom screen's size, row 0
    // at the bottom; only its lower half is drawn. HudTexture() is 0 when the last Draw made none.
    void SetHudPass(bool on) { HudWanted = on; }
    unsigned HudTexture() const { return HudReady ? HudTex : 0u; }
    // Whether a screen shows melonDS's own picture this frame (a feature not drawn here yet).
    bool Fallback(int screen) const { return FallbackScreen[screen]; }
    // The 3D layer drawn by the GPU at the screens' size (on, the default), or melonDS's software 3D
    // picture (256x192) as the 2D renderer then sees exactly what melonDS's does (tests).
    void SetHigh3D(bool on) { High3D = on; }
    // (tests) terrain tiles the game stops drawing in 3D a frame early drawn that frame too (Hold3D: on)
    void SetHold3D(bool on, bool logAll = false) { Hold3DOn = on; Hold3DLogAll = logAll; }
    // (tests) A 256-pixel picture in the middle of a wide screen: 3D objects that do not reach its
    // 256 pixels all hidden (on), or only those standing still there (off, the default: the intro's
    // characters now stop and go away beyond the wide screen's sides, screen/widescreen.cpp, and walk
    // in and out across them; those it keeps waiting just off the DS's screen stay out of sight).
    void SetFit3DHide(bool on) { Fit3DHideOn = on; }
    bool High3DActive() const { return High3D && Hi3D != nullptr; }
    // What the GPU drew for a screen, as melonDS's pictures are (BGRA, top row first); tests.
    void Read(int screen, std::vector<uint32_t>& bgra);

private:
    struct Engine
    {
        unsigned bgVram = 0, objVram = 0, pal = 0, oam = 0, lines = 0, scroll = 0, sprList = 0, sprPos = 0;
        unsigned bgVramTex = 0, objVramTex = 0, palTex = 0, oamTex = 0, linesTex = 0, scrollTex = 0, sprListTex = 0, sprPosTex = 0;
        unsigned fbo = 0;
        unsigned bgVramMask = 0, objVramMask = 0;
        int screen = 0;
        bool fallback = false;
    };
    void UploadEngine(int n, const Frame& f);
    void UploadLevel(const Frame& f);
    void FillMotion(int n, float alpha);
    void Pair3D();
    void Hold3D();
    const Frame3D& WithHeld3D(const Frame3D& scene, float alpha);
    void Fit3D();
    void ApplyFit3D(Frame3D& scene) const;
    Engine E[2];
    unsigned Program = 0, Vao = 0, Tex3D = 0, SoftTex[2] = {0, 0};
    unsigned ScreenTex[2] = {0, 0};         // by engine (each engine's render target)
    unsigned HudTex = 0, HudFbo = 0;        // (SetHudPass)
    int HudW = 0, HudH = 0;
    bool HudWanted = false, HudReady = false;
    unsigned ScreenByScreen[2] = {0, 0};    // by screen (top, bottom)
    int CurW[2] = {0, 0}, CurH = 0;   // (CurW by engine)
    float TopWide = 256.0f;
    float TopShift = 0.0f;    // (Frame::topShift)
    bool EdgeUniform[2][2] = {{false, false}, {false, false}};   // (FillBar: by screen, side)
    // A level's terrain drawn from the whole level's map (Frame::level): chunk table, chunks, then the
    // tiles' BG entries, as u16; where the BG's own coordinates are in the level.
    unsigned LevelBuf = 0, LevelTex = 0;
    int LevelBG = -1, LevelOriginX = 0, LevelOriginY = 0, LevelLoop = 0xFFFF;
    unsigned LevelEntries = 0, LevelChunkCount = 0, LevelTileCount = 0;
    std::vector<uint16_t> LevelStaging;
    bool FallbackScreen[2] = {false, false};
    const Frame* Current = nullptr;
    const Frame* Previous = nullptr;
    std::vector<int> Pair3DTable;          // current polygon -> previous polygon, or -1
    std::vector<int> Pair3DRot;            // which of the partner's vertices is each one's (start, direction)
    std::vector<std::pair<float, float>> Pair3DMotion;   // an unpaired polygon's guessed motion (pixels a frame)
    int Pairs3D = 0, Unpaired3DCount = 0;
    Frame3D Interp3D;                      // the current scene's geometry, moved between the frames
    // Terrain tiles the game draws in 3D (pipes) that left the scene this frame (Hold3D): the game
    // cleared them (Mega Mario smashed a pipe) and draws what flies off in their place only from
    // the next frame, so this frame (on a DS too) has neither. They are drawn this frame as well,
    // moved with the terrain.
    std::vector<melonDS::Polygon> Held3DPolys;
    std::vector<melonDS::Vertex> Held3DVerts;   // 10 a polygon, where they were in the previous frame
    float Held3DX = 0.0f, Held3DY = 0.0f;       // how far the terrain moved in the 3D layer since (pixels)
    long Held3DEvents = 0;
    Frame3D WithHeld;
    // A 256-pixel picture moved to the middle of a wide screen (Frame::topShift) with its 3D seen
    // wider (Fit3D): each current polygon's fate, and the scene drawn with them.
    enum : uint8_t { Fit_Keep = 0, Fit_Hide = 1, Fit_Stretch = 2 };
    std::vector<uint8_t> Fit3DFate;
    int Fit3DHidden = 0, Fit3DStretched = 0;
    bool Fit3DHideOn = false;
    // The parts of the 3D scene in the frame before (Fit3D: polygons that touch and have the same
    // texture): texture key, place (3D layer, 1/16 pixels), the x it was last seen moving from, the
    // frames since, and whether it stands still.
    struct Fit3DTrack
    {
        uint64_t key;
        int32_t x, y, ax;
        int stillFrames;
        bool standing;
    };
    std::vector<Fit3DTrack> Fit3DTracks;
    int32_t Fit3DX0 = 0, Fit3DX1 = 0;      // the old screen's ends in the 3D layer (1/16 pixels)
    Frame3D Fitted;
    std::vector<uint32_t> Staging;
    std::unique_ptr<GL3D> Hi3D;
    bool High3D = true;
    bool Hold3DOn = true, Hold3DLogAll = false;
};

// Features the GPU renderer draws (Frame::features); anything else falls back.
uint64_t SupportedFeatures();
}
