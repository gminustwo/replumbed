// The program's own renderer for the DS picture (gl_renderer.h).
//
// The shader follows melonDS's software 2D renderer (GPU2D_Soft.cpp, GPU2D.cpp; GPL-3.0-or-later)
// rule for rule: the layer order (priority 3 to 0, BG3 to BG0, then sprites), the two topmost
// pixels and their color effects, windows, master brightness and the conversion to 8-bit color,
// each pixel's value computed the same way. It samples each layer at a position instead of
// walking a scanline, so it can draw at any scale: at scale 1 the positions are the DS's own.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "gl_renderer.h"
#include "gles.h"
#include "PC/Link.hpp"
#include "PC/Values.hpp"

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
// Per-line registers in the shader's buffer (uLines), 32 words a line: engine A's 192 lines, then engine B's.
enum
{
    L_DispCnt = 0, L_BGCnt01 = 1, L_BGCnt23 = 2, L_BGPos0 = 3, L_XRef0 = 7, L_YRef0 = 8, L_XRef1 = 9, L_YRef1 = 10,
    L_AB0 = 11, L_CD0 = 12, L_AB1 = 13, L_CD1 = 14, L_Win0 = 15, L_Win1 = 16, L_WinCnt = 17, L_WinAct = 18,
    L_Blend = 19, L_EVY = 20, L_VCount = 21, L_Enabled = 22, L_Words = 32
};
// The palette buffer (uPal): standard BG 0-255, standard OBJ 256-511, BG extended 512-16895, OBJ extended 16896-20991.
const int kPalStdObj = 256, kPalExtBG = 512, kPalExtObj = 512 + 16384, kPalSize = 512 + 16384 + 4096;
// The sprites that can be in each cell of a screen (UploadSprites): kCellRows rows of cells of 32x8 pixels.
const int kCellRows = 24, kCellWide = 32;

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

// The HUD's pieces that aren't of a screen (HudPiece), two triangles each. (With kScreenWindows between the first lines and the rest.)
const char* kHudVertex = R"(#version 330 core
uniform samplerBuffer uItems;
uniform vec2 uTopScale, uTarget;
uniform int uFirst;
flat out int vItem;
out vec2 vAt;                   // in it, in the target's pixels
void main()
{
    vItem = (uFirst + gl_VertexID / 6) * 5;
    int k = gl_VertexID % 6;
    vec2 corner = vec2(k == 1 || k == 2 || k == 4 ? 1.0 : 0.0, k == 2 || k == 4 || k == 5 ? 1.0 : 0.0);
    vec4 to = texelFetch(uItems, vItem) * uTopScale.xyxy;
    vAt = corner * to.zw + (corner * 2.0 - 1.0);        // (a pixel more, for smooth edges)
    vec2 at = (to.xy + vAt) / uTarget;
    gl_Position = vec4(at.x * 2.0 - 1.0, 1.0 - at.y * 2.0, 0.0, 1.0);
}
)";
const char* kHudFragmentTop = R"(#version 330 core
uniform usamplerBuffer uLines;
out vec4 oColor;
)";
const char* kHudFragment = R"(
uniform samplerBuffer uItems;
uniform sampler2D uSheet;
flat in int vItem;
in vec2 vAt;
void main()
{
    int line = clamp(int(192.0 - gl_FragCoord.y / uTopScale.y), 0, 191), x = clamp(int(gl_FragCoord.x / uTopScale.x), 0, uTopWide > 256.0 ? 254 : 255);
    #define T(i) texelFetch(uLines, uTopLines + line * 32 + (i)).r
    uint dispCnt = T(0);
    if ((dispCnt & 0xE000u) != 0u && (windowMask(dispCnt, T(17), T(18), T(15), T(16), x) & 0x10u) == 0u) discard;
    vec2 size = texelFetch(uItems, vItem).zw * uTopScale;
    vec4 color = texelFetch(uItems, vItem + 2), edge = texelFetch(uItems, vItem + 3), how = texelFetch(uItems, vItem + 4);
    float opacity = color.a, border = how.z * uTopScale.y;
    vec4 c;
    if (how.x < 1.5)
    {
        vec4 from = texelFetch(uItems, vItem + 1);
        c = texture(uSheet, (from.xy + vAt / size * from.zw) / vec2(textureSize(uSheet, 0)));
        if (any(lessThan(vAt, vec2(0.0))) || any(greaterThan(vAt, size))) c = vec4(0.0);
        if (how.z > 0.5) c.rgb = c.a * Recolor(c.rgb / max(c.a, 0.001), int(how.z + 0.5));
        c.rgb = mix(c.rgb, vec3(c.a), edge.a);
    }
    else if (how.x > 3.5)
    {
        // A bubble: clear in its middle, its edge in the player's color and those of soap, and two lights on it.
        vec2 q = (vAt - size / 2.0) / (min(size.x, size.y) / 2.0);
        float r = length(q), px = 2.0 / min(size.x, size.y), inside = clamp((1.0 - r) / px + 0.5, 0.0, 1.0), rim = smoothstep(0.62, 0.99, r);
        float turn = atan(q.y, q.x) + how.y;
        vec3 soap = 0.5 + 0.5 * cos(vec3(0.0, 2.1, 4.2) + turn * 2.0 + r * 7.0);
        c = vec4(mix(color.rgb, soap, 0.35), 0.10 + 0.62 * rim * rim);
        c.rgb = mix(c.rgb, vec3(1.0), smoothstep(0.93, 0.99, r) * 0.55);
        float light = 1.0 - smoothstep(0.75, 1.0, length((q - vec2(-0.42, -0.5)) * mat2(3.2, 2.6, -1.9, 4.4)));
        light = max(light, 0.6 * (1.0 - smoothstep(0.7, 1.0, length((q - vec2(0.5, 0.55)) * 9.0))));
        c = mix(c, vec4(1.0), light * 0.9);
        c.rgb *= c.a;
        c *= inside;
    }
    else
    {
        // How far outside this is.
        float d;
        if (how.x < 2.5)
        {
            float r = min(how.y * uTopScale.y, min(size.x, size.y) / 2.0);
            vec2 q = abs(vAt - size / 2.0) - size / 2.0 + r;
            d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
        }
        else
        {
            vec2 side = normalize(vec2(size.y, size.x / 2.0));
            float y = edge.a > 0.5 ? size.y - vAt.y : vAt.y;
            d = max(-y, dot(vec2(abs(vAt.x - size.x / 2.0) - size.x / 2.0, y), side));
        }
        c = vec4(mix(edge.rgb, color.rgb, border > 0.0 ? clamp(0.5 - d - border, 0.0, 1.0) : 1.0), 1.0);
        float rim = how.w * uTopScale.y;
        if (rim > 0.0) c.rgb = mix(texelFetch(uItems, vItem + 1).rgb, c.rgb, clamp(0.5 - d - rim, 0.0, 1.0));
        c *= clamp(0.5 - d, 0.0, 1.0);
    }
    c *= opacity;
    uint bl = T(19) & 0xFFFFu, how2 = (bl >> 6) & 3u;
    if ((bl & 0x10u) != 0u && how2 >= 2u)       // (the sprites are made lighter or darker)
    {
        float ev = float(min(T(20) & 0xFFu, 16u)) / 16.0;
        c.rgb = how2 == 2u ? mix(c.rgb, vec3(c.a), ev) : c.rgb * (1.0 - ev);
    }
    uint mb = T(20) >> 16;
    float f = float(min(mb & 0x1Fu, 16u)) / 16.0;
    if ((mb >> 14) == 1u) c.rgb = mix(c.rgb, vec3(c.a), f);
    else if ((mb >> 14) == 2u) c.rgb *= 1.0 - f;
    oColor = c;
}
)";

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

