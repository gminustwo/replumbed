// The program's own renderer for the DS picture (gl_renderer.h).
//
// The shader follows melonDS's software 2D renderer (GPU2D_Soft.cpp, GPU2D.cpp; GPL-3.0-or-later)
// rule for rule: the layer order (priority 3 to 0, BG3 to BG0, then sprites), the two topmost
// pixels and their color effects, windows, master brightness and the conversion to 8-bit color,
// each pixel's value computed the same way. It samples each layer at a position instead of
// walking a scanline, so it can draw at any scale: at scale 1 the positions are the DS's own.
//
// Copyright (C) 2026 the nsmb-ds-recomp authors. GPL-3.0-or-later.
#include "gl_renderer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "frontend/glad/glad.h"

namespace render
{
namespace
{
// Per-line registers in the shader's buffer (uLines), 32 words a line.
enum
{
    L_DispCnt = 0, L_BGCnt01 = 1, L_BGCnt23 = 2, L_BGPos0 = 3, L_XRef0 = 7, L_YRef0 = 8, L_XRef1 = 9, L_YRef1 = 10,
    L_AB0 = 11, L_CD0 = 12, L_AB1 = 13, L_CD1 = 14, L_Win0 = 15, L_Win1 = 16, L_WinCnt = 17, L_WinAct = 18,
    L_Blend = 19, L_EVY = 20, L_VCount = 21, L_Enabled = 22, L_Words = 32
};
// The palette buffer (uPal): standard BG 0-255, standard OBJ 256-511, BG extended 512-16895, OBJ extended 16896-20991.
const int kPalStdObj = 256, kPalExtBG = 512, kPalExtObj = 512 + 16384, kPalSize = 512 + 16384 + 4096;
const int kListStride = 129;   // per line: the count, then up to 128 sprite numbers

const char* kVertex = R"(#version 330 core
void main()
{
    // One triangle over the whole target.
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";

const char* kFragment = R"(#version 330 core
uniform usamplerBuffer uBG, uOBJ, uPal, uOAM, uLines, uList;
uniform samplerBuffer uScroll, uSprPos;
uniform usampler2D u3D;
uniform sampler2D u3DHi;        // the 3D layer drawn by the GPU (GL3D): b, g, r (/63), alpha (/31)
uniform bool uHi3D;
uniform float uWide;             // this screen's width in DS pixels (256, or a wide view's)
uniform float u3DWide;           // the width the game's 3D covers (squeezed into 256 pixels by the game)
uniform float uShift;            // the 2D picture moved right by this (a 256-pixel picture in the middle of a wide screen)
// A level's terrain BG drawn from the whole level's map (render/level_layer.h): uLevel holds the
// chunk table (512), the chunks (256 tile numbers each) and, from uLevelEntries, 4 BG entries a tile.
uniform usamplerBuffer uLevel;
uniform int uLevelBG;            // the BG drawn so (-1: none)
uniform ivec2 uLevelOrigin;      // the level's place of the BG's own (0, 0)
uniform int uLevelLoop;          // a level that loops: x masked so (0xFFFF: no)
uniform int uLevelEntries;
uniform uint uLevelChunkCount, uLevelTileCount;
uniform float u3DShift;          // the 3D layer moved right by this
uniform vec2 u3DScale;          // its size over 256x192
uniform int uEngine;
uniform vec2 uScale;
uniform uint uBGMask, uOBJMask;
uniform bool uObjOnly;           // only the sprites, the rest clear (GLRenderer::SetHudPass)
out vec4 oColor;

uint L(int line, int i) { return texelFetch(uLines, line * 32 + i).r; }
uint bg8(uint a) { return texelFetch(uBG, int(a & uBGMask)).r; }
uint bg16(uint a) { return bg8(a) | (bg8(a + 1u) << 8); }
uint obj8(uint a) { return texelFetch(uOBJ, int(a & uOBJMask)).r; }
uint pal(int i) { return texelFetch(uPal, i).r; }
// A 15-bit color as the 2D renderer keeps it: 6 bits a channel.
uint rgb6(uint c) { return ((c & 0x1Fu) << 1) | (((c & 0x3E0u) >> 4) << 8) | (((c & 0x7C00u) >> 9) << 16); }

uint tilesetBase(uint dispCnt, uint bgcnt)
{
    uint t = (bgcnt & 0x3Cu) << 12;
    if (uEngine == 0) t += (dispCnt & 0x07000000u) >> 8;
    return t;
}
uint tilemapBase(uint dispCnt, uint bgcnt)
{
    uint m = (bgcnt & 0x1F00u) << 3;
    if (uEngine == 0) m += (dispCnt & 0x38000000u) >> 11;
    return m;
}

// DrawBG_Text: the pixel (6-bit color, flag in bits 24-31), 0 when transparent.
uint bgText(int n, int line, float u, float v, uint dispCnt, uint bgcnt)
{
    uint xpos = uint(int(floor(texelFetch(uScroll, line * 8 + n * 2).r + u))) & 0xFFFFu;
    uint yoff = uint(int(floor(texelFetch(uScroll, line * 8 + n * 2 + 1).r + v))) & 0xFFFFu;
    uint tileset = tilesetBase(dispCnt, bgcnt);
    uint tilemap = tilemapBase(dispCnt, bgcnt);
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
    if ((bgcnt & 0x80u) != 0u)
    {
        uint c = bg8(tileset + ((tile & 0x3FFu) << 6) + (ty << 3) + tx);
        if (c == 0u) return 0u;
        if ((dispCnt & 0x40000000u) != 0u)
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
void affinePos(int n, int line, float u, float v, out uint fX, out uint fY)
{
    int k = n - 2;
    int refX = int(L(line, 7 + k * 2)), refY = int(L(line, 8 + k * 2));
    uint ab = L(line, 11 + k * 2), cd = L(line, 12 + k * 2);
    int A = int(ab << 16) >> 16, B = int(ab) >> 16, C = int(cd << 16) >> 16, D = int(cd) >> 16;
    float dy = v - float(line);
    // (uScroll holds, for an affine BG, how far its reference point is moved between two frames)
    float ox = texelFetch(uScroll, line * 8 + n * 2).r, oy = texelFetch(uScroll, line * 8 + n * 2 + 1).r;
    fX = uint(refX + int(round(u * float(A) + dy * float(B) + ox)));
    fY = uint(refY + int(round(u * float(C) + dy * float(D) + oy)));
}

uint bgAffine(int n, int line, float u, float v, uint dispCnt, uint bgcnt)
{
    uint fX, fY;
    affinePos(n, line, u, v, fX, fY);
    uint size = (bgcnt >> 14) & 3u;
    uint coordmask = ((0x8000u << size) - 1u) & ~0x7FFu;   // 0x07800, 0x0F800, 0x1F800, 0x3F800
    uint yshift = 7u + size - 3u;
    uint overflow = (bgcnt & 0x2000u) != 0u ? 0u : ~(coordmask | 0x7FFu);
    if (((fX | fY) & overflow) != 0u) return 0u;
    uint tileset = tilesetBase(dispCnt, bgcnt), tilemap = tilemapBase(dispCnt, bgcnt);
    uint tile = bg8(tilemap + ((((fY & coordmask) >> 11) << yshift) + ((fX & coordmask) >> 11)));
    uint c = bg8(tileset + (tile << 6) + (((fY >> 8) & 7u) << 3) + ((fX >> 8) & 7u));
    if (c == 0u) return 0u;
    return rgb6(pal(int(c))) | (0x01000000u << n);
}

// The BG map entry at a place of the level (pixels), from the whole level's map: its chunk, the tile
// number there, the tile's entry for that 8x8 quarter. Outside the level: 0 (nothing drawn).
uint levelEntry(int x, int y)
{
    if (uLevelLoop != 0xFFFF) x &= uLevelLoop;
    if (x < 0 || y < 0 || x >= 8192 || y >= 4096) return 0u;
    uint chunk = texelFetch(uLevel, ((y >> 8) << 5) + (x >> 8)).r;
    if (chunk >= uLevelChunkCount) return 0u;
    uint t = texelFetch(uLevel, 512 + int(chunk) * 256 + ((y >> 4) & 15) * 16 + ((x >> 4) & 15)).r;
    if (t >= uLevelTileCount) return 0u;
    return texelFetch(uLevel, uLevelEntries + int(t) * 4 + ((y >> 3) & 1) * 2 + ((x >> 3) & 1)).r;
}

uint bgExtended(int n, int line, float u, float v, uint dispCnt, uint bgcnt)
{
    uint fX, fY;
    affinePos(n, line, u, v, fX, fY);
    uint size = (bgcnt >> 14) & 3u;
    if ((bgcnt & 0x80u) != 0u)
    {
        // bitmaps
        uint xmask = size == 0u ? 0x07FFFu : size == 1u ? 0x0FFFFu : 0x1FFFFu;
        uint ymask = size == 0u ? 0x07FFFu : size == 3u ? 0x1FFFFu : 0x0FFFFu;
        uint yshift = size == 0u ? 7u : size == 1u ? 8u : 9u;
        if ((bgcnt & 0x2000u) == 0u && ((fX & ~xmask) != 0u || (fY & ~ymask) != 0u)) return 0u;
        uint base = (bgcnt & 0x1F00u) << 6;
        uint off = (((fY & ymask) >> 8) << yshift) + ((fX & xmask) >> 8);
        if ((bgcnt & 0x4u) != 0u)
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
    uint tileset = tilesetBase(dispCnt, bgcnt), tilemap = tilemapBase(dispCnt, bgcnt);
    uint tile, tx = (fX >> 8) & 7u, ty = (fY >> 8) & 7u;
    if (uEngine == 0 && n == uLevelBG)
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
    uint color = (dispCnt & 0x40000000u) != 0u ? pal(512 + n * 4096 + int(tile >> 12) * 256 + int(c)) : pal(int(c));
    return rgb6(color) | (0x01000000u << n);
}

// The BG n's pixel in this mode (DrawScanlineBGMode, ...7): 0 when transparent or not drawn.
uint drawBG(int n, uint mode, int line, int x, float u, float v, uint dispCnt, uint bgcnt)
{
    if (n == 0 && uEngine == 0 && (dispCnt & 0x8u) != 0u)
    {
        // the 3D layer (DrawBG_3D), with its X scroll (GPU3D::GetLine)
        uint xs = L(line, 21) >> 16;
        int xoff = (xs & 0x100u) != 0u ? int(xs) - 512 : int(xs);
        if (uHi3D)
        {
            // (a wide view's 3D is squeezed into 256 pixels by the game: stretched back here)
            float sx = (gl_FragCoord.x / uScale.x - u3DShift) * (256.0 / u3DWide) + float(xoff);
            if (sx < 0.0 || sx >= 256.0) return 0u;
            // (GL3D keeps the DS's orientation: its row 0 is the top line, as melonDS's compositor reads it)
            float sy = 192.0 - gl_FragCoord.y / uScale.y;
            ivec2 t = ivec2(int(floor(sx * u3DScale.x)), int(floor(sy * u3DScale.y)));
            vec4 c = texelFetch(u3DHi, t, 0);
            uint a = uint(round(c.a * 31.0));
            if (a == 0u) return 0u;
            return uint(round(c.b * 63.0)) | (uint(round(c.g * 63.0)) << 8) | (uint(round(c.r * 63.0)) << 16) |
                   (a << 24) | 0x40000000u;
        }
        int src = int(floor((float(x) - u3DShift) * (256.0 / u3DWide))) + xoff;
        if (src < 0 || src > 255) return 0u;
        uint c = texelFetch(u3D, ivec2(src, line), 0).r;
        if ((c >> 24) == 0u) return 0u;
        return c | 0x40000000u;
    }
    if (mode == 6u) return 0u;
    if (n == 3)
    {
        if (mode == 7u) return 0u;
        if (mode >= 3u) return bgExtended(3, line, u, v, dispCnt, bgcnt);
        if (mode >= 1u) return bgAffine(3, line, u, v, dispCnt, bgcnt);
        return bgText(3, line, u, v, dispCnt, bgcnt);
    }
    if (n == 2)
    {
        if (mode == 7u) return 0u;
        if (mode == 5u) return bgExtended(2, line, u, v, dispCnt, bgcnt);
        if (mode == 4u || mode == 2u) return bgAffine(2, line, u, v, dispCnt, bgcnt);
        return bgText(2, line, u, v, dispCnt, bgcnt);
    }
    return bgText(n, line, u, v, dispCnt, bgcnt);
}

const int kSpriteW[16] = int[16](8, 16, 8, 8, 16, 32, 8, 8, 32, 32, 16, 8, 64, 64, 32, 8);
const int kSpriteH[16] = int[16](8, 8, 16, 8, 16, 8, 32, 8, 32, 16, 32, 8, 64, 32, 64, 8);

// The sprite pixel here (DrawSprites, DrawSprite_Normal, InterleaveSprites): the first opaque one
// in the DS's order (priority, then OAM number); false when none.
bool objPixel(int line, float u, float v, uint dispCnt, out uint pix, out uint prio)
{
    int base = line * 129;
    int count = int(texelFetch(uList, base).r);
    for (int j = 0; j < count; j++)
    {
        int num = int(texelFetch(uList, base + 1 + j).r);
        uint a0 = texelFetch(uOAM, num * 4).r, a1 = texelFetch(uOAM, num * 4 + 1).r, a2 = texelFetch(uOAM, num * 4 + 2).r;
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
        }
        else
        {
            lx = int(floor(lxf));
            ly = int(floor(lyf));
            if ((a1 & 0x1000u) != 0u) lx = w - 1 - lx;
            if ((a1 & 0x2000u) != 0u) ly = h - 1 - ly;
        }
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
        if (c == 0u) continue;
        uint color;
        if (c256) color = (dispCnt & 0x80000000u) != 0u ? pal(16896 + int((a2 >> 12) * 256u + c)) : pal(256 + int(c));
        else color = pal(256 + int(((a2 >> 12) << 4) + c));
        prio = (a2 >> 10) & 3u;
        pix = rgb6(color) | ((((a0 >> 10) & 3u) == 1u ? 0x80u : 0x10u) << 24);
        return true;
    }
    return false;
}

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

uint windowMask(int line, int x, uint dispCnt)
{
    uint winCnt = L(line, 17), act = L(line, 18);
    uint wm = (winCnt >> 16) & 0xFFu;
    if ((dispCnt & 0x4000u) != 0u)
    {
        uint w1 = L(line, 16);
        if (winActive((act >> 8) & 0xFFu, w1 & 0xFFu, (w1 >> 8) & 0xFFu, uint(x))) wm = (winCnt >> 8) & 0xFFu;
    }
    if ((dispCnt & 0x2000u) != 0u)
    {
        uint w0 = L(line, 15);
        if (winActive(act & 0xFFu, w0 & 0xFFu, (w0 >> 8) & 0xFFu, uint(x))) wm = winCnt & 0xFFu;
    }
    return wm;
}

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

void main()
{
    float dsx = gl_FragCoord.x / uScale.x;
    float dsy = 192.0 - gl_FragCoord.y / uScale.y;
    // Where each layer is sampled: the top-left of this sub-pixel, so that at scale 1 it is the DS's
    // own pixel position (the 2D layers' moved by uShift; x is the screen's, for the 3D layer).
    float u = dsx - uShift - 0.5 / uScale.x, v = dsy - 0.5 / uScale.y;
    int line = clamp(int(floor(dsy)), 0, 191);
    int x = clamp(int(floor(dsx)), 0, int(uWide) - 1);
    // (the windows' edges are 8-bit: before the first column, its state goes on; past the last, the
    // one before it, as a window from 0 to 255, the game's whole screen, leaves out column 255; on a
    // wide screen, column 255 too, where that would be a line across the picture)
    int wx = int(floor(dsx - uShift));
    wx = wx < 0 ? 0 : wx > (uWide > 256.0 ? 254 : 255) ? 254 : wx;
    uint dispCnt = L(line, 0);
    uint vcount = L(line, 21) & 0xFFFFu;
    uint dispmode = (dispCnt >> 16) & (uEngine == 1 ? 1u : 3u);
    if (uObjOnly)
    {
        // The sprites alone, on a clear picture (the bottom screen's HUD pieces shown on the top one),
        // with the screen's fade.
        uint spix = 0u, sprio = 0u;
        if (vcount > 192u || (uEngine == 1 && L(line, 22) == 0u) || dispmode != 1u || (dispCnt & 0x1080u) != 0x1000u ||
            !objPixel(line, u, v, dispCnt, spix, sprio)) { oColor = vec4(0.0); return; }
        uint smb = L(line, 20) >> 16, sf = min(smb & 0x1Fu, 16u);
        if ((smb >> 14) == 1u) spix = brightUp(spix, sf, 0u);
        else if ((smb >> 14) == 2u) spix = brightDown(spix, sf, 0xFu);
        uint sr = spix & 0x3Fu, sg = (spix >> 8) & 0x3Fu, sb = (spix >> 16) & 0x3Fu;
        oColor = vec4(float((sr << 2) | (sr >> 4)), float((sg << 2) | (sg >> 4)), float((sb << 2) | (sb >> 4)), 255.0) / 255.0;
        return;
    }
    if (vcount > 192u || (uEngine == 1 && L(line, 22) == 0u)) { oColor = vec4(1.0); return; }
    uint outc;
    if (dispmode == 0u) outc = 0x003F3F3Fu;
    else if ((dispCnt & 0x80u) != 0u) outc = 0xFF3F3F3Fu;
    else
    {
        uint top = rgb6(pal(0)) | 0x20000000u, second = top;
        uint wm = (dispCnt & 0xE000u) != 0u ? windowMask(line, wx, dispCnt) : 0xFFu;
        uint mode = dispCnt & 7u;
        uint cnt01 = L(line, 1), cnt23 = L(line, 2);
        uint bgcnt[4] = uint[4](cnt01 & 0xFFFFu, cnt01 >> 16, cnt23 & 0xFFFFu, cnt23 >> 16);
        uint opix = 0u, oprio = 0u;
        bool hasObj = (dispCnt & 0x1000u) != 0u && objPixel(line, u, v, dispCnt, opix, oprio);
        for (int p = 3; p >= 0; p--)
        {
            for (int n = 3; n >= 0; n--)
            {
                if ((bgcnt[n] & 3u) != uint(p) || (dispCnt & (0x100u << n)) == 0u) continue;
                if ((wm & (1u << n)) == 0u) continue;
                uint px = drawBG(n, mode, line, x, u, v, dispCnt, bgcnt[n]);
                if (px != 0u) { second = top; top = px; }
            }
            if (hasObj && oprio == uint(p) && (wm & 0x10u) != 0u) { second = top; top = opix; }
        }
        uint bl = L(line, 19);
        outc = composite(top, second, wm, bl & 0xFFFFu, (bl >> 16) & 0xFFu, bl >> 24, L(line, 20) & 0xFFu);
    }
    if (dispmode != 0u)
    {
        uint mb = L(line, 20) >> 16;
        uint f = min(mb & 0x1Fu, 16u);
        if ((mb >> 14) == 1u) outc = brightUp(outc, f, 0u);
        else if ((mb >> 14) == 2u) outc = brightDown(outc, f, 0xFu);
    }
    uint r = outc & 0x3Fu, g = (outc >> 8) & 0x3Fu, b = (outc >> 16) & 0x3Fu;
    oColor = vec4(float((r << 2) | (r >> 4)), float((g << 2) | (g >> 4)), float((b << 2) | (b >> 4)), 255.0) / 255.0;
}
)";

// Draws melonDS's own picture (a screen that falls back) scaled up, pixel for pixel (from uLeft
// on: a picture moved to the middle of a wide screen, black beside it).
const char* kBlitFragment = R"(#version 330 core
uniform sampler2D uSoft;
uniform vec2 uScale;
uniform float uLeft;
out vec4 oColor;
void main()
{
    ivec2 p = ivec2(floor((gl_FragCoord.xy - vec2(uLeft, 0.0)) / uScale));
    if (p.x < 0 || p.x > 255) { oColor = vec4(0.0, 0.0, 0.0, 1.0); return; }
    oColor = vec4(texelFetch(uSoft, ivec2(p.x, 191 - p.y), 0).rgb, 1.0);
}
)";

unsigned Compile(const char* vs, const char* fs, std::string& why)
{
    auto stage = [&](GLenum type, const char* src) -> GLuint {
        GLuint s = glCreateShader(type);
        glShaderSource(s, 1, &src, nullptr);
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
    GLuint v = stage(GL_VERTEX_SHADER, vs), f = stage(GL_FRAGMENT_SHADER, fs);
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

void MakeTBO(unsigned& buf, unsigned& tex, GLenum format, size_t bytes)
{
    glGenBuffers(1, &buf);
    glBindBuffer(GL_TEXTURE_BUFFER, buf);
    glBufferData(GL_TEXTURE_BUFFER, (GLsizeiptr)bytes, nullptr, GL_STREAM_DRAW);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_BUFFER, tex);
    glTexBuffer(GL_TEXTURE_BUFFER, format, buf);
}

void Fill(unsigned buf, const void* data, size_t bytes)
{
    glBindBuffer(GL_TEXTURE_BUFFER, buf);
    glBufferData(GL_TEXTURE_BUFFER, (GLsizeiptr)bytes, nullptr, GL_STREAM_DRAW);   // (a fresh store: no wait for the last draw)
    glBufferSubData(GL_TEXTURE_BUFFER, 0, (GLsizeiptr)bytes, data);
}

unsigned BlitProgram = 0;
}

uint64_t SupportedFeatures()
{
    uint64_t f = F_DispOff | F_DispNormal | F_BGText | F_BGAffine | F_BGExtTile | F_BGExtBmp256 | F_BGExtBmpDirect | F_3D |
                 F_Win0 | F_Win1 | F_BlendAlpha | F_BlendUp | F_BlendDown | F_MasterUp | F_MasterDown | F_Capture |
                 F_ForcedBlank | F_BGExtPal | F_OBJExtPal | F_OBJNormal | F_OBJSemi | F_OBJ8bpp | F_OBJ1D | F_OBJ2D |
                 F_OBJAffine | F_OBJDouble |
                 F_BGLineChange | F_EngineOff;
    for (int m = 0; m <= 7; m++)
        if (m != 6) f |= F_Mode0 << m;
    return f;
}

GLRenderer::GLRenderer() = default;

GLRenderer::~GLRenderer()
{
    if (!Program) return;
    glDeleteProgram(Program);
    for (Engine& e : E)
    {
        unsigned bufs[] = {e.bgVram, e.objVram, e.pal, e.oam, e.lines, e.scroll, e.sprList, e.sprPos};
        unsigned texs[] = {e.bgVramTex, e.objVramTex, e.palTex, e.oamTex, e.linesTex, e.scrollTex, e.sprListTex, e.sprPosTex};
        glDeleteBuffers(8, bufs);
        glDeleteTextures(8, texs);
        glDeleteFramebuffers(1, &e.fbo);
    }
    glDeleteBuffers(1, &LevelBuf);
    glDeleteTextures(1, &LevelTex);
    glDeleteTextures(2, ScreenTex);
    glDeleteTextures(2, SoftTex);
    glDeleteTextures(1, &HudTex);
    glDeleteFramebuffers(1, &HudFbo);
    glDeleteTextures(1, &Tex3D);
    glDeleteVertexArrays(1, &Vao);
}

bool GLRenderer::Init(std::string& why)
{
    Program = Compile(kVertex, kFragment, why);
    if (!Program) return false;
    BlitProgram = Compile(kVertex, kBlitFragment, why);
    if (!BlitProgram) return false;
    glGenVertexArrays(1, &Vao);
    for (int n = 0; n < 2; n++)
    {
        Engine& e = E[n];
        e.bgVramMask = n ? 0x1FFFF : 0x7FFFF;
        e.objVramMask = n ? 0x1FFFF : 0x3FFFF;
        MakeTBO(e.bgVram, e.bgVramTex, GL_R8UI, e.bgVramMask + 1);
        MakeTBO(e.objVram, e.objVramTex, GL_R8UI, e.objVramMask + 1);
        MakeTBO(e.pal, e.palTex, GL_R16UI, kPalSize * 2);
        MakeTBO(e.oam, e.oamTex, GL_R16UI, 1024);
        MakeTBO(e.lines, e.linesTex, GL_R32UI, 192 * L_Words * 4);
        MakeTBO(e.scroll, e.scrollTex, GL_R32F, 192 * 8 * 4);
        MakeTBO(e.sprList, e.sprListTex, GL_R16UI, 192 * kListStride * 2);
        MakeTBO(e.sprPos, e.sprPosTex, GL_R32F, 128 * 2 * 4);
        glGenFramebuffers(1, &e.fbo);
    }
    MakeTBO(LevelBuf, LevelTex, GL_R16UI, 1024);
    glGenTextures(2, ScreenTex);
    glGenTextures(2, SoftTex);
    for (int s = 0; s < 2; s++)
    {
        glBindTexture(GL_TEXTURE_2D, SoftTex[s]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, 192, 0, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    glGenTextures(1, &HudTex);
    glGenFramebuffers(1, &HudFbo);
    glGenTextures(1, &Tex3D);
    glBindTexture(GL_TEXTURE_2D, Tex3D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R32UI, 256, 192, 0, GL_RED_INTEGER, GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    // The 3D layer at the screens' size (melonDS's GL 3D renderer, adapted: gl3d.cpp). Without it the
    // 3D layer is melonDS's software picture.
    Hi3D = GL3D::New();
    if (!Hi3D) fprintf(stderr, "gpu: error: the 3D renderer did not start: the 3D layer stays 256x192\n");
    GLint maxTbo = 0;
    glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &maxTbo);
    if (maxTbo < 512 * 1024)
    {
        why = "the graphics driver's texture buffers are too small (" + std::to_string(maxTbo) + " texels)";
        return false;
    }
    return true;
}

void GLRenderer::UploadEngine(int n, const Frame& f)
{
    Engine& e = E[n];
    const EngineState& s = f.engine[n];
    e.screen = (n == 0) == f.engineAOnTop ? 0 : 1;
    e.fallback = (f.features[n] & ~SupportedFeatures()) != 0;
    if (e.fallback) return;

    Fill(e.bgVram, s.bgVram.data(), e.bgVramMask + 1);
    Fill(e.objVram, s.objVram.data(), e.objVramMask + 1);

    std::vector<uint16_t> pal(kPalSize);
    memcpy(pal.data(), s.palette, 1024);
    memcpy(pal.data() + kPalExtBG, s.bgExtPal.data(), 32 * 1024);
    memcpy(pal.data() + kPalExtObj, s.objExtPal.data(), 8 * 1024);
    Fill(e.pal, pal.data(), pal.size() * 2);
    Fill(e.oam, s.oam, 1024);

    std::vector<uint32_t> lines(192 * L_Words, 0);
    for (int y = 0; y < 192; y++)
    {
        const LineState& l = s.lines[y];
        uint32_t* w = &lines[y * L_Words];
        w[L_DispCnt] = l.dispCnt;
        w[L_BGCnt01] = l.bgCnt[0] | ((uint32_t)l.bgCnt[1] << 16);
        w[L_BGCnt23] = l.bgCnt[2] | ((uint32_t)l.bgCnt[3] << 16);
        for (int b = 0; b < 4; b++)
        {
            w[L_BGPos0 + b] = l.bgXPos[b] | ((uint32_t)l.bgYPos[b] << 16);
        }
        w[L_XRef0] = (uint32_t)l.bgXRef[0];
        w[L_YRef0] = (uint32_t)l.bgYRef[0];
        w[L_XRef1] = (uint32_t)l.bgXRef[1];
        w[L_YRef1] = (uint32_t)l.bgYRef[1];
        w[L_AB0] = (uint16_t)l.rotA[0] | ((uint32_t)(uint16_t)l.rotB[0] << 16);
        w[L_CD0] = (uint16_t)l.rotC[0] | ((uint32_t)(uint16_t)l.rotD[0] << 16);
        w[L_AB1] = (uint16_t)l.rotA[1] | ((uint32_t)(uint16_t)l.rotB[1] << 16);
        w[L_CD1] = (uint16_t)l.rotC[1] | ((uint32_t)(uint16_t)l.rotD[1] << 16);
        w[L_Win0] = l.win0[0] | (l.win0[1] << 8) | (l.win0[2] << 16) | ((uint32_t)l.win0[3] << 24);
        w[L_Win1] = l.win1[0] | (l.win1[1] << 8) | (l.win1[2] << 16) | ((uint32_t)l.win1[3] << 24);
        w[L_WinCnt] = l.winCnt[0] | (l.winCnt[1] << 8) | (l.winCnt[2] << 16) | ((uint32_t)l.winCnt[3] << 24);
        w[L_WinAct] = l.win0Active | (l.win1Active << 8);
        w[L_Blend] = l.blendCnt | ((uint32_t)l.eva << 16) | ((uint32_t)l.evb << 24);
        w[L_EVY] = l.evy | ((uint32_t)l.masterBright << 16);
        w[L_VCount] = l.vcount | ((uint32_t)l.x3d << 16);
        w[L_Enabled] = l.enabled;
    }
    Fill(e.lines, lines.data(), lines.size() * 4);
}

namespace
{
// The difference of two 9-bit (BG scroll, sprite X) or 8-bit (sprite Y) positions, the short way.
int Wrap9(int d) { return ((d + 256) & 511) - 256; }
int Wrap8(int d) { return ((d + 128) & 255) - 128; }
const int kSpriteW[16] = {8, 16, 8, 8, 16, 32, 8, 8, 32, 32, 16, 8, 64, 64, 32, 8};
const int kSpriteH[16] = {8, 8, 16, 8, 16, 8, 32, 8, 32, 16, 32, 8, 64, 32, 64, 8};
// How far something may move in one frame and still be drawn between its two positions; anything
// further jumped (a new screen, a teleport, another object in the same slot).
const int kMaxStep = 64, kMaxSpriteStep = 32, kMax3DStep = 48;
// An unpaired 3D polygon takes the motion of the one paired before it only that near (pixels); a
// particle pairs with one alike at most kParticleStep away.
const float kGuessNear = 24.0f, kParticleStep = 8.0f;
// A 3D object at most kSmallObject pixels across is checked as a whole (Pair3D, step 4): one that moved
// further than max(kSmallObjectStep, its size) is not moved between frames, and a pair in it that moved
// more than max(kSmallObjectSlack, a quarter of its size) unlike the rest is undone.
const float kSmallObject = 16.0f, kSmallObjectStep = 4.0f, kSmallObjectSlack = 2.0f;
// One at most kTinyObject pixels across (the little Toads far off in the intro, 2-3 pixels, side by side)
// is drawn where the frame has it: moving it between frames shows nothing, pairing it may be wrong.
const float kTinyObject = 6.0f;
// Polygons up to kObjectPart pixels across count as parts of objects (bigger: a fade, the ground).
const float kObjectPart = 64.0f;
}

namespace
{
// Which sprite of the previous frame each of this one's is (-1: none). The game lists its sprites in the same order every
// frame, but for those that come and go: the two lists are laid side by side so that the most sprites meet their like, the
// same picture before another of the same size and kind (an animation), and nearer ones before those further away.
void PairSprites(const uint16_t* now, const uint16_t* before, int negX, int pairs[128])
{
    struct Seen { int slot, x, y; uint16_t a0, a1, a2; };
    auto visible = [&](const uint16_t* oam, Seen* out) {
        int n = 0;
        for (int i = 0; i < 128; i++)
        {
            const uint16_t a0 = oam[i * 4], a1 = oam[i * 4 + 1];
            if (!(a0 & 0x100) && (a0 & 0x200)) continue;            // hidden
            const int x = a1 & 0x1FF;
            out[n++] = {i, x >= negX ? x - 512 : x, a0 & 0xFF, a0, a1, oam[i * 4 + 2]};
        }
        return n;
    };
    static thread_local Seen a[128], b[128];
    static thread_local float best[129][129];
    static thread_local uint8_t step[129][129];                     // 1: a pair, 2: a new sprite, 3: one that is gone
    const int na = visible(now, a), nb = visible(before, b);
    std::fill(pairs, pairs + 128, -1);
    for (int i = 0; i <= na; i++) best[i][0] = 0, step[i][0] = 2;
    for (int j = 0; j <= nb; j++) best[0][j] = 0, step[0][j] = 3;
    for (int i = 1; i <= na; i++)
        for (int j = 1; j <= nb; j++)
        {
            const Seen &p = a[i - 1], &q = b[j - 1];
            best[i][j] = best[i - 1][j];
            step[i][j] = 2;
            if (best[i][j - 1] > best[i][j]) best[i][j] = best[i][j - 1], step[i][j] = 3;
            if (((p.a0 ^ q.a0) & 0xC300) || ((p.a1 ^ q.a1) & 0xC000)) continue;
            const int dx = std::abs(Wrap9(p.x - q.x)), dy = std::abs(Wrap8(p.y - q.y));
            if (dx > kMaxSpriteStep || dy > kMaxSpriteStep) continue;
            const float score = best[i - 1][j - 1] + (((p.a2 ^ q.a2) & 0xF3FF) == 0 ? 4.0f : 2.0f) - (dx + dy) / 64.0f;
            if (score >= best[i][j]) best[i][j] = score, step[i][j] = 1;
        }
    for (int i = na, j = nb; i > 0 && j > 0;)
        if (step[i][j] == 1) pairs[a[--i].slot] = b[--j].slot;
        else if (step[i][j] == 2) i--;
        else j--;
}
}

// What moves between two frames, at alpha (0: the previous frame, 1: this one): the BGs' scroll
// (each line, each BG: text BGs' position; affine BGs' reference point as an offset) and the
// sprites' positions, with each line's list of the sprites on it in the order the DS lets them win.
void GLRenderer::FillMotion(int n, float alpha)
{
    Engine& e = E[n];
    const EngineState& c = Current->engine[n];
    const bool between = Previous && Previous != Current && alpha < 1.0f && Previous->number + 1 == Current->number;
    const EngineState* p = between ? &Previous->engine[n] : nullptr;
    const float back = 1.0f - alpha;

    std::vector<float> scroll(192 * 8, 0.0f);
    for (int y = 0; y < 192; y++)
    {
        const LineState& l = c.lines[y];
        const uint32_t mode = l.dispCnt & 7;
        for (int b = 0; b < 4; b++)
        {
            const bool affine = (b == 2 && (mode == 2 || mode == 4 || mode == 5)) || (b == 3 && mode >= 1 && mode <= 5);
            float x = affine ? 0.0f : (float)l.bgXPos[b], yy = affine ? 0.0f : (float)l.bgYPos[b];
            if (p)
            {
                const LineState& q = p->lines[y];
                // The same BG on this line in both frames: the mode, the BG's enable and BG0's 3D bit, its control.
                const bool same = ((q.dispCnt ^ l.dispCnt) & (0x7u | 0x8u | (0x100u << b))) == 0 && q.bgCnt[b] == l.bgCnt[b];
                if (same && affine)
                {
                    const int k = b - 2;
                    const long long dx = (long long)l.bgXRef[k] - q.bgXRef[k], dy = (long long)l.bgYRef[k] - q.bgYRef[k];
                    if (std::llabs(dx) <= kMaxStep * 256 && std::llabs(dy) <= kMaxStep * 256)
                    {
                        x = (float)(-dx * back);
                        yy = (float)(-dy * back);
                    }
                }
                else if (same)
                {
                    const int dx = Wrap9((l.bgXPos[b] & 0x1FF) - (q.bgXPos[b] & 0x1FF));
                    const int dy = Wrap9((l.bgYPos[b] & 0x1FF) - (q.bgYPos[b] & 0x1FF));
                    if (std::abs(dx) <= kMaxStep && std::abs(dy) <= kMaxStep)
                    {
                        x -= dx * back;
                        yy -= dy * back;
                    }
                }
            }
            scroll[y * 8 + b * 2] = x;
            scroll[y * 8 + b * 2 + 1] = yy;
        }
    }
    Fill(e.scroll, scroll.data(), scroll.size() * 4);

    const uint16_t* oam = (const uint16_t*)c.oam;
    const uint16_t* poam = p ? (const uint16_t*)p->oam : nullptr;
    std::vector<float> pos(256);
    std::vector<int> order;
    // OAM's 9-bit X: 448-511 is left of the screen (-64..-1), the rest positive, so that a wide
    // view shows sprites past 256 (on the DS's 256 pixels this is the same picture). A picture
    // moved to the middle shows from -shift to the screen's width - shift: what is past its
    // right end counts as left of it.
    const bool wideHere = e.screen == WideScreen();
    const float shift = wideHere ? TopShift : 0.0f;
    const int negX = shift > 0.0f ? (int)std::ceil(TopWide - shift) : 448;
    const float leftEnd = -shift, rightEnd = (wideHere ? TopWide : 256.0f) - shift;
    int pairs[128];
    if (poam) PairSprites(oam, poam, negX, pairs);
    else std::fill(pairs, pairs + 128, -1);
    for (int i = 0; i < 128; i++)
    {
        const uint16_t a0 = oam[i * 4], a1 = oam[i * 4 + 1];
        const int rawX = a1 & 0x1FF, cx = rawX >= negX ? rawX - 512 : rawX, cy = a0 & 0xFF;
        float x = (float)cx, y = (float)cy;
        const bool hidden = !(a0 & 0x100) && (a0 & 0x200);
        if (const int before = hidden ? -1 : pairs[i]; before >= 0)
        {
            const int bx = poam[before * 4 + 1] & 0x1FF;
            x -= Wrap9(cx - (bx >= negX ? bx - 512 : bx)) * back;
            y -= Wrap8(cy - (poam[before * 4] & 0xFF)) * back;
        }
        pos[i * 2] = x;
        pos[i * 2 + 1] = y;
        if (hidden) continue;
        const int mode = (a0 >> 10) & 3;
        if (mode == 2 || mode == 3) continue;           // window and bitmap sprites (the frame falls back)
        order.push_back(i);
    }
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        return ((oam[a * 4 + 2] >> 10) & 3) < ((oam[b * 4 + 2] >> 10) & 3);
    });
    std::vector<uint16_t> list(192 * kListStride, 0);
    for (int i : order)
    {
        const uint16_t a0 = oam[i * 4], a1 = oam[i * 4 + 1];
        const int size = (a0 >> 14) | ((a1 & 0xC000) >> 12);
        const bool twice = (a0 & 0x100) && (a0 & 0x200);   // (an affine sprite's double-size box)
        const int w = kSpriteW[size] << (twice ? 1 : 0), h = kSpriteH[size] << (twice ? 1 : 0);
        const float x = pos[i * 2];
        if (x <= leftEnd - w || x >= rightEnd) continue;
        const int y0 = (int)std::floor(pos[i * 2 + 1]);
        for (int y = 0; y < 192; y++)
        {
            if (((y - y0) & 0xFF) >= h + 1) continue;   // (one line more: a position between two lines)
            uint16_t* l = &list[y * kListStride];
            l[1 + l[0]++] = (uint16_t)i;
        }
    }
    Fill(e.sprList, list.data(), list.size() * 2);
    Fill(e.sprPos, pos.data(), pos.size() * 4);
}

// Pairs each 3D polygon with its counterpart in the previous frame. melonDS numbers the polygons
// the game sends in a frame (culled ones too), and the game sends the same models the same way each
// frame, so the counterpart is the polygon with the same number, shifted by the models that came or
// went before it; texture coordinates and motion confirm it, and a search nearby finds the shift
// anew where they do not. A partner must have the same vertex count, texture and attributes, and
// must not have moved further than kMax3DStep.
void GLRenderer::Pair3D()
{
    Pair3DTable.clear();
    Pairs3D = Unpaired3DCount = 0;
    if (!Previous || Previous == Current || Previous->number + 1 != Current->number) return;
    const Frame3D& c = Current->three;
    const Frame3D& p = Previous->three;
    if (!c.valid || !p.valid) return;
    Pair3DTable.assign(c.Polys.size(), -1);
    Pair3DRot.assign(c.Polys.size(), 0);
    Pair3DMotion.assign(c.Polys.size(), {0.0f, 0.0f});
    // Each polygon's place among all the game sent (culled ones too), and both lists in that order.
    auto ordinal = [](const Frame3D& f, int i) { return f.Submission.size() == f.Polys.size() ? f.Submission[i] : (u32)i; };
    auto byOrdinal = [&](const Frame3D& f) {
        std::vector<int> order(f.Polys.size());
        for (size_t i = 0; i < order.size(); i++) order[i] = (int)i;
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return ordinal(f, a) < ordinal(f, b); });
        return order;
    };
    // What a partner must have the same: vertex count, texture, palette, attributes and kind.
    auto keyOf = [](const Polygon& q) {
        return std::make_pair(((uint64_t)q.TexParam << 32) | (q.Attr & 0x3F00FFF0),
                              ((uint64_t)q.TexPalette << 32) | ((uint64_t)q.NumVertices << 8) | (q.Translucent ? 1 : 0) |
                                  (q.IsShadow ? 2 : 0) | (q.IsShadowMask ? 4 : 0) | (q.WBuffer ? 8 : 0));
    };
    const std::vector<int> oc = byOrdinal(c), op = byOrdinal(p);
    std::vector<u32> pOrd(op.size());
    std::vector<std::pair<uint64_t, uint64_t>> pkey(op.size());
    for (size_t kk = 0; kk < op.size(); kk++)
    {
        pOrd[kk] = ordinal(p, op[kk]);
        pkey[kk] = keyOf(p.Polys[op[kk]]);
    }
    // The texture coordinates as a set (whatever corner the list starts at), with the key: the
    // previous polygons that could be a polygon's partner when its number shifted (step 2 below).
    auto texSet = [](const Frame3D& f, int i) {
        uint64_t sum = 0, mix = 0;
        for (u32 v = 0; v < f.Polys[i].NumVertices && v < 10; v++)
        {
            uint64_t h = ((uint64_t)(uint16_t)f.Verts[(size_t)i * 10 + v].TexCoords[0] << 16) |
                         (uint16_t)f.Verts[(size_t)i * 10 + v].TexCoords[1];
            h *= 0x9E3779B97F4A7C15ull;
            h ^= h >> 29;
            sum += h;
            mix ^= h * 0xBF58476D1CE4E5B9ull;
        }
        return sum ^ (mix << 1);
    };
    auto groupOf = [&](const std::pair<uint64_t, uint64_t>& key, uint64_t tex) {
        return (key.first * 0x94D049BB133111EBull) ^ (key.second * 0x9E3779B97F4A7C15ull) ^ tex;
    };
    std::unordered_map<uint64_t, std::vector<long>> groups;   // previous polygons by group, in number order
    for (size_t kk = 0; kk < op.size(); kk++) groups[groupOf(pkey[kk], texSet(p, op[kk]))].push_back((long)kk);
    std::vector<char> used(op.size(), 0);
    long shift = 0;               // a polygon's place now minus its place last frame (models that came or went before it)
    float predX = 0, predY = 0;   // how the polygon paired last moved (its model, or the camera)
    float predCX = 0, predCY = 0; // and where it is
    std::vector<float> movesX, movesY;   // every pair's motion
    std::vector<int> distant;                // unpaired polygons far from the one paired before them
    auto centroid = [](const Frame3D& f, int i, float& x, float& y) {
        const u32 n = std::min<u32>(f.Polys[i].NumVertices, 10);
        x = y = 0;
        for (u32 v = 0; v < n; v++)
        {
            x += (float)f.Verts[(size_t)i * 10 + v].FinalPosition[0];
            y += (float)f.Verts[(size_t)i * 10 + v].FinalPosition[1];
        }
        if (n) { x /= n; y /= n; }
    };
    auto corner = [](u32 v, int rot, u32 nv) {
        return rot < (int)nv ? (v + rot) % nv : (nv - 1 - v + (rot - nv)) % nv;
    };
    for (int i : oc)
    {
        const Polygon& a = c.Polys[i];
        const auto key = keyOf(a);
        const u32 nv = std::min<u32>(a.NumVertices, 10);
        // How a previous polygon fits: the best start corner and direction of its vertex list (the
        // same polygon can list them from another corner, or reversed when it turns around), with
        // the same texture coordinates first (they are the polygon's own while its model moves),
        // then how far its vertices are from where the last pair's motion predicts (pixels a vertex).
        auto fit = [&](long kk, int& rotOut, float& devOut, bool& sameOut) {
            if (used[kk] || pkey[kk] != key) return false;
            const int k = op[kk];
            bool any = false;
            for (u32 rot = 0; rot < nv * 2; rot++)
            {
                bool same = true, near = true;
                float dev = 0;
                for (u32 v = 0; v < nv; v++)
                {
                    const Vertex& va = c.Verts[(size_t)i * 10 + v];
                    const Vertex& vb = p.Verts[(size_t)k * 10 + corner(v, rot, nv)];
                    if (va.TexCoords[0] != vb.TexCoords[0] || va.TexCoords[1] != vb.TexCoords[1]) same = false;
                    const float dx = (float)(va.FinalPosition[0] - vb.FinalPosition[0]);
                    const float dy = (float)(va.FinalPosition[1] - vb.FinalPosition[1]);
                    if (std::fabs(dx) > kMax3DStep || std::fabs(dy) > kMax3DStep) { near = false; break; }
                    dev += std::fabs(dx - predX) + std::fabs(dy - predY);
                }
                if (!near) continue;
                dev = nv ? dev / nv : 0.0f;
                if (rot != 0 && rot != nv) dev += 0.5f;   // (another start corner only when it fits better)
                if (!any || (same && !sameOut) || (same == sameOut && dev < devOut))
                {
                    any = true;
                    rotOut = (int)rot;
                    devOut = dev;
                    sameOut = same;
                }
            }
            return any;
        };
        // 1. The polygon with the same number (shifted by the models that came or went before it,
        // then unshifted): the same one, when its texture coordinates are the same and it moved
        // within kSameMove pixels of how its neighbor did (another copy of the same model, such as
        // the next coin, is further), or (texture coordinates that change, as on scrolling water)
        // when it moved just so. The previous frame may have culled it: then it has no partner.
        constexpr float kSameMove = 12.0f, kSameMoveOtherTexels = 3.0f;
        const long here = (long)ordinal(c, i);
        auto findOrdinal = [&](long o) {
            const long at = (long)(std::lower_bound(pOrd.begin(), pOrd.end(), (u32)std::max(0L, o)) - pOrd.begin());
            return at < (long)op.size() && (long)pOrd[at] == o ? at : -1L;
        };
        long best = -1;
        int bestRot = 0;
        for (long o : {here - shift, here})
        {
            const long kk = findOrdinal(o);
            int rot = 0;
            float dev = 0;
            bool same = false;
            if (kk >= 0 && fit(kk, rot, dev, same) && (same ? dev <= kSameMove : dev <= kSameMoveOtherTexels))
            {
                best = kk;
                bestRot = rot;
                break;
            }
            if (shift == 0) break;
        }
        // 2. Otherwise models came or went before it: the nearest number with the same texture
        // coordinates that moved like that sets the shift anew.
        if (best < 0)
        {
            auto g = groups.find(groupOf(key, texSet(c, i)));
            if (g != groups.end())
            {
                // Outward from the expected number, nearest first, up to kMaxShift numbers away.
                constexpr long kMaxShift = 1024;
                const std::vector<long>& list = g->second;
                const long want = here - shift;
                const long mid = (long)(std::lower_bound(list.begin(), list.end(), want,
                                                         [&](long kk, long o) { return (long)pOrd[kk] < o; }) - list.begin());
                long bestDistance = kMaxShift + 1;
                float bestDev = 1e30f;
                for (long lo = mid - 1, hi = mid; lo >= 0 || hi < (long)list.size();)
                {
                    const long dLo = lo >= 0 ? want - (long)pOrd[list[lo]] : 1L << 30;
                    const long dHi = hi < (long)list.size() ? (long)pOrd[list[hi]] - want : 1L << 30;
                    const bool takeLo = dLo <= dHi;
                    const long distance = std::labs(takeLo ? dLo : dHi);
                    if (distance > bestDistance) break;
                    const long kk = takeLo ? list[lo--] : list[hi++];
                    int rot = 0;
                    float dev = 0;
                    bool same = false;
                    if (!fit(kk, rot, dev, same) || !same || dev > kSameMove) continue;
                    if (distance < bestDistance || dev < bestDev)
                    {
                        bestDistance = distance;
                        bestDev = dev;
                        best = kk;
                        bestRot = rot;
                    }
                }
            }
        }
        if (best >= 0)
        {
            used[best] = 1;
            const int k = op[best];
            Pair3DTable[i] = k;
            Pair3DRot[i] = bestRot;
            shift = (long)ordinal(c, i) - (long)pOrd[best];
            Pairs3D++;
            // This pair's motion predicts the next polygon's.
            float sx = 0, sy = 0;
            for (u32 v = 0; v < nv; v++)
            {
                const Vertex& va = c.Verts[(size_t)i * 10 + v];
                const Vertex& vb = p.Verts[(size_t)k * 10 + corner(v, bestRot, nv)];
                sx += (float)(va.FinalPosition[0] - vb.FinalPosition[0]);
                sy += (float)(va.FinalPosition[1] - vb.FinalPosition[1]);
            }
            if (nv) { predX = sx / nv; predY = sy / nv; }
            centroid(c, i, predCX, predCY);
            movesX.push_back(predX);
            movesY.push_back(predY);
        }
        else
        {
            // No partner: it moves as the polygon paired before it did (its model, mostly), when
            // that one is near; else as most of the scene did (the camera; below): a guess from
            // another object, a character's, sent puffs of smoke flying between frames.
            float x, y;
            centroid(c, i, x, y);
            const bool nearby = std::fabs(x - predCX) <= kGuessNear && std::fabs(y - predCY) <= kGuessNear;
            Pair3DMotion[i] = {predX, predY};
            if (!nearby) distant.push_back(i);
            Unpaired3DCount++;
        }
    }
    if (!distant.empty())
    {
        // (the median of the pairs' motions: the camera's, when it moves; nothing when it does not)
        float mx = 0, my = 0;
        if (!movesX.empty())
        {
            const size_t h = movesX.size() / 2;
            std::nth_element(movesX.begin(), movesX.begin() + h, movesX.end());
            std::nth_element(movesY.begin(), movesY.begin() + h, movesY.end());
            mx = movesX[h];
            my = movesY[h];
        }
        for (int i : distant) Pair3DMotion[i] = {mx, my};
    }

