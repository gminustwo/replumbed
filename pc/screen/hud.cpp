// Where a level's HUD is and what it looks like (hud.h).
//
// Sizes are in units of 1/720 of the screen's height, those of New Super Mario Bros. U Deluxe's layouts (GameScene, PaZanki_02),
// which say where its lives, star coins, coins, score and time are to each other; the pieces' places on the DS's screens were
// measured on its picture.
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
using render::HudPiece;

const uint32_t kBG1 = 2;                                // (HudPiece::layers)
const float kUnit = 192.0f / 720.0f;                    // in DS pixels

struct Source
{
    const char* key;
    const char* name;
    int place;                              // the default
    float height;                           // the room it takes in a stack
};
const Source kSources[PC_HUD_PIECE_COUNT] = {           // (as PCHudPiece)
    {"coins", "Coins", HudTopLeft, 46},
    {"time", "Time", HudTopRight, 56},
    {"progress", "Progress", HudTop, 0},                // (as wide as there is room: Layout::strip)
    {"lives", "Lives", HudTopLeft, 61},
    {"score", "Score", HudTopRight, 56},
    {"star_coins", "Star coins", HudTopLeft, 54},
    {"item", "Stored item", HudBottomRight, 136},
};
// From the screen's top down, whatever is in one place.
const int kOrder[PC_HUD_PIECE_COUNT] = {PC_HUD_PROGRESS, PC_HUD_LIVES, PC_HUD_STAR_COINS, PC_HUD_COINS, PC_HUD_TIME, PC_HUD_SCORE, PC_HUD_ITEM};
const char* const kPlaces[HudPlaceCount] = {"top-left", "top", "top-right", "bottom-left", "bottom", "bottom-right"};
const float kTop = 28, kLeft = 52, kRight = 75, kGap = 4, kScoreGap = 46;
const float kItemMargin = 40, kStripMargin = 14;
const float kMegaMeterHeight = 82;                      // of the game's own, at the top's middle

// The sheet's cells (tools/elements/hud.py).
enum SheetCell { White = 0, Gold = 10, Times = 20, Mario, Luigi, Coin, Clock, StarCoin, StarPlace, Flag, LuigiFlag, Boss };
const float kCell = 64, kCellPixels = 256;
const int kSheetAcross = 8;
const float kDigit = 25.6f, kGoldDigit = 23.04f, kSpaced = 27.6f;       // from one digit to the next

// The strip on the DS's lower screen: its panel, and in it the line from the start to the end.
const float kPanelX = 7, kPanelY = 38, kPanelW = 242, kPanelH = 55;
const float kStartX = 20, kStripWidth = 212;
const uint32_t kNavy = 0x293194, kSand = 0xFFAD5A, kPanel = 0xB5B5B5, kPanelEdge = 0x404040, kRing = 0x34AE71, kDisc = 0xEBEBEB;

std::string Get(const std::map<std::string, std::string>& settings, const std::string& key, const char* def)
{
    const auto it = settings.find("hud." + key);
    return it == settings.end() ? def : it->second;
}

struct Layout
{
    const HudState& now;
    float unit;                             // in DS pixels, with the player's size
    float strip;                            // of a pixel of the DS's strip, in units
    std::vector<HudPiece> out;
    float ox = 0, oy = 0;                   // where the piece being drawn is, in DS pixels