// The same for what is not always as much. The buffer's size stays as it was made, and when there is more than that, a larger one takes
// its place, with a texture of its own: Intel's driver for the HD Graphics 4000 goes on reading only as much as there was in it when
// the texture was made (issue #11: levels without their ground).
void FillUpTo(unsigned& buf, unsigned& tex, size_t& room, GLenum format, const void* data, size_t bytes)
{
    if (bytes > room)
    {
        glDeleteTextures(1, &tex);
        glDeleteBuffers(1, &buf);
        room = std::max(bytes, room * 2);
        glActiveTexture(GL_TEXTURE0);
        MakeTBO(buf, tex, format, room);
    }
    glBindBuffer(GL_TEXTURE_BUFFER, buf);
    glBufferData(GL_TEXTURE_BUFFER, (GLsizeiptr)room, nullptr, GL_STREAM_DRAW);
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

GLRenderer::GLRenderer()
{
    for (Models& m : Others) m.SetBelow({&Players[0], &Players[1], &Players[2], &Players[3]});
    SetPlayers({});
}

GLRenderer::~GLRenderer()
{
    if (!Vao) return;
    glDeleteProgram(HudProgram);
    glDeleteBuffers(1, &HudItems);
    glDeleteTextures(1, &HudItemsTex);
    for (Engine& e : E)
    {
        unsigned bufs[] = {e.bgVram, e.objVram, e.pal, e.oam, e.sprList, e.sprPos, e.hudList};
        unsigned texs[] = {e.bgVramTex, e.objVramTex, e.palTex, e.oamTex, e.sprListTex, e.sprPosTex, e.hudListTex};
        glDeleteBuffers(7, bufs);
        glDeleteTextures(7, texs);
        glDeleteFramebuffers(1, &e.fbo);
        for (Half& to : Halves[&e - E])
            if (to.fbo) glDeleteFramebuffers(1, &to.fbo), glDeleteTextures(1, &to.tex);
    }
    glDeleteBuffers(1, &LinesBuf);
    glDeleteTextures(1, &LinesTex);
    glDeleteBuffers(1, &LevelBuf);
    glDeleteTextures(1, &LevelTex);
    glDeleteTextures(2, ScreenTex);
    glDeleteTextures(2, SoftTex);
    glDeleteTextures(1, &Tex3D);
    glDeleteVertexArrays(1, &Vao);
}

bool GLRenderer::Init(std::string& why)
{
    // (whether the graphics driver takes them at all: the level's one)
    ScreenLook level;
    level.kind[0] = ScreenLook::High3D, level.kind[1] = level.kind[3] = ScreenLook::Text256, level.kind[2] = ScreenLook::LevelX;
    level.priority[1] = 2, level.priority[2] = 1, level.priority[3] = 3;
    level.sprites = level.windows = level.blending = true;
    if (!Programs.For(level, why)) return false;
    BlitProgram = CompileProgram(kScreenVertex, kBlitFragment, why);
    if (!BlitProgram) return false;
    HudProgram = CompileProgram(kHudVertex, (std::string(kHudFragmentTop) + kScreenWindows + kRecolor).c_str(), why, kHudFragment);
    if (!HudProgram) return false;
    MakeTBO(HudItems, HudItemsTex, GL_RGBA32F, HudItemsRoom);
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
        MakeTBO(e.sprList, e.sprListTex, GL_R16UI, e.sprListRoom);
        MakeTBO(e.sprPos, e.sprPosTex, GL_R32F, 128 * 4 * 4);
        MakeTBO(e.hudList, e.hudListTex, GL_R16UI, e.hudListRoom);
        glGenFramebuffers(1, &e.fbo);
    }
    MakeTBO(LinesBuf, LinesTex, GL_R32UI, sizeof Lines);
    MakeTBO(LevelBuf, LevelTex, GL_R16UI, LevelRoom);
    glGenTextures(2, ScreenTex);
    glGenTextures(2, SoftTex);
    for (int s = 0; s < 2; s++)
    {
        glBindTexture(GL_TEXTURE_2D, SoftTex[s]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, 192, 0, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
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
    if (maxTbo < 512 * 1024 && !gles::Active())
    {
        why = "the graphics driver's texture buffers are too small (" + std::to_string(maxTbo) + " texels)";
        return false;
    }
    return true;
}

bool GLRenderer::PrepareHd(std::string& why)
{
    ScreenLook level;
    level.hd = level.pack = level.sprites = level.blending = true;
    level.kind[0] = ScreenLook::High3D, level.kind[1] = ScreenLook::Behind, level.kind[2] = ScreenLook::LevelX;
    level.priority[1] = 3, level.priority[2] = 1;
    HdReady = HdReady || Programs.For(level, why);
    return HdReady;
}

bool GLRenderer::SetHd(bool on, std::string& why)
{
    if (on && !PrepareHd(why)) return false;
    HdOn = on;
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

    static_assert(sizeof Lines == 2 * 192 * L_Words * 4);
    for (int y = 0; y < 192; y++)
    {
        const LineState& l = s.lines[y];
        uint32_t* w = &Lines[n][y * L_Words];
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
}

namespace
{
// The difference of two 9-bit (BG scroll, sprite X) or 8-bit (sprite Y) positions, the short way.
int Wrap9(int d) { return ((d + 256) & 511) - 256; }
int Wrap8(int d) { return ((d + 128) & 255) - 128; }

bool StoredItemSprite(uint32_t owner, uint16_t attr2)
{
    if (owner == (PC_OWNER_HUD | PC_HUD_MAP_ITEM)) return true;
    // StagePictures and BattlePictures share the item tag with the empty
    // label and frame. Only the five power-ups use OBJ palettes 9 to 13.
    const int palette = attr2 >> 12;
    return owner == (PC_OWNER_HUD | PC_HUD_ITEM) && palette >= 9 && palette <= 13;
}

const int kSpriteW[16] = {8, 16, 8, 8, 16, 32, 8, 8, 32, 32, 16, 8, 64, 64, 32, 8};
const int kSpriteH[16] = {8, 8, 16, 8, 16, 8, 32, 8, 32, 16, 32, 8, 64, 32, 64, 8};
// How far something may move in one frame and still be drawn between its two positions; anything
// further jumped (a new screen, a teleport).
const int kMaxStep = 64, kMaxSpriteStep = 32;
}

namespace
{
// How well two pictures of the same kind go together that are so far apart. A list whose first one goes (scores, a trail, debris)
// moves up: the others are then where they were, one place further on in it, and not where the one before them was.
float PairScore(float distance, bool same) { return std::max(0.05f, 1.0f - distance / 24.0f) + (same ? 0.5f : 0.0f); }

// Which picture of the frame before each one is, by its owner and number: the owner's pictures in the order it draws them.
using PictureMap = std::unordered_map<uint64_t, const game::SpriteOwner*>;
uint64_t PictureKey(const game::SpriteOwner& o) { return (uint64_t)o.owner << 32 | o.picture; }

void PairPictures(const EngineState& nowState, const EngineState& beforeState, PictureMap& out)
{
    struct Picture { const game::SpriteOwner* o; uint32_t look; };
    using Lists = std::unordered_map<uint32_t, std::vector<Picture>>;
    auto list = [](const EngineState& s, Lists& lists) {
        const uint16_t* oam = (const uint16_t*)s.oam;
        std::unordered_map<uint64_t, bool> seen;
        for (int i = 0; i < 128; i++)
        {
            const game::SpriteOwner& o = s.owners[i];
            if (!o.owner || !seen.emplace(PictureKey(o), true).second) continue;
            lists[o.owner].push_back({&o, (uint32_t)(oam[i * 4 + 2] & 0xF3FF) | (uint32_t)(oam[i * 4] >> 14) << 16 | (uint32_t)(oam[i * 4 + 1] >> 14) << 18});
        }
        for (auto& [owner, l] : lists)
            std::sort(l.begin(), l.end(), [](const Picture& a, const Picture& b) { return a.o->picture < b.o->picture; });
    };
    Lists now, before;
    list(nowState, now);
    list(beforeState, before);
    std::vector<float> best;
    std::vector<uint8_t> step;                                      // 1: a pair, 2: a new picture, 3: one that is gone
    for (const auto& [owner, a] : now)
    {
        const auto old = before.find(owner);
        if (old == before.end()) continue;
        const std::vector<Picture>& b = old->second;
        const size_t n = a.size(), m = b.size(), w = m + 1;
        best.assign((n + 1) * w, 0.0f);
        step.assign((n + 1) * w, 0);
        for (size_t i = n; i-- > 0;)
            for (size_t j = m; j-- > 0;)
            {
                float score = best[(i + 1) * w + j];
                uint8_t s = 2;
                if (best[i * w + j + 1] > score) score = best[i * w + j + 1], s = 3;
                const int dx = std::abs(a[i].o->x - b[j].o->x), dy = std::abs(a[i].o->y - b[j].o->y);
                if (dx <= kMaxSpriteStep && dy <= kMaxSpriteStep)
                {
                    const float pair = best[(i + 1) * w + j + 1] + PairScore((float)std::hypot(dx, dy), a[i].look == b[j].look);
                    if (pair >= score) score = pair, s = 1;
                }
                best[i * w + j] = score;
                step[i * w + j] = s;
            }
        for (size_t i = 0, j = 0; i < n && j < m;)
            if (step[i * w + j] == 1) out[PictureKey(*a[i++].o)] = b[j++].o;
            else if (step[i * w + j] == 2) i++;
            else j++;
    }
}

// For the few sprites that nobody told their owner of (EngineState::owners).
// Which sprite of the previous frame each of this one's is (-1: none). The game lists its sprites in the same order every
// frame, but for those that come and go: the two lists are laid side by side so that the most sprites meet their like, the
// same picture before another of the same size and kind (an animation), and nearer ones before those further away.
void PairSprites(const EngineState& nowState, const EngineState& beforeState, int negX, int pairs[128])
{
    const uint16_t *now = (const uint16_t*)nowState.oam, *before = (const uint16_t*)beforeState.oam;
    struct Seen { int slot, x, y; uint16_t a0, a1, a2; };
    auto visible = [&](const uint16_t* oam, const game::SpriteOwner* owners, Seen* out) {
        int n = 0;
        for (int i = 0; i < 128; i++)
        {
            const uint16_t a0 = oam[i * 4], a1 = oam[i * 4 + 1];
            if (owners[i].owner || (!(a0 & 0x100) && (a0 & 0x200))) continue;       // (its owner knows, or hidden)
            const int x = a1 & 0x1FF;
            out[n++] = {i, x >= negX ? x - 512 : x, a0 & 0xFF, a0, a1, oam[i * 4 + 2]};
        }
        return n;
    };
    static thread_local Seen a[128], b[128];
    static thread_local float best[129][129];
    static thread_local uint8_t step[129][129];                     // 1: a pair, 2: a new sprite, 3: one that is gone
    const int na = visible(now, nowState.owners, a), nb = visible(before, beforeState.owners, b);
    std::fill(pairs, pairs + 128, -1);
    if (!na || !nb) return;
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
            const float score = best[i - 1][j - 1] + PairScore((float)std::hypot(dx, dy), ((p.a2 ^ q.a2) & 0xF3FF) == 0);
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

    float* const scroll = Scroll[n];
    std::fill(scroll, scroll + 192 * 12, 0.0f);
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
                        scroll[y * 12 + 8 + k * 2] = (q.rotA[k] - l.rotA[k]) * back;
                        scroll[y * 12 + 9 + k * 2] = (q.rotC[k] - l.rotC[k]) * back;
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
            scroll[y * 12 + b * 2] = x;
            scroll[y * 12 + b * 2 + 1] = yy;
        }
    }
    const uint16_t* oam = (const uint16_t*)c.oam;
    const uint16_t* poam = p ? (const uint16_t*)p->oam : nullptr;
    std::vector<float> pos(512, -1.0f);
    std::vector<int> order;
    // OAM's 9-bit X: 448-511 is left of the screen (-64..-1), the rest positive, so that a wide
    // view shows sprites past 256 (on the DS's 256 pixels this is the same picture). A picture
    // moved to the middle shows from -shift to the screen's width - shift: what is past its
    // right end counts as left of it.
    const bool wideHere = e.screen == WideScreen();
    const float shift = wideHere && !(Current && Current->roomRight > 0.0f) ? TopShift : 0.0f;       // (a room's picture is as wide as the screen)
    const int negX = shift > 0.0f ? (int)std::ceil(TopWide - shift) : 448;
    const float leftEnd = -shift, rightEnd = (wideHere ? TopWide : 256.0f) - shift;
    int pairs[128];
    if (poam) PairSprites(c, *p, negX, pairs);
    else std::fill(pairs, pairs + 128, -1);
    // The pictures the game drew in the frame before, by whose they are and which of theirs.
    PictureMap drawn;
    if (p) PairPictures(c, *p, drawn);
    const bool scrolls = p && n == 0 && Current->level.bg >= 0;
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
        else if (const game::SpriteOwner& o = c.owners[i]; p && !hidden && o.owner)
        {
            // A sprite goes with its picture, whatever its picture looks like now. One that was not there goes with the level.
            const auto it = drawn.find(PictureKey(o));
            const bool still = !scrolls || (o.owner & PC_OWNER_HUD);
            const int dx = it != drawn.end() ? o.x - it->second->x : still ? 0 : (int)ScrollX;
            const int dy = it != drawn.end() ? o.y - it->second->y : still ? 0 : (int)ScrollY;
            if (std::abs(dx) <= kMaxSpriteStep && std::abs(dy) <= kMaxSpriteStep)
            {
                x -= dx * back;
                y -= dy * back;
            }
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
    // (the HUD's sprites are in a list of their own, for its pieces)
    const bool apart = HudOn && HudFrame();
    const int left = (int)std::floor(leftEnd), columns = std::max(1, ((int)std::ceil(rightEnd) - left + kCellWide - 1) / kCellWide), cells = kCellRows * columns;
    e.cellsLeft = left, e.cellColumns = columns;
    // Each cell's first sprite and how many there are, then the sprites: once to count them, once to write them.
    std::vector<uint16_t> lists[2];
    std::vector<int> next[2];
    lists[0].resize(cells * 2), next[0].resize(cells);
    if (apart) lists[1].resize(cells * 2), next[1].resize(cells);
    for (int pass = 0; pass < 2; pass++)
    {
        for (int i : order)
        {
            const uint16_t a0 = oam[i * 4], a1 = oam[i * 4 + 1];
            const int size = (a0 >> 14) | ((a1 & 0xC000) >> 12);
            const bool twice = (a0 & 0x100) && (a0 & 0x200);   // (an affine sprite's double-size box)
            const int w = kSpriteW[size] << (twice ? 1 : 0), h = kSpriteH[size] << (twice ? 1 : 0);
            const float x = pos[i * 2];
            if (x <= leftEnd - w || x >= rightEnd) continue;
            const int inHud = apart && (c.owners[i].owner & 0xF0000000u) == PC_OWNER_HUD ? 1 : 0;
            const int from = std::clamp(((int)std::floor(x) - left) >> 5, 0, columns - 1), to = std::clamp(((int)std::floor(x) + w + 1 - left) >> 5, 0, columns - 1);
            const int y0 = (int)std::floor(pos[i * 2 + 1]);
            for (int row = 0; row < kCellRows; row++)
            {
                // (it is on h lines, or on one more at a position between two; over the lower end, it goes on at the top)
                bool here = false;
                for (int y = row * 8; y < row * 8 + 8 && !here; y++) here = ((y - y0) & 0xFF) < h + 1;
                if (!here) continue;
                for (int cell = row * columns + from; cell <= row * columns + to; cell++)
                    if (!pass) lists[inHud][cell * 2 + 1]++;
                    else lists[inHud][next[inHud][cell]++] = (uint16_t)(inHud ? i | (c.owners[i].owner & 0xFF) << 8 : i);
            }
        }
        for (int l = 0; l < 2 && !pass; l++)
        {
            size_t at = lists[l].size();
            for (size_t cell = 0; cell < next[l].size(); cell++)
            {
                next[l][cell] = (int)at;
                lists[l][cell * 2] = (uint16_t)at;
                at += lists[l][cell * 2 + 1];
            }
            lists[l].resize(at);
        }
    }
    e.anySprites = !order.empty() && lists[0].size() > (size_t)cells * 2;
    if (e.anySprites) FillUpTo(e.sprList, e.sprListTex, e.sprListRoom, GL_R16UI, lists[0].data(), lists[0].size() * 2);
    if (apart) FillUpTo(e.hudList, e.hudListTex, e.hudListRoom, GL_R16UI, lists[1].data(), lists[1].size() * 2);
    Artwork& art = Art[n];
    art = {};
    // The map's artwork is 3D. Its 2D layers also carry untagged lettering
    // such as the level name. In stages MarkWindow tags the pause menu as HUD.
    const bool scene = !Filter.Protect || (n == 0 && FilterScene() && Current->scene == PlayScene::Stage);
    // The map draws the item on engine A, the stage on B, even in DS mode.
    const int item = n == 0 ? PC_HUD_MAP_ITEM : PC_HUD_ITEM;
    if (Filter.Active() && (scene || (Current->hudDrawn & (1u << item))))
    {
        art.itemOnly = !scene;
        const int wide = (int)std::ceil(wideHere ? TopWide : 256.0f);
        // Filter stage tiles at their own resolution. A zoomed-out view
        // can cover up to 1.5 screens of terrain in each direction.
        const bool extra = scene && n == 0 && LevelBG == 2 && c.lines[0].rotD[0] > 256;
        if (extra)
        {
            art.extraRows[2] = 96;
            if (c.lines[0].rotD[1] > 256) art.extraRows[3] = 96;
        }
        // The largest stored item is 64x64 plus the eight-pixel filter border.
        art.w = art.itemOnly ? 64 + 16 : std::max(320, wide + (extra ? (wide + 1) / 2 : 0) + 16);
        unsigned enabled = 0;
        for (const auto& line : c.lines) enabled |= (line.dispCnt >> 8) & 31;
        for (int layer = 0; scene && layer < 4; ++layer)
        {
            if (!(enabled & (1 << layer))) continue;
            if (layer == 0 && n == 0 && (c.lines[0].dispCnt & 8)) continue;
            art.base[layer] = art.h + 8;
            art.h += 208 + art.extraRows[layer];
        }
        // Assemble complete sprites, not single 8x8 cells. The spare border
        // belongs to the sprite, so a filter never sees the next sprite.
        // Cap atlas size before scaling, including the second ScaleFX 3x pass.
        const int limit = std::min(2048, Filter.AtlasLimit());
        const int start = art.h;
        int x = 0, y = start, high = 0;
        for (int i : order)
        {
            if (!(enabled & 16)) break;
            const uint32_t owner = c.owners[i].owner;
            if (art.itemOnly)
            {
                if (!StoredItemSprite(owner, oam[i*4+2])) continue;
            }
            else if (Filter.Protect && (owner & PC_OWNER_HUD)) continue;
            int size = (oam[i*4] >> 14) | ((oam[i*4+1] & 0xc000) >> 12);
            const int w = kSpriteW[size]+16, h = kSpriteH[size]+16;
            if (x + w > art.w) { x = 0; y += high; high = 0; }
            if (y + h > limit) continue;
            pos[256+i*2] = (float)(x+8);
            pos[257+i*2] = (float)(y+8);
            art.rect[i] = {x+8,y+8,w-16,h-16};
            x += w;
            high = std::max(high,h);
        }
        art.h = y + high;
        if (art.w > Filter.AtlasLimit() || art.h > limit) art = {};
    }
    Fill(e.sprPos, pos.data(), pos.size() * 4);
}

// A level's terrain (Frame::level) into LevelBuf, and where the BG's own coordinates are in the level:
// its reference point is what the corner shows, or short of it by a multiple of 512 (the map's size).
void GLRenderer::UploadLevel(const Frame& f)
{
    const LevelLayer& l = f.level;
    LevelBG = -1;
    if (l.bg < 2 || l.bg > 3 || l.chunks.empty() || l.entries.empty()) return;
    const LineState& top = f.engine[0].lines[0];
    const int k = l.bg - 2;
    auto snap = [](int32_t d) { return (int32_t)std::lround(d / 512.0) * 512; };
    LevelOriginX = snap(l.cornerX - (top.bgXRef[k] >> 8));
    LevelOriginY = snap(l.cornerY - (top.bgYRef[k] >> 8));
    LevelLoop = l.loopMask;
    LevelChunkCount = (unsigned)(l.chunks.size() / 256);
    LevelTileCount = (unsigned)(l.entries.size() / 4);
    LevelEntries = 512 + (unsigned)l.chunks.size();
    LevelStaging.resize(LevelEntries + l.entries.size());
    for (int i = 0; i < 512; i++) LevelStaging[i] = l.chunkTable[i];
    std::copy(l.chunks.begin(), l.chunks.end(), LevelStaging.begin() + 512);
    std::copy(l.entries.begin(), l.entries.end(), LevelStaging.begin() + LevelEntries);
    FillUpTo(LevelBuf, LevelTex, LevelRoom, GL_R16UI, LevelStaging.data(), LevelStaging.size() * 2);
    LevelBG = l.bg;
}

void GLRenderer::Upload(const Frame& prev, const Frame& cur)
{
    Previous = &prev;
    Current = &cur;
    TopWide = std::max(256.0f, cur.topWidth);
    TopShift = std::clamp(cur.topShift, 0.0f, cur.roomRight > 0.0f ? TopWide - 256.0f : (TopWide - 256.0f) / 2.0f);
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
    Fill(LinesBuf, Lines, sizeof Lines);
    UploadLevel(cur);
    Pack.Prepare(cur);
    glBindTexture(GL_TEXTURE_2D, Tex3D);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 192, GL_RED_INTEGER, GL_UNSIGNED_INT, cur.layer3D.data());
    for (int s = 0; s < 2; s++)
    {
        glBindTexture(GL_TEXTURE_2D, SoftTex[s]);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 192, GL_BGRA, GL_UNSIGNED_BYTE, cur.soft[s].data());
    }
    const bool follows = Previous != Current && Previous->number + 1 == Current->number;
    // How far a level's terrain moved: its BG's reference point, the game's camera.
    ScrollX = ScrollY = 0.0f;
    if (follows && Current->level.bg >= 0)
    {
        const LineState &p = Previous->engine[0].lines[0], &c = Current->engine[0].lines[0];
        ScrollX = (float)Wrap9((p.bgXRef[0] >> 8) - (c.bgXRef[0] >> 8));
        ScrollY = (float)Wrap9((p.bgYRef[0] >> 8) - (c.bgYRef[0] >> 8));
        if (std::fabs(ScrollX) > kMaxStep || std::fabs(ScrollY) > kMaxStep) ScrollX = ScrollY = 0.0f;
    }
    // (Fader's first member is its FadeMask: 4 bytes, then a Model of 0x90 for each shape, the last two of them the curtain)
    if (const uint32_t fader = game::Symbol("_ZN4Game5faderE"))
        Scene.SetCurtain(fader + 4 + 8 * 0x90, fader + 4 + 10 * 0x90), Scene.SetMasks(fader + 4, fader + 4 + 10 * 0x90);
    Behind.Prepare(cur, follows);
    Scene.Pair(follows ? &Previous->three : nullptr, Current->three, ScrollX * 256.0f / std::max(256.0f, Current->gameWidth), ScrollY,
               Hold3DOn && Current->level.bg >= 0);
    for (Models& m : Others) m.Pair(follows ? &Previous->three : nullptr, Current->three, ScrollX * 256.0f / std::max(256.0f, Current->gameWidth), ScrollY);
    for (Models& m : Players) m.Pair(follows ? &Previous->three : nullptr, Current->three, ScrollX * 256.0f / std::max(256.0f, Current->gameWidth), ScrollY);
    if (Scene.Held() && (++Held3DEvents <= 3 || Hold3DLogAll))
        fprintf(stderr, "render: %d 3D terrain tiles the game stopped drawing a frame before what replaces them drawn one frame "
                "longer, the game's frame %llu\n", Scene.Held(), (unsigned long long)Current->number);
}

void GLRenderer::SetPlayers(const PlayerLooks& looks)
{
    NowLooks = looks;
    uint32_t whose[kPlayers] = {};
    for (int i = 0; i < kPlayers; i++)
        if (looks.pack[i] >= 0) whose[looks.pack[i]] |= 1u << i;
    for (int i = 0; i < kPlayers; i++) Players[i].SetPlayers(whose[i], looks);
    for (Models& m : Others) m.SetPlayers(~0u, looks);
}

GLRenderer::PlayArea GLRenderer::VisibleArea() const
{
    if (!Pillarbox || !Current || Current->roomRight <= 0.0f || Focus() || Both()) return {0, TopWide};
    // FindRoom gives the edges before the picture is moved to the middle.
    return {std::max(0.0f, TopShift + Current->roomLeft), std::min(TopWide, TopShift + Current->roomRight)};
}

bool GLRenderer::SetPixelFilter(int mode, bool protect, std::string& why)
{
    if (!Filter.Select(mode, protect, kScreenVertex, ScreenPrograms::TextureDecoder().c_str(), GL3D::TextureDecoder(), why))
        return false;
    if (Filter.Active() && !Decoder.id)
    {
        Decoder.id = Filter.Decode2D;
        ScreenPrograms::Locate(Decoder);
    }
    return true;
}

// Use the captured scene, not the current input mode. Both the world map
// and a paused stage accept menu controls while the game stays visible.
bool GLRenderer::FilterScene() const
{
    return Current && Current->scene != PlayScene::Other && !Current->message && !Current->bottomFocus && !Current->bothScreens;
}

void GLRenderer::FilterEngine(int n, float wide)
{
    const Artwork& a = Art[n];
    if (!a.h || E[n].fallback) return;
    if (!Filter.Active() || !Filter.Begin(a.w, a.h, a.itemOnly)) return;
    BindEngine(n, false, false);
    glUseProgram(Decoder.id);
    glUniform1i(glGetUniformLocation(Decoder.id, "engine"), n);
    // rgb6 expands 5-bit palette entries to even values. HD normalizes
    // these by 62, while the DS compositor expects all six bits.
    const bool hd = HdActive() || (n == 0 && BehindTex);
    glUniform1f(glGetUniformLocation(Decoder.id, "paletteMax"), hd ? 62.0f : 63.0f);
    const auto layer = glGetUniformLocation(Decoder.id, "layer");
    const auto origin = glGetUniformLocation(Decoder.id, "origin");
    const auto kind = glGetUniformLocation(Decoder.id, "kind");

    // Decode the original registers of each run, including layers used by
    // detached HUD pieces. An eight-pixel border isolates each background.
    FindLineRuns(n, a.itemOnly ? 16 : 31, false);
    for (const auto& r : LineRuns)
    {
        if (r.empty) continue;
        UseProgram(n, r, 1, 1, wide, false, true);
        if (a.itemOnly) break;
        int start = r.first == 0 ? -8 : r.first;
        int end = r.last == 191 ? 200 : r.last + 1;
        for (int i = 0; i < 4; ++i)
        {
            int type = r.look.kind[i];
            if (a.base[i] < 0 || type == ScreenLook::Off || type >= ScreenLook::Soft3D) continue;
            const int extra = r.last == 191 ? a.extraRows[i] : 0;
            glViewport(0, a.base[i] + start, a.w, end - start + extra);
            glUniform1i(layer, i);
            glUniform1i(kind, type);
            glUniform2i(origin, 8, a.base[i]);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
    }
    glUniform4uiv(Decoder.at[ScreenPrograms::Run], 8, &Lines[n][0]);
    for (int i = 0; i < 128; ++i)
    {
        const auto& r = a.rect[i];
        if (!r.w) continue;
        glViewport(r.x, r.y, r.w, r.h);
        glUniform1i(layer, -1-i);
        glUniform2i(origin, r.x, r.y);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    Filter.Run(Filter.Output[n]);
}

void GLRenderer::Draw(float scale, float alpha, int screens)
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
    // (the HUD's pieces can be from the screen that isn't wanted)
    const bool hud = HudOn && HudFrame() && !HudPieces.empty(), drawn[2] = {(screens >> E[0].screen & 1) != 0, (screens >> E[1].screen & 1) != 0};
    // The 3D scene first, at the screens' size; it leaves its own GL state behind.
    const bool hi3d = High3D && Hi3D && Current && Current->three.valid && !E[0].fallback && (drawn[0] || hud);
    const auto begin = [&](GpuTimes::Part p) { if (Times) Times->Begin(p); };
    const auto end = [&] { if (Times) Times->End(); };
    if (hi3d)
    {
        begin(GpuTimes::Scene3D);
        // (engine A's 3D: the game squeezed its camera's width into 256 pixels; drawn at that width)
        Hi3D->FilterWith(Filter.Active() && (!Filter.Protect || FilterScene()) ? &Filter : nullptr);
        Hi3D->SetScale(scale * std::max(256.0f, Current->gameWidth) / 256.0f, h / 192.0f);
        const Frame3D& now = Current->three;
        constexpr int kLiquidFrames = 1920;     // until their motion starts again
        Hi3D->SetTime(((float)(Current->number % kLiquidFrames) + alpha) / kLiquidFrames);
        // (a room in the middle: the scene is seen from further left, so that what is beside the room is there too)
        const float gw = Current->gameWidth;
        const bool room = Current->roomRight > 0.0f && Scene.Ready();
        Moved3D = room;
        Scene.Aside(room ? 2.0f * TopShift / gw : 0.0f, !Current->wipeInMiddle);
        if (Scene.Ready())
        {
            std::vector<Models*> others;
            HiddenByOthers.assign(now.Sent.size(), 0);
            for (int i = 0; i < kModelPacks + kPlayers; i++)
            {
                Models* const m = i < kModelPacks ? &Others[i] : &Players[i - kModelPacks];
                if (!m->IsOpen()) continue;
                others.push_back(m);
                m->Aside(room ? 2.0f * TopShift / gw : 0.0f);
                m->At(alpha);
                for (size_t i = 0; i < std::min(HiddenByOthers.size(), m->Hidden().size()); i++) HiddenByOthers[i] |= m->Hidden()[i];
            }
            Scene.Hide(others.empty() ? nullptr : &HiddenByOthers);
            // (a picture for 256 pixels, seen wider: what goes across all of those, a fade, goes across the wide one)
            const float side = (gw - 256.0f) / 2.0f;
            const bool wider = TopShift > 0.0f && gw > 256.5f;
            Hi3D->Render(Scene.At(alpha, room ? TopShift * 256.0f / gw : wider ? side * 256.0f / gw : 0.0f, room ? 256.0f : wider ? (256.0f + side) * 256.0f / gw : 0.0f), now, HdActive() ? &Pack : nullptr, others);
        }
        else Hi3D->Render(now, now, HdActive() ? &Pack : nullptr);
        end();
    }
    begin(GpuTimes::Backgrounds);
    BehindTex = HdReady && !Original && Behind.Any() && !E[0].fallback && (drawn[0] || hud) ? Behind.Draw(ew[0], h, alpha) : 0;
    end();
    begin(GpuTimes::Screens);
    if (Current && Filter.Active())
        for (int n = 0; n < 2; ++n)
            if (drawn[n] || hud) FilterEngine(n, wide[n]);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_TRUE);
    glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBindVertexArray(Vao);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    for (int n = 0; n < 2; n++)
    {
        Engine& e = E[n];
        const int w = ew[n];
        glViewport(0, 0, w, h);
        // (The engine's texture is the target; Screen() maps screens to engines.)
        glBindFramebuffer(GL_FRAMEBUFFER, e.fbo);
        FallbackScreen[e.screen] = e.fallback;
        if (!drawn[n]) continue;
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
        BindEngine(n, false, hi3d);
        FindLineRuns(n, 0, hi3d);
        for (const LineRun& r : LineRuns)
        {
            // Its rows: each pixel is of the line that its middle is on.
            const auto row = [&](int line) { return (int)std::floor(h / 192.0f * (192 - line) + 0.5f); };
            const int low = row(r.last + 1), high = row(r.first);
            if (high <= low) continue;
            if (LineRuns.size() > 1 || r.empty) glEnable(GL_SCISSOR_TEST), glScissor(0, low, w, high - low);
            if (r.empty)
            {
                const float color[4] = {r.white, r.white, r.white, 1.0f};
                glClearBufferfv(GL_COLOR, 0, color);
            }
            else if (UseProgram(n, r, w / wide[n], h / 192.0f, wide[n], hi3d)) glDrawArrays(GL_TRIANGLES, 0, 3);
        }
        glDisable(GL_SCISSOR_TEST);
    }
    end();
    begin(GpuTimes::Hud);
    if (hud)
    {
        const int top = E[0].screen == Focus() ? 0 : 1;
        DrawHud(top, ew[top] / wide[top], h / 192.0f, ew[top], h, hi3d, wide);
    }
    // Mask the completed picture so the same edges apply to sprites, 3D and HD backgrounds.
    const PlayArea area = VisibleArea();
    if ((screens & 1) && (area.left > 0.0f || area.right < TopWide))
    {
        const int w = Width(0);
        const int left = (int)std::lround(area.left * w / TopWide);
        const int right = (int)std::lround(area.right * w / TopWide);
        const float black[] = {0, 0, 0, 1};
        glBindFramebuffer(GL_FRAMEBUFFER, ScreenFbo(0));
        glEnable(GL_SCISSOR_TEST);
        glScissor(0, 0, left, h);
        glClearBufferfv(GL_COLOR, 0, black);
        glScissor(right, 0, w - right, h);
        glClearBufferfv(GL_COLOR, 0, black);
        glDisable(GL_SCISSOR_TEST);
    }
    end();
    glActiveTexture(GL_TEXTURE0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    // Screen() gives the texture of the engine on each screen.
    unsigned byEngine[2] = {ScreenTex[0], ScreenTex[1]};
    ScreenByScreen[E[0].screen] = byEngine[0];
    ScreenByScreen[E[1].screen] = byEngine[1];
}

// The HUD's pieces, over the screen that is shown.
void GLRenderer::DrawHud(int top, float sx, float sy, int w, int h, bool hi3d, const float* wide)
{
    constexpr size_t kTexels = 5;           // of a piece, for kHudVertex
    std::vector<float> items;
    items.reserve(HudPieces.size() * kTexels * 4);
    for (const HudPiece& p : HudPieces)
    {
        const auto color = [&](uint32_t c, float a) {
            for (int s = 16; s >= 0; s -= 8) items.push_back((c >> s & 255) / 255.0f);
            items.push_back(a);
        };
        items.insert(items.end(), {p.x, p.y, p.w, p.h});
        if (p.kind == HudPiece::Box) color(p.rimColor, 1.0f);
        else items.insert(items.end(), {p.sx, p.sy, p.sw, p.sh});
        color(p.color, p.sprites);
        color(p.edge, p.kind == HudPiece::Arrow ? (p.up ? 1.0f : 0.0f) : p.light);
        items.insert(items.end(), {(float)p.kind, p.radius, p.kind == HudPiece::Sheet ? (float)p.look : p.border, p.rim});
    }
    FillUpTo(HudItems, HudItemsTex, HudItemsRoom, GL_RGBA32F, items.data(), items.size() * sizeof(float));

    glBindFramebuffer(GL_FRAMEBUFFER, E[top].fbo);
    glViewport(0, 0, w, h);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    int bound = -1;                         // the engine BindEngine did
    for (size_t i = 0; i < HudPieces.size();)
    {
        const HudPiece& p = HudPieces[i];
        if (p.kind != HudPiece::Screen)
        {
            size_t end = i;
            while (end < HudPieces.size() && HudPieces[end].kind != HudPiece::Screen && HudPieces[end].face == p.face && (!p.face || HudPieces[end].who == p.who)) end++;
            bound = -1;
            glUseProgram(HudProgram);
            const auto at = [&](const char* name) { return glGetUniformLocation(HudProgram, name); };
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_BUFFER, HudItemsTex);
            glUniform1i(at("uItems"), 0);
            glActiveTexture(GL_TEXTURE0 + 1);
            glBindTexture(GL_TEXTURE_2D, p.face == HudPiece::OwnFlag ? Players[p.who].Flag() : p.face ? Players[p.who].Face() : Pack.HudSheet());
            glUniform1i(at("uSheet"), 1);
            glActiveTexture(GL_TEXTURE0 + 11);
            glBindTexture(GL_TEXTURE_BUFFER, LinesTex);
            glUniform1i(at("uLines"), 11);
            glUniform1i(at("uTopLines"), top * 192 * L_Words);
            glUniform2f(at("uTopScale"), sx, sy);
            glUniform1f(at("uTopWide"), wide[top]);
            glUniform2f(at("uTarget"), (float)w, (float)h);
            glUniform1i(at("uFirst"), (GLint)i);
            glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(6 * (end - i)));
            i = end;
            continue;
        }
        i++;
        const int n = E[0].screen == p.screen ? 0 : 1;
        if (n != bound) BindEngine(n, true, hi3d);
        bound = n;
        const int x0 = (int)std::floor(p.x * sx), x1 = (int)std::ceil((p.x + p.w) * sx);
        const int y0 = (int)std::floor(h - (p.y + p.h) * sy), y1 = (int)std::ceil(h - p.y * sy);
        glEnable(GL_SCISSOR_TEST);
        glScissor(x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0));
        FindLineRuns(n, p.layers, hi3d);
        for (const LineRun& r : LineRuns)
        {
            if (r.empty || r.last + 1 <= p.sy || r.first >= p.sy + p.sh) continue;
            const ScreenPrograms::Program* const o = UseProgram(n, r, sx, sy, wide[n], hi3d);
            if (!o) continue;
            glUniform4f(o->at[ScreenPrograms::PieceFrom], p.sx, p.sy, p.sw, p.sh);
            glUniform4f(o->at[ScreenPrograms::PieceTo], p.x * sx, p.y * sy, p.w * sx, p.h * sy);
            glUniform1ui(o->at[ScreenPrograms::Piece], (unsigned)p.piece);
            glUniform2f(o->at[ScreenPrograms::Opacity], p.sprites, p.ground);
            glUniform2f(o->at[ScreenPrograms::TopScale], sx, sy);
            glUniform1f(o->at[ScreenPrograms::TopWide], wide[top]);
            glUniform1i(o->at[ScreenPrograms::TopLines], top * 192 * L_Words);
            if (r.look.hd) glUniform1f(o->at[ScreenPrograms::HdLod], HdLod(sy * p.h / p.sh));
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
        glDisable(GL_SCISSOR_TEST);
    }
    glDisable(GL_BLEND);
}

