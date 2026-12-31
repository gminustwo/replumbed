// Co-op: which player something in the picture belongs to, and the colors of those who play as somebody that another one already is.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once
#include <cstdint>

#include "PC/Values.hpp"

namespace render
{
constexpr int kPlayers = 4;

// How a player's colors are changed. The first of each kind stays as it is.
enum PlayerLook
{
    LookOwn,
    LookMario2, LookMario3, LookMario4,         // yellow and purple; light blue and black; pink and teal
    LookLuigi2, LookLuigi3, LookLuigi4,         // purple and black; orange and teal; ice blue and white
    LookOther2, LookOther3, LookOther4          // a character of a player's own: all of its colors but its skin turned
};

struct PlayerLooks
{
    int look[kPlayers] = {};
    int pack[kPlayers] = {};                    // whose character's file it is (GLRenderer::Character), -1: none
};

// Whose this is (Owner in the capture). What isn't a player's own is the first one's: who stands on the map.
inline int PlayerOf(uint32_t owner) { return (owner & 0xF0000000u) == PC_OWNER_PLAYER ? (int)(owner % kPlayers) : 0; }

// vec3 Recolor(vec3 color, int look), for the shaders that draw them.
extern const char* const kRecolor;
// The same here: 0xRRGGBB.
uint32_t Recolor(uint32_t color, int look);
}