    // 3. Particles: polygons still without a partner, sharing no corner with a paired one (puffs of
    // smoke, sparkles), that the game draws each with a polygon number of its own, given anew each
    // frame (and fading): the nearest unused previous polygon alike but for that number, a few
    // pixels away at most, nearest pairs first.
    auto cornerKey = [](const Vertex& v) {
        return ((uint64_t)(uint32_t)v.HiresPosition[0] << 32) | (uint32_t)v.HiresPosition[1];
    };
    if (Unpaired3DCount)
    {
    std::unordered_set<uint64_t> pairedCorners;
    for (size_t i = 0; i < c.Polys.size(); i++)
        if (Pair3DTable[i] >= 0)
            for (u32 v = 0; v < c.Polys[i].NumVertices && v < 10; v++) pairedCorners.insert(cornerKey(c.Verts[i * 10 + v]));
    auto looseKey = [&](const Polygon& q) {
        auto k = keyOf(q);
        return (k.first & ~(uint64_t)0x3F000000) * 0x9E3779B97F4A7C15ull ^ k.second;
    };
    std::unordered_map<uint64_t, std::vector<long>> spare;   // unused previous polygons by loose key
    for (size_t kk = 0; kk < op.size(); kk++)
        if (!used[kk]) spare[looseKey(p.Polys[op[kk]])].push_back((long)kk);
    struct Candidate { float d; int i; long kk; };
    std::vector<Candidate> candidates;
    for (int i = 0; i < (int)c.Polys.size(); i++)
    {
        if (Pair3DTable[i] >= 0) continue;
        bool shares = false;
        for (u32 v = 0; v < c.Polys[i].NumVertices && v < 10 && !shares; v++)
            shares = pairedCorners.count(cornerKey(c.Verts[(size_t)i * 10 + v])) != 0;
        if (shares) continue;
        auto s = spare.find(looseKey(c.Polys[i]));
        if (s == spare.end()) continue;
        float x, y;
        centroid(c, i, x, y);
        for (long kk : s->second)
        {
            float px, py;
            centroid(p, op[kk], px, py);
            const float d = std::hypot(x - px, y - py);
            if (d <= kParticleStep) candidates.push_back({d, i, kk});
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.d < b.d; });
    for (const Candidate& cd : candidates)
    {
        if (Pair3DTable[cd.i] >= 0 || used[cd.kk]) continue;
        const int k = op[cd.kk];
        const u32 nv = std::min<u32>(c.Polys[cd.i].NumVertices, 10);
        // (the start corner and direction that put the corners nearest theirs)
        int bestRot = 0;
        float bestD = 1e30f;
        for (u32 rot = 0; rot < nv * 2; rot++)
        {
            float d = 0;
            for (u32 v = 0; v < nv; v++)
            {
                const Vertex& va = c.Verts[(size_t)cd.i * 10 + v];
                const Vertex& vb = p.Verts[(size_t)k * 10 + corner(v, rot, nv)];
                d += std::fabs((float)(va.FinalPosition[0] - vb.FinalPosition[0])) +
                     std::fabs((float)(va.FinalPosition[1] - vb.FinalPosition[1]));
            }
            if (d < bestD) { bestD = d; bestRot = (int)rot; }
        }
        used[cd.kk] = 1;
        Pair3DTable[cd.i] = k;
        Pair3DRot[cd.i] = bestRot;
        Pairs3D++;
        Unpaired3DCount--;
    }
    }