    HudPiece& Add(HudPiece::Kind kind, float x, float y, float w, float h)
    {
        HudPiece p;
        p.kind = kind;
        p.x = ox + x * unit;
        p.y = oy + y * unit;
        p.w = w * unit;
        p.h = h * unit;
        out.push_back(p);
        return out.back();
    }
    // A picture of the sheet's around a place.
    HudPiece& Picture(int cell, float x, float y, float size = 1.0f)
    {
        const float w = kCell * size;
        HudPiece& p = Add(HudPiece::Sheet, x - w / 2, y - w / 2, w, w);
        p.sx = (cell % kSheetAcross) * kCellPixels;
        p.sy = (cell / kSheetAcross) * kCellPixels;
        p.sw = p.sh = kCellPixels;
        return p;
    }
    // A part of one of the DS's screens around a place: k units to its pixel.
    HudPiece& Screen(int piece, int screen, float sx, float sy, float sw, float sh, float x, float y, float k)
    {
        HudPiece& p = Add(HudPiece::Screen, x - sw * k / 2, y - sh * k / 2, sw * k, sh * k);
        p.screen = screen;
        p.piece = piece;
        // (the game has moved what is right of the middle to the wide screen's end: PC_hudX)
        p.sx = sx + (screen == 0 && sx > 128.0f ? now.extra : 0.0f);
        p.sy = sy;
        p.sw = sw;
        p.sh = sh;
        return p;
    }
    // border: how wide its edge is, in units.
    HudPiece& Box(float x, float y, float w, float h, uint32_t color, float border = 0, uint32_t edge = 0)
    {
        HudPiece& p = Add(HudPiece::Box, x, y, w, h);
        p.color = color;
        p.border = border * unit;
        p.edge = edge;
        return p;
    }
    HudPiece& Circle(float x, float y, float across, uint32_t color, float border, uint32_t edge, float opacity)
    {
        HudPiece& p = Box(x - across / 2, y - across / 2, across, across, color, border, edge);
        p.radius = p.h / 2;
        p.sprites = opacity;
        return p;
    }

    float Width(int piece) const
    {
        switch (piece)
        {
        case PC_HUD_COINS: return 47 + 2 * kGoldDigit;
        case PC_HUD_TIME: return 124;
        case PC_HUD_PROGRESS: return kPanelW * strip;
        case PC_HUD_LIVES: return 62 + (now.lives > 9 ? 2 : 1) * kDigit;
        case PC_HUD_SCORE: return 8 * kSpaced + kDigit;
        case PC_HUD_STAR_COINS: return 141;
        default: return kSources[piece].height;
        }
    }
    float Height(int piece) const { return piece == PC_HUD_PROGRESS ? kPanelH * strip : kSources[piece].height; }

    void Draw(int piece)
    {
        if (piece == PC_HUD_PROGRESS) DrawStrip();
        else if (piece == PC_HUD_ITEM) DrawItem();
        else if (now.sheet) DrawCounter(piece);
        else DrawOwn(piece);
    }

    // As New Super Mario Bros. U Deluxe has them.
    void DrawCounter(int piece)
    {
        switch (piece)
        {
        case PC_HUD_LIVES:
            Picture(now.luigi ? Luigi : Mario, 24, 31);
            Picture(Times, 53, 39);
            if (now.lives > 9) Picture(White + now.lives / 10 % 10, 62 + kDigit * 0.5f, 39);
            Picture(White + now.lives % 10, 62 + kDigit * (now.lives > 9 ? 1.5f : 0.5f), 39);
            break;
        case PC_HUD_STAR_COINS:
            for (int i = 0; i < 3; i++)
            {
                const HudState::Star& c = now.star[i];
                if (c.there) Picture(StarCoin, 24 + 47.0f * i, 27, c.scale).light = c.bright ? 0.5f : 0.0f;
                else Picture(StarPlace, 24 + 47.0f * i, 27);
            }
            break;
        case PC_HUD_COINS:
            Picture(Coin, 24, 23);
            Picture(Gold + now.coins / 10 % 10, 47 + kGoldDigit * 0.5f, 26);
            Picture(Gold + now.coins % 10, 47 + kGoldDigit * 1.5f, 26);
            break;
        case PC_HUD_TIME:
        case PC_HUD_SCORE:
        {
            if (piece == PC_HUD_TIME) Picture(Clock, 17, 28);
            const int digits = piece == PC_HUD_TIME ? 3 : 9;
            const float last = Width(piece) - kDigit / 2;
            for (int i = digits - 1; i >= 0; i--)
            {
                int left = piece == PC_HUD_TIME ? now.time : now.score;
                for (int k = 0; k < i; k++) left /= 10;
                Picture(White + left % 10, last - i * kSpaced, 28);
            }
            break;
        }
        }
    }