// What an engine shows on its lines (of a piece of the HUD: of these layers, 0 is the screen), in runs of those with the same registers.
void GLRenderer::FindLineRuns(int n, uint32_t layers, bool hi3d)
{
    LineRuns.clear();
    const Engine& e = E[n];
    const bool pack = HdActive(), behind = n == 0 && BehindTex && !layers;
    const uint32_t narrow = NarrowLayers(n);
    const bool room = e.screen == WideScreen() && Current && Current->roomRight > 0.0f;
    // What a line shows. (The BGs by mode: DrawScanlineBGMode, ...7.)
    const auto look = [&](const uint32_t* w) {
        ScreenLook k;
        const uint32_t cnt = w[L_DispCnt], mode = cnt & 7;
        k.hd = pack || (n == 0 && BehindTex);
        k.pack = pack;
        k.engineB = n == 1;
        k.piece = layers != 0;
        k.sprites = (cnt & 0x1000) && (layers ? layers & 16 : e.anySprites && !(narrow & 0x100000));
        k.windows = !layers && (cnt & 0xE000);
        k.narrow = !layers && narrow;
        if (room) k.room = LevelBG >= 2 ? (uint8_t)LevelBG : 1;
        const uint32_t bl = w[L_Blend] & 0xFFFF;
        k.blending = !layers && ((bl & 0x3F00) || ((bl & 0x80) && (bl & 0x3F)));
        for (int b = 0; b < 4; b++)
        {
            if (!(cnt & 0x100u << b) || (layers ? !(layers >> b & 1) : (narrow >> (16 + b) & 1) != 0)) continue;
            const uint32_t control = w[b < 2 ? L_BGCnt01 : L_BGCnt23] >> (b & 1 ? 16 : 0) & 0xFFFF;
            const bool wide = control & 0x80, extended = cnt & 0x40000000;
            ScreenLook::Kind kind = !wide ? ScreenLook::Text16 : extended ? ScreenLook::Text256X : ScreenLook::Text256;
            if (behind && (b == 1 || b == 3)) kind = b == 1 ? ScreenLook::Behind : ScreenLook::Off;
            else if (b == 0 && n == 0 && (cnt & 8)) kind = hi3d ? ScreenLook::High3D : ScreenLook::Soft3D;
            else if (mode == 6 || (mode == 7 && b >= 2)) kind = ScreenLook::Off;
            else if ((b == 2 && mode == 5) || (b == 3 && mode >= 3))
                kind = wide ? control & 4 ? ScreenLook::Bitmap : ScreenLook::Bitmap256
                            : n == 0 && b == LevelBG ? extended ? ScreenLook::LevelX : ScreenLook::Level : extended ? ScreenLook::TilesX : ScreenLook::Tiles;
            else if ((b == 2 && (mode == 2 || mode == 4)) || (b == 3 && mode >= 1)) kind = ScreenLook::Affine;
            k.kind[b] = kind;
            k.priority[b] = control & 3;
        }
        k.Simplify();
        return k;
    };
    const auto turns = [](ScreenLook::Kind k) { return k >= ScreenLook::Affine && k <= ScreenLook::Bitmap; };
    // Whether the program can draw line b as it draws line a: what of the registers it looks at.
    const auto same = [&](const ScreenLook& k, int a, int b) {
        const uint32_t *p = &Lines[n][a * L_Words], *q = &Lines[n][b * L_Words];
        const float *s = &Scroll[n][a * 12], *t = &Scroll[n][b * 12];
        if (p[L_DispCnt] != q[L_DispCnt] || p[L_BGCnt01] != q[L_BGCnt01] || p[L_BGCnt23] != q[L_BGCnt23] || p[L_Enabled] != q[L_Enabled] ||
            p[L_EVY] != q[L_EVY] || ((p[L_VCount] & 0xFFFF) > 192) != ((q[L_VCount] & 0xFFFF) > 192)) return false;
        if (!layers && p[L_Blend] != q[L_Blend]) return false;
        if (k.windows && memcmp(p + L_Win0, q + L_Win0, 4 * 4)) return false;
        for (int g = 0; g < 4; g++)
        {
            const ScreenLook::Kind kind = (ScreenLook::Kind)k.kind[g];
            if (g >= 2 && (turns(kind) || k.room == g))
            {
                // (its reference point goes on by B and D from line to line)
                const int i = (g - 2) * 2, d = b - a;
                if (p[L_AB0 + i] != q[L_AB0 + i] || p[L_CD0 + i] != q[L_CD0 + i] || (int32_t)(q[L_XRef0 + i] - p[L_XRef0 + i]) != (int16_t)(p[L_AB0 + i] >> 16) * d ||
                    (int32_t)(q[L_YRef0 + i] - p[L_YRef0 + i]) != (int16_t)(p[L_CD0 + i] >> 16) * d || memcmp(s + 8 + i, t + 8 + i, 8) || memcmp(s + g * 2, t + g * 2, 8)) return false;
            }
            else if (kind == ScreenLook::High3D || kind == ScreenLook::Soft3D)
            {
                if (p[L_VCount] >> 16 != q[L_VCount] >> 16) return false;
            }
            else if (kind != ScreenLook::Off && kind != ScreenLook::Behind && memcmp(s + g * 2, t + g * 2, 8)) return false;
        }
        return true;
    };
    for (int y = 0; y < 192; y++)
    {
        if (!LineRuns.empty() && same(LineRuns.back().look, LineRuns.back().first, y)) { LineRuns.back().last = y; continue; }
        const uint32_t* w = &Lines[n][y * L_Words];
        LineRun r{y, y, look(w)};
        const uint32_t shows = w[L_DispCnt] >> 16 & (n ? 1 : 3), bright = w[L_EVY] >> 16;
        // Nothing but white: an engine that is off, a display that is; or blanked, which a fade to black still darkens.
        if ((w[L_VCount] & 0xFFFF) > 192 || (n == 1 && !w[L_Enabled]) || !shows) r.empty = true;
        else if (w[L_DispCnt] & 0x80)
        {
            const uint32_t f = std::min(bright & 31, 16u);
            r.empty = true;
            if (bright >> 14 == 2)
            {
                const uint32_t six = 63 - ((63 * f + 15) >> 4);
                r.white = r.look.hd ? 1.0f - f / 16.0f : (six << 2 | six >> 4) / 255.0f;
            }
        }
        else if (layers && (w[L_DispCnt] >> 16 & 3) != 1) r.empty = true;
        LineRuns.push_back(r);
    }
}