    // 4. Small objects (a few pixels across: the little Toads far off in the intro, many alike side
    // by side): their polygons, tiny and alike, can pair with the same ones of the object next to
    // it, and the unpaired ones between would then stretch from one object to the other. An object
    // is the polygons whose boxes touch (a model's pieces need not share corners); a pair that moved
    // unlike the rest of its object is undone (its corners then follow the others), and an object
    // that as a whole moved further than its own size (taken for its neighbor) is not moved between
    // the frames at all.
    {
        const int n = (int)c.Polys.size();
        std::vector<int> parent(n);
        for (int i = 0; i < n; i++) parent[i] = i;
        auto find = [&](int i) {
            while (parent[i] != i) i = parent[i] = parent[parent[i]];
            return i;
        };
        struct Box { int32_t x0, y0, x1, y1; int poly; };
        std::vector<Box> boxes;
        boxes.reserve(n);
        for (int i = 0; i < n; i++)
        {
            Box b{INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN, i};
            for (u32 v = 0; v < c.Polys[i].NumVertices && v < 10; v++)
            {
                const Vertex& vt = c.Verts[(size_t)i * 10 + v];
                b.x0 = std::min(b.x0, vt.FinalPosition[0]);
                b.x1 = std::max(b.x1, vt.FinalPosition[0]);
                b.y0 = std::min(b.y0, vt.FinalPosition[1]);
                b.y1 = std::max(b.y1, vt.FinalPosition[1]);
            }
            // (a model's bigger polygons keep its small details with it; the biggest, a fade over the
            // screen, the ground, would join everything into one)
            if (b.x0 <= b.x1 && std::max(b.x1 - b.x0, b.y1 - b.y0) <= (int32_t)kObjectPart) boxes.push_back(b);
        }
        std::sort(boxes.begin(), boxes.end(), [](const Box& a, const Box& b) { return a.x0 < b.x0; });
        std::vector<int> active;
        for (int k = 0; k < (int)boxes.size(); k++)
        {
            const Box& b = boxes[k];
            size_t keep = 0;
            for (size_t j = 0; j < active.size(); j++)
            {
                const Box& a = boxes[active[j]];
                if (a.x1 + 1 < b.x0) continue;
                active[keep++] = active[j];
                if (a.y0 <= b.y1 + 1 && b.y0 <= a.y1 + 1)
                {
                    const int ra = find(a.poly), rb = find(b.poly);
                    if (ra != rb) parent[ra] = rb;
                }
            }
            active.resize(keep);
            active.push_back(k);
        }
        struct Object { int32_t x0 = INT32_MAX, y0 = INT32_MAX, x1 = INT32_MIN, y1 = INT32_MIN; std::vector<int> polys; };
        std::unordered_map<int, Object> objects;
        for (const Box& b : boxes)
        {
            Object& o = objects[find(b.poly)];
            o.polys.push_back(b.poly);
            o.x0 = std::min(o.x0, b.x0);
            o.x1 = std::max(o.x1, b.x1);
            o.y0 = std::min(o.y0, b.y0);
            o.y1 = std::max(o.y1, b.y1);
        }
        auto motionOf = [&](int i, float& mx, float& my) {
            float cx, cy, px, py;
            centroid(c, i, cx, cy);
            centroid(p, Pair3DTable[i], px, py);
            mx = cx - px;
            my = cy - py;
        };
        auto unpair = [&](int i, float mx, float my) {
            if (Pair3DTable[i] >= 0)
            {
                Pair3DTable[i] = -1;
                Pairs3D--;
                Unpaired3DCount++;
            }
            Pair3DMotion[i] = {mx, my};
        };
        for (auto& [root, o] : objects)
        {
            const float size = (float)std::max(o.x1 - o.x0, o.y1 - o.y0);
            if (size > kSmallObject) continue;
            if (size <= kTinyObject)
            {
                for (int i : o.polys) unpair(i, 0.0f, 0.0f);
                continue;
            }
            std::vector<float> xs, ys;
            for (int i : o.polys)
                if (Pair3DTable[i] >= 0)
                {
                    float mx, my;
                    motionOf(i, mx, my);
                    xs.push_back(mx);
                    ys.push_back(my);
                }
            if (xs.empty()) continue;
            const size_t h = xs.size() / 2;
            std::vector<float> sx = xs, sy = ys;
            std::nth_element(sx.begin(), sx.begin() + h, sx.end());
            std::nth_element(sy.begin(), sy.begin() + h, sy.end());
            const float mx = sx[h], my = sy[h];
            if (std::max(std::fabs(mx), std::fabs(my)) > std::max(kSmallObjectStep, size))
            {
                for (int i : o.polys) unpair(i, 0.0f, 0.0f);
                continue;
            }
            const float tolerance = std::max(kSmallObjectSlack, size / 4.0f);
            size_t k = 0;
            for (int i : o.polys)
            {
                if (Pair3DTable[i] < 0)
                {
                    Pair3DMotion[i] = {mx, my};
                    continue;
                }
                const float dx = xs[k], dy = ys[k];
                k++;
                if (std::fabs(dx - mx) > tolerance || std::fabs(dy - my) > tolerance) unpair(i, mx, my);
            }
        }
    }
}

// A level's terrain (Frame::level) into LevelBuf, and where the BG's own coordinates are in the level:
// its reference point is the camera's place, or short of it by a multiple of 512 (the map's size).
void GLRenderer::UploadLevel(const Frame& f)
{
    const LevelLayer& l = f.level;
    LevelBG = -1;
    if (l.bg < 2 || l.bg > 3 || l.chunks.empty() || l.entries.empty()) return;
    const LineState& top = f.engine[0].lines[0];
    const int k = l.bg - 2;
    auto snap = [](int32_t d) { return (int32_t)std::lround(d / 512.0) * 512; };
    LevelOriginX = snap(l.cameraX - (top.bgXRef[k] >> 8));
    LevelOriginY = snap(l.cameraY - (top.bgYRef[k] >> 8));
    LevelLoop = l.loopMask;
    LevelChunkCount = (unsigned)(l.chunks.size() / 256);
    LevelTileCount = (unsigned)(l.entries.size() / 4);
    LevelEntries = 512 + (unsigned)l.chunks.size();
    LevelStaging.resize(LevelEntries + l.entries.size());
    for (int i = 0; i < 512; i++) LevelStaging[i] = l.chunkTable[i];
    std::copy(l.chunks.begin(), l.chunks.end(), LevelStaging.begin() + 512);
    std::copy(l.entries.begin(), l.entries.end(), LevelStaging.begin() + LevelEntries);
    Fill(LevelBuf, LevelStaging.data(), LevelStaging.size() * 2);
    LevelBG = l.bg;
}

void GLRenderer::Upload(const Frame& prev, const Frame& cur)
{
    Previous = &prev;
    Current = &cur;
    TopWide = std::max(256.0f, cur.topWidth);
    TopShift = std::clamp(cur.topShift, 0.0f, (TopWide - 256.0f) / 2.0f);
    // Each screen's edges in melonDS's picture (the same as this renderer's at 1x): 16 columns of one
    // color on every line (FillBar).
    for (int s = 0; s < 2; s++)
    {
        const std::vector<u32>& pic = cur.soft[s];
        bool left = pic.size() >= 256 * 192, right = left;
        for (int y = 0; y < 192 && (left || right); y++)
        {
            const u32* row = pic.data() + y * 256;
            for (int x = 1; x < 16; x++)
            {
                left = left && row[x] == row[0];
                right = right && row[255 - x] == row[255];
            }
        }
        EdgeUniform[s][0] = left;
        EdgeUniform[s][1] = right;
    }
    for (int n = 0; n < 2; n++) UploadEngine(n, cur);
    UploadLevel(cur);
    glBindTexture(GL_TEXTURE_2D, Tex3D);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 192, GL_RED_INTEGER, GL_UNSIGNED_INT, cur.layer3D.data());
    for (int s = 0; s < 2; s++)
    {
        glBindTexture(GL_TEXTURE_2D, SoftTex[s]);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 192, GL_BGRA, GL_UNSIGNED_BYTE, cur.soft[s].data());
    }
    Pair3D();
    Hold3D();
    Fit3D();
}

