// The minigames on the one screen: they need both of the DS's screens, which are shown as one tall picture, and its touch screen.
// The mouse touches its lower half, and so does a controller: a stick or the d-pad moves a pointer there, the button that accepts
// touches. For the minigame that wants to be blown at: any of the buttons the DS has besides (X, Y, L, R), or the mouse's right one.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once
#include <cstdint>

#include "overlay.h"

namespace nsmb
{
class MinigamePointer
{
public:
    // Once for each picture shown. keys: what the player holds (the DS's bits), of which what the pointer takes is cleared; x, y:
    // the sticks, -1 to 1. on: the minigames are on the screen; back: a menu whose arrow the button that goes back touches.
    void Update(bool on, bool back, double now, uint32_t& keys, float x, float y);
    void Hide() { shownUntil = 0; }         // the mouse is in use
    bool Touches() const { return down || goesBack; }
    bool Used(double now) const;            // now or a moment ago
    int X() const { return goesBack ? 236 : (int)px; }      // on the lower screen
    int Y() const { return goesBack ? 171 : (int)py; }
    bool Blows() const { return blows; }
    // Into the lower screen's place in the window.
    void Draw(render::Overlay& overlay, const render::Rect& screen, double now) const;

private:
    float px = 128.0f, py = 96.0f;
    bool on = false, down = false, goesBack = false, blows = false;
    double last = 0, shownUntil = 0;
};

// Both screens of a mod with a program of its own (state.h: SetOwnProgram), whose places are for the DS's two: in a window of w x h.
// large: this one gets most of it, and the other what is left beside it, at least a third of its size (-1: both the same). above: one
// above the other; so it is too in a window that isn't wider than it is high.
struct TwoScreens { int x[2], y[2], w[2], h[2]; };
TwoScreens PlaceScreens(int w, int h, int large, bool above);
// Or only this one, as large as it can be. (The other one is far outside.)
TwoScreens PlaceOneScreen(int w, int h, int which);
// What such a mod gets of the buttons and the touch screen (0x80000000 | x << 8 | y): Select touches the stored item in a level.
struct GameState;
uint32_t OwnKeys(const GameState& last, uint32_t keys, uint32_t& touch);
}
