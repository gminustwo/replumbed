// The bottom screen's parts the one-screen view still needs (idea from the NSMB DS Vanilla+ native
// port, which the user liked, 2026-12-05; written anew here):
//
// - On the world map, Select (a tap of Back on a controller) shows the bottom screen, the world's
//   overview, as a panel over the map; Select or B closes it. While it is open the game gets no
//   buttons, and the mouse touches the panel.
// - In a level, the collected star coins (gold medallions) show at the top right beside the timer
//   and the stored item at the top center (frontend: drawn from the bottom screen's sprites), and
//   Select uses the stored item (it touches the item's circle on the bottom screen for the game:
//   the DS uses it only by touch).
//
// Copyright (C) 2026 the nsmb-ds-recomp authors. GPL-3.0-or-later.
#pragma once
#include <cstdint>

#include "state.h"

namespace nsmb
{
// Before each game frame (the game's thread): the player's keys (DS bits: A 0, B 1, Select 2, ...)
// for the game, with the touch (0x80000000 | x << 8 | y, or 0) it gets.
uint32_t BottomKeys(const GameState& last, uint32_t keys, uint32_t& touch);
// After each game frame (the game's thread).
void BottomAfterFrame(const uint8_t* mainRam, uint32_t ramMask, const GameState& s);

// For the window (the main thread):
bool MapPanelOpen();   // the overview is wanted on screen
bool OnMap();          // the world map, its overview not taken over by a menu of its own
bool LevelHud();       // in a level, with the top screen shown: the star coins and stored item drawn on it
int StoredItem();      // the stored item (0: none)

// Where the pieces are on the bottom screen (DS pixels) and where they go on the top one, whose
// view is topWidth DS pixels wide (the timer sits at its right end, moved by the widescreen HUD).
struct Piece
{
    float sx, sy, sw, sh;   // on the bottom screen
    float x, y, w, h;       // on the top screen
};
int StarCoinPieces(float topWidth, Piece out[3]);
Piece StoredItemPiece(float topWidth);
}