// Hold3D: the previous scene's terrain tiles (an axis-aligned quad of one 16x16-texel tile of a
// texture, opaque) with no partner in this scene, unless a tile of this scene now covers their
// place or many left at once (a new area, not a smashed pipe). Only in a level (Frame::level).
void GLRenderer::Hold3D()
{
    Held3DPolys.clear();
    Held3DVerts.clear();
    if (!Hold3DOn || !Pairs3D || !Previous || !Current || Current->level.bg < 0) return;
    const Frame3D& c = Current->three;
    const Frame3D& p = Previous->three;
    if (Pair3DTable.size() != c.Polys.size()) return;
    struct Box { float x0, y0, x1, y1; };
    auto tile = [](const Frame3D& f, size_t i, Box& b) {
        const Polygon& q = f.Polys[i];
        if (q.NumVertices != 4 || q.Translucent || q.Degenerate || q.IsShadow || q.IsShadowMask ||
            !(q.TexParam & 0x1C000000))
            return false;
        const Vertex* v = &f.Verts[i * 10];
        int32_t x0 = v[0].FinalPosition[0], x1 = x0, y0 = v[0].FinalPosition[1], y1 = y0;
        int32_t s0 = v[0].TexCoords[0], s1 = s0, t0 = v[0].TexCoords[1], t1 = t0;
        for (int k = 1; k < 4; k++)
        {
            x0 = std::min(x0, v[k].FinalPosition[0]); x1 = std::max(x1, v[k].FinalPosition[0]);
            y0 = std::min(y0, v[k].FinalPosition[1]); y1 = std::max(y1, v[k].FinalPosition[1]);
            s0 = std::min<int32_t>(s0, v[k].TexCoords[0]); s1 = std::max<int32_t>(s1, v[k].TexCoords[0]);
            t0 = std::min<int32_t>(t0, v[k].TexCoords[1]); t1 = std::max<int32_t>(t1, v[k].TexCoords[1]);
        }
        if (x1 <= x0 || y1 <= y0 || s1 - s0 != 256 || t1 - t0 != 256) return false;
        for (int k = 0; k < 4; k++)
        {
            const bool cornerX = v[k].FinalPosition[0] == x0 || v[k].FinalPosition[0] == x1;
            const bool cornerY = v[k].FinalPosition[1] == y0 || v[k].FinalPosition[1] == y1;
            if (!cornerX || !cornerY) return false;
        }
        b = {(float)x0, (float)y0, (float)x1, (float)y1};
        return true;
    };
    // How the terrain moved: engine A's BG2 (the level's terrain) reference point, the game's camera.
    const LineState& lp = Previous->engine[0].lines[0];
    const LineState& lc = Current->engine[0].lines[0];
    auto wrap = [](int32_t d) { return ((d % 512) + 512 + 256) % 512 - 256; };
    const float gw = std::max(256.0f, Current->gameWidth);
    const float dx = (float)wrap((lp.bgXRef[0] >> 8) - (lc.bgXRef[0] >> 8)) * 256.0f / gw;
    const float dy = (float)wrap((lp.bgYRef[0] >> 8) - (lc.bgYRef[0] >> 8));
    if (std::fabs(dx) > 32.0f || std::fabs(dy) > 32.0f) return;
    std::vector<char> used(p.Polys.size(), 0);
    for (int k : Pair3DTable)
        if (k >= 0) used[(size_t)k] = 1;
    std::vector<Box> now;
    for (size_t i = 0; i < c.Polys.size(); i++)
    {
        Box b;
        if (tile(c, i, b)) now.push_back(b);
    }
    std::vector<size_t> gone;
    for (size_t k = 0; k < p.Polys.size(); k++)
    {
        Box b;
        if (used[k] || !tile(p, k, b)) continue;
        b = {b.x0 + dx, b.y0 + dy, b.x1 + dx, b.y1 + dy};
        if (b.x1 <= 0.0f || b.x0 >= 256.0f || b.y1 <= 0.0f || b.y0 >= 192.0f) continue;
        bool covered = false;
        for (const Box& o : now)
        {
            const float w = std::min(b.x1, o.x1) - std::max(b.x0, o.x0), h = std::min(b.y1, o.y1) - std::max(b.y0, o.y0);
            if (w > 0.0f && h > 0.0f && w * h * 2.0f > (b.x1 - b.x0) * (b.y1 - b.y0)) { covered = true; break; }
        }
        if (!covered) gone.push_back(k);
    }
    if (gone.empty() || gone.size() > 64) return;
    Held3DX = dx;
    Held3DY = dy;
    for (size_t k : gone)
    {
        Held3DPolys.push_back(p.Polys[k]);
        Held3DVerts.insert(Held3DVerts.end(), p.Verts.begin() + (ptrdiff_t)k * 10, p.Verts.begin() + (ptrdiff_t)k * 10 + 10);
    }
    if (++Held3DEvents <= 3 || Hold3DLogAll)
    {
        const Vertex& v = p.Verts[gone[0] * 10];
        fprintf(stderr, "render: %zu 3D terrain tiles the game stopped drawing a frame before what replaces them drawn one frame "
                "longer (the first at %d, %d in the 3D layer), the game's frame %llu%s\n",
                gone.size(), v.FinalPosition[0], v.FinalPosition[1], (unsigned long long)Current->number,
                Held3DEvents == 3 && !Hold3DLogAll ? " (not logged again)" : "");
    }
}