    // The same with the DS's own pictures.
    void DrawOwn(int piece)
    {
        switch (piece)
        {
        case PC_HUD_LIVES:
            Screen(piece, 1, 178, 9, 18, 22, 24, 31, 2.2f);
            Screen(piece, 1, 199, 13, 14, 14, 54, 39, 1.6f);
            if (now.lives > 9) Screen(piece, 1, 216, 12, 9, 16, 77, 39, 2.2f);
            Screen(piece, 1, 225, 12, 10, 16, now.lives > 9 ? 98.0f : 78.0f, 39, 2.2f);
            break;
        case PC_HUD_STAR_COINS:
            for (int i = 0; i < 3; i++)
            {
                const float x = 24 + 47.0f * i;
                Circle(x, 27, 46, 0x002973, 2.5f, 0xA59C84, 0.7f);
                if (now.star[i].there) Screen(piece, 1, 25.5f + 44.25f * i, 144.0f - 6.0f * i, 44, 44, x, 27, 1.4f);
            }
            break;
        case PC_HUD_COINS:
            Screen(piece, 0, 15, 2, 12, 14, 24, 23, 2.8f);
            Screen(piece, 0, 42, 2, 17, 15, 68, 24, 2.5f);
            break;
        case PC_HUD_TIME: Screen(piece, 0, 201, 0, 43, 18, 66, 28, 2.6f); break;
        case PC_HUD_SCORE:
            // (its digits climb there)
            for (int i = 7; i >= 0; i--) Screen(piece, 1, 130.0f - 8 * i, 110.0f + i, 9, 16, Width(piece) - 11 - i * 19.0f, 28, 2.2f);
            break;
        }
    }

    // Two circles, and what is in them. (Nothing hides less of the level.)
    void DrawItem()
    {
        const float h = kSources[PC_HUD_ITEM].height, k = h / 64, show = now.item ? 1.0f : 0.6f;
        Circle(h / 2, h / 2, h, kDisc, 4 * k, kRing, show);
        Screen(PC_HUD_ITEM, 1, 183, 119, 66, 66, h / 2, h / 2, k).sprites = show;
    }

    void DrawStrip()
    {
        const float k = strip;
        const auto box = [&](float x, float y, float w, float h, uint32_t color, float border = 0, uint32_t edge = 0) -> HudPiece& {
            return Box((x - kPanelX) * k, (y - kPanelY) * k, w * k, h * k, color, border * k, edge);
        };
        HudPiece& panel = box(kPanelX, kPanelY, kPanelW, kPanelH, kPanel, 1.2f, kPanelEdge);
        panel.sprites = 0.55f;
        panel.radius = 7 * k * unit;

        box(24, 83, 202, 2, kNavy);
        for (int x = 25; x < 222; x += 4) box((float)x, 82, 1, 4, kNavy);
        box(16, 80, 8, 8, 0xFFFFFF, 1, kNavy);
        const auto picture = [&](int cell, float x, float y, float across) { Picture(cell, (x - kPanelX) * k, (y - kPanelY) * k, across * k / 62); };
        if (now.boss && now.sheet) picture(Boss, 232, 78, 18);
        else if (now.boss) Screen(PC_HUD_PROGRESS, 1, 224, 72, 17, 18, (232.5f - kPanelX) * k, (81 - kPanelY) * k, k).layers = kBG1;
        else
        {
            static const struct { float x, y, w, h; uint32_t color; } kCastle[] = {
                {225, 67, 2, 1, kNavy}, {228, 67, 2, 1, kNavy}, {231, 67, 2, 1, kNavy}, {234, 67, 2, 1, kNavy}, {237, 67, 2, 1, kNavy},
                {225, 68, 14, 4, kNavy}, {226, 68, 12, 3, kSand},
                {227, 68, 1, 1, kNavy}, {230, 68, 1, 1, kNavy}, {233, 68, 1, 1, kNavy}, {236, 68, 1, 1, kNavy},
                {226, 72, 12, 4, kNavy}, {227, 72, 10, 4, kSand}, {228, 74, 2, 2, kNavy}, {231, 74, 2, 2, kNavy}, {234, 74, 2, 2, kNavy},
                {224, 76, 16, 3, kNavy}, {225, 77, 14, 1, kSand},
                {225, 79, 14, 8, kNavy}, {226, 79, 12, 7, kSand}, {230, 81, 4, 6, kNavy},
            };
            for (const auto& c : kCastle) box(c.x, c.y, c.w, c.h, c.color);
        }

        const float w = kPanelW * k, h = kPanelH * k;
        if (!now.sheet)
        {
            Screen(PC_HUD_FLAG, 1, kPanelX, kPanelY, kPanelW, kPanelH, w / 2, h / 2, k);
            Screen(PC_HUD_PROGRESS, 1, kPanelX, kPanelY, kPanelW, kPanelH, w / 2, h / 2, k);
            return;
        }
        if (now.drawn >> PC_HUD_FLAG & 1)
        {
            const float x = kStartX + kStripWidth * now.flag, up = now.flagUp;
            box(x - 1.3f, 50 - up, 2.6f, 33, 0xFFFFFF, 0.7f, 0x000000);
            picture(now.luigi ? LuigiFlag : Flag, x + 7.5f, 57 - up, 16);
        }
        if (now.head)
        {
            const float x = kStartX + kStripWidth * now.progress;
            HudPiece& arrow = Add(HudPiece::Arrow, (x - 8 - kPanelX) * k, (66 - kPanelY) * k, 16 * k, 15 * k);
            arrow.color = 0xF7E300;
            arrow.border = 1.2f * k * unit;
            picture(now.luigi ? Luigi : Mario, x, 54, 22.5f);
        }
    }
};
}

