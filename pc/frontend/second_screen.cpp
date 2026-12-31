// The DS's lower screen on a display of its own (second_screen.h).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "second_screen.h"

#include <algorithm>
#include <atomic>
#include <cstdio>

#ifdef __ANDROID__
#include <EGL/egl.h>
#include <android/native_window_jni.h>
#include <jni.h>

#include <chrono>
#include <condition_variable>
#include <mutex>

#include "droid.h"

namespace
{
// From Android's own thread: the surface of the window there, and touches on it.
std::mutex lock;
std::condition_variable letGo;
ANativeWindow* window = nullptr;
int windowW = 0, windowH = 0;
unsigned serial = 0;                        // (another one with each surface)
bool held = false;                          // the drawing thread has made something of it
std::atomic<bool> there{false}, down{false};
std::atomic<Uint32> downAt{0};
std::atomic<float> atX{0}, atY{0};

// The drawing thread's.
unsigned seen = 0;
int width = 0, height = 0;
EGLSurface surface = EGL_NO_SURFACE, mainSurface = EGL_NO_SURFACE;
bool paced = false;
}

extern "C" JNIEXPORT void JNICALL Java_io_github_gminustwo_replumbed_BottomDisplay_surface(JNIEnv* env, jclass, jobject s, jint w, jint h)
{
    ANativeWindow* next = s ? ANativeWindow_fromSurface(env, s) : nullptr;
    std::unique_lock<std::mutex> l(lock);
    if (window) ANativeWindow_release(window);
    window = next, windowW = w, windowH = h;
    serial++;
    // (Android takes it away when this returns: not while something is being drawn there)
    if (!next)
    {
        down = false;
        letGo.wait_for(l, std::chrono::seconds(1), [] { return !held; });
    }
}

extern "C" JNIEXPORT void JNICALL Java_io_github_gminustwo_replumbed_BottomDisplay_touch(JNIEnv*, jclass, jboolean on, jfloat x, jfloat y)
{
    atX = x, atY = y;
    if (on && !down) downAt = SDL_GetTicks() | 1;
    down = on;
}

extern "C" JNIEXPORT void JNICALL Java_io_github_gminustwo_replumbed_BottomDisplay_there(JNIEnv*, jclass, jboolean is) { there = is; }

bool second::There() { return there; }

void second::Want(SDL_Window*, SDL_GLContext, bool on, bool)
{
    static bool wanted = false;
    if (on != wanted) droid::WantSecondDisplay(wanted = on);
}

bool second::Ready(int& w, int& h)
{
    std::lock_guard<std::mutex> l(lock);
    if (serial != seen)
    {
        seen = serial;
        const EGLDisplay display = eglGetCurrentDisplay();
        if (surface != EGL_NO_SURFACE) eglDestroySurface(display, surface);
        surface = EGL_NO_SURFACE;
        if (window)
        {
            // (the same kind as the main window's, or the context could not draw there)
            EGLint id = 0, count = 0;
            EGLConfig config = nullptr;
            eglQueryContext(display, eglGetCurrentContext(), EGL_CONFIG_ID, &id);
            const EGLint wanted[] = {EGL_CONFIG_ID, id, EGL_NONE};
            if (eglChooseConfig(display, wanted, &config, 1, &count) && count == 1)
            {
                EGLint format = 0;
                eglGetConfigAttrib(display, config, EGL_NATIVE_VISUAL_ID, &format);
                ANativeWindow_setBuffersGeometry(window, 0, 0, format);
                surface = eglCreateWindowSurface(display, config, window, nullptr);
            }
            if (surface == EGL_NO_SURFACE) fprintf(stderr, "display: error: nothing can be drawn on the second display (EGL error %X)\n", (unsigned)eglGetError());
            else fprintf(stderr, "display: the lower screen is on the second display, %dx%d\n", windowW, windowH);
            paced = false;
        }
        else fprintf(stderr, "display: the lower screen is not on the second display anymore\n");
        held = surface != EGL_NO_SURFACE;
        width = windowW, height = windowH;
        letGo.notify_all();
    }
    w = width, h = height;
    return surface != EGL_NO_SURFACE && w > 0 && h > 0;
}

bool second::Begin()
{
    const EGLDisplay display = eglGetCurrentDisplay();
    mainSurface = eglGetCurrentSurface(EGL_DRAW);
    if (surface == EGL_NO_SURFACE || !eglMakeCurrent(display, surface, surface, eglGetCurrentContext())) return false;
    if (!paced) eglSwapInterval(display, 0), paced = true;       // (the main window's display sets the pace)
    return true;
}

