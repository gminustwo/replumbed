// The touchscreen (Android; elsewhere for tests, --fingers): the DS's buttons over the picture, and fingers as a mouse for the rest.
//
// A finger that lands on a control holds it until it leaves the screen; on A, B, X or Y it slides to the next one. In a level the d-pad
// is where its finger lands in the lower left, in menus only where it is drawn, so that the DS's own touch menus can be tapped around it.
// The controls go away once a controller or a keyboard is used, and come back at the next touch. In the settings and on the start screen
// there are none: a finger taps, and drags what is longer than the screen.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once
#include <SDL.h>

#include <cstdint>

struct ImDrawList;

namespace touch
{
void Start(bool here);                          // before SDL_Init: whether there is a touchscreen to take care of
bool Here();
void Set(bool on, float size);                  // the settings' (size: 1 as it is)

// What the program is showing: its own menu, the minigames (whose screen is all touch: only the menu's button), a level, the world map, other.
enum class Place { Menu, Minigames, Level, Map, Other };
void Show(Place place, int w, int h);           // each picture, before its events; w, h: the window's pixels
// The stored item's circle on the screen, which is a control as well (r 0: not there).
void Item(float x, float y, float r);

// In place of SDL_PollEvent: fingers come as the controls' or as a mouse's events, and Android's back button as Esc.
bool Poll(SDL_Event* e);

bool Controls();                                // they are on the screen
uint32_t Bits();                                // what they hold (controls.h: a bit for each action)
bool TakeMenu();                                // the menu's button was pressed since the last time
// How far the controls reach into the picture at the bottom, from the left and from the right, in the window's pixels.
float Left();
float Right();
void Draw(ImDrawList* dl);
}