uint32_t GLRenderer::NarrowLayers(int n) const
{
    // (the program writes that one)
    return E[n].screen == Focus() && Current ? Current->narrowLayers | (Current->message == PC_MESSAGE_INTERRUPTED && HasHudSheet() ? 0x100000u : 0u) : 0u;
}

// An engine's memory, for the programs.
void GLRenderer::BindEngine(int n, bool hud, bool hi3d)
{
    const Engine& e = E[n];
    const bool pack = HdActive();
    using P = ScreenPrograms;
    const struct { P::Unit unit; GLenum target; unsigned tex; } binds[] = {
        {P::BG, GL_TEXTURE_BUFFER, e.bgVramTex}, {P::OBJ, GL_TEXTURE_BUFFER, e.objVramTex}, {P::Pal, GL_TEXTURE_BUFFER, e.palTex}, {P::OAM, GL_TEXTURE_BUFFER, e.oamTex},
        {P::Lines, GL_TEXTURE_BUFFER, LinesTex}, {P::List, GL_TEXTURE_BUFFER, hud ? e.hudListTex : e.sprListTex}, {P::SprPos, GL_TEXTURE_BUFFER, e.sprPosTex},
        {P::Layer3D, GL_TEXTURE_2D, Tex3D}, {P::Layer3DHigh, GL_TEXTURE_2D, hi3d ? Hi3D->OutputTexture() : 0u}, {P::LevelMap, GL_TEXTURE_BUFFER, LevelTex},
        {P::HdMap, GL_TEXTURE_BUFFER, pack ? Pack.MapTexture(n) : 0u}, {P::HdSpr, GL_TEXTURE_BUFFER, pack ? Pack.SpriteTexture(n) : 0u},
        {P::HdXf, GL_TEXTURE_BUFFER, pack ? Pack.Transforms() : 0u}, {P::HdTiles, GL_TEXTURE_2D_ARRAY, pack ? Pack.Tiles() : 0u},
        {P::BehindUnit, GL_TEXTURE_2D, n == 0 ? BehindTex : 0u}};
    for (const auto& b : binds)
    {
        glActiveTexture(GL_TEXTURE0 + b.unit);
        glBindTexture(b.target, b.tex);
    }
}

