// SPDX-License-Identifier: GPL-3.0-or-later
#include "window_mode.h"
#include <cstdio>

#ifdef _WIN32
#include <SDL_syswm.h>

namespace
{
bool WindowError(const char* operation)
{
    SDL_SetError("%s (%lu)", operation, GetLastError());
    return false;
}

// A monitor-sized WS_POPUP can trigger an exclusive OpenGL presentation path.
// Keep a normal, non-topmost window, including while another app has focus.
bool FitMonitor(SDL_Window* window)
{
    SDL_SysWMinfo info{};
    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_WINDOWS) return false;
    const HWND hwnd = info.info.win.window;
    MONITORINFO monitor{sizeof(MONITORINFO)};
    if (!GetMonitorInfo(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor))
        return WindowError("Cannot get monitor bounds");
    const RECT& r = monitor.rcMonitor;
    const LONG_PTR style = GetWindowLongPtr(hwnd, GWL_STYLE);
    if ((style & WS_POPUP) && !SetWindowLongPtr(hwnd, GWL_STYLE, style & ~WS_POPUP))
        return WindowError("Cannot change window style");
    if (!SetWindowPos(hwnd, HWND_NOTOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top,
                      SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_FRAMECHANGED))
        return WindowError("Cannot fit window to monitor");
    return true;
}
}

void WindowMode::Restore(SDL_Window* window)
{
    SDL_SetWindowBordered(window, SDL_TRUE);
    SDL_SetWindowPosition(window, saved.x, saved.y);
    SDL_SetWindowSize(window, saved.w, saved.h);
    if (maximized) SDL_MaximizeWindow(window);
}
#endif

WindowMode::Mode WindowMode::Read(std::string_view value)
{
#ifdef _WIN32
    if (value == "borderless") return Borderless;
#endif
    return value == "1" ? Fullscreen : Windowed;
}

const char* WindowMode::Setting() const
{
    return current == Borderless ? "borderless" : current == Fullscreen ? "1" : "0";
}

bool WindowMode::Set(SDL_Window* window, Mode next)
{
    if (current == next) return true;
    if (current == Fullscreen && SDL_SetWindowFullscreen(window, 0) < 0) return false;
#ifdef _WIN32
    if (current == Borderless) Restore(window);
#endif
    current = Windowed;
    if (next == Fullscreen && SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN_DESKTOP) < 0) return false;
#ifdef _WIN32
    if (next == Borderless)
    {
        maximized = (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) != 0;
        if (maximized) SDL_RestoreWindow(window);
        SDL_GetWindowPosition(window, &saved.x, &saved.y);
        SDL_GetWindowSize(window, &saved.w, &saved.h);
        SDL_SetWindowBordered(window, SDL_FALSE);
        if (!FitMonitor(window))
        {
            Restore(window);
            return false;
        }
    }
#endif
    current = next;
    if (next != Windowed) last = next;
    fprintf(stderr, "display: %s\n", next == Borderless ? "windowed fullscreen" : next == Fullscreen ? "borderless fullscreen" : "a window");
    return true;
}

void WindowMode::OnDisplayChange(SDL_Window* window, const SDL_Event& event)
{
#ifdef _WIN32
    if (current == Borderless && event.type == SDL_WINDOWEVENT && event.window.windowID == SDL_GetWindowID(window) &&
        event.window.event == SDL_WINDOWEVENT_DISPLAY_CHANGED && !FitMonitor(window))
        fprintf(stderr, "display: cannot follow monitor change: %s\n", SDL_GetError());
#endif
}