HudSettings::HudSettings()
{
    for (int i = 0; i < PC_HUD_PIECE_COUNT; i++) place[i] = kSources[i].place;
}

const char* HudPieceName(int piece) { return kSources[piece].name; }
const char* HudPieceKey(int piece) { return kSources[piece].key; }
int HudDefaultPlace(int piece) { return kSources[piece].place; }
int HudOrder(int n) { return kOrder[n]; }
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

HudState ReadHudState(const render::Frame* before, const render::Frame& frame, float alpha)
{
    const auto value = [](const render::Frame& f, int v) { return f.hudValues[v - PC_OUT_HUD_COINS]; };
    HudState h;
    h.drawn = frame.hudDrawn;
    h.coins = (int)value(frame, PC_OUT_HUD_COINS);
    h.time = (int)value(frame, PC_OUT_HUD_TIME);
    h.lives = (int)(value(frame, PC_OUT_HUD_LIVES) & 0xFFFF);
    h.luigi = value(frame, PC_OUT_HUD_LIVES) >> 16 & 1;
    h.score = (int)value(frame, PC_OUT_HUD_SCORE);
    for (int i = 0; i < 3; i++)
    {
        const uint32_t v = value(frame, PC_OUT_HUD_STAR_COINS) >> 10 * i & 0x3FF;
        h.star[i] = {(v & 0x100) != 0, (v & 0x200) != 0, (v & 0xFF) / 128.0f};
    }
    const uint32_t p = value(frame, PC_OUT_HUD_PROGRESS);
    h.progress = (p & 0xFFFF) / 4096.0f;
    h.head = p >> 16 & 1;
    h.boss = p >> 17 & 1;
    const uint32_t f = value(frame, PC_OUT_HUD_FLAG);
    h.flag = (f & 0xFFFF) / 4096.0f;
    h.flagUp = (float)(f >> 16);
    if (before && before->hud && before->number + 1 == frame.number)
    {
        const float from = (value(*before, PC_OUT_HUD_PROGRESS) & 0xFFFF) / 4096.0f;
        if (std::fabs(h.progress - from) < 0.02f) h.progress = from + (h.progress - from) * alpha;     // (else through a pipe)
    }
    return h;
}

bool OnMapFrame(const render::Frame& frame) { return frame.hudDrawn >> PC_HUD_MAP_CIRCLE & 1; }

