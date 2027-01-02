// The programs for the DS's 2D layers (screen_programs.h).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "screen_programs.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

#include "frontend/glad/glad.h"

namespace render
{
const char* const kScreenVertex = R"(#version 330 core
void main()
{
    // One triangle over the whole target.
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";

// (T: the top screen's register i of the line)
const char* const kScreenWindows = R"(
uniform vec2 uTopScale;
uniform float uTopWide;
uniform int uTopLines;            // (where they are in uLines)
// Unit::CalculateWindowMask: a window's horizontal state at x, from its state where the line
// starts and the events at x1 (on) and x2 (off, first when both are at the same place).
bool winActive(uint start, uint x1, uint x2, uint x)
{
    if ((start & 1u) == 0u) return false;
    bool h = (start & 2u) != 0u;
    bool e1 = x1 <= x, e2 = x2 <= x;
    if (e1 || e2) h = !(e2 && (!e1 || x2 >= x1));
    return h;
}

uint windowMask(uint dispCnt, uint winCnt, uint act, uint w0, uint w1, int x)
{
    uint wm = (winCnt >> 16) & 0xFFu;
    if ((dispCnt & 0x4000u) != 0u)
    {
        if (winActive((act >> 8) & 0xFFu, w1 & 0xFFu, (w1 >> 8) & 0xFFu, uint(x))) wm = (winCnt >> 8) & 0xFFu;
    }
    if ((dispCnt & 0x2000u) != 0u)
    {
        if (winActive(act & 0xFFu, w0 & 0xFFu, (w0 >> 8) & 0xFFu, uint(x))) wm = winCnt & 0xFFu;
    }
    return wm;
}

)";

namespace
{
// What each program begins with, after what it is made for (K_...: Text).
const char* const kLayers = R"(
uniform usamplerBuffer uBG, uOBJ, uPal, uOAM, uLines, uList;
uniform samplerBuffer uSprPos;
uniform usampler2D u3D;
uniform sampler2D u3DHi;        // the 3D layer drawn by the GPU (GL3D): b, g, r (/63), alpha (/31)
uniform float uWide;             // this screen's width in DS pixels (256, or a wide view's)
uniform float u3DWide;           // the width the game's 3D covers (squeezed into 256 pixels by the game)
uniform uint uNarrow;            // what of that picture ends where it does, or goes on beside it (Frame::narrowLayers)
uniform vec2 uRoom;              // a level's room that is narrower than the screen: where its sides are in the picture (0, 0: none)
uniform uint uPipes[16], uBare[16];  // LevelLayer::pipes, bare
uniform float uShift;            // the 2D picture moved right by this (a 256-pixel picture in the middle of a wide screen)
// A level's terrain BG drawn from the whole level's map (render/level_layer.h): uLevel holds the
// chunk table (512), the chunks (256 tile numbers each) and, from uLevelEntries, 4 BG entries a tile.
uniform usamplerBuffer uLevel;
uniform ivec2 uLevelOrigin;      // the level's place of the BG's own (0, 0)
uniform ivec2 uLevelSides;       // beside these the outermost tiles go on
uniform int uLevelLoop;          // a level that loops: x masked so (0xFFFF: no)
uniform int uLevelEntries;
uniform uint uLevelChunkCount, uLevelTileCount;
uniform float u3DShift;          // the 3D layer moved right by this
uniform vec2 u3DScale;          // its size over 256x192
// The run of lines that is drawn, in which nothing of this changes: the first one's registers and scroll, the first and the last one.
uniform uvec4 uRun[8];
uniform vec4 uRunScroll[3];
uniform vec4 uArtMap[2];   // source origin and step for the two affine layers
uniform ivec2 uRunLines;
uniform ivec2 uCells;            // the sprites' cells: where the first column begins, how many there are
uniform vec2 uScale;
uniform uint uBGMask, uOBJMask;
// A piece of the HUD (GLRenderer::HudPiece): its place on its own screen in DS pixels, on the target in the target's; the top
// screen's lines, for its windows and fade.
uniform vec4 uPieceFrom, uPieceTo;
uniform uint uPiece;             // (its number: the HUD's list has it beside each sprite's)
uniform vec2 uOpacity;            // of its sprites, its BGs
out vec4 oColor;

#define L(i) uRun[(i) >> 2][(i) & 3]
uint bg8(uint a) { return texelFetch(uBG, int(a & uBGMask)).r; }
uint bg16(uint a) { return bg8(a) | (bg8(a + 1u) << 8); }
uint obj8(uint a) { return texelFetch(uOBJ, int(a & uOBJMask)).r; }
uint pal(int i) { return texelFetch(uPal, i).r; }
// A 15-bit color as the 2D renderer keeps it: 6 bits a channel.
uint rgb6(uint c) { return ((c & 0x1Fu) << 1) | (((c & 0x3E0u) >> 4) << 8) | (((c & 0x7C00u) >> 9) << 16); }

uint bgControl(int n) { return n == 0 ? L(1) & 0xFFFFu : n == 1 ? L(1) >> 16 : n == 2 ? L(2) & 0xFFFFu : L(2) >> 16; }
vec2 bgScroll(int n) { return n == 0 ? uRunScroll[0].xy : n == 1 ? uRunScroll[0].zw : n == 2 ? uRunScroll[1].xy : uRunScroll[1].zw; }
uint tilesetBase(uint bgcnt)
{
    uint t = (bgcnt & 0x3Cu) << 12;
    if (K_ENGINE == 0) t += (L(0) & 0x07000000u) >> 8;
    return t;
}
uint tilemapBase(uint bgcnt)
{
    uint m = (bgcnt & 0x1F00u) << 3;
    if (K_ENGINE == 0) m += (L(0) & 0x38000000u) >> 11;
    return m;
}

// DrawBG_Text: the pixel (6-bit color, flag in bits 24-31), 0 when transparent.
uint bgText(int n, int kind, float u, float v)
{
    uint bgcnt = bgControl(n);
    vec2 scroll = bgScroll(n);
    uint xpos = uint(int(floor(scroll.x + u))) & 0xFFFFu;
    uint yoff = uint(int(floor(scroll.y + v))) & 0xFFFFu;
    uint tileset = tilesetBase(bgcnt);
    uint tilemap = tilemapBase(bgcnt);
    uint widexmask = (bgcnt & 0x4000u) != 0u ? 0x100u : 0u;
    if ((bgcnt & 0x8000u) != 0u)
    {
        tilemap += (yoff & 0x1F8u) << 3;
        if ((bgcnt & 0x4000u) != 0u) tilemap += (yoff & 0x100u) << 3;
    }
    else tilemap += (yoff & 0xF8u) << 3;
    uint tile = bg16(tilemap + ((xpos & 0xF8u) >> 2) + ((xpos & widexmask) << 3));
    uint ty = (tile & 0x800u) != 0u ? 7u - (yoff & 7u) : (yoff & 7u);
    uint tx = (tile & 0x400u) != 0u ? 7u - (xpos & 7u) : (xpos & 7u);
    uint color;
    if (kind != KIND_TEXT16)
    {
        uint c = bg8(tileset + ((tile & 0x3FFu) << 6) + (ty << 3) + tx);
        if (c == 0u) return 0u;
        if (kind == KIND_TEXT256X)
        {
            int slot = (n < 2 && (bgcnt & 0x2000u) != 0u) ? 2 + n : n;
            color = pal(512 + slot * 4096 + int(tile >> 12) * 256 + int(c));
        }
        else color = pal(int(c));
    }
    else
    {
        uint b = bg8(tileset + ((tile & 0x3FFu) << 5) + (ty << 2) + (tx >> 1));
        uint c = (tx & 1u) != 0u ? (b >> 4) : (b & 0xFu);
        if (c == 0u) return 0u;
        color = pal(int((tile & 0xF000u) >> 8) + int(c));
    }
    return rgb6(color) | (0x01000000u << n);
}

// The affine BGs' position in the map (1/256 pixel) at (u, v): the line's reference point plus
// the line's matrix; at the DS's own pixel positions exactly what DrawBG_Affine steps through.
void affinePos(int n, float u, float v, out uint fX, out uint fY)
{
#ifdef DECODE_ART
    vec4 map = n == 2 ? uArtMap[0] : uArtMap[1];
    if (map.z > 0.0)
    {
        fX = uint(int(map.x + round(u + uShift)) * 256);
        fY = uint(int(map.y + round(v)) * 256);
        return;
    }
#endif
    int refX = int(n == 2 ? L(7) : L(9)), refY = int(n == 2 ? L(8) : L(10));
    uint ab = n == 2 ? L(11) : L(13), cd = n == 2 ? L(12) : L(14);
    int A = int(ab << 16) >> 16, B = int(ab) >> 16, C = int(cd << 16) >> 16, D = int(cd) >> 16;
    float dy = v - float(uRunLines.x);       // (the reference point goes on by B and D each line)
    // (uRunScroll holds, for an affine BG, how far its reference point is moved between two frames)
    vec2 moved = bgScroll(n);
    float ox = moved.x, oy = moved.y;
    // (and from 8 on, its matrix's change along the line: a camera that zooms)
    vec2 turned = n == 2 ? uRunScroll[2].xy : uRunScroll[2].zw;
    float oa = turned.x, oc = turned.y;
    fX = uint(refX + int(round(u * (float(A) + oa) + dy * float(B) + ox)));
    fY = uint(refY + int(round(u * (float(C) + oc) + dy * float(D) + oy)));
}

uint bgAffine(int n, float u, float v)
{
    uint bgcnt = bgControl(n), fX, fY;
    affinePos(n, u, v, fX, fY);
    uint size = (bgcnt >> 14) & 3u;
    uint coordmask = ((0x8000u << size) - 1u) & ~0x7FFu;   // 0x07800, 0x0F800, 0x1F800, 0x3F800
    uint yshift = 7u + size - 3u;
    uint overflow = (bgcnt & 0x2000u) != 0u ? 0u : ~(coordmask | 0x7FFu);
    if (((fX | fY) & overflow) != 0u) return 0u;
    uint tileset = tilesetBase(bgcnt), tilemap = tilemapBase(bgcnt);
    uint tile = bg8(tilemap + ((((fY & coordmask) >> 11) << yshift) + ((fX & coordmask) >> 11)));
    uint c = bg8(tileset + (tile << 6) + (((fY >> 8) & 7u) << 3) + ((fX >> 8) & 7u));
    if (c == 0u) return 0u;
    return rgb6(pal(int(c))) | (0x01000000u << n);
}

// The BG map entry at a place of the level (pixels), from the whole level's map: its chunk, the tile
// number there, the tile's entry for that 8x8 quarter. Outside the level: 0 (nothing drawn).
int inRoom(int x) { return x < uLevelSides.x ? uLevelSides.x + (x & 15) : x >= uLevelSides.y ? uLevelSides.y - 16 + (x & 15) : x; }
bool bareBeside(int x, int y)
{
    return (x < uLevelSides.x || x >= uLevelSides.y) && y >= 0 && y < 4096 && (uBare[(x < uLevelSides.x ? 0 : 8) + (y >> 9)] >> ((y >> 4) & 31) & 1u) != 0u;
}
uint levelEntry(int x, int y)
{
#if K_ROOM
    if (bareBeside(x, y)) return 0u;
    x = inRoom(x);
#endif
    if (uLevelLoop != 0xFFFF) x &= uLevelLoop;
    if (x < 0 || y < 0 || x >= 8192 || y >= 4096) return 0u;
    uint chunk = texelFetch(uLevel, ((y >> 8) << 5) + (x >> 8)).r;
    if (chunk >= uLevelChunkCount) return 0u;
    uint t = texelFetch(uLevel, 512 + int(chunk) * 256 + ((y >> 4) & 15) * 16 + ((x >> 4) & 15)).r;
    if (t >= uLevelTileCount) return 0u;
    return texelFetch(uLevel, uLevelEntries + int(t) * 4 + ((y >> 3) & 1) * 2 + ((x >> 3) & 1)).r;
}

uint bgExtended(int n, int kind, float u, float v)
{
    uint bgcnt = bgControl(n), fX, fY;
    affinePos(n, u, v, fX, fY);
    uint size = (bgcnt >> 14) & 3u;
    if (kind == KIND_BITMAP || kind == KIND_BITMAP256)
    {
        // bitmaps
        uint xmask = size == 0u ? 0x07FFFu : size == 1u ? 0x0FFFFu : 0x1FFFFu;
        uint ymask = size == 0u ? 0x07FFFu : size == 3u ? 0x1FFFFu : 0x0FFFFu;
        uint yshift = size == 0u ? 7u : size == 1u ? 8u : 9u;
        if ((bgcnt & 0x2000u) == 0u && ((fX & ~xmask) != 0u || (fY & ~ymask) != 0u)) return 0u;
        uint base = (bgcnt & 0x1F00u) << 6;
        uint off = (((fY & ymask) >> 8) << yshift) + ((fX & xmask) >> 8);
        if (kind == KIND_BITMAP)
        {
            uint color = bg16(base + (off << 1));
            if ((color & 0x8000u) == 0u) return 0u;
            return rgb6(color) | (0x01000000u << n);
        }
        uint c = bg8(base + off);
        if (c == 0u) return 0u;
        return rgb6(pal(int(c))) | (0x01000000u << n);
    }
    // 16-bit tiles, as the text BGs have them
    uint coordmask = ((0x8000u << size) - 1u) & ~0x7FFu;   // 0x07800, 0x0F800, 0x1F800, 0x3F800
    uint yshift = 7u + size - 3u;
    uint overflow = (bgcnt & 0x2000u) != 0u ? 0u : ~(coordmask | 0x7FFu);
    uint tileset = tilesetBase(bgcnt), tilemap = tilemapBase(bgcnt);
    uint tile, tx = (fX >> 8) & 7u, ty = (fY >> 8) & 7u;
    if (kind == KIND_LEVEL || kind == KIND_LEVELX)
    {
        // The level's terrain: the tile at this place in the whole level (as the game would write it)
        tile = levelEntry((int(fX) >> 8) + uLevelOrigin.x, (int(fY) >> 8) + uLevelOrigin.y);
    }
    else
    {
        if (((fX | fY) & overflow) != 0u) return 0u;
        tile = bg16(tilemap + (((((fY & coordmask) >> 11) << yshift) + ((fX & coordmask) >> 11)) << 1));
    }
    if ((tile & 0x400u) != 0u) tx = 7u - tx;
    if ((tile & 0x800u) != 0u) ty = 7u - ty;
    uint c = bg8(tileset + ((tile & 0x3FFu) << 6) + (ty << 3) + tx);
    if (c == 0u) return 0u;
    uint color = kind == KIND_TILESX || kind == KIND_LEVELX ? pal(512 + n * 4096 + int(tile >> 12) * 256 + int(c)) : pal(int(c));
    return rgb6(color) | (0x01000000u << n);
}

// Beside a room, where a pipe goes on: the place in its last column, across the screen; else less than 0.
float pipeBeside()
{
#if K_ROOM && K_LEVEL >= 2
    float u = gl_FragCoord.x / uScale.x - uShift;
    if (u >= uRoom.x && u < uRoom.y) return -1.0;
    uint fX, fY;
    affinePos(K_LEVEL, u, 192.0 - (gl_FragCoord.y + 0.5) / uScale.y, fX, fY);
    int row = ((int(fY) >> 8) + uLevelOrigin.y) >> 4;
    if (row < 0 || row > 255 || (uPipes[(u < uRoom.x ? 0 : 8) + (row >> 5)] >> (row & 31) & 1u) == 0u) return -1.0;
    return (u < uRoom.x ? uRoom.x + 0.5 : uRoom.y - 0.5) + uShift;
#else
    return -1.0;
#endif
}

// The 3D layer (DrawBG_3D), with its X scroll (GPU3D::GetLine): where it is taken from (less than 0: nowhere).
float across3D(float at)
{
    uint xs = L(21) >> 16;
    int xoff = (xs & 0x100u) != 0u ? int(xs) - 512 : int(xs);
    return (at - u3DShift) * (256.0 / u3DWide) + float(xoff);
}
vec4 high3D()
{
    // (a wide view's 3D is squeezed into 256 pixels by the game: stretched back here)
    float at = pipeBeside();
    float sx = across3D(at < 0.0 ? gl_FragCoord.x / uScale.x : at);
    if (sx < 0.0 || sx >= 256.0) return vec4(0.0);
    // (GL3D keeps the DS's orientation: its row 0 is the top line, as melonDS's compositor reads it)
    float sy = 192.0 - gl_FragCoord.y / uScale.y;
    return texelFetch(u3DHi, ivec2(int(floor(sx * u3DScale.x)), int(floor(sy * u3DScale.y))), 0);
}

// The BG n's pixel (DrawScanlineBGMode, ...7): 0 when transparent.
uniform sampler2D uArt;
uniform ivec4 uLayer;
uniform int uFactor;
uint packPixel(vec4 c)
{
    uvec3 b = uvec3(round(c.rgb * 63.0));
    return b.r | b.g << 8 | b.b << 16;
}

vec4 filteredBG(int n, bool text, float u, float v)
{
    vec2 p = vec2(u + uShift + 8.0, v + float(uLayer[n]));
    // Restore the fractional part of the scroll lost in the integer atlas.
    if (text) p += fract(bgScroll(n) - vec2(uShift, 0));
    else if (n >= 2)
    {
        vec4 map = n == 2 ? uArtMap[0] : uArtMap[1];
        if (map.z > 0.0) p = vec2(8.0, float(uLayer[n])) + map.xy + vec2(u + uShift, v) * map.zw;
    }
    return texelFetch(uArt, ivec2(floor(p * float(uFactor))), 0);
}

uint drawBG(int n, int kind, int line, int x, float u, float v)
{
    if (kind == KIND_3DHIGH)
    {
        vec4 c = high3D();
        uint a = uint(round(c.a * 31.0));
        if (a == 0u) return 0u;
        return uint(round(c.b * 63.0)) | (uint(round(c.g * 63.0)) << 8) | (uint(round(c.r * 63.0)) << 16) |
               (a << 24) | 0x40000000u;
    }
    if (kind == KIND_3D)
    {
        uint xs = L(21) >> 16;
        int src = int(floor((float(x) - u3DShift) * (256.0 / u3DWide))) + ((xs & 0x100u) != 0u ? int(xs) - 512 : int(xs));
        if (src < 0 || src > 255) return 0u;
        uint c = texelFetch(u3D, ivec2(src, line), 0).r;
        if ((c >> 24) == 0u) return 0u;
        return c | 0x40000000u;
    }
    bool text = kind == KIND_TEXT16 || kind == KIND_TEXT256 || kind == KIND_TEXT256X;
    if (uFactor > 0 && uLayer[n] >= 0)
    {
        vec4 c = filteredBG(n, text, u, v);
        return c.a < 0.5 ? 0u : packPixel(c) | (0x01000000u << n);
    }
    if (text) return bgText(n, kind, u, v);
    if (kind == KIND_AFFINE) return bgAffine(n, u, v);
    return bgExtended(n, kind, u, v);
}

const int kSpriteW[16] = int[16](8, 16, 8, 8, 16, 32, 8, 8, 32, 32, 16, 8, 64, 64, 32, 8);
const int kSpriteH[16] = int[16](8, 8, 16, 8, 16, 8, 32, 8, 32, 16, 32, 8, 64, 32, 64, 8);

// The sprites that can be here: each cell of 32x8 pixels has a list of its own.
int spritesAt(float u, float v, out int count)
{
    int cell = ((clamp(int(floor(v)), 0, 191) >> 3) * uCells.y + clamp((int(floor(u)) - uCells.x) >> 5, 0, uCells.y - 1)) * 2;
    count = int(texelFetch(uList, cell + 1).r);
    return int(texelFetch(uList, cell).r);
}

// The sprite pixel here (DrawSprites, DrawSprite_Normal, InterleaveSprites): the first opaque one
// in the DS's order (priority, then OAM number); false when none.
uint spriteColor(uint a0, uint a2, int w, int lx, int ly, uint dispCnt)
{
    bool c256 = (a0 & 0x2000u) != 0u;
    uint tilenum = a2 & 0x3FFu, tile;
    if ((dispCnt & 0x10u) != 0u)
        tile = (tilenum << ((dispCnt >> 20) & 3u)) + ((uint(ly >> 3) * uint(w >> 3)) << (c256 ? 1u : 0u));
    else
        tile = tilenum + uint(ly >> 3) * 0x20u;
    uint c;
    if (c256) c = obj8((tile << 5) + (uint(ly & 7) << 3) + (uint(lx >> 3) << 6) + uint(lx & 7));
    else
    {
        uint b = obj8((tile << 5) + (uint(ly & 7) << 2) + (uint(lx >> 3) << 5) + uint((lx & 7) >> 1));
        c = (lx & 1) != 0 ? (b >> 4) : (b & 0xFu);
    }
    if (c == 0u) return 0u;
    uint color;
    if (c256) color = (dispCnt & 0x80000000u) != 0u ? pal(16896 + int((a2 >> 12) * 256u + c)) : pal(256 + int(c));
    else color = pal(256 + int(((a2 >> 12) << 4) + c));
    return rgb6(color) | 0x10000000u;
}

bool objPixel(float u, float v, out uint pix, out uint prio)
{
    uint dispCnt = L(0);
    int count;
    int base = spritesAt(u, v, count);
    for (int j = 0; j < count; j++)
    {
        uint entry = texelFetch(uList, base + j).r;
#if K_PIECE
        if (entry >> 8 != uPiece) continue;
#endif
        int num = int(entry & 0xFFu);
        uint a0 = texelFetch(uOAM, num * 4).r, a1 = texelFetch(uOAM, num * 4 + 1).r;
        int size = int((a0 >> 14) | ((a1 & 0xC000u) >> 12));
        int w = kSpriteW[size], h = kSpriteH[size];
        bool affine = (a0 & 0x100u) != 0u;
        // (an affine sprite with the double-size bit is drawn in a box twice its size)
        int bw = affine && (a0 & 0x200u) != 0u ? w * 2 : w, bh = affine && (a0 & 0x200u) != 0u ? h * 2 : h;
        float lxf = u - texelFetch(uSprPos, num * 2).r;
        if (lxf < 0.0 || lxf >= float(bw)) continue;
        float lyf = mod(v - texelFetch(uSprPos, num * 2 + 1).r, 256.0);
        if (lyf >= float(bh)) continue;
        int lx, ly;
        vec2 uv = vec2(lxf, lyf);
        if (affine)
        {
            // DrawSprite_Rotscale: the texel through the sprite's matrix (OAM group (attr1 >> 9) & 31,
            // parameters at halfwords 3, 7, 11, 15 of the group), from the box's center; at a scale
            // above 1 the sub-pixel position turns it smoothly.
            int grp = int((a1 >> 9) & 0x1Fu) * 16;
            float pa = float(int(texelFetch(uOAM, grp + 3).r << 16) >> 16), pb = float(int(texelFetch(uOAM, grp + 7).r << 16) >> 16);
            float pc = float(int(texelFetch(uOAM, grp + 11).r << 16) >> 16), pd = float(int(texelFetch(uOAM, grp + 15).r << 16) >> 16);
            float cx = lxf - float(bw >> 1), cy = lyf - float(bh >> 1);
            int rx = int(floor(cx * pa + cy * pb)) + (w << 7), ry = int(floor(cx * pc + cy * pd)) + (h << 7);
            if (rx < 0 || ry < 0 || rx >= (w << 8) || ry >= (h << 8)) continue;
            lx = rx >> 8;
            ly = ry >> 8;
            uv = vec2(rx, ry) / 256.0;
        }
        else
        {
            lx = int(floor(lxf));
            ly = int(floor(lyf));
            if ((a1 & 0x1000u) != 0u) lx = w - 1 - lx;
            if ((a1 & 0x2000u) != 0u) ly = h - 1 - ly;
            if (uFactor > 0) {
                if ((a1 & 0x1000u) != 0u) uv.x = float(w) - uv.x - 0.0001;
                if ((a1 & 0x2000u) != 0u) uv.y = float(h) - uv.y - 0.0001;
                uv = clamp(uv,vec2(0),vec2(w,h)-0.0001);
            }
        }
        uint a2 = texelFetch(uOAM, num * 4 + 2).r;
        uint sampleColor;
        float start = texelFetch(uSprPos, 256 + num * 2).r;
        if (uFactor > 0 && start >= 0.0)
        {
            vec2 origin = vec2(start, texelFetch(uSprPos, 257 + num * 2).r);
            vec4 value = texelFetch(uArt, ivec2((origin + uv) * float(uFactor)), 0);
            if (value.a < 0.5) continue;
            sampleColor = packPixel(value);
        }
        else
        {
            sampleColor = spriteColor(a0, a2, w, lx, ly, dispCnt);
            if (sampleColor == 0u) continue;
        }
        prio = (a2 >> 10) & 3u;
        pix = (sampleColor & 0xffffffu) | ((((a0 >> 10) & 3u) == 1u ? 0x80u : 0x10u) << 24);
        return true;
    }
    return false;
}

#if !K_PIECE
// What the windows let through here.
uint windowsHere(float dsx)
{
    uint wm = 0xFFu;
#if K_WINDOWS
    // (the windows' edges are 8-bit: before the first column, its state goes on; past the last, the
    // one before it, as a window from 0 to 255, the game's whole screen, leaves out column 255; on a
    // wide screen, column 255 too, where that would be a line across the picture)
    int wx = int(floor(dsx - uShift));
    wx = wx < 0 ? 0 : wx > (uWide > 256.0 ? 254 : 255) ? 254 : wx;
    wm = windowMask(L(0), L(17), L(18), L(15), L(16), wx);
#endif
#if K_NARROW
    wm &= ~(uNarrow >> 16);
#endif
    return wm;
}
// Where a BG is taken from across the picture: beside the DS's 256 pixels, its first or last column if that goes on there.
float across(int n, float u, bool beside)
{
#if K_NARROW
    if (beside && (uNarrow & (0x100u << n)) != 0u) return (uNarrow >> 24) != 0u ? float(uNarrow >> 24) + 0.5 : u < 0.0 ? 0.5 : 255.5;
#endif
    return u;
}
#endif

uint blend4(uint a, uint b, uint eva, uint evb)
{
    uint r = min(((a & 0x3Fu) * eva + (b & 0x3Fu) * evb + 8u) >> 4, 63u);
    uint g = min((((a >> 8) & 0x3Fu) * eva + ((b >> 8) & 0x3Fu) * evb + 8u) >> 4, 63u);
    uint bl = min((((a >> 16) & 0x3Fu) * eva + ((b >> 16) & 0x3Fu) * evb + 8u) >> 4, 63u);
    return r | (g << 8) | (bl << 16) | 0xFF000000u;
}
uint blend5(uint a, uint b)
{
    uint eva = ((a >> 24) & 0x1Fu) + 1u, evb = 32u - eva;
    if (eva == 32u) return a;
    uint r = min(((a & 0x3Fu) * eva + (b & 0x3Fu) * evb + 16u) >> 5, 63u);
    uint g = min((((a >> 8) & 0x3Fu) * eva + ((b >> 8) & 0x3Fu) * evb + 16u) >> 5, 63u);
    uint bl = min((((a >> 16) & 0x3Fu) * eva + ((b >> 16) & 0x3Fu) * evb + 16u) >> 5, 63u);
    return r | (g << 8) | (bl << 16) | 0xFF000000u;
}
uint channelUp(uint c, uint f, uint bias) { return c + ((((63u - c) * f) + bias) >> 4); }
uint channelDown(uint c, uint f, uint bias) { return c - (((c * f) + bias) >> 4); }
uint brightUp(uint v, uint f, uint bias)
{
    return channelUp(v & 0x3Fu, f, bias) | (channelUp((v >> 8) & 0x3Fu, f, bias) << 8) |
           (channelUp((v >> 16) & 0x3Fu, f, bias) << 16) | 0xFF000000u;
}
uint brightDown(uint v, uint f, uint bias)
{
    return channelDown(v & 0x3Fu, f, bias) | (channelDown((v >> 8) & 0x3Fu, f, bias) << 8) |
           (channelDown((v >> 16) & 0x3Fu, f, bias) << 16) | 0xFF000000u;
}

// SoftRenderer::ColorComposite
uint composite(uint val1, uint val2, uint wm, uint blendCnt, uint eva, uint evb, uint evy)
{
    uint flag1 = val1 >> 24, flag2 = val2 >> 24;
    uint target2 = (flag2 & 0x80u) != 0u ? 0x1000u : (flag2 & 0x40u) != 0u ? 0x0100u : (flag2 << 8);
    uint effect = 0u;
    if ((flag1 & 0x80u) != 0u && (blendCnt & target2) != 0u)
    {
        effect = 1u;
        if ((flag1 & 0x40u) != 0u) { eva = flag1 & 0x1Fu; evb = 16u - eva; }
    }
    else if ((flag1 & 0x40u) != 0u && (blendCnt & target2) != 0u) effect = 4u;
    else
    {
        if ((flag1 & 0x80u) != 0u) flag1 = 0x10u;
        else if ((flag1 & 0x40u) != 0u) flag1 = 0x01u;
        if ((blendCnt & flag1) != 0u && (wm & 0x20u) != 0u)
        {
            effect = (blendCnt >> 6) & 3u;
            if (effect == 1u && (blendCnt & target2) == 0u) effect = 0u;
        }
    }
    if (effect == 1u) return blend4(val1, val2, eva, evb);
    if (effect == 2u) return brightUp(val1, evy, 0x8u);
    if (effect == 3u) return brightDown(val1, evy, 0x7u);
    if (effect == 4u) return blend5(val1, val2);
    return val1;
}

)";

// The rest of it, without a texture pack.
const char* const kPlain = R"(
// A place that is on the edge between two DS pixels but for rounding, on it: it is always of the one it begins.
vec2 onEdge(vec2 at)
{
    vec2 edge = floor(at + 0.5);
    return mix(at, edge, lessThan(abs(at - edge), vec2(1.0 / 1024.0)));
}

// What is over what: at LAYERS, Layers() writes what each layer of this run does.
#if K_PIECE
// A piece's pixel at a place of its own screen: 6-bit color, or 0 for none. What is over what goes as on the screen.
uint piecePixel(vec2 at)
{
    if (at.x < 0.0 || at.y < float(uRunLines.x) || at.y >= float(uRunLines.y + 1)) return 0u;
    int line = int(floor(at.y));
    uint opix = 0u, oprio = 0u;
    bool hasObj = K_OBJ != 0 && objPixel(at.x, at.y, opix, oprio);
    LAYERS
    return 0u;
}

vec4 piece()
{
    // The top screen here: its windows (a level's opening and closing) hide the piece as they do the game's own sprites.
    vec2 at = vec2(gl_FragCoord.x, 192.0 * uTopScale.y - gl_FragCoord.y);
    int line = clamp(int(at.y / uTopScale.y), 0, 191), x = clamp(int(at.x / uTopScale.x), 0, uTopWide > 256.0 ? 254 : 255);
    #define T(i) texelFetch(uLines, uTopLines + line * 32 + (i)).r
    uint dispCnt = T(0);
    if ((dispCnt & 0xE000u) != 0u && (windowMask(dispCnt, T(17), T(18), T(15), T(16), x) & 0x10u) == 0u) return vec4(0.0);
    // (four places in the pixel: a piece is not drawn at a whole scale)
    vec4 sum = vec4(0.0);
    for (int i = 0; i < 4; i++)
    {
        vec2 q = at + vec2((i & 1) != 0 ? 0.25 : -0.25, (i & 2) != 0 ? 0.25 : -0.25);
        uint c = piecePixel(onEdge(uPieceFrom.xy + (q - uPieceTo.xy) / uPieceTo.zw * uPieceFrom.zw));
        if (c != 0u) sum += vec4(float(c & 0x3Fu) / 63.0, float((c >> 8) & 0x3Fu) / 63.0, float((c >> 16) & 0x3Fu) / 63.0, 1.0) *
                            (c >= 0x10000000u ? uOpacity.x : uOpacity.y);
    }
    sum /= 4.0;
    uint mb = T(20) >> 16;
    float f = float(min(mb & 0x1Fu, 16u)) / 16.0;
    if ((mb >> 14) == 1u) sum.rgb = mix(sum.rgb, vec3(sum.a), f);
    else if ((mb >> 14) == 2u) sum.rgb *= 1.0 - f;
    return sum;
}

void main() { oColor = piece(); }
#else

void main()
{
    float dsx = gl_FragCoord.x / uScale.x;
    float dsy = 192.0 - gl_FragCoord.y / uScale.y;
    // Where each layer is sampled: the top-left of this sub-pixel, so that at scale 1 it is the DS's
    // own pixel position (the 2D layers' moved by uShift; x is the screen's, for the 3D layer).
    vec2 from = onEdge(vec2(dsx - uShift - 0.5 / uScale.x, dsy - 0.5 / uScale.y));
    float u = from.x, v = from.y;
    int line = clamp(int(floor(dsy)), uRunLines.x, uRunLines.y);
    int x = clamp(int(floor(dsx)), 0, int(uWide) - 1);
    uint wm = windowsHere(dsx);
    bool beside = u < 0.0 || u >= 256.0;
#if K_NARROW
    if (beside) wm &= ~uNarrow;
#endif
    uint opix = 0u, oprio = 0u;
    bool hasObj = K_OBJ != 0 && (wm & 0x10u) != 0u && objPixel(u, v, opix, oprio);
    uint bl = L(19);
    // From the front: what is under the first pixel is looked for only where composite() can need it.
    uint top = 0u, second = 0u;
    bool done = false;
    LAYERS
    uint back = rgb6(pal(0)) | 0x20000000u;
    if (top == 0u) top = back;
    if (second == 0u) second = back;
    uint outc = K_BLEND == 0 ? top : composite(top, second, wm, bl & 0xFFFFu, (bl >> 16) & 0xFFu, bl >> 24, L(20) & 0xFFu);
    uint mb = L(20) >> 16;
    uint f = min(mb & 0x1Fu, 16u);
    if ((mb >> 14) == 1u) outc = brightUp(outc, f, 0u);
    else if ((mb >> 14) == 2u) outc = brightDown(outc, f, 0xFu);
    uint r = outc & 0x3Fu, g = (outc >> 8) & 0x3Fu, b = (outc >> 16) & 0x3Fu;
    oColor = vec4(float((r << 2) | (r >> 4)), float((g << 2) | (g >> 4)), float((b << 2) | (b >> 4)), 255.0) / 255.0;
}
#endif
)";

