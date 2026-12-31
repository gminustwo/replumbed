// The DS's lower screen on a display of its own: the lower one of a handheld with two (on Android a Presentation, BottomDisplay.java), or a
// second one at a computer. The program goes on drawing with its one OpenGL context: into the window there between Begin and End.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once
#include <SDL.h>

namespace second
{
bool There();                               // there is a display for it
// From now on it is to be there, or not anymore (the drawing thread). test: a hidden window, without a second display.
void Want(SDL_Window* main, SDL_GLContext context, bool on, bool test = false);
// Before each picture (the drawing thread): whether its window is there, and its size in pixels.
bool Ready(int& width, int& height);
bool Begin();                               // what is drawn goes there
void End();                                 // it is shown, and what is drawn goes to the main window again
// Its window's events, which are nobody else's.
bool Event(const SDL_Event& e);
bool Touch(float& x, float& y);             // it is touched (or clicked), in its pixels
}
