// Where a level's HUD is (hud.h). The pieces' places on the DS's screens were measured on its picture.
//
// Copyright (C) 2026 the nsmb-ds-recomp authors. GPL-3.0-or-later.
#include "hud.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace nsmb
{
namespace
{
const uint32_t kSprites = 0x10, kBG1 = 2, kBG2 = 4;

struct Source
{
    const char* key;
    const char* name;
    int place;                              // the default
    int screen;                             // of the DS's
    float x, y, w, h;
    uint32_t layers;
    float scale;                            // against the counters of the upper screen
};
// (in the order they are stacked from the screen's edge)
const Source kSources[PC_HUD_PIECE_COUNT] = {
    {"coins", "Coins", HudTopLeft, 0, 12, 0, 46, 18, kSprites, 1.0f},
    {"time", "Time", HudTopRight, 0, 201, 0, 43, 18, kSprites, 1.0f},
    {"level", "Level number", HudTopLeft, 1, 18, 10, 78, 20, kSprites, 0.75f},
    {"progress", "Progress", HudTop, 1, 9, 42, 238, 48, kSprites | kBG1, 0.0f},      // (as wide as there is room: kProgress)
    {"lives", "Lives", HudTopRight, 1, 170, 8, 79, 24, kSprites | kBG2, 0.75f},
    {"score", "Score", HudTopRight, 1, 11, 109, 148, 31, kSprites | kBG2, 0.6f},
    {"star_coins", "Star coins", HudBottomLeft, 1, 29, 135, 127, 50, kSprites | kBG2, 0.55f},
    {"item", "Stored item", HudBottomRight, 1, 183, 119, 66, 66, kSprites, 0.55f},
};
const char* const kPlaces[HudPlaceCount] = {"top-left", "top", "top-right", "bottom-left", "bottom", "bottom-right"};
const float kMarginX = 10.0f, kMarginY = 4.0f, kGap = 3.0f;
const float kMegaMeterHeight = 22.0f;       // of the game's own, at the top's middle
const float kStretch = 1.25f;               // the counters' digits with elements, which are wider (tools/elements/make.py: STRETCH)

float ProgressScale(float width) { return std::clamp(width * 0.32f, 108.0f, 150.0f) / 238.0f; }

// A piece, without the corners of its rectangle that hold parts of others: the score's slants over the star coins'.
void Add(std::vector<render::HudPiece>& out, const render::HudPiece& p)
{
    if ((p.piece != PC_HUD_SCORE && p.piece != PC_HUD_STAR_COINS) || p.layers == kSprites)
    {
        out.push_back(p);
        return;
    }
    const bool score = p.piece == PC_HUD_SCORE;
    const float at = score ? 100.0f : 74.0f, k = p.w / p.sw, ky = p.h / p.sh;    // where it is cut, on the DS's screen
    render::HudPiece l = p, r = p;
    l.sw = at - p.sx;
    r.sx = at;
    r.sw = p.sw - l.sw;
    if (score) r.sh -= 5.0f;
    else l.sy += 8.0f, l.sh -= 8.0f;
    for (render::HudPiece* q : {&l, &r})
    {
        q->x = p.x + (q->sx - p.sx) * k;
        q->y = p.y + (q->sy - p.sy) * ky;
        q->w = q->sw * k;
        q->h = q->sh * ky;
        out.push_back(*q);
    }
}

std::string Get(const std::map<std::string, std::string>& settings, const std::string& key, const char* def)
{
    const auto it = settings.find("hud." + key);
    return it == settings.end() ? def : it->second;
}
}

HudSettings::HudSettings()
{
    for (int i = 0; i < PC_HUD_PIECE_COUNT; i++) place[i] = kSources[i].place;
}

const char* HudPieceName(int piece) { return kSources[piece].name; }
const char* HudPieceKey(int piece) { return kSources[piece].key; }
int HudDefaultPlace(int piece) { return kSources[piece].place; }
const char* HudPlaceKey(int place) { return place < 0 || place >= HudPlaceCount ? "hidden" : kPlaces[place]; }

HudSettings ReadHudSettings(const std::map<std::string, std::string>& settings)
{
    HudSettings s;
    s.show = Get(settings, "show", "1") == "1";
    s.within169 = Get(settings, "within_16_9", "0") == "1";
    s.scale = std::clamp(atoi(Get(settings, "size", "100").c_str()), 50, 200) / 100.0f;
    s.opacity = std::clamp(atoi(Get(settings, "opacity", "100").c_str()), 10, 100) / 100.0f;
    for (int i = 0; i < PC_HUD_PIECE_COUNT; i++)
    {
        const std::string v = Get(settings, kSources[i].key, HudPlaceKey(kSources[i].place));
        if (v == "hidden") s.place[i] = HudHidden;
        for (int p = 0; p < HudPlaceCount; p++)
            if (v == kPlaces[p]) s.place[i] = p;
    }
    return s;
}

std::vector<render::HudPiece> LayoutHud(const HudSettings& s, uint32_t drawn, bool itemStored, float width, float away, bool elements)
{
    std::vector<render::HudPiece> out;
    if (!s.show || away >= 1.0f) return out;
    const float extra = std::max(0.0f, width - 256.0f);
    const float inset = s.within169 ? std::max(0.0f, (width - 192.0f * 16.0f / 9.0f) / 2.0f) : 0.0f;
    const float left = inset + kMarginX, right = width - inset - kMarginX;

    render::HudPiece all[PC_HUD_PIECE_COUNT];
    bool here[PC_HUD_PIECE_COUNT] = {};
    for (int i = 0; i < PC_HUD_PIECE_COUNT; i++)
    {
        const Source& q = kSources[i];
        here[i] = s.place[i] >= 0 && (drawn >> i & 1);
        render::HudPiece& p = all[i];
        p.screen = q.screen;
        p.layers = q.layers;
        p.piece = i;
        // (what is there without being anything yet hides less of the level)
        if (i == PC_HUD_STAR_COINS) p.ground = 0.5f;
        if (i == PC_HUD_ITEM && !itemStored) p.sprites = 0.6f;
        // (the game has moved what is right of the middle to the wide screen's end: PC_hudX)
        p.sx = q.x + (q.screen == 0 && q.x > 128.0f ? std::round(extra) : 0.0f);
        p.sy = q.y;
        p.sw = q.w;
        p.sh = q.h;
        const float k = s.scale * (i == PC_HUD_PROGRESS ? ProgressScale(width - 2 * inset) : q.scale);
        p.w = q.w * k;
        p.h = q.h * k;
        if (elements && (render::kWideCounters >> i & 1)) p.w *= kStretch;
        // (the elements have nothing behind the counters, and an outline for a star coin that is missing)
        if (elements && i != PC_HUD_PROGRESS) p.layers = kSprites;
    }

    // The lives beside the time (nearer the middle), where there is room for both.
    float middle = 0.0f;                    // half of what is at the top's or bottom's middle
    if (here[PC_HUD_TIME] && here[PC_HUD_LIVES] && s.place[PC_HUD_TIME] == s.place[PC_HUD_LIVES])
        for (int i = 0; i < PC_HUD_PIECE_COUNT; i++)
            if (here[i] && s.place[i] % 3 == 1 && s.place[i] / 3 == s.place[PC_HUD_TIME] / 3) middle = std::max(middle, all[i].w / 2 + kGap);
    const float both = all[PC_HUD_TIME].w + kGap + all[PC_HUD_LIVES].w;
    const bool beside = here[PC_HUD_TIME] && here[PC_HUD_LIVES] && s.place[PC_HUD_TIME] == s.place[PC_HUD_LIVES] &&
                        s.place[PC_HUD_TIME] % 3 != 1 && both <= (right - left) / 2 - middle;

    for (int place = 0; place < HudPlaceCount; place++)
    {
        const bool top = place < 3;
        const int column = place % 3;
        float edge = kMarginY;              // from the screen's top or bottom
        if (place == HudTop && (drawn >> PC_HUD_MEGA_METER & 1)) edge += kMegaMeterHeight;
        for (int i = 0; i < PC_HUD_PIECE_COUNT; i++)
        {
            if (!here[i] || s.place[i] != place || (beside && i == PC_HUD_LIVES)) continue;
            render::HudPiece* row[2] = {&all[i], beside && i == PC_HUD_TIME ? &all[PC_HUD_LIVES] : nullptr};
            const float h = std::max(row[0]->h, row[1] ? row[1]->h : 0.0f);
            for (int k = 0; k < 2; k++)
            {
                render::HudPiece* p = row[k];
                if (!p) continue;
                const float before = k ? row[0]->w + kGap : 0.0f;
                p->x = column == 0 ? left + before : column == 2 ? right - before - p->w : (width - p->w) / 2;
                const float in = edge + (h - p->h) / 2;
                // (all of a stack leaves together: by the way of the one furthest in, and more)
                p->y = top ? in : 192.0f - in - p->h;
                p->y += (top ? -1.0f : 1.0f) * away * (in + p->h + 2.0f);
                Add(out, *p);
            }
            edge += h + kGap;
        }
    }
    return out;
}
}