// With a texture pack (hdtex.h): the same picture put together in 8 bits a color, with smooth edges: a layer that covers a
// part of a pixel is mixed in by that much, over what the DS would show without it.
const char* const kHd = R"(
uniform usamplerBuffer uHdMap, uHdSpr;   // HdTextures::MapTexture, SpriteTexture
uniform samplerBuffer uHdXf;             // Transforms
uniform sampler2DArray uHdTiles;         // Tiles
uniform ivec4 uHdBase;                   // TileBase
uniform ivec4 uHdGroundAt;               // GroundPlace
uniform float uHdLod;                    // how much smaller than the pack's pictures they are drawn
uniform sampler2D uBehind;               // Scenery's picture, in place of BG1 and BG3

struct Px { vec3 c; float a; uint f; float ev; };   // color, how much it covers, the DS's flag of its layer, the 3D layer's alpha

vec3 color5(uint c) { return vec3(float(c & 31u), float((c >> 5) & 31u), float((c >> 10) & 31u)) / 31.0; }

// A tile of the pack at p (0-8 across it).
vec4 hdTile(uint e, vec2 p)
{
    uint t = (e & 0xFFFFu) - 1u;
    float edge = 0.5 * exp2(ceil(uHdLod));
    vec2 q = clamp(p * 8.0, edge, 64.0 - edge) + vec2(float(t & 31u), float((t >> 5) & 31u)) * 64.0;
    vec4 c = textureLod(uHdTiles, vec3(q / 2048.0, float(t >> 10)), uHdLod);
    int xf = int(e >> 16) * 3;
    if (xf != 0)
    {
        vec4 v = vec4(c.rgb, 1.0);
        c.rgb = clamp(vec3(dot(v, texelFetch(uHdXf, xf)), dot(v, texelFetch(uHdXf, xf + 1)), dot(v, texelFetch(uHdXf, xf + 2))), 0.0, 1.0);
    }
    return c;
}

