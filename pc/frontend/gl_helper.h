// A second OpenGL context that shares the window's programs: a thread of its own makes them there while the window draws on.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once
#include <SDL.h>

class GlHelper
{
public:
    // On the main thread, with the window's context current (it is afterwards too). false: there is none here.
    bool Make(SDL_Window* window, SDL_GLContext context);
    // On the thread, before and after its work.
    bool Enter();
    void Leave();
    // On the main thread, after the thread's end.
    void Delete();

private:
#ifdef __ANDROID__
    void *Display = nullptr, *Surface = nullptr, *Context = nullptr;
#else
    SDL_Window* Hidden = nullptr;
    SDL_GLContext Context = nullptr;
#endif
};
