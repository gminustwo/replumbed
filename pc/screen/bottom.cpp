// The bottom screen's parts the one-screen view still needs (bottom.h).
//
// Copyright (C) 2026 the nsmb-ds-recomp authors. GPL-3.0-or-later.
#include "bottom.h"

#include <atomic>
#include <cstdio>

#include "game_host.h"

namespace nsmb
{
namespace
{
const uint32_t kKeyB = 1u << 1, kKeySelect = 1u << 2, kKeyItem = 1u << 12;     // (the item's: controls.h)
// The stored item's circle on the bottom screen in a level (x 184-247, y 120-183): a touch in it
// uses the item. Touched for this many game frames, then let go.
const uint32_t kItemX = 216, kItemY = 152;
const int kTapFrames = 4;

std::atomic<bool> panelOpen{false}, onMap{false}, hudLate{false};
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
        // The stored item's button: a touch on its circle, as the DS has it.
        if ((pressed & kKeyItem) && !last.paused && tap == 0)
        {
            tap = kTapFrames;
            fprintf(stderr, "input: the stored item touched for the game (item %d)\n", storedItem.load());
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
    return keys & ~heldBack & 0xFFF;
}

void BottomAfterFrame(const GameState& s)
{
    const Scene scene = (Scene)s.scene;
    onMap = scene == Scene::Worldmap && !s.bottomMenu;
    hudLate = s.hudLate;
    storedItem = scene == Scene::Stage ? (&game::Var<uint8_t>("_ZN4Game22playerInventoryPowerupE"))[game::Var<uint32_t>("_ZN4Game13localPlayerIDE") & 1] : 0;
}

bool MapPanelOpen() { return panelOpen; }
bool OnMap() { return onMap; }
bool HudLate() { return hudLate; }
int StoredItem() { return storedItem; }
}