void second::End()
{
    const EGLDisplay display = eglGetCurrentDisplay();
    eglSwapBuffers(display, surface);
    eglMakeCurrent(display, mainSurface, mainSurface, eglGetCurrentContext());
}

bool second::Event(const SDL_Event&) { return false; }

bool second::Touch(float& x, float& y)
{
    x = atX, y = atY;
    // (a short tap lasts at least two of the game's frames)
    return down || (downAt && SDL_GetTicks() - downAt < 40);
}

#else

#ifdef _WIN32
#include <SDL_syswm.h>
#endif

namespace
{
SDL_Window *mainWindow = nullptr, *window = nullptr;
SDL_GLContext context = nullptr;
bool paced = false, down = false;
float atX = 0, atY = 0;

int Other()
{
    const int own = mainWindow ? std::max(0, SDL_GetWindowDisplayIndex(mainWindow)) : 0;
    for (int i = 0; i < SDL_GetNumVideoDisplays(); i++)
        if (i != own) return i;
    return -1;
}
}

bool second::There() { return SDL_GetNumVideoDisplays() > 1; }

void second::Want(SDL_Window* main, SDL_GLContext c, bool on, bool test)
{
    mainWindow = main, context = c;
    if (on == (window != nullptr)) return;
    if (!on)
    {
        SDL_DestroyWindow(window);
        window = nullptr;
        down = false;
        fprintf(stderr, "display: the lower screen is not on the second display anymore\n");
        return;
    }
    const int display = Other();
    if (display < 0 && !test) return;
    SDL_Rect at{0, 0, 640, 480};
    if (!test) SDL_GetDisplayBounds(display, &at);
    const Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_BORDERLESS | SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_SKIP_TASKBAR;
    window = SDL_CreateWindow("Replumbed: the lower screen", at.x, at.y, at.w, at.h, flags | (test ? SDL_WINDOW_HIDDEN : 0));
    paced = false;
    if (!window) fprintf(stderr, "display: error: no window on the second display: %s\n", SDL_GetError());
    else fprintf(stderr, "display: the lower screen is on the second display, %dx%d\n", at.w, at.h);
#ifdef _WIN32
    // (a click there leaves the main window in front: in exclusive fullscreen it would be minimized)
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (window && SDL_GetWindowWMInfo(window, &info) && info.subsystem == SDL_SYSWM_WINDOWS)
        SetWindowLongPtrA(info.info.win.window, GWL_EXSTYLE, GetWindowLongPtrA(info.info.win.window, GWL_EXSTYLE) | WS_EX_NOACTIVATE);
#endif
    if (!test) SDL_RaiseWindow(main);       // (the keyboard is the game's)
}

bool second::Ready(int& w, int& h)
{
    if (!window) return false;
    SDL_GL_GetDrawableSize(window, &w, &h);
    return w > 0 && h > 0;
}

bool second::Begin()
{
    if (SDL_GL_MakeCurrent(window, context) != 0)
    {
        fprintf(stderr, "display: error: nothing can be drawn on the second display: %s\n", SDL_GetError());
        SDL_GL_MakeCurrent(mainWindow, context);
        SDL_DestroyWindow(window);
        window = nullptr;
        return false;
    }
    if (!paced) SDL_GL_SetSwapInterval(0), paced = true;         // (the main window's display sets the pace)
    return true;
}

void second::End()
{
    SDL_GL_SwapWindow(window);
    SDL_GL_MakeCurrent(mainWindow, context);
}

bool second::Event(const SDL_Event& e)
{
    if (!window) return false;
    const Uint32 id = SDL_GetWindowID(window);
    const auto at = [](int x, int y) {
        int w = 1, h = 1, pw = 1, ph = 1;
        SDL_GetWindowSize(window, &w, &h);
        SDL_GL_GetDrawableSize(window, &pw, &ph);
        atX = x * (float)pw / w, atY = y * (float)ph / h;
    };
    switch (e.type)
    {
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
        if (e.button.windowID != id) return false;
        if (e.button.button == SDL_BUTTON_LEFT) at(e.button.x, e.button.y), down = e.type == SDL_MOUSEBUTTONDOWN;
        return true;
    case SDL_MOUSEMOTION:
        if (e.motion.windowID != id) return false;
        at(e.motion.x, e.motion.y);
        return true;
    case SDL_WINDOWEVENT: return e.window.windowID == id;
    default: return false;
    }
}

bool second::Touch(float& x, float& y)
{
    x = atX, y = atY;
    return down;
}
#endif