// The scene with the held terrain tiles (Hold3D) among its opaque polygons, alpha of the way from
// where they were to where the terrain is now.
const Frame3D& GLRenderer::WithHeld3D(const Frame3D& scene, float alpha)
{
    const size_t n = Held3DPolys.size();
    if (!n || scene.Polys.size() + n > GL3D::MaxPolygons) return scene;
    WithHeld.CopyGeometry(scene);
    size_t at = 0;
    while (at < WithHeld.Polys.size() && !WithHeld.Polys[at].Translucent) at++;
    WithHeld.Polys.insert(WithHeld.Polys.begin() + (ptrdiff_t)at, Held3DPolys.begin(), Held3DPolys.end());
    WithHeld.Verts.insert(WithHeld.Verts.begin() + (ptrdiff_t)at * 10, Held3DVerts.begin(), Held3DVerts.end());
    if (WithHeld.Submission.size() + n == WithHeld.Polys.size())
        WithHeld.Submission.insert(WithHeld.Submission.begin() + (ptrdiff_t)at, n, 0xFFFFFFFFu);
    const float hx = Held3DX * alpha, hy = Held3DY * alpha;
    for (size_t i = 0; i < n; i++)
        for (int k = 0; k < 4; k++)
        {
            Vertex& v = WithHeld.Verts[(at + i) * 10 + k];
            v.FinalPosition[0] += (int32_t)std::lround(hx);
            v.FinalPosition[1] += (int32_t)std::lround(hy);
            v.HiresPosition[0] += (int32_t)std::lround(hx * 16.0f);
            v.HiresPosition[1] += (int32_t)std::lround(hy * 16.0f);
        }
    WithHeld.RenderNumPolygons = (u32)WithHeld.Polys.size();
    WithHeld.Relink();
    return WithHeld;
}

