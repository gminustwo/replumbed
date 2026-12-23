// The bottom screen's parts the one-screen view still needs (bottom.h). Addresses are from New
// Super Mario Bros. (USA, A2DE); the pieces' places were measured on the game's bottom screen.
//
// Copyright (C) 2026 the nsmb-ds-recomp authors. GPL-3.0-or-later.
#include "bottom.h"

#include <atomic>
#include <cstdio>

namespace nsmb
{
namespace
{
const uint32_t kKeyB = 1u << 1, kKeySelect = 1u << 2;
// Game::playerInventoryPowerup (u8 a player): the stored item, 0 none.
const uint32_t kStoredItem = 0x0208B32C;
// The stored item's circle on the bottom screen in a level (x 184-247, y 120-183): a touch in it
// uses the item. Touched for this many game frames, then let go.
const uint32_t kItemX = 216, kItemY = 152;
const int kTapFrames = 4;

std::atomic<bool> panelOpen{false}, onMap{false}, levelHud{false};
std::atomic<int> storedItem{0};
uint32_t prevKeys = 0;
uint32_t heldBack = 0;   // keys that closed or opened the panel: kept from the game until let go
int tap = 0;
}

uint32_t BottomKeys(const GameState& last, uint32_t keys, uint32_t& touch)
{
    const uint32_t pressed = keys & ~prevKeys;
    prevKeys = keys;
    const Scene scene = (Scene)last.scene;
    const bool map = scene == Scene::Worldmap && !last.bottomMenu;
    if (map)
    {
        if (panelOpen && (pressed & (kKeySelect | kKeyB)))
        {
            panelOpen = false;
            heldBack = keys;
            fprintf(stderr, "state: the world's overview closed (%s)\n", pressed & kKeySelect ? "Select" : "B");
        }
        else if (!panelOpen && (pressed & kKeySelect))
        {
            panelOpen = true;
            heldBack = keys;
            fprintf(stderr, "state: the world's overview (the bottom screen) opened (Select)\n");
        }
        if (panelOpen) keys = 0;    // (the open panel takes the buttons; the mouse touches it)
        else touch = 0;              // (the bottom screen is out of sight)
        keys &= ~kKeySelect;
    }
    else if (panelOpen)
    {
        panelOpen = false;
        fprintf(stderr, "state: the world's overview closed (the map left)\n");
    }
    if (scene == Scene::Stage && !last.bottomMenu)
    {
        // Select uses the stored item: a touch on its circle, as the DS has it.
        if ((pressed & kKeySelect) && !last.paused && tap == 0)
        {
            tap = kTapFrames;
            fprintf(stderr, "input: Select: the stored item touched for the game (item %d)\n", storedItem.load());
        }
        keys &= ~kKeySelect;
    }
    else tap = 0;
    if (tap > 0)
    {
        touch = 0x80000000u | (kItemX << 8) | kItemY;
        tap--;
    }
    heldBack &= keys;
    return keys & ~heldBack;
}

void BottomAfterFrame(const uint8_t* mainRam, uint32_t ramMask, const GameState& s)
{
    const Scene scene = (Scene)s.scene;
    onMap = scene == Scene::Worldmap && !s.bottomMenu;
    levelHud = scene == Scene::Stage && !s.bottomMenu;
    storedItem = levelHud.load() ? mainRam[kStoredItem & ramMask] : 0;
}

bool MapPanelOpen() { return panelOpen; }
bool OnMap() { return onMap; }
bool LevelHud() { return levelHud; }
int StoredItem() { return storedItem; }

int StarCoinPieces(float topWidth, Piece out[3])
{
    // On the bottom screen: three coins rising to the right (31x32 each, measured in 1-1), drawn
    // there as sprites only once collected (the empty slots are its background, left out here).
    // On the top: 0.4 their size, in a row ending just left of the timer's clock (x 204-217,
    // y 2-14 on a DS; the widescreen HUD moves it right by the view's extra width).
    const float clockLeft = 204.0f + (topWidth > 256.0f ? topWidth - 256.0f : 0.0f);
    const float k = 0.4f, size = 35.0f, pitch = 15.0f;
    for (int i = 0; i < 3; i++)
    {
        Piece& p = out[i];
        p.sx = 30.0f + 44.0f * i;
        p.sy = 148.0f - 6.0f * i;
        p.sw = p.sh = size;
        p.w = p.h = size * k;
        p.x = clockLeft - 3.0f - p.w - pitch * (2 - i);
        p.y = 8.5f - p.h / 2;
    }
    return 3;
}

Piece StoredItemPiece(float topWidth)
{
    // The item's circle (64x64 at 184, 120), at the top center, 24 pixels across.
    Piece p;
    p.sx = 184.0f;
    p.sy = 120.0f;
    p.sw = p.sh = 64.0f;
    p.w = p.h = 24.0f;
    p.x = topWidth / 2 - p.w / 2;
    p.y = 1.0f;
    return p;
}
}