// The program for a run of an engine's lines, with all that it asks for.
const ScreenPrograms::Program* GLRenderer::UseProgram(int n, const LineRun& r, float scaleX, float scaleY, float wide, bool hi3d, bool decode)
{
    using P = ScreenPrograms;
    std::string why;
    const P::Program* const o = decode ? &Decoder : Programs.For(r.look, why);
    if (!o)
    {
        if (!why.empty()) fprintf(stderr, "gpu: error: a program for the 2D layers (%09llX) could not be made: %s\n", (unsigned long long)r.look.Number(), why.c_str());
        return nullptr;
    }
    const Engine& e = E[n];
    const int* at = o->at;
    glUseProgram(o->id);
    const bool art = !decode && Filter.Active() && Art[n].h &&
                     (!r.look.piece || !Filter.Protect || Art[n].itemOnly);
    glUniform1i(at[P::ArtFactor], art ? Filter.Factor() : 0);
    if (art)
    {
        Filter.Output[n].Bind(P::Artwork);
        glUniform4iv(at[P::ArtLayers], 1, Art[n].base);
    }
    glUniform4uiv(at[P::Run], 8, &Lines[n][r.first * L_Words]);
    glUniform4fv(at[P::RunScroll], 3, &Scroll[n][r.first * 12]);
    glUniform2i(at[P::RunLines], r.first, r.last);
    glUniform2i(at[P::Cells], e.cellsLeft, e.cellColumns);
    if (r.look.hd)
    {
        glUniform4iv(at[P::HdBase], 1, Pack.TileBase(n));
        glUniform4iv(at[P::HdGroundAt], 1, Pack.GroundPlace());
        glUniform1f(at[P::HdLod], HdLod(scaleY));
    }
    glUniform2f(at[P::Scale], scaleX, scaleY);
    glUniform1f(at[P::Wide], wide);
    const float wide3D = std::max(256.0f, Current ? Current->gameWidth : 256.0f);
    glUniform1f(at[P::Wide3D], wide3D);
    glUniform2i(at[P::LevelOrigin], LevelOriginX, LevelOriginY);
    glUniform1i(at[P::LevelLoop], LevelLoop);
    glUniform1i(at[P::LevelEntries], (int)LevelEntries);
    glUniform1ui(at[P::LevelChunkCount], LevelChunkCount);
    glUniform1ui(at[P::LevelTileCount], LevelTileCount);
    // (a moved 2D picture: the 3D layer centered on it)
    const float shift = e.screen == WideScreen() ? TopShift : 0.0f;
    const bool room = r.look.room != 0;
    if (room)
    {
        glUniform2f(at[P::Room], Current->roomLeft, Current->roomRight);
        glUniform2i(at[P::LevelSides], Current->level.from, Current->level.to);
        glUniform1uiv(at[P::Pipes], 16, Current->level.pipes[0]);
        glUniform1uiv(at[P::Bare], 16, Current->level.bare[0]);
    }
    else if (decode)
        glUniform2i(at[P::LevelSides], -65536, 65536);
    glUniform1f(at[P::Shift], shift);
    if (art || decode)
    {
        // Decode whole source texels into the atlas. Apply the remaining
        // fraction and zoom once, when sampling the enlarged result.
        float map[2][4] = {};
        if (n == 0 && LevelBG == 2 && Current->scene == PlayScene::Stage)
        {
            const LineState& line = Current->engine[n].lines[r.first];
            const float* scroll = &Scroll[n][r.first * 12];
            for (int k = 0; k < 2; k++)
            {
                const auto kind = r.look.kind[k + 2];
                if (kind < ScreenLook::Affine || kind > ScreenLook::LevelX || line.rotB[k] || line.rotC[k] ||
                    line.rotA[k] != line.rotD[k] || scroll[9 + k * 2] != 0) continue;
                const float dx = line.rotA[k] + scroll[8 + k * 2];
                const float dy = line.rotD[k] + scroll[8 + k * 2];
                if (dx <= 0 || dy <= 0 || std::fabs(dx - dy) > 0.01f ||
                    dy > (Art[n].extraRows[k + 2] ? 384 : 256)) continue;
                const float x = (line.bgXRef[k] + scroll[4 + k * 2] - shift * dx) / 256;
                const float y = (line.bgYRef[k] + scroll[5 + k * 2] - r.first * line.rotD[k]) / 256;
                map[k][0] = decode ? std::floor(x) : x - std::floor(x);
                map[k][1] = decode ? std::floor(y) : y - std::floor(y);
                map[k][2] = dx / 256;
                map[k][3] = dy / 256;
            }
        }
        glUniform4fv(at[P::ArtMap], 2, map[0]);
    }
    glUniform1ui(at[P::Narrow], NarrowLayers(n));
    glUniform1f(at[P::Shift3D], shift > 0.0f ? shift - (room ? hi3d && Moved3D ? shift : 0.0f : (wide3D - 256.0f) / 2.0f) : 0.0f);
    glUniform1ui(at[P::BGMask], e.bgVramMask);
    glUniform1ui(at[P::OBJMask], e.objVramMask);
    glUniform2f(at[P::Scale3D], hi3d ? Hi3D->Width() / 256.0f : 1.0f, hi3d ? Hi3D->Height() / 192.0f : 1.0f);
    return o;
}