// The game drew this 3D for a 256-pixel screen, seen wider here (the title screen's camera made
// wider, screen/widescreen.cpp): what lay outside those 256 pixels was never meant to be seen (in the
// new game's intro, the other brother waiting off screen and props for later). The polygons are
// grouped into objects (boxes that touch), and an object is drawn only if some of it is inside the
// old screen, then all of it (a character half out of the old screen shows whole). A polygon across
// the whole old screen (a fade over it) is not an object: it is stretched across the wide screen.
void GLRenderer::Fit3D()
{
    Fit3DFate.clear();
    Fit3DHidden = Fit3DStretched = 0;
    if (!Current || TopShift <= 0.0f || Current->gameWidth <= 256.5f || !Current->three.valid)
    {
        Fit3DTracks.clear();
        return;
    }
    const Frame3D& c = Current->three;
    const float gw = Current->gameWidth, side = (gw - 256.0f) / 2.0f;
    Fit3DX0 = (int32_t)std::lround(side * 256.0f / gw * 16.0f);
    Fit3DX1 = (int32_t)std::lround((256.0f + side) * 256.0f / gw * 16.0f);
    const int32_t touch = 16;   // (a pixel)
    struct Box { int32_t x0, y0, x1, y1; int poly; };
    std::vector<Box> boxes;
    Fit3DFate.assign(c.Polys.size(), Fit_Keep);
    for (size_t i = 0; i < c.Polys.size(); i++)
    {
        const Polygon& p = c.Polys[i];
        const u32 nv = std::min<u32>(p.NumVertices, 10);
        if (p.Degenerate || !nv) continue;
        Box b{INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN, (int)i};
        for (u32 v = 0; v < nv; v++)
        {
            const Vertex& vt = c.Verts[i * 10 + v];
            b.x0 = std::min(b.x0, vt.HiresPosition[0]);
            b.x1 = std::max(b.x1, vt.HiresPosition[0]);
            b.y0 = std::min(b.y0, vt.HiresPosition[1]);
            b.y1 = std::max(b.y1, vt.HiresPosition[1]);
        }
        if (b.x0 <= Fit3DX0 + touch && b.x1 >= Fit3DX1 - touch)
        {
            Fit3DFate[i] = Fit_Stretch;
            Fit3DStretched++;
            continue;
        }
        boxes.push_back(b);
    }
    // Objects: boxes that touch, found sweeping across x.
    std::vector<int> parent(boxes.size());
    for (size_t k = 0; k < boxes.size(); k++) parent[k] = (int)k;
    auto find = [&](int k) {
        while (parent[k] != k) k = parent[k] = parent[parent[k]];
        return k;
    };
    std::sort(boxes.begin(), boxes.end(), [](const Box& a, const Box& b) { return a.x0 < b.x0; });
    std::vector<int> active;
    for (int k = 0; k < (int)boxes.size(); k++)
    {
        const Box& b = boxes[k];
        size_t keep = 0;
        for (size_t j = 0; j < active.size(); j++)
        {
            const Box& a = boxes[active[j]];
            if (a.x1 + touch < b.x0) continue;   // (passed: no later box reaches it)
            active[keep++] = active[j];
            if (a.y0 <= b.y1 + touch && b.y0 <= a.y1 + touch)
            {
                const int ra = find(active[j]), rb = find(k);
                if (ra != rb) parent[ra] = rb;
            }
        }
        active.resize(keep);
        active.push_back(k);
    }
    std::vector<int32_t> lo(boxes.size(), INT32_MAX), hi(boxes.size(), INT32_MIN);
    for (int k = 0; k < (int)boxes.size(); k++)
    {
        const int r = find(k);
        lo[r] = std::min(lo[r], boxes[k].x0);
        hi[r] = std::max(hi[r], boxes[k].x1);
    }
    // Which parts are hidden: those outside the DS's 256 pixels that stand still there. The intro
    // keeps characters waiting just off the DS's screen the whole time (Luigi at x -64, a green
    // shell at x 336), in sight on a 21:9 screen; one walking in or out is drawn all the way (the
    // game's own stops and exits are moved beyond the wide screen: screen/widescreen.cpp).
    // Parts: polygons that touch and have the same texture (so two characters side by side stay
    // two), followed from the frame before by texture and place. A part that stayed within kStill
    // of where it was last seen moving (in x: the screen shakes when lightning strikes; measured at
    // its middle, or at its far edge while the 3D layer's edge cuts it off) for more than 30 frames
    // stands (Peach walks in at a third of a pixel a frame); a new one takes the state of a part of
    // its texture nearby in the frame before (one breaking off a walking character walks), or
    // stands if there is none until it moves. (Fit3DHideOn: every object out there hidden, as
    // before; tests.)
    auto texKey = [&](int poly) {
        const Polygon& p = c.Polys[poly];
        return ((uint64_t)p.TexParam << 32) ^ ((uint64_t)p.TexPalette << 4) ^ (uint64_t)(p.Attr & 0x3F0000F0u);
    };
    std::vector<int> part(boxes.size());
    for (size_t k = 0; k < boxes.size(); k++) part[k] = (int)k;
    auto findPart = [&](int k) {
        while (part[k] != k) k = part[k] = part[part[k]];
        return k;
    };
    {
        std::vector<int> act;
        for (int k = 0; k < (int)boxes.size(); k++)
        {
            const Box& b = boxes[k];
            size_t keep = 0;
            for (size_t j = 0; j < act.size(); j++)
            {
                const Box& a = boxes[act[j]];
                if (a.x1 + touch < b.x0) continue;
                act[keep++] = act[j];
                if (a.y0 <= b.y1 + touch && b.y0 <= a.y1 + touch && texKey(a.poly) == texKey(b.poly))
                {
                    const int ra = findPart(act[j]), rb = findPart(k);
                    if (ra != rb) part[ra] = rb;
                }
            }
            act.resize(keep);
            act.push_back(k);
        }
    }
    std::vector<int32_t> plo(boxes.size(), INT32_MAX), phi(boxes.size(), INT32_MIN);
    std::vector<int32_t> ptop(boxes.size(), INT32_MAX), pbot(boxes.size(), INT32_MIN);
    for (int k = 0; k < (int)boxes.size(); k++)
    {
        const int r = findPart(k);
        plo[r] = std::min(plo[r], boxes[k].x0);
        phi[r] = std::max(phi[r], boxes[k].x1);
        ptop[r] = std::min(ptop[r], boxes[k].y0);
        pbot[r] = std::max(pbot[r], boxes[k].y1);
    }
    const int32_t kStill = (int32_t)std::lround(3.0f * 256.0f / gw * 16.0f);    // (3 screen pixels)
    const int32_t kCut = 16, kCutRight = 256 * 16 - 16;                         // (the 3D layer's edges)
    const int32_t kReach = (int32_t)std::lround(12.0f * 256.0f / gw * 16.0f);   // (how far a part is followed)
    const int32_t kReachY = 24 * 16;
    std::vector<Fit3DTrack> tracks;
    std::vector<bool> used(Fit3DTracks.size(), false);
    std::vector<char> standing(boxes.size(), 0);
    for (int k = 0; k < (int)boxes.size(); k++)
    {
        if (findPart(k) != k) continue;
        const uint64_t key = texKey(boxes[k].poly);
        const int32_t cx = plo[k] <= kCut ? phi[k] : phi[k] >= kCutRight ? plo[k] : (plo[k] + phi[k]) / 2;
        const int32_t cy = (ptop[k] + pbot[k]) / 2;
        int best = -1, near = -1;
        int64_t bestD = INT64_MAX, nearD = INT64_MAX;
        for (size_t t = 0; t < Fit3DTracks.size(); t++)
        {
            const Fit3DTrack& q = Fit3DTracks[t];
            if (q.key != key || std::abs(cx - q.x) > kReach || std::abs(cy - q.y) > kReachY) continue;
            const int64_t dx = cx - q.x, dy = cy - q.y, d = dx * dx + dy * dy;
            if (!used[t] && d < bestD) { bestD = d; best = (int)t; }
            if (d < nearD) { nearD = d; near = (int)t; }
        }
        Fit3DTrack n{key, cx, cy, cx, 0, true};   // (new, nothing like it before: stands until it moves)
        if (best >= 0 || near >= 0)
        {
            const Fit3DTrack& q = Fit3DTracks[best >= 0 ? best : near];
            if (best >= 0) used[best] = true;
            if (std::abs(cx - q.ax) > kStill) n.standing = false;   // (moved: its place from here on)
            else
            {
                n.ax = q.ax;
                n.stillFrames = q.stillFrames + 1;
                n.standing = q.standing || n.stillFrames > 30;
            }
        }
        tracks.push_back(n);
        standing[k] = n.standing;
    }
    Fit3DTracks.swap(tracks);
    for (int k = 0; k < (int)boxes.size(); k++)
    {
        const Box& b = boxes[k];
        const int r = find(k), pr = findPart(k);
        const bool outsidePart = phi[pr] <= Fit3DX0 || plo[pr] >= Fit3DX1;
        const bool hide = Fit3DHideOn ? !(hi[r] > Fit3DX0 && lo[r] < Fit3DX1) : outsidePart && standing[pr];
        if (!hide) continue;
        Fit3DFate[b.poly] = Fit_Hide;
        Fit3DHidden++;
    }
}

