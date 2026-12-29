// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <SDL.h>
#include <string_view>

class WindowMode
{
public:
    enum Mode { Windowed, Fullscreen, Borderless };

    static Mode Read(std::string_view value);
    const char* Setting() const;
    Mode Current() const { return current; }
    Mode Toggled() const { return current == Windowed ? last : Windowed; }
    bool Set(SDL_Window* window, Mode next);
    void OnDisplayChange(SDL_Window* window, const SDL_Event& event);

private:
    Mode current = Windowed;
    Mode last = Fullscreen;
#ifdef _WIN32
    SDL_Rect saved{};
    bool maximized = false;
    void Restore(SDL_Window* window);
#endif
};
