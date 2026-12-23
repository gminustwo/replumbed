// Widescreen: the game's view made wider than the DS's 256 pixels.
//
// The game already supports a view of any size: its zoom (levels that zoom out, the start of a
// level) sets how much of the stage the camera shows, and the camera, the scrolling, the level's
// tiles streamed into the BG maps and the checks for what is on screen follow it. One function
// computes the camera's size from the zoom (width = zoom x 256, height = zoom x 192); it is
// replaced here so the width is zoom x the view width chosen. The game squeezes the wider view's
// 3D into the DS's 256 pixels (the GPU renderer stretches it back); its 2D layers are drawn 1:1.
//
// Besides: the sprite writers' right edge (a patch point, so the HUD can be drawn past 256
// pixels), and the HUD's layout moved for the wider screen.
//
// The world map is a 3D scene seen in perspective: its camera's projection takes the screen's
// shape (4:3) from a word next to its code, set here to the view's, so the DS draws the wider
// view squeezed into 256 pixels as in a level; its HUD is moved the same way.
//
// Addresses are from New Super Mario Bros. (USA, A2DE); the hook's guard words make sure the
// overlay that has the function is the one in memory.
//
// Copyright (C) 2026 the nsmb-ds-recomp authors. GPL-3.0-or-later.
#include "widescreen.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "ARM.h"
#include "extra.h"
#include "NDS.h"
#include "patch_values.h"
#include "rc_host.h"
#include "state.h"