// A character of a BG at p: the pack's, or the game's own pixels.
vec4 hdChar(int n, uint tileset, uint tile, vec2 p, bool c256, bool ext, int slot, vec2 screen, bool text)
{
    if ((tile & 0x400u) != 0u) p.x = 8.0 - p.x;
    if ((tile & 0x800u) != 0u) p.y = 8.0 - p.y;
    uint ch = tile & 0x3FFu, row = c256 && !ext ? 0u : tile >> 12;
    if (K_PACK != 0 && int(tileset) == uHdBase[n])
    {
        uint e = texelFetch(uHdMap, n * 16384 + int(row * 1024u + ch)).r;
        if ((e & 0xFFFFu) != 0u) return hdTile(e, p);
    }
    if (uFactor > 0 && uLayer[n] >= 0)
        return filteredBG(n, text, screen.x, screen.y);
    uvec2 t = uvec2(clamp(ivec2(floor(p)), ivec2(0), ivec2(7)));
    uint c;
    if (c256) c = bg8(tileset + (ch << 6) + (t.y << 3) + t.x);
    else
    {
        uint b = bg8(tileset + (ch << 5) + (t.y << 2) + (t.x >> 1));
        c = (t.x & 1u) != 0u ? (b >> 4) : (b & 0xFu);
    }
    if (c == 0u) return vec4(0.0);
    return vec4(color5(pal(ext ? 512 + slot * 4096 + int(row) * 256 + int(c) : int(row * 16u + c))), 1.0);
}