unsigned GLRenderer::ScreenFbo(int screen, int high, int& w, int& h)
{
    unsigned from = ScreenFbo(screen);
    w = Width(screen), h = Height();
    for (Half& to : Halves[screen])
    {
        if (h < high * 2 || w < 2) break;
        const int hw = w / 2, hh = h / 2;
        if (!to.fbo) glGenTextures(1, &to.tex), glGenFramebuffers(1, &to.fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, to.fbo);
        if (to.w != hw || to.h != hh)
        {
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, to.tex);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, hw, hh, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glBindTexture(GL_TEXTURE_2D, 0);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, to.tex, 0);
            to.w = hw, to.h = hh;
        }
        glBindFramebuffer(GL_READ_FRAMEBUFFER, from);
        glBlitFramebuffer(0, 0, w, h, 0, 0, hw, hh, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        from = to.fbo, w = hw, h = hh;
    }
    return from;
}

float GLRenderer::HudAway(float alpha) const
{
    if (!Current) return 0.0f;
    const bool follows = Previous && Previous->hud && Previous->number + 1 == Current->number;
    const float before = (float)(follows ? Previous->hudSlide : Current->hudSlide);
    return std::clamp(-(before + (Current->hudSlide - before) * alpha) / kHudSlide, 0.0f, 1.0f);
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
}