void GLRenderer::ApplyFit3D(Frame3D& scene) const
{
    if (Fit3DFate.size() != scene.Polys.size()) return;
    for (size_t i = 0; i < scene.Polys.size(); i++)
    {
        if (Fit3DFate[i] == Fit_Hide) scene.Polys[i].Degenerate = true;
        else if (Fit3DFate[i] == Fit_Stretch)
            for (u32 v = 0; v < scene.Polys[i].NumVertices && v < 10; v++)
            {
                Vertex& vt = scene.Verts[i * 10 + v];
                if (vt.HiresPosition[0] <= Fit3DX0 + 16) { vt.HiresPosition[0] = 0; vt.FinalPosition[0] = 0; }
                else if (vt.HiresPosition[0] >= Fit3DX1 - 16) { vt.HiresPosition[0] = 256 * 16; vt.FinalPosition[0] = 256; }
            }
    }
}

void GLRenderer::Draw(float scale, float alpha)
{
    alpha = std::clamp(alpha, 0.0f, 1.0f);
    for (int n = 0; n < 2; n++)
        if (Current && !E[n].fallback) FillMotion(n, alpha);
    const int h = std::max(1, (int)std::lround(192.0f * scale));
    float wide[2];   // each engine's width in DS pixels (the top screen's may be wide)
    int ew[2];
    for (int n = 0; n < 2; n++)
    {
        wide[n] = E[n].screen == WideScreen() ? TopWide : 256.0f;
        ew[n] = std::max(1, (int)std::lround(wide[n] * scale));
        if (ew[n] == CurW[n] && h == CurH) continue;
        glBindTexture(GL_TEXTURE_2D, ScreenTex[n]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, ew[n], h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, E[n].fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ScreenTex[n], 0);
        CurW[n] = ew[n];
    }
    CurH = h;
    // The 3D scene first, at the screens' size; it leaves its own GL state behind.
    const bool hi3d = High3D && Hi3D && Current && Current->three.valid && !E[0].fallback;
    if (hi3d)
    {
        // (engine A's 3D: the game squeezed its camera's width into 256 pixels; drawn at that width)
        Hi3D->SetScale(scale * std::max(256.0f, Current->gameWidth) / 256.0f, h / 192.0f);
        if (alpha < 1.0f && Pairs3D && Pair3DTable.size() == Current->three.Polys.size())
        {
            // The scene with each paired polygon's vertices between their two positions.
            const Frame3D& c = Current->three;
            const Frame3D& p = Previous->three;
            Interp3D.CopyGeometry(c);
            auto lerp = [&](int32_t a, int32_t b) { return (int32_t)std::lround(a + (b - a) * alpha); };
            for (size_t i = 0; i < c.Polys.size(); i++)
            {
                const int k = Pair3DTable[i];
                if (k < 0) continue;
                Polygon& poly = Interp3D.Polys[i];
                const Polygon& pp = p.Polys[k];
                const u32 nv = std::min<u32>(poly.NumVertices, 10);
                const int rot = Pair3DRot[i];
                for (u32 v = 0; v < nv; v++)
                {
                    // (the partner's vertex in the same corner: its list may start elsewhere)
                    const u32 w = rot < (int)nv ? (v + rot) % nv : (nv - 1 - v + (rot - nv)) % nv;
                    Vertex& dst = Interp3D.Verts[i * 10 + v];
                    const Vertex& a = p.Verts[(size_t)k * 10 + w];
                    for (int d = 0; d < 2; d++)
                    {
                        dst.FinalPosition[d] = lerp(a.FinalPosition[d], dst.FinalPosition[d]);
                        dst.HiresPosition[d] = lerp(a.HiresPosition[d], dst.HiresPosition[d]);
                    }
                    poly.FinalZ[v] = lerp(pp.FinalZ[w], poly.FinalZ[v]);
                    poly.FinalW[v] = lerp(pp.FinalW[w], poly.FinalW[v]);
                }
            }
            // A polygon with no partner (it just turned toward the camera) mostly shares edges with
            // paired ones: its vertices where a paired polygon has one take that vertex's place
            // between the frames, and its other vertices move as those did, so the model does not
            // crack open around it. One that shares none moves back along the motion guessed for it.
            if (Unpaired3DCount)
            {
                struct Moved { int32_t hx, hy, fx, fy, z, w; };
                std::unordered_map<uint64_t, Moved> moved;
                auto key = [](const Vertex& v) {
                    return ((uint64_t)(uint32_t)v.HiresPosition[0] << 32) | (uint32_t)v.HiresPosition[1];
                };
                for (size_t i = 0; i < c.Polys.size(); i++)
                {
                    if (Pair3DTable[i] < 0) continue;
                    const Polygon& poly = Interp3D.Polys[i];
                    for (u32 v = 0; v < poly.NumVertices && v < 10; v++)
                    {
                        const Vertex& now = c.Verts[i * 10 + v];
                        const Vertex& mid = Interp3D.Verts[i * 10 + v];
                        moved.emplace(key(now), Moved{mid.HiresPosition[0], mid.HiresPosition[1], mid.FinalPosition[0],
                                                      mid.FinalPosition[1], poly.FinalZ[v], poly.FinalW[v]});
                    }
                }
                for (size_t i = 0; i < c.Polys.size(); i++)
                {
                    if (Pair3DTable[i] >= 0) continue;
                    Polygon& poly = Interp3D.Polys[i];
                    const u32 nv = std::min<u32>(poly.NumVertices, 10);
                    bool found[10] = {};
                    int shared = 0;
                    double hx = 0, hy = 0;   // the shared vertices' mean move (1/16 pixels)
                    for (u32 v = 0; v < nv; v++)
                    {
                        const Vertex& now = c.Verts[i * 10 + v];
                        auto it = moved.find(key(now));
                        if (it == moved.end()) continue;
                        Vertex& dst = Interp3D.Verts[i * 10 + v];
                        hx += it->second.hx - now.HiresPosition[0];
                        hy += it->second.hy - now.HiresPosition[1];
                        dst.HiresPosition[0] = it->second.hx;
                        dst.HiresPosition[1] = it->second.hy;
                        dst.FinalPosition[0] = it->second.fx;
                        dst.FinalPosition[1] = it->second.fy;
                        poly.FinalZ[v] = it->second.z;
                        poly.FinalW[v] = it->second.w;
                        found[v] = true;
                        shared++;
                    }
                    if (shared) { hx /= shared; hy /= shared; }
                    else
                    {
                        const float back = 1.0f - alpha;
                        hx = -Pair3DMotion[i].first * back * 16.0f;
                        hy = -Pair3DMotion[i].second * back * 16.0f;
                    }
                    if (hx == 0 && hy == 0) continue;
                    for (u32 v = 0; v < nv; v++)
                    {
                        if (found[v]) continue;
                        Vertex& dst = Interp3D.Verts[i * 10 + v];
                        dst.HiresPosition[0] += (int32_t)std::lround(hx);
                        dst.HiresPosition[1] += (int32_t)std::lround(hy);
                        dst.FinalPosition[0] += (int32_t)std::lround(hx / 16.0);
                        dst.FinalPosition[1] += (int32_t)std::lround(hy / 16.0);
                    }
                }
            }
            // A vertex on the screen's edge in this frame is where the DS clipped its polygon: it
            // stays on that edge, so a polygon cut there still reaches it (moved with the rest, a
            // scrolling view would open a gap along the edge).
            for (size_t i = 0; i < c.Polys.size(); i++)
                for (u32 v = 0; v < c.Polys[i].NumVertices && v < 10; v++)
                {
                    const Vertex& now = c.Verts[i * 10 + v];
                    Vertex& dst = Interp3D.Verts[i * 10 + v];
                    const int32_t hx = now.HiresPosition[0], hy = now.HiresPosition[1];
                    if (hx <= 8 || hx >= 256 * 16 - 8)
                    {
                        dst.HiresPosition[0] = hx;
                        dst.FinalPosition[0] = now.FinalPosition[0];
                    }
                    if (hy <= 8 || hy >= 192 * 16 - 8)
                    {
                        dst.HiresPosition[1] = hy;
                        dst.FinalPosition[1] = now.FinalPosition[1];
                    }
                }
            ApplyFit3D(Interp3D);
            Hi3D->Render(WithHeld3D(Interp3D, alpha), c);
        }
        else if (!Fit3DFate.empty() && (Fit3DHidden || Fit3DStretched))
        {
            Fitted.CopyGeometry(Current->three);
            ApplyFit3D(Fitted);
            Hi3D->Render(Fitted, Current->three);
        }
        else Hi3D->Render(WithHeld3D(Current->three, 1.0f), Current->three);
    }
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_TRUE);
    glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBindVertexArray(Vao);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    // (pass 2: the bottom screen's sprites alone, into HudTex, when wanted)
    const int hudEngine = E[0].screen == 1 ? 0 : 1;
    HudReady = false;
    for (int pass = 0; pass < 3; pass++)
    {
        const bool hud = pass == 2;
        if (hud && (!HudWanted || E[hudEngine].fallback || !Current)) break;
        const int n = hud ? hudEngine : pass;
        Engine& e = E[n];
        const int w = ew[n];
        glViewport(0, 0, w, h);
        // (The engine's texture is the target; Screen() maps screens to engines.)
        if (hud)
        {
            if (HudW != w || HudH != h)
            {
                glBindTexture(GL_TEXTURE_2D, HudTex);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                glBindFramebuffer(GL_FRAMEBUFFER, HudFbo);
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, HudTex, 0);
                HudW = w;
                HudH = h;
            }
            glBindFramebuffer(GL_FRAMEBUFFER, HudFbo);
            // (the screen's lower half only: the pieces shown are there; GL counts rows from the bottom)
            glEnable(GL_SCISSOR_TEST);
            glScissor(0, 0, w, h / 2 + 1);
        }
        else glBindFramebuffer(GL_FRAMEBUFFER, e.fbo);
        if (!hud) FallbackScreen[e.screen] = e.fallback;
        if (e.fallback)
        {
            glUseProgram(BlitProgram);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, SoftTex[e.screen]);
            glUniform1i(glGetUniformLocation(BlitProgram, "uSoft"), 0);
            const bool moved = e.screen == WideScreen() && TopShift > 0.0f;
            const float sxs = moved ? w / wide[n] : w / 256.0f;
            glUniform2f(glGetUniformLocation(BlitProgram, "uScale"), sxs, h / 192.0f);
            glUniform1f(glGetUniformLocation(BlitProgram, "uLeft"), moved ? TopShift * sxs : 0.0f);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            continue;
        }
        glUseProgram(Program);
        const struct { const char* name; GLenum target; unsigned tex; } binds[] = {
            {"uBG", GL_TEXTURE_BUFFER, e.bgVramTex}, {"uOBJ", GL_TEXTURE_BUFFER, e.objVramTex},
            {"uPal", GL_TEXTURE_BUFFER, e.palTex}, {"uOAM", GL_TEXTURE_BUFFER, e.oamTex},
            {"uLines", GL_TEXTURE_BUFFER, e.linesTex}, {"uList", GL_TEXTURE_BUFFER, e.sprListTex},
            {"uScroll", GL_TEXTURE_BUFFER, e.scrollTex}, {"uSprPos", GL_TEXTURE_BUFFER, e.sprPosTex},
            {"u3D", GL_TEXTURE_2D, Tex3D}, {"u3DHi", GL_TEXTURE_2D, hi3d ? Hi3D->OutputTexture() : 0u},
            {"uLevel", GL_TEXTURE_BUFFER, LevelTex}};
        for (int i = 0; i < (int)(sizeof binds / sizeof *binds); i++)
        {
            glActiveTexture(GL_TEXTURE0 + i);
            glBindTexture(binds[i].target, binds[i].tex);
            glUniform1i(glGetUniformLocation(Program, binds[i].name), i);
        }
        glUniform1i(glGetUniformLocation(Program, "uEngine"), n);
        glUniform2f(glGetUniformLocation(Program, "uScale"), w / wide[n], h / 192.0f);
        glUniform1f(glGetUniformLocation(Program, "uWide"), wide[n]);
        const float wide3D = std::max(256.0f, Current ? Current->gameWidth : 256.0f);
        glUniform1f(glGetUniformLocation(Program, "u3DWide"), wide3D);
        glUniform1i(glGetUniformLocation(Program, "uLevelBG"), LevelBG);
        glUniform2i(glGetUniformLocation(Program, "uLevelOrigin"), LevelOriginX, LevelOriginY);
        glUniform1i(glGetUniformLocation(Program, "uLevelLoop"), LevelLoop);
        glUniform1i(glGetUniformLocation(Program, "uLevelEntries"), (int)LevelEntries);
        glUniform1ui(glGetUniformLocation(Program, "uLevelChunkCount"), LevelChunkCount);
        glUniform1ui(glGetUniformLocation(Program, "uLevelTileCount"), LevelTileCount);
        // (a moved 2D picture: the 3D layer centered on it)
        const float shift = E[n].screen == WideScreen() ? TopShift : 0.0f;
        glUniform1f(glGetUniformLocation(Program, "uShift"), shift);
        glUniform1f(glGetUniformLocation(Program, "u3DShift"), shift > 0.0f ? shift - (wide3D - 256.0f) / 2.0f : 0.0f);
        glUniform1ui(glGetUniformLocation(Program, "uBGMask"), e.bgVramMask);
        glUniform1ui(glGetUniformLocation(Program, "uOBJMask"), e.objVramMask);
        glUniform1i(glGetUniformLocation(Program, "uHi3D"), hi3d ? 1 : 0);
        glUniform2f(glGetUniformLocation(Program, "u3DScale"), hi3d ? Hi3D->Width() / 256.0f : 1.0f,
                    hi3d ? Hi3D->Height() / 192.0f : 1.0f);
        glUniform1i(glGetUniformLocation(Program, "uObjOnly"), hud ? 1 : 0);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        if (hud)
        {
            glDisable(GL_SCISSOR_TEST);
            HudReady = true;
        }
    }
    glActiveTexture(GL_TEXTURE0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    // Screen() gives the texture of the engine on each screen.
    unsigned byEngine[2] = {ScreenTex[0], ScreenTex[1]};
    ScreenByScreen[E[0].screen] = byEngine[0];
    ScreenByScreen[E[1].screen] = byEngine[1];
}