vec4 hdText(int n, int kind, float u, float v)
{
    uint bgcnt = bgControl(n);
    vec2 scroll = bgScroll(n);
    float fx = scroll.x + u, fy = scroll.y + v;
    uint xpos = uint(int(floor(fx))) & 0xFFFFu, yoff = uint(int(floor(fy))) & 0xFFFFu;
    uint tilemap = tilemapBase(bgcnt);
    uint widexmask = (bgcnt & 0x4000u) != 0u ? 0x100u : 0u;
    if ((bgcnt & 0x8000u) != 0u)
    {
        tilemap += (yoff & 0x1F8u) << 3;
        if ((bgcnt & 0x4000u) != 0u) tilemap += (yoff & 0x100u) << 3;
    }
    else tilemap += (yoff & 0xF8u) << 3;
    uint tile = bg16(tilemap + ((xpos & 0xF8u) >> 2) + ((xpos & widexmask) << 3));
    return hdChar(n, tilesetBase(bgcnt), tile, vec2(float(xpos & 7u) + fract(fx), float(yoff & 7u) + fract(fy)), kind != KIND_TEXT16,
                  kind == KIND_TEXT256X, (n < 2 && (bgcnt & 0x2000u) != 0u) ? 2 + n : n, vec2(u,v), true);
}