namespace nsmb
{
using melonDS::u8;
using melonDS::u32;

namespace
{
// Overlay 0 (the stage's shared code), 0x020ADADC: the camera's size for player r1.
const uint32_t kCameraSizeFn = 0x020ADADC;
const uint32_t kZoom = 0x020CADB4;           // fx32 [2], 1.0 = 0x1000
const uint32_t kCameraWidth = 0x020CADA4;    // fx32 [2], 256.0 at zoom 1
const uint32_t kCameraHeight = 0x020CAD8C;   // fx32 [2], 192.0 at zoom 1

bool enabled = false;
std::atomic<int32_t> viewWidthFx{0x100000};   // the view's width in DS pixels (20.12 fixed point)
std::atomic<float> viewWidth{256.0f};
uint64_t cameraSizeRuns = 0;                  // (the camera's size is computed every frame in a level)
std::atomic<float> frameViewWidth{256.0f};
std::atomic<float> frameGameWidth{256.0f};

// The main screen's UI layout (a BNCL file in memory: "JNCL", a count, then 8-byte elements
// whose first two halfwords are x and y, 12 bits each): in a level, the HUD. Its elements are
// placed for 256 pixels; in a wide view those on the right move right by the extra width and
// those in the middle by half of it.
const uint32_t kMainLayoutPtr = 0x0208588C;   // UI::bncl
struct LayoutPatch
{
    uint32_t addr = 0;                        // the layout patched
    float width = 256.0f;                     // for this view width
    std::vector<uint16_t> original, patched;  // each element's x halfword
};
LayoutPatch hud;

// Overlay 8 (the world map), WorldMapCamera::onUpdate: both its G3i_PerspectiveW_ calls (the
// projection drawn with, and the one kept for the camera) load the aspect, fx32 4/3, from this
// literal (ldr r2, [pc, #...]; the code reads it from memory each time, and the recompiled
// code's chunks end before it). The guard: those two loads, so it is ov008 that is in memory
// there (ov009 shares its addresses).
const uint32_t kMapAspect = 0x020D1BEC;
const uint32_t kMapAspectLoads[2][2] = {{0x020D1B4C, 0xE59F2098}, {0x020D1B80, 0xE59F2064}};
const int32_t kAspect43 = 0x1555;             // 4/3, the game's own
int32_t AspectFor(float width) { return (int32_t)std::lround(width / 192.0f * 4096.0f); }

// The world map's camera (WorldMapCamera, ov008), found in memory by its vtable and those of its
// target and position (Vec3s, at +0xCC and +0xDC). Its update keeps the camera's x between two
// limits set at its creation for each world (+0x150, +0x154), which keep the world's edges off
// the 4:3 screen. A wider view sees further to each side, most at the screen's top line (the
// farthest ground): the limits are pulled in by that much. A world too narrow for it: the middle.
const uint32_t kMapCameraVtable = 0x020E8C44;
const uint32_t kVec3Vtable = 0x02039208;
const uint32_t kOv008Start = 0x020CC2E0, kOv008End = 0x020EE340;   // (the overlay's own literals of the vtable)
struct MapCamera
{
    uint32_t addr = 0;
    int32_t left = 0, right = 0;          // the game's limits (fx32)
    int32_t setLeft = 0, setRight = 0;    // the ones in memory now (others: the game set new ones)
    float loggedExtra = -1.0f;
};
MapCamera mapCamera;
uint64_t afterFrames = 0, lastCameraScan = 0;

// The game's text boxes (TextBox, the main program: the world map's pause menu and save
// dialog, ...) are drawn as sprites at x offsets from the DS screen's own place; on a wide
// world map they are moved right by half the extra width, to the middle. The functions' x
// argument is changed and they run as they are.
int32_t textShift = 0;   // (set after each frame for the next; the game's thread)
void ShiftR0(melonDS::ARMv5* cpu) { cpu->R[0] += (uint32_t)textShift; }   // renderAButton, renderOpaqueBox (x, y, ...)
void ShiftR1(melonDS::ARMv5* cpu) { cpu->R[1] += (uint32_t)textShift; }   // renderText (this, x, y)
void ShiftR2(melonDS::ARMv5* cpu) { cpu->R[2] += (uint32_t)textShift; }   // renderArrows (this, option, x, y)

// The title screen (and the new game's intro, the same scene) is a picture for 256 pixels: 2D
// layers the game has no wider version of, and 3D (the intro's characters) seen through an
// orthographic camera (TitleScreenCamera, ov009). The renderer moves the 2D picture to the middle
// of the wide screen, the layers' maps going on at its sides; the camera is made wider by the
// same amount on each side, so the 3D fills the screen around the same middle.
// TitleScreenCamera::setOrtho(this, top, bottom, left, right) (right on the stack), called once
// when the camera is made, with the stage camera's size (0..256 x 0..192 at zoom 1).
const uint32_t kTitleSetOrtho = 0x020D39A4;
struct TitleCamera
{
    uint32_t addr = 0, vtable = 0;   // the camera made wider (while it is there)
    float width = 256.0f;            // the width its 3D covers, in screen pixels
};
TitleCamera titleCamera;
void TitleSetOrtho(melonDS::ARMv5* cpu)
{
    const float width = viewWidth;
    const int32_t left = (int32_t)cpu->R[3];
    const int32_t right = (int32_t)rc::Read32(cpu, cpu->R[13]);
    if (!enabled || width <= 256.0f || right <= left) return;
    // (the ortho spans right - left for 256 pixels: as much again on each side for the rest)
    const int32_t e = (int32_t)std::lround((double)(right - left) * (width - 256.0f) / 512.0);
    cpu->R[3] = (uint32_t)(left - e);
    rc::Write32(cpu, cpu->R[13], (uint32_t)(right + e));
    titleCamera.addr = cpu->R[0];
    titleCamera.vtable = rc::Read32(cpu, cpu->R[0]);
    titleCamera.width = 256.0f + 2.0f * e * 256.0f / (float)(right - left);
    fprintf(stderr, "widescreen: the title screen's 3D camera %.1f pixels wide\n", titleCamera.width);
}
float frameShift = 0.0f;

// The patch points for a 256-pixel picture moved right by shift on a wide screen (the title
// screen's; 0: the game's own values): the sprite writers keep sprites in its left side too (and,
// for the bottom screen's menus drawn wide, its right side), and the intro's characters stop and
// go away beyond the 3D camera's sides (extra: how far it sees past each side of the 256 pixels)
// instead of 32 pixels past the DS's screen, where a wide screen shows them.
void SetTitleValues(float shift, float extra, bool bottomWide)
{
    const uint32_t left = (uint32_t)std::ceil(shift);
    rc::SetValue(kSpriteLeftEdge, (uint32_t)-(int32_t)left);
    rc::SetValue(kSpriteLeftEdgeHalf, (uint32_t)-(int32_t)((left + 1) / 2));
    rc::SetValue(kSubSpriteRightEdge, bottomWide ? 256 + left : 256);
    rc::SetValue(kSubSpriteLeftEdge, bottomWide ? (uint32_t)-(int32_t)left : 0);
    rc::SetValue(kSubSpriteLeftEdgeHalf, bottomWide ? (uint32_t)-(int32_t)((left + 1) / 2) : 0);
    const uint32_t beyond = (uint32_t)std::ceil(std::max(0.0f, extra)) << 12;
    rc::SetValue(kIntroOffstage, 0x20000 + beyond);
    rc::SetValue(kIntroExit, 0x120000 + beyond);
    if (shift <= 0.0f) rc::SetValue(kSpriteRightEdge, 256);
}

// The terrain tiles the game draws in 3D (pipes and the like; a level's BG leaves them blank): each
// frame overlay 0's 0x020BB430 builds a list of them for the camera's view (0x020AF0CC: the tiles
// of the columns and rows the camera covers, from its x, 0x020CAE1C, and width) and draws it
// (0x020AEF4C: a grid placed at the camera's x, rounded down to 16 pixels). The list has room
// for 28 columns of 16 pixels (448): a wider view (21:9 off the 16-pixel grid, or any wide view
// zoomed out) wrote its further columns over the next row's first ones, so tiles went missing at
// the right edge and wrong ones showed at the left. Such a view is built and drawn in strips of
// 28 columns: the function runs once a strip, each time with the camera's x moved to the strip's
// start and its width cut to the strip's (the strip at the camera's own x last, so that the
// camera is as it was when it is done); the draw puts each strip's grid at its own place in the
// level. (Idea from the NSMB DS Vanilla+ native port's strips; done here with the camera.)
const uint32_t kTileWrapper = 0x020BB430, kTileBuild = 0x020AF0CC, kTileDraw = 0x020AEF4C;
const uint32_t kCameraX = 0x020CAE1C;                // fx32 [2]
const uint32_t kStagePlayer = 0x020887F0;            // u8: the player whose view is drawn
const int kListColumns = 28;
int kTileColumns = kListColumns;   // (strips this wide; tests may set fewer: SetTileStrips)
struct TileStrips
{
    bool chain = false;   // the wrapper returns into itself for the next strip
    bool inPass = false;  // a strip is being built and drawn: the camera is moved
    int strip = 0, columns = 0;
    uint32_t self = 0, ret = 0, sp = 0, player = 0, realX = 0, realW = 0;
};
TileStrips tileStrips;
uint64_t tileStripFrames = 0;
bool tileStripsOn = true;

void TileWrapper(melonDS::ARMv5* cpu)
{
    TileStrips& t = tileStrips;
    if (t.chain && cpu->R[13] == t.sp && cpu->R[0] == 1 && t.strip > 0)
    {
        // (the wrapper "returned" here from a strip, with its result 1 and its caller's stack: the
        // next strip, for the same object)
        cpu->R[0] = t.self;
        t.strip--;
    }
    else
    {
        if (t.inPass || t.chain)
        {
            // (left in the middle: put the camera back first)
            rc::Write32(cpu, kCameraX + t.player * 4, t.realX);
            rc::Write32(cpu, kCameraWidth + t.player * 4, t.realW);
            static int told = 0;
            if (told++ < 5)
                fprintf(stderr, "widescreen: warning: the 3D terrain's strips were left at strip %d (r0 %08X, sp %08X, was %08X)\n",
                        t.strip, cpu->R[0], cpu->R[13], t.sp);
        }
        t = TileStrips();
        const uint32_t p = rc::Read32(cpu, kStagePlayer) & 0xFF;
        if (p > 1) return;
        const uint32_t x = rc::Read32(cpu, kCameraX + p * 4), w = rc::Read32(cpu, kCameraWidth + p * 4);
        const int columns = (int)(((uint64_t)w + (x & 0xFFFF) + 0xFFFF) >> 16);
        // (the log: when the most strips this view can need changes, off the grid or on it)
        static int logged = 1;
        const int most = (int)(((uint64_t)w + 0xFFFF + 0xFFFF) >> 16);
        const int strips = (most + kTileColumns - 1) / kTileColumns;
        if (strips != logged)
        {
            fprintf(stderr, "widescreen: the 3D terrain (pipes) built and drawn in up to %d strips of %d columns (the view %.1f pixels wide)\n",
                    strips, kTileColumns, w / 4096.0);
            logged = strips;
        }
        if (!tileStripsOn || columns <= kTileColumns || columns > kTileColumns * 8) return;
        t.columns = columns;
        t.strip = (columns + kTileColumns - 1) / kTileColumns - 1;
        t.self = cpu->R[0];
        t.ret = cpu->R[14];
        t.sp = cpu->R[13];
        t.player = p;
        t.realX = x;
        t.realW = w;
        if (tileStripFrames++ == 0)
            fprintf(stderr, "widescreen: the 3D terrain list needed %d columns: built and drawn in %d strips (the first time)\n",
                    columns, t.strip + 1);
    }
    t.inPass = true;
    t.chain = t.strip > 0;
    cpu->R[14] = t.chain ? kTileWrapper : t.ret;
}

void TileBuild(melonDS::ARMv5* cpu)
{
    const TileStrips& t = tileStrips;
    if (!t.inPass) return;
    const int columns = std::min(kTileColumns, t.columns - t.strip * kTileColumns);
    rc::Write32(cpu, kCameraX + t.player * 4, t.realX + (uint32_t)(t.strip * kTileColumns) * 0x10000u);
    rc::Write32(cpu, kCameraWidth + t.player * 4, (uint32_t)columns * 0x10000u - (t.realX & 0xFFFF));
}

void TileDraw(melonDS::ARMv5* cpu)
{
    TileStrips& t = tileStrips;
    if (!t.inPass) return;
    // (the draw reads the camera's x, not its width: the width is the game's again)
    rc::Write32(cpu, kCameraWidth + t.player * 4, t.realW);
    if (t.strip == 0) t.inPass = false;   // (the last strip is at the camera's own x)
}

void CameraSize(melonDS::ARMv5* cpu)
{
    cameraSizeRuns++;
    const uint32_t p = cpu->R[1] & 1;
    const int32_t zoom = (int32_t)rc::Read32(cpu, kZoom + p * 4);
    rc::Write32(cpu, kCameraWidth + p * 4, (uint32_t)(((int64_t)zoom * viewWidthFx.load() + 0x800) >> 12));
    rc::Write32(cpu, kCameraHeight + p * 4, (uint32_t)(((int64_t)zoom * 0xC0000 + 0x800) >> 12));
    rc::Return(cpu);
}
}

void Enable(bool on)
{
    enabled = on;
    rc::RemoveHooks();
    if (on)
    {
        rc::AddHook({kCameraSizeFn, false, {0xE92D4010u, 0xE59F005Cu, 0xE3A02000u, 0xE790E101u}, CameraSize, "camera size"});
        rc::AddHook({0x020145F8, false, {0xE92D4070u, 0xE24DD018u, 0xE1A04000u, 0xE5D43076u}, ShiftR1, "text box text", true});
        rc::AddHook({0x020144BC, false, {0xE92D40F0u, 0xE24DD01Cu, 0xE1A06000u, 0xE5D6C076u}, ShiftR2, "text box arrows", true});
        rc::AddHook({0x02014824, false, {0xE92D4000u, 0xE24DD01Cu, 0xE3A03000u, 0xE58D3000u}, ShiftR0, "text box A button", true});
        rc::AddHook({0x0201486C, false, {0xE92D4000u, 0xE24DD01Cu, 0xE3A03000u, 0xE58D3000u}, ShiftR0, "text box", true});
        rc::AddHook({kTitleSetOrtho, false, {0xE92D4070u, 0xE24DD018u, 0xE3A00A01u, 0xE58D0000u}, TitleSetOrtho,
                     "title camera", true});
        rc::AddHook({kTileWrapper, false, {0xE92D4010u, 0xE59F1020u, 0xE1A04000u, 0xE5D11000u}, TileWrapper,
                     "3D terrain list", true});
        rc::AddHook({kTileBuild, false, {0xE92D4FF0u, 0xE24DD014u, 0xE59F61D8u, 0xE3A03000u}, TileBuild,
                     "3D terrain build", true});
        rc::AddHook({kTileDraw, false, {0xE92D47F0u, 0xE24DD028u, 0xE59F314Cu, 0xE59F214Cu}, TileDraw,
                     "3D terrain draw", true});
    }
    tileStrips = TileStrips();
    textShift = 0;
    titleCamera = TitleCamera();
    // The game's own values (the patch points read them from the start).
    viewWidth = 256.0f;
    viewWidthFx = 0x100000;
    SetTitleValues(0.0f, 0.0f, false);
}

void SetTileStrips(bool on, int columns)
{
    tileStripsOn = on;
    kTileColumns = std::clamp(columns, 4, kListColumns);
}

void SetViewWidth(float px)
{
    px = enabled ? std::clamp(px, 256.0f, kMaxViewWidth) : 256.0f;
    if (std::fabs(px - viewWidth.load()) < 0.05f) return;
    viewWidth = px;
    viewWidthFx = (int32_t)(px * 4096.0f + 0.5f);
    fprintf(stderr, "widescreen: the game's view %.1f pixels wide (%.2f:1)%s\n", px, px / 192.0f,
            px > 256.0f ? "" : ", the DS's own");
}

float ViewWidth() { return viewWidth; }
float FrameViewWidth() { return frameViewWidth; }
float FrameGameWidth() { return frameGameWidth; }
float FrameShift() { return frameShift; }

void AfterFrame(melonDS::NDS& nds, const GameState& gs)
{
    u8* ram = nds.MainRAM;
    const u32 mask = nds.MainRAMMask;
    auto rd16 = [&](uint32_t a) { return (uint16_t)(ram[a & mask] | (ram[(a + 1) & mask] << 8)); };
    auto wr16 = [&](uint32_t a, uint16_t v) { ram[a & mask] = (u8)v; ram[(a + 1) & mask] = (u8)(v >> 8); };
    auto rd32 = [&](uint32_t a) { return (uint32_t)rd16(a) | ((uint32_t)rd16(a + 2) << 16); };
    auto wr32 = [&](uint32_t a, uint32_t v) { wr16(a, (uint16_t)v); wr16(a + 2, (uint16_t)(v >> 16)); };
    auto xAt = [&](uint32_t layout, size_t i) { return layout + 8 + (uint32_t)i * 8; };

    const float width = viewWidth;
    const bool level = gs.scene == (uint16_t)Scene::Stage;
    const bool hooked = level && cameraSizeRuns != 0;   // (the camera hook has run: the game draws a wide view)
    const bool inLevel = hooked && !gs.paused;          // (the pause menu is drawn for the DS's 256 pixels)

    // The world map's projection: the shape it was drawn with in this frame (the word as the
    // camera read it: only this writes it between frames, and an overlay just loaded has the
    // game's 4:3), then the view's shape for the next frame.
    const bool map = gs.scene == (uint16_t)Scene::Worldmap;
    float mapWidth = 256.0f;
    if (rd32(kMapAspectLoads[0][0]) == kMapAspectLoads[0][1] && rd32(kMapAspectLoads[1][0]) == kMapAspectLoads[1][1])
    {
        const int32_t used = (int32_t)rd32(kMapAspect);
        if (used >= kAspect43 && used <= AspectFor(kMaxViewWidth))   // (the game's or ours)
        {
            mapWidth = used == kAspect43 ? 256.0f : used * 192.0f / 4096.0f;
            const int32_t want = map && enabled && width > 256.0f ? AspectFor(width) : kAspect43;
            if (want != used) wr32(kMapAspect, (uint32_t)want);
        }
    }
    // The map camera's x limits for the width the next frame draws (see MapCamera).
    afterFrames++;
    auto isCamera = [&](uint32_t a) {
        return rd32(a) == kMapCameraVtable && rd32(a + 0xCC) == kVec3Vtable && rd32(a + 0xDC) == kVec3Vtable;
    };
    if (!map || (mapCamera.addr && !isCamera(mapCamera.addr))) mapCamera = MapCamera();
    if (map && !mapCamera.addr && afterFrames - lastCameraScan >= 15)
    {
        lastCameraScan = afterFrames;
        for (uint32_t off = 0; off + 0x160 <= mask + 1; off += 4)
        {
            uint32_t w;
            memcpy(&w, ram + off, 4);
            const uint32_t a = 0x02000000u + off;
            if (w != kMapCameraVtable || (a >= kOv008Start && a < kOv008End) || !isCamera(a)) continue;
            mapCamera.addr = a;
            mapCamera.left = mapCamera.setLeft = (int32_t)rd32(a + 0x150);
            mapCamera.right = mapCamera.setRight = (int32_t)rd32(a + 0x154);
            break;
        }
    }
    if (mapCamera.addr)
    {
        const uint32_t c = mapCamera.addr;
        const int32_t l = (int32_t)rd32(c + 0x150), r = (int32_t)rd32(c + 0x154);
        if (l != mapCamera.setLeft) mapCamera.left = l;    // (the game set a limit of its own)
        if (r != mapCamera.setRight) mapCamera.right = r;
        float extra = 0.0f;
        if (enabled && width > 256.0f)
        {
            auto fx = [&](uint32_t a) { return (float)(int32_t)rd32(c + a) / 4096.0f; };
            const float h = fx(0xE4) - fx(0xD4);   // the camera's height over its target (on the ground)
            const float across = std::hypot(fx(0xE0) - fx(0xD0), fx(0xE8) - fx(0xD8));
            const float half = fx(0x14C) * 3.14159265f / 180.0f;   // half the vertical field of view
            const float pitch = std::atan2(h, across);              // below the horizon
            const float dist = std::hypot(h, across);
            // The depth (along the view) of the ground at the screen's top line.
            float depth = pitch - half > 0.05f ? h / std::sin(pitch - half) * std::cos(half) : dist * 8.0f;
            depth = std::clamp(depth, 0.0f, dist * 8.0f);
            extra = depth * std::tan(half) * (width - 256.0f) / 192.0f;
        }
        const int32_t e = (int32_t)std::lround(extra * 4096.0f);
        int32_t nl = mapCamera.left + e, nr = mapCamera.right - e;
        if (nl > nr) nl = nr = (int32_t)(((int64_t)mapCamera.left + mapCamera.right) / 2);
        if (nl != l) wr32(c + 0x150, (uint32_t)nl);
        if (nr != r) wr32(c + 0x154, (uint32_t)nr);
        mapCamera.setLeft = nl;
        mapCamera.setRight = nr;
        if (std::fabs(extra - mapCamera.loggedExtra) > 16.0f)
        {
            fprintf(stderr, "widescreen: the world map camera (%08X) kept from x %.0f to %.0f (the game's %.0f to %.0f)%s\n",
                    c, nl / 4096.0, nr / 4096.0, mapCamera.left / 4096.0, mapCamera.right / 4096.0,
                    nl == nr && extra > 0.0f ? ": the world is narrower than the view" : "");
            mapCamera.loggedExtra = extra;
        }
    }

    const bool mapWide = map && mapWidth > 256.0f;
    // The title screen: its 256-pixel picture in the middle, the 3D around it (see TitleCamera).
    const bool title = gs.scene == (uint16_t)Scene::TitleScreen && enabled && width > 256.0f;
    if (titleCamera.addr && rd32(titleCamera.addr) != titleCamera.vtable) titleCamera = TitleCamera();
    frameShift = title ? (width - 256.0f) / 2.0f : 0.0f;
    frameViewWidth = inLevel || title ? width : mapWide ? mapWidth : 256.0f;
    frameGameWidth = hooked ? width : mapWide ? mapWidth : title ? titleCamera.width : 256.0f;
    // The title's left side for sprites, its menus' sprites when drawn wide, the intro's characters'
    // stops beyond what its 3D camera sees.
    SetTitleValues(frameShift, title && titleCamera.addr ? (titleCamera.width - 256.0f) / 2.0f : 0.0f, title && gs.bottomMenu);
    // The sprite writers' right edge: the screen's right end (on the title, the picture is moved).
    rc::SetValue(kSpriteRightEdge, (uint32_t)std::ceil(width - frameShift));
    // The text boxes drawn in the next frame: in the middle of a wide world map.
    textShift = map && enabled && width > 256.0f ? (int32_t)std::lround((width - 256.0f) / 2.0f) : 0;
    // The HUD: placed for the wide view in a level and on the world map.
    const bool wideHud = (inLevel || (map && enabled)) && width > 256.0f;

    const uint32_t layout = nds.ARM9Read32(kMainLayoutPtr);
    const bool valid = (layout >> 24) == 0x02 && rd16(layout) == 0x4E4A && rd16(layout + 2) == 0x4C43;   // "JNCL"
    // The layout patched before, if it is still there with our values: put back when not wanted
    // (or wanted for another width).
    if (hud.addr)
    {
        bool still = hud.addr == layout && valid && rd16(layout + 6) == hud.patched.size();
        for (size_t i = 0; still && i < hud.patched.size(); i++) still = rd16(xAt(layout, i)) == hud.patched[i];
        if (still && wideHud && hud.width == width) return;
        if (still)
            for (size_t i = 0; i < hud.original.size(); i++) wr16(xAt(layout, i), hud.original[i]);
        hud = LayoutPatch();
    }
    if (!valid || !wideHud) return;
    const uint16_t count = rd16(layout + 6);
    if (count == 0 || count > 64) return;
    const float extra = width - 256.0f;
    hud.addr = layout;
    hud.width = width;
    for (uint16_t i = 0; i < count; i++)
    {
        const uint16_t raw = rd16(xAt(layout, i));
        const int x = (int16_t)(raw << 4) >> 4;   // (12-bit signed)
        const int moved = x > 160 ? x + (int)(extra + 0.5f) : x >= 96 ? x + (int)(extra / 2 + 0.5f) : x;
        const uint16_t out = (uint16_t)((raw & 0xF000) | (moved & 0xFFF));
        hud.original.push_back(raw);
        hud.patched.push_back(out);
        wr16(xAt(layout, i), out);
    }
    fprintf(stderr, "widescreen: the HUD's %u elements placed for %.1f pixels\n", (unsigned)count, width);
}

// A save state keeps what this module changed in the game's memory (the HUD moved, the map
// camera's limits, the title camera widened) and what the game had there before: after a load
// AfterFrame finds its own changes as it left them, and puts back or redoes them for the view
// width of now (a state saved at 16:9 and loaded at 21:9, or at 4:3).
void WidescreenSaveExtra(ExtraWriter& w)
{
    w.Put(cameraSizeRuns);
    w.Put(hud.addr);
    w.Put(hud.width);
    w.PutVector(hud.original);
    w.PutVector(hud.patched);
    w.Put(mapCamera.addr);
    w.Put(mapCamera.left);
    w.Put(mapCamera.right);
    w.Put(mapCamera.setLeft);
    w.Put(mapCamera.setRight);
    w.Put(titleCamera.addr);
    w.Put(titleCamera.vtable);
    w.Put(titleCamera.width);
    w.Put(textShift);
    w.Put(frameShift);
    w.Put(frameViewWidth.load());
    w.Put(frameGameWidth.load());
}

bool WidescreenLoadExtra(ExtraReader& r)
{
    LayoutPatch h;
    MapCamera m;
    TitleCamera t;
    uint64_t runs = 0;
    int32_t shift = 0;
    float fs = 0, fv = 256.0f, fg = 256.0f;
    r.Get(runs);
    r.Get(h.addr);
    r.Get(h.width);
    r.GetVector(h.original);
    r.GetVector(h.patched);
    r.Get(m.addr);
    r.Get(m.left);
    r.Get(m.right);
    r.Get(m.setLeft);
    r.Get(m.setRight);
    r.Get(t.addr);
    r.Get(t.vtable);
    r.Get(t.width);
    r.Get(shift);
    r.Get(fs);
    r.Get(fv);
    r.Get(fg);
    if (!r.ok || h.original.size() != h.patched.size()) return false;
    cameraSizeRuns = runs;
    hud = h;
    mapCamera = m;
    titleCamera = t;
    textShift = enabled ? shift : 0;
    frameShift = fs;
    frameViewWidth = fv;
    frameGameWidth = fg;
    lastCameraScan = 0;
    return true;
}
}