void GLRenderer::Read(int screen, std::vector<uint32_t>& bgra)
{
    const int engine = E[0].screen == screen ? 0 : 1;
    const int w = CurW[engine], h = CurH;
    std::vector<uint8_t> rgba((size_t)w * h * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, E[engine].fbo);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    bgra.resize((size_t)w * h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
        {
            const uint8_t* p = &rgba[((size_t)(h - 1 - y) * w + x) * 4];
            bgra[(size_t)y * w + x] = 0xFF000000u | ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
        }
}

void GLRenderer::DumpPairs(const std::string& path) const
{
    if (!Current || !Previous) return;
    FILE* f = fopen(path.c_str(), "w");
    if (!f) return;
    const Frame3D& c = Current->three;
    const Frame3D& p = Previous->three;
    auto verts = [&](const Frame3D& fr, size_t i) {
        std::string out;
        char buf[64];
        for (u32 v = 0; v < fr.Polys[i].NumVertices && v < 10; v++)
        {
            const Vertex& x = fr.Verts[i * 10 + v];
            snprintf(buf, sizeof buf, " (%d,%d t%d,%d)", x.FinalPosition[0], x.FinalPosition[1], x.TexCoords[0], x.TexCoords[1]);
            out += buf;
        }
        return out;
    };
    for (size_t i = 0; i < c.Polys.size(); i++)
    {
        const int k = i < Pair3DTable.size() ? Pair3DTable[i] : -1;
        fprintf(f, "cur %zu ord %u tex %08X attr %08X n %u:%s", i, i < c.Submission.size() ? c.Submission[i] : 0u,
                c.Polys[i].TexParam, c.Polys[i].Attr, c.Polys[i].NumVertices, verts(c, i).c_str());
        if (k >= 0)
            fprintf(f, " | prev %d ord %u rot %d:%s\n", k, (size_t)k < p.Submission.size() ? p.Submission[k] : 0u,
                    i < Pair3DRot.size() ? Pair3DRot[i] : 0, verts(p, (size_t)k).c_str());
        else
            fprintf(f, " | none\n");
    }
    for (size_t k = 0; k < p.Polys.size(); k++)
        fprintf(f, "old %zu ord %u tex %08X attr %08X n %u:%s\n", k, k < p.Submission.size() ? p.Submission[k] : 0u,
                p.Polys[k].TexParam, p.Polys[k].Attr, p.Polys[k].NumVertices, verts(p, k).c_str());
    fclose(f);
}
}