// The affine BGs, with 8-bit tile numbers or 16-bit ones.
vec4 hdAffine(int n, int kind, float u, float v)
{
    uint bgcnt = bgControl(n), fX, fY;
    affinePos(n, u, v, fX, fY);
    uint size = (bgcnt >> 14) & 3u;
    uint coordmask = ((0x8000u << size) - 1u) & ~0x7FFu;
    uint yshift = 7u + size - 3u;
    uint overflow = (bgcnt & 0x2000u) != 0u ? 0u : ~(coordmask | 0x7FFu);
    uint tilemap = tilemapBase(bgcnt), tile;
    if (kind == KIND_LEVEL || kind == KIND_LEVELX)
    {
        ivec2 at = ivec2(int(fX) >> 8, int(fY) >> 8) + uLevelOrigin, block = (at >> 4) - uHdGroundAt.xy;
#if K_ROOM
        if (bareBeside(at.x, at.y)) return vec4(0.0);
        block.x = (inRoom(at.x) >> 4) - uHdGroundAt.x;
#endif
        if (K_PACK != 0 && block.x >= 0 && block.y >= 0 && block.x < uHdGroundAt.z && block.y < uHdGroundAt.w)
        {
            uint e = texelFetch(uHdMap, 65536 + (block.y * uHdGroundAt.z + block.x) * 4 + ((at.y >> 3) & 1) * 2 + ((at.x >> 3) & 1)).r;
            if (e == 0xFFFFFFFFu) return vec4(0.0);
            if ((e & 0xFFFFu) != 0u) return hdTile(e, vec2(float(fX & 0x7FFu), float(fY & 0x7FFu)) / 256.0);
        }
        tile = levelEntry(at.x, at.y);
    }
    else
    {
        if (((fX | fY) & overflow) != 0u) return vec4(0.0);
        uint at = (((fY & coordmask) >> 11) << yshift) + ((fX & coordmask) >> 11);
        tile = kind != KIND_AFFINE ? bg16(tilemap + (at << 1)) : bg8(tilemap + at);
    }
    return hdChar(n, tilesetBase(bgcnt), tile, vec2(float(fX & 0x7FFu), float(fY & 0x7FFu)) / 256.0, true,
                  kind == KIND_TILESX || kind == KIND_LEVELX, n, vec2(u,v), false);
}

Px hdBG(int n, int kind, int line, int x, float u, float v)
{
    Px p = Px(vec3(0.0), 0.0, 1u << n, 0.0);
    if (kind == KIND_BEHIND) return Px(texelFetch(uBehind, ivec2(gl_FragCoord.xy), 0).rgb, 1.0, 1u << n, 0.0);
    if (kind == KIND_3DHIGH)
    {
        vec4 c = high3D();
        if (c.a < 0.5 / 31.0) return p;
        return Px(c.bgr, 1.0, 0x40u, c.a);
    }
    if (kind == KIND_3D)
    {
        uint c = drawBG(n, kind, line, x, u, v);
        if (c == 0u) return p;
        return Px(vec3(float(c & 63u), float((c >> 8) & 63u), float((c >> 16) & 63u)) / 63.0, 1.0, 0x40u, float((c >> 24) & 31u) / 31.0);
    }
    vec4 c;
    if (kind == KIND_BITMAP || kind == KIND_BITMAP256)
    {
        if (uFactor > 0 && uLayer[n] >= 0)
        {
            vec4 value = filteredBG(n, false, u, v);
            return Px(value.rgb, value.a, p.f, 0.0);
        }
        uint b = bgExtended(n, kind, u, v);
        if (b == 0u) return p;
        c = vec4(float(b & 63u) / 62.0, float((b >> 8) & 63u) / 62.0, float((b >> 16) & 63u) / 62.0, 1.0);
    }
    else if (kind == KIND_TEXT16 || kind == KIND_TEXT256 || kind == KIND_TEXT256X) c = hdText(n, kind, u, v);
    else c = hdAffine(n, kind, u, v);
    p.c = c.rgb;
    p.a = c.a;
    return p;
}

// The sprites here, by priority: colors times how much they cover.
void hdSprites(float u, float v, out vec4 sum[4], out uint flag[4])
{
    uint dispCnt = L(0);
    for (int i = 0; i < 4; i++) { sum[i] = vec4(0.0); flag[i] = 0x10u; }
    int count;
    int base = spritesAt(u, v, count);
    float left = 1.0;
    for (int j = 0; j < count && left > 0.004; j++)
    {
        uint entry = texelFetch(uList, base + j).r;
#if K_PIECE
        if (entry >> 8 != uPiece) continue;
#endif
        int num = int(entry & 0xFFu);
        uint a0 = texelFetch(uOAM, num * 4).r, a1 = texelFetch(uOAM, num * 4 + 1).r, a2 = texelFetch(uOAM, num * 4 + 2).r;
        int size = int((a0 >> 14) | ((a1 & 0xC000u) >> 12));
        int w = kSpriteW[size], h = kSpriteH[size];
        bool affine = (a0 & 0x100u) != 0u;
        int bw = affine && (a0 & 0x200u) != 0u ? w * 2 : w, bh = affine && (a0 & 0x200u) != 0u ? h * 2 : h;
        vec2 p = vec2(u - texelFetch(uSprPos, num * 2).r, mod(v - texelFetch(uSprPos, num * 2 + 1).r, 256.0));
        if (p.x < 0.0 || p.x >= float(bw) || p.y >= float(bh)) continue;
        if (affine)
        {
            int grp = int((a1 >> 9) & 0x1Fu) * 16;
            float pa = float(int(texelFetch(uOAM, grp + 3).r << 16) >> 16), pb = float(int(texelFetch(uOAM, grp + 7).r << 16) >> 16);
            float pc = float(int(texelFetch(uOAM, grp + 11).r << 16) >> 16), pd = float(int(texelFetch(uOAM, grp + 15).r << 16) >> 16);
            vec2 c = p - vec2(float(bw >> 1), float(bh >> 1));
            p = vec2(c.x * pa + c.y * pb, c.x * pc + c.y * pd) / 256.0 + vec2(float(w), float(h)) / 2.0;
            if (p.x < 0.0 || p.y < 0.0 || p.x >= float(w) || p.y >= float(h)) continue;
        }
        else
        {
            if ((a1 & 0x1000u) != 0u) p.x = max(float(w) - p.x, 0.0);
            if ((a1 & 0x2000u) != 0u) p.y = max(float(h) - p.y, 0.0);
        }
        p = min(p, vec2(float(w), float(h)) - 0.001);
        ivec2 cell = ivec2(p) >> 3, at = ivec2(p) & 7;
        uint e = K_PACK != 0 ? texelFetch(uHdSpr, num * 64 + cell.y * (w >> 3) + cell.x).r : 0u;
        vec4 c;
        if ((e & 0xFFFFu) != 0u) c = hdTile(e, p - vec2(cell * 8));
        else if (uFactor > 0 && texelFetch(uSprPos, 256 + num * 2).r >= 0.0)
        {
            vec2 origin = vec2(texelFetch(uSprPos, 256 + num * 2).r, texelFetch(uSprPos, 257 + num * 2).r);
            c = texelFetch(uArt, ivec2((origin + p) * float(uFactor)), 0);
        }
        else
        {
            bool c256 = (a0 & 0x2000u) != 0u;
            uint tile = a2 & 0x3FFu, k;
            if ((dispCnt & 0x10u) != 0u) tile = (tile << ((dispCnt >> 20) & 3u)) + ((uint(cell.y) * uint(w >> 3)) << (c256 ? 1u : 0u));
            else tile += uint(cell.y) * 0x20u;
            if (c256) k = obj8((tile << 5) + (uint(at.y) << 3) + (uint(cell.x) << 6) + uint(at.x));
            else
            {
                uint b = obj8((tile << 5) + (uint(at.y) << 2) + (uint(cell.x) << 5) + uint(at.x >> 1));
                k = (at.x & 1) != 0 ? (b >> 4) : (b & 0xFu);
            }
            if (k == 0u) continue;
            c = vec4(color5(c256 ? (dispCnt & 0x80000000u) != 0u ? pal(16896 + int((a2 >> 12) * 256u + k)) : pal(256 + int(k))
                                 : pal(256 + int(((a2 >> 12) << 4) + k))), 1.0);
        }
        if (c.a <= 0.0) continue;
        uint prio = (a2 >> 10) & 3u;
        if (sum[prio].a <= 0.0) flag[prio] = ((a0 >> 10) & 3u) == 1u ? 0x80u : 0x10u;
        sum[prio] += vec4(c.rgb * c.a, c.a) * left;
        left *= 1.0 - c.a;
    }
}

