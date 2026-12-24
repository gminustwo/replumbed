// A level's HUD on the one screen: the counters of the DS's upper screen and the pieces of its lower one (the level's number,
// the way to its end, lives, score, star coins, the stored item), each at a place the player chooses (the menu's HUD page). The
// game draws them all as on the DS, and the renderer puts them there (render/gl_renderer.h: SetHud).
//
// Copyright (C) 2026 the nsmb-ds-recomp authors. GPL-3.0-or-later.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "PC/Values.hpp"
#include "gl_renderer.h"

namespace nsmb
{
enum HudPlace { HudHidden = -1, HudTopLeft, HudTop, HudTopRight, HudBottomLeft, HudBottom, HudBottomRight, HudPlaceCount };

struct HudSettings
{
    bool show = true;
    int place[PC_HUD_PIECE_COUNT];          // PCHudPiece -> HudPlace
    float scale = 1.0f, opacity = 1.0f;
    bool within169 = false;                 // on a wider screen, no further out than on a 16:9 one
    HudSettings();
};

const char* HudPieceName(int piece);        // "Star coins"
const char* HudPieceKey(int piece);         // settings.ini [hud] star_coins
int HudDefaultPlace(int piece);
const char* HudPlaceKey(int place);         // "top-left"
HudSettings ReadHudSettings(const std::map<std::string, std::string>& settings);

// Where the pieces are now: drawn has a bit for each the game drew (Frame::hudDrawn), width is the view's in DS pixels, away how
// far they are out of the picture (0: not, 1: all of them), elements whether a pack draws them (HdTextures::HasElements).
std::vector<render::HudPiece> LayoutHud(const HudSettings& s, uint32_t drawn, bool itemStored, float width, float away, bool elements);
}