std::vector<HudPiece> LayoutMapItem(const render::Frame& frame)
{
    // The circle's sprites are 48 by 48 pixels, the circle in them is 38 across.
    float x = 1e9f, y = 1e9f;
    const render::EngineState& e = frame.engine[0];
    const uint16_t* oam = (const uint16_t*)e.oam;
    for (int i = 0; i < 128; i++)
    {
        if (e.owners[i].owner != (PC_OWNER_HUD | PC_HUD_MAP_CIRCLE)) continue;
        const int at = oam[i * 4 + 1] & 0x1FF;
        x = std::min(x, (float)(at >= 448 ? at - 512 : at));
        y = std::min(y, (float)(oam[i * 4] & 0xFF));
    }
    if (x > 1000.0f) return {};
    std::vector<HudPiece> out(2);
    HudPiece& circle = out[0];
    circle.kind = HudPiece::Box;
    circle.x = x + 5;
    circle.y = y + 5;
    circle.w = circle.h = 38;
    circle.radius = 19;
    circle.color = 0xFFFFFF;
    circle.border = 2.8f;
    circle.edge = kRing;
    HudPiece& item = out[1];
    item.screen = 0;
    item.piece = PC_HUD_MAP_ITEM;
    item.x = item.sx = x;
    item.y = item.sy = y;
    item.w = item.sw = item.h = item.sh = 48;
    return out;
}

std::vector<HudPiece> LayoutHud(const HudSettings& s, const HudState& now, float width, float away)
{
    // (all of it comes and goes with the DS's upper screen's counters)
    if (!s.show || away >= 1.0f || !(now.drawn >> PC_HUD_IN_PLAY & 1)) return {};
    const float unit = kUnit * s.scale;
    const float inset = s.within169 ? std::max(0.0f, (width - 192.0f * 16.0f / 9.0f) / 2.0f) : 0.0f;
    const float across = width - 2 * inset, high = 192.0f / unit;
    Layout l{now, unit, std::clamp(across * 0.27f - 20.0f, 72.0f, 105.0f) / kPanelW / kUnit, {}};

    bool here[PC_HUD_PIECE_COUNT];
    for (int i = 0; i < PC_HUD_PIECE_COUNT; i++) here[i] = s.place[i] >= 0 && (now.drawn >> i & 1);

    // The score beside the time (nearer the middle), where there is room for both.
    const int timePlace = s.place[PC_HUD_TIME];
    bool beside = here[PC_HUD_TIME] && here[PC_HUD_SCORE] && timePlace == s.place[PC_HUD_SCORE] && timePlace % 3 != 1;
    if (beside)
    {
        float middle = 0.0f;                // half of what is at the top's or bottom's middle
        for (int i = 0; i < PC_HUD_PIECE_COUNT; i++)
            if (here[i] && s.place[i] % 3 == 1 && s.place[i] / 3 == timePlace / 3) middle = std::max(middle, l.Width(i) / 2 + kGap);
        beside = (kRight + l.Width(PC_HUD_TIME) + kScoreGap + l.Width(PC_HUD_SCORE) + middle) * unit <= across / 2;
    }

    for (int place = 0; place < HudPlaceCount; place++)
    {
        const bool top = place < 3;
        const int column = place % 3;
        float edge = 0;                     // from the screen's top or bottom, in units
        for (int k = 0; k < PC_HUD_PIECE_COUNT; k++)
        {
            const int i = kOrder[top ? k : PC_HUD_PIECE_COUNT - 1 - k];
            if (!here[i] || s.place[i] != place || (beside && i == PC_HUD_SCORE)) continue;
            const bool strip = i == PC_HUD_PROGRESS, item = i == PC_HUD_ITEM;
            if (edge == 0)
            {
                edge = strip ? kStripMargin : item ? kItemMargin : kTop;
                if (place == HudTop && (now.drawn >> PC_HUD_MEGA_METER & 1)) edge += kMegaMeterHeight / s.scale;
            }
            const float w = l.Width(i), h = l.Height(i), side = strip || item ? kItemMargin : column == 0 ? kLeft : kRight;
            l.ox = inset + (column == 0 ? side * unit : column == 2 ? across - (side + w) * unit : (across - w * unit) / 2);
            // (all of a stack leaves together: by the way of the one furthest in, and more)
            l.oy = ((top ? edge : high - edge - h) + (top ? -1.0f : 1.0f) * away * (edge + h + 8)) * unit;
            l.Draw(i);
            if (beside && i == PC_HUD_TIME)
            {
                l.ox += (column == 2 ? -(kScoreGap + l.Width(PC_HUD_SCORE)) : w + kScoreGap) * unit;
                l.Draw(PC_HUD_SCORE);
            }
            edge += h + kGap;
        }
    }
    return std::move(l.out);
}
}