// composite() with colors of 0 to 1.
vec3 hdComposite(vec3 c1, uint flag1, float ev, vec3 c2, uint flag2, uint wm, uint blendCnt, float eva, float evb, float evy)
{
    uint target2 = (flag2 & 0x80u) != 0u ? 0x1000u : (flag2 & 0x40u) != 0u ? 0x0100u : (flag2 << 8);
    if ((flag1 & 0x80u) != 0u && (blendCnt & target2) != 0u) return min(c1 * eva + c2 * evb, 1.0);
    if ((flag1 & 0x40u) != 0u && (blendCnt & target2) != 0u) return mix(c2, c1, min((ev * 31.0 + 1.0) / 32.0, 1.0));
    if ((flag1 & 0x80u) != 0u) flag1 = 0x10u;
    else if ((flag1 & 0x40u) != 0u) flag1 = 0x01u;
    if ((blendCnt & flag1) == 0u || (wm & 0x20u) == 0u) return c1;
    uint effect = (blendCnt >> 6) & 3u;
    if (effect == 1u) return (blendCnt & target2) != 0u ? min(c1 * eva + c2 * evb, 1.0) : c1;
    if (effect == 2u) return c1 + (1.0 - c1) * evy;
    if (effect == 3u) return c1 * (1.0 - evy);
    return c1;
}

#if K_PIECE
vec4 hdPiece()
{
    vec2 at = vec2(gl_FragCoord.x, 192.0 * uTopScale.y - gl_FragCoord.y);
    int tline = clamp(int(at.y / uTopScale.y), 0, 191), tx = clamp(int(at.x / uTopScale.x), 0, uTopWide > 256.0 ? 254 : 255);
    #define T(i) texelFetch(uLines, uTopLines + tline * 32 + (i)).r
    uint topCnt = T(0);
    if ((topCnt & 0xE000u) != 0u && (windowMask(topCnt, T(17), T(18), T(15), T(16), tx) & 0x10u) == 0u) return vec4(0.0);
    vec2 p = uPieceFrom.xy + (at - uPieceTo.xy) / uPieceTo.zw * uPieceFrom.zw;
    if (p.x < 0.0 || p.y < float(uRunLines.x) || p.y >= float(uRunLines.y + 1)) return vec4(0.0);
    int line = int(floor(p.y));
    vec4 spr[4];
    uint flag[4];
#if K_OBJ
    hdSprites(p.x, p.y, spr, flag);
#endif
    vec4 sum = vec4(0.0);
    float left = 1.0;
    LAYERS
    uint mb = T(20) >> 16;
    float f = float(min(mb & 0x1Fu, 16u)) / 16.0;
    if ((mb >> 14) == 1u) sum.rgb = mix(sum.rgb, vec3(sum.a), f);
    else if ((mb >> 14) == 2u) sum.rgb *= 1.0 - f;
    return sum;
}

void main() { oColor = hdPiece(); }
#else

void main()
{
    float dsx = gl_FragCoord.x / uScale.x, dsy = 192.0 - gl_FragCoord.y / uScale.y;
    float u = dsx - uShift, v = dsy;
    int line = clamp(int(floor(dsy)), uRunLines.x, uRunLines.y);
    int x = clamp(int(floor(dsx)), 0, int(uWide) - 1);
    uint wm = windowsHere(dsx);
    bool beside = u < 0.0 || u >= 256.0;
#if K_NARROW
    if (beside) wm &= ~uNarrow;
#endif
    uint bl = L(19), blendCnt = bl & 0xFFFFu;
    float eva = float((bl >> 16) & 0xFFu) / 16.0, evb = float(bl >> 24) / 16.0, evy = float(L(20) & 0xFFu) / 16.0;
    // What is under the next layer: its color and flag; c: what the screen shows with the layers so far.
    vec3 under = color5(pal(0));
    uint underFlag = 0x20u;
    vec3 c = K_BLEND == 0 ? under : hdComposite(under, underFlag, 0.0, under, underFlag, wm, blendCnt, eva, evb, evy);
    vec4 spr[4];
    uint flag[4];
    bool hasObj = K_OBJ != 0 && (wm & 0x10u) != 0u;
    if (hasObj) hdSprites(u, v, spr, flag);
    // (from the back)
    LAYERS
    uint mb = L(20) >> 16;
    float f = float(min(mb & 0x1Fu, 16u)) / 16.0;
    if ((mb >> 14) == 1u) c += (1.0 - c) * f;
    else if ((mb >> 14) == 2u) c *= 1.0 - f;
    oColor = vec4(c, 1.0);
}
#endif
)";

const char* const kUniformNames[ScreenPrograms::kUniforms] = {
    "uRun", "uRunScroll", "uRunLines", "uCells", "uWide", "u3DWide", "uNarrow", "uRoom", "uPipes", "uBare", "uShift", "uLevelOrigin", "uLevelSides",
    "uLevelLoop", "uLevelEntries", "uLevelChunkCount", "uLevelTileCount", "u3DShift", "u3DScale", "uScale", "uBGMask", "uOBJMask", "uPieceFrom",
    "uPieceTo", "uPiece", "uOpacity", "uTopScale", "uTopWide", "uTopLines", "uHdBase", "uHdGroundAt", "uHdLod", "uLayer", "uFactor", "uArtMap"};
const char* const kSamplers[ScreenPrograms::kUnits] = {"uBG", "uOBJ", "uPal", "uOAM", "uLines", "uList", "uSprPos", "u3D", "u3DHi", "uLevel", "uHdMap", "uHdSpr",
                                                       "uHdXf", "uHdTiles", "uBehind", "uArt"};
const char* const kKinds[] = {"OFF", "TEXT16", "TEXT256", "TEXT256X", "AFFINE", "TILES", "TILESX", "LEVEL", "LEVELX", "BITMAP256", "BITMAP", "3D", "3DHIGH", "BEHIND"};

// What a layer does to the picture so far, in each of the four ways that the programs put it together: the sprites of a priority ($P), and a BG
// ($N: its number, $K: its kind). Layers() writes them out one after another. Until 0.0.6 they were macros in macros: Intel's driver for the HD
// Graphics 4000 took none of those programs (issue #22). Short lines, too: what else an old driver's preprocessor can't do isn't known.
struct Steps { const char *sprites, *bg; };
#define TAKE(px) \
    "    if (" px " != 0u)\n    {\n" \
    "        if (top != 0u) { second = " px "; done = true; }\n" \
    "        else\n        {\n" \
    "            top = " px ";\n" \
    "            if (K_BLEND == 0 || (bl & 0x3F00u) == 0u) done = true;\n" \
    "            else if ((top & 0xC0000000u) == 0u && ((bl & 0xC0u) != 0x40u || (bl & (top >> 24)) == 0u || (wm & 0x20u) == 0u)) done = true;\n" \
    "        }\n    }\n"
const Steps kPlainSteps = {
    "if (!done && hasObj && oprio == $Pu)\n{\n" TAKE("opix") "}\n",
    "if (!done && (wm & (1u << $N)) != 0u)\n{\n    uint px = drawBG($N, $K, line, x, across($N, u, beside), v);\n" TAKE("px") "}\n"};
#undef TAKE
const Steps kPlainPieceSteps = {
    "if (hasObj && oprio == $Pu) return opix;\n",
    "{\n    uint px = drawBG($N, $K, line, int(at.x), at.x, at.y);\n    if (px != 0u) return px;\n}\n"};
const Steps kHdSteps = {R"(if (hasObj && spr[$P].a > 0.0)
{
    vec3 s = spr[$P].rgb / spr[$P].a;
    vec3 over = K_BLEND == 0 ? s : hdComposite(s, flag[$P], 0.0, under, underFlag, wm, blendCnt, eva, evb, evy);
    c = mix(c, over, spr[$P].a);
    under = mix(under, s, spr[$P].a);
    if (spr[$P].a >= 0.5) underFlag = flag[$P];
}
)", R"(if ((wm & (1u << $N)) != 0u)
{
    Px q = hdBG($N, $K, line, x, across($N, u, beside), v);
    if (q.a > 0.0)
    {
        vec3 over = K_BLEND == 0 ? q.c : hdComposite(q.c, q.f, q.ev, under, underFlag, wm, blendCnt, eva, evb, evy);
        c = mix(c, over, q.a);
        under = mix(under, q.c, q.a);
        if (q.a >= 0.5) underFlag = q.f;
    }
}
)"};
const Steps kHdPieceSteps = {
    "sum += spr[$P] * left * uOpacity.x;\nleft *= 1.0 - spr[$P].a;\n",
    "{\n    Px q = hdBG($N, $K, line, int(p.x), p.x, p.y);\n    sum += vec4(q.c * q.a, q.a) * left * uOpacity.y;\n    left *= 1.0 - q.a;\n}\n"};

void Replace(std::string& s, const std::string& a, const std::string& b)
{
    for (size_t at = 0; (at = s.find(a, at)) != std::string::npos; at += b.size()) s.replace(at, a.size(), b);
}

// The layers from the front, or for a picture with a pack from the back: of the same priority, the sprites are before the BGs, and BG 0 is before BG 3.
std::string Layers(const ScreenLook& k)
{
    const Steps& steps = k.hd ? k.piece ? kHdPieceSteps : kHdSteps : k.piece ? kPlainPieceSteps : kPlainSteps;
    const bool fromBack = k.hd && !k.piece;
    std::string all;
    const auto add = [&](std::string step) { all = fromBack ? step + all : all + step; };
    for (int p = 0; p < 4; p++)
    {
        if (k.sprites)
        {
            std::string step = steps.sprites;
            Replace(step, "$P", std::to_string(p));
            add(step);
        }
        for (int n = 0; n < 4; n++)
        {
            if (k.kind[n] == ScreenLook::Off || k.priority[n] != p) continue;
            std::string step = steps.bg;
            Replace(step, "$N", std::to_string(n));
            Replace(step, "$K", std::string("KIND_") + kKinds[k.kind[n]]);
            add(step);
        }
    }
    return all;
}

// What a program is made for, as its first lines.
std::string Facts(const ScreenLook& k)
{
    std::string s = "#version 330 core\n";
    const auto fact = [&](const char* name, int value) { s += std::string("#define ") + name + " " + std::to_string(value) + "\n"; };
    for (int i = 0; i < (int)(sizeof kKinds / sizeof *kKinds); i++) fact((std::string("KIND_") + kKinds[i]).c_str(), i);
    fact("K_ENGINE", k.engineB), fact("K_PIECE", k.piece), fact("K_OBJ", k.sprites), fact("K_WINDOWS", k.windows), fact("K_BLEND", k.blending);
    fact("K_NARROW", k.narrow), fact("K_ROOM", k.room != 0), fact("K_LEVEL", k.room), fact("K_PACK", k.pack);
    return s;
}

// The looks that the game's levels, menus, map and minigames have, the most frequent first (ScreenLook::Number; the log has the numbers of
// others that were needed), without a texture pack.
const uint64_t kAhead[] = {
    0x070D8282C, 0x040000000, 0x05001000C, 0x044001111, 0x050000000, 0x054E41111, 0x044001110, 0x054E41110, 0x0509C683C, 0x04004683C,
    0x2509C683C, 0x0501C083C, 0x24004683C, 0x04004083C, 0x140000000, 0x240000000, 0x2501C083C, 0x24004083C, 0x044000100, 0x000000000,
    0x040011111, 0x004001000, 0x00000111C, 0x054200100, 0x0509C663C, 0x040000001, 0x040003000, 0x000003000, 0x044001000, 0x010003000,
    0x014001000, 0x044000000, 0x014C11101, 0x054C11101, 0x034C11101, 0x000001110, 0x040001110, 0x024000000, 0x020001110, 0x020001111,
    0x054001000, 0x034001100, 0x014001100, 0x000001111, 0x044001100, 0x054001100, 0x044411101, 0x004411101, 0x050003000, 0x040001111,
    0x020000000, 0x018000000, 0x060000000, 0x01C000000, 0x010401000, 0x030001000, 0x004001100, 0x010001000, 0x030401000, 0x014401000,
    0x034401000, 0x034801000, 0x014801000, 0x024001000, 0x008000000, 0x014811101, 0x034811101, 0x010501100, 0x004000A00, 0x05021010C,
    0x07021010C, 0x024001100, 0x014C01000, 0x004000000, 0x02000000C, 0x00000000C, 0x010A13101, 0x034A13101, 0x030A13101, 0x014A13101,
    0x030501100, 0x04000010C, 0x06000010C, 0x014C01100, 0x034C01000, 0x070631101, 0x050631101, 0x054100100, 0x024000100, 0x050001000,
    0x004000100, 0x054100101, 0x014100101, 0x050001100, 0x014100100, 0x014C11001, 0x034C11001, 0x030C11001, 0x000001001, 0x010C11001,
    0x01000000C, 0x000001101, 0x000001000, 0x04000000C, 0x06000000C, 0x014501100, 0x034501100, 0x014501101, 0x000001100, 0x020001100,
    0x010E1110C, 0x014E01100, 0x034E01100, 0x030E1110C, 0x050901101, 0x070901101, 0x05061110C, 0x07061110C, 0x010801100, 0x030801100,
    0x014D01100, 0x0709C663C, 0x00C000010, 0x208000000, 0x218000000};
}

void ScreenLook::Simplify()
{
    // Without sprites, only the order of the layers counts: of the same priority, the BG with the lower number is in front.
    if (sprites) return;
    int next = 0, last = -1;
    const uint8_t was[4] = {priority[0], priority[1], priority[2], priority[3]};
    for (int p = 0; p < 4; p++)
        for (int n = 0; n < 4; n++)
            if (kind[n] != Off && was[n] == p)
            {
                if (n < last) next++;
                priority[n] = (uint8_t)next;
                last = n;
            }
}

uint64_t ScreenLook::Number() const
{
    uint64_t n = 0;
    for (int i = 0; i < 4; i++) n |= (uint64_t)kind[i] << (i * 4) | (uint64_t)(kind[i] != Off ? priority[i] : 0) << (16 + i * 2);
    const bool flags[] = {hd, pack, engineB, piece, sprites, windows, blending, narrow};
    for (int i = 0; i < 8; i++) n |= (uint64_t)flags[i] << (24 + i);
    return n | (uint64_t)room << 32;
}

ScreenLook ScreenLook::Of(uint64_t number)
{
    ScreenLook k;
    for (int i = 0; i < 4; i++) k.kind[i] = number >> (i * 4) & 15, k.priority[i] = number >> (16 + i * 2) & 3;
    bool* const flags[] = {&k.hd, &k.pack, &k.engineB, &k.piece, &k.sprites, &k.windows, &k.blending, &k.narrow};
    for (int i = 0; i < 8; i++) *flags[i] = number >> (24 + i) & 1;
    k.room = number >> 32 & 3;
    return k;
}

void ScreenPrograms::MakeAhead(bool pack, bool scenes, bool idle)
{
    using Clock = std::chrono::steady_clock;
    if (const int set = pack * 2 + scenes; set != AheadSet)
    {
        AheadSet = set, AheadNext = 0;
        Ahead.clear();
        std::lock_guard<std::mutex> lock(Lock);
        const auto add = [&](const ScreenLook& k) {
            const uint64_t n = k.Number();
            if (!Made.count(n) && !Finished.count(n) && n != Making && std::find(Ahead.begin(), Ahead.end(), n) == Ahead.end()) Ahead.push_back(n);
        };
        for (uint64_t number : kAhead)
        {
            ScreenLook k = ScreenLook::Of(number);
            k.hd = k.pack = pack;
            add(k);
            // (the same level with a picture of Scenery's behind it)
            if (!scenes || k.engineB || k.piece || k.kind[2] < ScreenLook::TilesX || k.kind[2] > ScreenLook::LevelX) continue;
            k.hd = true;
            k.kind[1] = ScreenLook::Behind, k.kind[3] = ScreenLook::Off;
            k.Simplify();
            add(k);
        }
        if (Works)
        {
            Wanted.assign(Ahead.begin(), Ahead.end());
            Change.notify_all();
        }
    }
    {
        std::lock_guard<std::mutex> lock(Lock);
        if (Works) return;
    }
    // (half of the time at most: each takes 40 to 110 ms the first time)
    const auto now = Clock::now();
    if (!idle || now < NextAhead) return;
    while (AheadNext < Ahead.size() && Made.count(Ahead[AheadNext])) AheadNext++;
    if (AheadNext >= Ahead.size()) return;
    std::string why;
    const uint64_t number = Ahead[AheadNext++];
    Made[number] = Make(ScreenLook::Of(number), why);
    const auto done = Clock::now();
    NextAhead = done + (done - now);
    if (AheadNext == Ahead.size()) Save();
}

const ScreenPrograms::Program* ScreenPrograms::For(const ScreenLook& look, std::string& why)
{
    const uint64_t number = look.Number();
    if (const auto it = Made.find(number); it != Made.end()) return it->second.id ? &it->second : nullptr;
    const auto from = std::chrono::steady_clock::now();
    {
        // The thread has made it, or is at it, or it isn't its turn yet.
        std::unique_lock<std::mutex> lock(Lock);
        Change.wait(lock, [&] { return Making != number; });
        Made.insert(Finished.begin(), Finished.end());
        Finished.clear();
        Wanted.erase(std::remove(Wanted.begin(), Wanted.end(), number), Wanted.end());
    }
    const bool ready = Made.count(number) != 0;
    if (!ready) Made[number] = Make(look, why);
    if (const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count(); ms > 3.0 && AheadSet >= 0)
        fprintf(stderr, "gpu: a picture waited %.0f ms for a program for the 2D layers, %09llX%s\n", ms, (unsigned long long)number,
                ready || std::find(Ahead.begin(), Ahead.end(), number) != Ahead.end() ? "" : ", not one of those made ahead");
    const Program& p = Made[number];
    return p.id ? &p : nullptr;
}

// (on the drawing thread, or on the other)
ScreenPrograms::Program ScreenPrograms::Make(const ScreenLook& look, std::string& why)
{
    const uint64_t number = look.Number();
    Program p;
    Binary kept;
    {
        std::lock_guard<std::mutex> lock(Lock);
        if (const auto it = Kept.find(number); it != Kept.end()) kept = it->second;
    }
    if (!kept.bytes.empty())
    {
        p.id = glCreateProgram();
        SetBinary(p.id, kept.format, kept.bytes.data(), (int)kept.bytes.size());
        GLint ok = 0;
        glGetProgramiv(p.id, GL_LINK_STATUS, &ok);
        if (!ok) glDeleteProgram(p.id), p.id = 0;
        while (!ok && glGetError() != GL_NO_ERROR) {}
    }
    if (!p.id)
    {
        std::string text = Facts(look) + (look.windows || look.piece ? kScreenWindows : "") + kLayers + (look.hd ? kHd : kPlain);
        Replace(text, "    LAYERS\n", Layers(look));
        p.id = CompileProgram(kScreenVertex, text.c_str(), why);
        if (!p.id) return p;
        GLint size = 0;
        if (GetBinary) glGetProgramiv(p.id, 0x8741, &size);         // GL_PROGRAM_BINARY_LENGTH
        if (size > 0)
        {
            kept.bytes.resize(size);
            GetBinary(p.id, size, &size, &kept.format, kept.bytes.data());
            kept.bytes.resize(std::max(0, size));
            std::lock_guard<std::mutex> lock(Lock);
            Kept[number] = std::move(kept);
            KeptNew = true;
        }
    }
    Locate(p);
    return p;
}

void ScreenPrograms::Locate(Program& p)
{
    glUseProgram(p.id);
    for (int i = 0; i < kUniforms; i++) p.at[i] = glGetUniformLocation(p.id, kUniformNames[i]);
    for (int i = 0; i < kUnits; i++)
        if (const GLint at = glGetUniformLocation(p.id, kSamplers[i]); at >= 0) glUniform1i(at, i);
}

// Reuse the renderer's DS palette, tile and sprite decoders. This pass only
// fills the native artwork atlas, before windows, priority and effects.
std::string ScreenPrograms::TextureDecoder()
{
    ScreenLook look;
    look.room = 1; // The level map extends to both sides in narrow rooms.
    return Facts(look) + R"(
#undef K_ENGINE
#define DECODE_ART
uniform int engine;
#define K_ENGINE engine
)" + kLayers + R"(
uniform int layer, kind;
uniform float paletteMax;
uniform ivec2 origin;
void main()
{
    ivec2 q = ivec2(gl_FragCoord.xy) - origin;
    uint c;
    if (layer >= 0)
        c = drawBG(layer, kind, q.y, q.x, float(q.x)-uShift, float(q.y));
    else
    {
        int i = -1-layer;
        uint a = texelFetch(uOAM,i*4).r, b = texelFetch(uOAM,i*4+1).r;
        int size = int((a >> 14) | ((b & 0xC000u) >> 12));
        c = spriteColor(a,texelFetch(uOAM,i*4+2).r,kSpriteW[size],q.x,q.y,L(0));
    }
    oColor = c == 0u ? vec4(0) : vec4(vec3(c&63u,(c>>8)&63u,(c>>16)&63u)/paletteMax,1.0);
}
)";
}

void ScreenPrograms::UseThread(std::function<bool()> enter, std::function<void()> leave)
{
    Enter = std::move(enter), Leave = std::move(leave);
    Works = true, Stop = false;
    Thread = std::thread([this] { Work(); });
}

void ScreenPrograms::Work()
{
    std::unique_lock<std::mutex> lock(Lock);
    if (!Enter())
    {
        fprintf(stderr, "gpu: warning: no OpenGL on a second thread: the programs for the 2D layers are made between pictures\n");
        Works = false;
        return;
    }
    int made = 0;
    auto from = std::chrono::steady_clock::now();
    for (;;)
    {
        if (Wanted.empty() && made)
        {
            fprintf(stderr, "gpu: %d programs for the 2D layers made ahead in %.1f s\n", made, std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count());
            made = 0;
            lock.unlock();
            Save();
            lock.lock();
        }
        Change.wait(lock, [&] { return Stop || !Wanted.empty(); });
        if (Stop) break;
        if (!made) from = std::chrono::steady_clock::now();
        Making = Wanted.front();
        Wanted.pop_front();
        lock.unlock();
        std::string why;
        const Program p = Make(ScreenLook::Of(Making), why);
        glFinish();                                                 // (only then it is there for the other context)
        lock.lock();
        if (!why.empty()) fprintf(stderr, "gpu: error: a program for the 2D layers (%09llX) could not be made: %s\n", (unsigned long long)Making, why.c_str());
        Finished[Making] = p;
        Making = ~0ull;
        made++;
        Change.notify_all();
    }
    lock.unlock();
    Leave();
}

// What the kept ones are for: this graphics driver, these shaders.
std::string ScreenPrograms::KeptFor() const
{
    uint64_t sum = 0xCBF29CE484222325ull;
    for (const char* text : {kScreenVertex, kScreenWindows, kLayers, kPlain, kHd, kPlainSteps.sprites, kPlainSteps.bg, kPlainPieceSteps.sprites, kPlainPieceSteps.bg,
                             kHdSteps.sprites, kHdSteps.bg, kHdPieceSteps.sprites, kHdPieceSteps.bg})
        for (const char* c = text; *c; c++) sum = (sum ^ (uint8_t)*c) * 0x100000001B3ull;
    return std::string("Replumbed's programs 1, ") + std::to_string(sum) + ", " + (const char*)glGetString(GL_RENDERER) + ", " + (const char*)glGetString(GL_VERSION);
}

void ScreenPrograms::KeepIn(const std::string& file, void* (*find)(const char*))
{
    GLint formats = 0;
    glGetIntegerv(0x87FE, &formats);                                // GL_NUM_PROGRAM_BINARY_FORMATS
    while (glGetError() != GL_NO_ERROR) {}
    if (formats <= 0) return;
    GetBinary = (decltype(GetBinary))find("glGetProgramBinary");
    SetBinary = (decltype(SetBinary))find("glProgramBinary");
    if (!GetBinary || !SetBinary) { GetBinary = nullptr, SetBinary = nullptr; return; }
    KeptFile = file, KeptIs = KeptFor();
    FILE* f = fopen(file.c_str(), "rb");
    if (!f) return;
    const std::string& wanted = KeptIs;
    std::string is(wanted.size(), 0);
    uint32_t size = 0;
    if (fread(&size, 4, 1, f) == 1 && size == wanted.size() && fread(&is[0], 1, size, f) == size && is == wanted)
    {
        struct { uint64_t number; uint32_t format, size; } head;
        while (fread(&head, sizeof head, 1, f) == 1 && head.size < 16u << 20)
        {
            Binary b;
            b.format = head.format;
            b.bytes.resize(head.size);
            if (fread(b.bytes.data(), 1, head.size, f) != head.size) break;
            Kept[head.number] = std::move(b);
        }
    }
    fclose(f);
    fprintf(stderr, "gpu: %d programs for the 2D layers kept from an earlier start\n", (int)Kept.size());
}

// (a file that is not written to its end is not used: it gets its name last)
void ScreenPrograms::Save()
{
    std::lock_guard<std::mutex> lock(Lock);
    if (!KeptNew || KeptFile.empty()) return;
    KeptNew = false;
    const std::string half = KeptFile + ".new", &is = KeptIs;
    FILE* f = fopen(half.c_str(), "wb");
    if (!f) return;
    const uint32_t size = (uint32_t)is.size();
    bool ok = fwrite(&size, 4, 1, f) == 1 && fwrite(is.data(), 1, size, f) == size;
    for (const auto& [number, b] : Kept)
    {
        const struct { uint64_t number; uint32_t format, size; } head = {number, b.format, (uint32_t)b.bytes.size()};
        ok = ok && fwrite(&head, sizeof head, 1, f) == 1 && fwrite(b.bytes.data(), 1, head.size, f) == head.size;
    }
    ok = fclose(f) == 0 && ok;
    if (ok) ok = rename(half.c_str(), KeptFile.c_str()) == 0;
    if (!ok) remove(half.c_str());
}

void ScreenPrograms::Clear()
{
    if (Thread.joinable())
    {
        {
            std::lock_guard<std::mutex> lock(Lock);
            Stop = true;
            Change.notify_all();
        }
        Thread.join();
        Works = false;
    }
    Made.insert(Finished.begin(), Finished.end());
    Finished.clear();
    for (auto& [number, p] : Made)
        if (p.id) glDeleteProgram(p.id);
    Made.clear();
}

unsigned CompileProgram(const char* vs, const char* fs, std::string& why, const char* fs2)
{
    auto stage = [&](GLenum type, const char* src, const char* src2 = "") -> GLuint {
        GLuint s = glCreateShader(type);
        const char* both[2] = {src, src2};
        glShaderSource(s, 2, both, nullptr);
        glCompileShader(s);
        GLint ok = 0;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok)
        {
            char log[4096];
            glGetShaderInfoLog(s, sizeof log, nullptr, log);
            why += std::string("shader: ") + log;
            glDeleteShader(s);
            return 0;
        }
        return s;
    };
    GLuint v = stage(GL_VERTEX_SHADER, vs), f = stage(GL_FRAGMENT_SHADER, fs, fs2);
    if (!v || !f) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok)
    {
        char log[4096];
        glGetProgramInfoLog(p, sizeof log, nullptr, log);
        why += std::string("link: ") + log;
        glDeleteProgram(p);
        return 0;
    }
    return p;
}
}
