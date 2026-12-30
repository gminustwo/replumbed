// A second OpenGL context (gl_helper.h).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "gl_helper.h"

#ifdef __ANDROID__
#include <EGL/egl.h>
#include <initializer_list>

// (SDL has one window there: a context of EGL's own, with a surface of one pixel that nothing is drawn on)
bool GlHelper::Make(SDL_Window*, SDL_GLContext)
{
    const EGLDisplay display = eglGetCurrentDisplay();
    const EGLContext window = eglGetCurrentContext();
    if (display == EGL_NO_DISPLAY || window == EGL_NO_CONTEXT) return false;
    EGLint id = 0, found = 0, version = 3;
    eglQueryContext(display, window, EGL_CONFIG_ID, &id);
    eglQueryContext(display, window, EGL_CONTEXT_CLIENT_VERSION, &version);
    const EGLint which[] = {EGL_CONFIG_ID, id, EGL_NONE}, one[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
    EGLConfig config = nullptr;
    if (!eglChooseConfig(display, which, &config, 1, &found) || found != 1) return false;
    for (EGLint minor : {2, 1})
    {
        const EGLint wanted[] = {EGL_CONTEXT_CLIENT_VERSION, version, 0x30FB, minor, EGL_NONE};     // (EGL_CONTEXT_MINOR_VERSION)
        Context = eglCreateContext(display, config, window, wanted);
        if (Context != EGL_NO_CONTEXT) break;
    }
    if (Context == EGL_NO_CONTEXT) return false;
    Surface = eglCreatePbufferSurface(display, config, one);        // (none: EGL_KHR_surfaceless_context does without)
    Display = display;
    return true;
}
bool GlHelper::Enter() { return eglMakeCurrent(Display, Surface, Surface, Context) == EGL_TRUE; }
void GlHelper::Leave()
{
    eglMakeCurrent(Display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglReleaseThread();
}
void GlHelper::Delete()
{
    if (!Display) return;
    if (Surface != EGL_NO_SURFACE) eglDestroySurface(Display, Surface);
    eglDestroyContext(Display, Context);
    Display = Surface = Context = nullptr;
}

#elif defined(__APPLE__)
// (macOS wants a window's context to be used on the main thread)
bool GlHelper::Make(SDL_Window*, SDL_GLContext) { return false; }
bool GlHelper::Enter() { return false; }
void GlHelper::Leave() {}
void GlHelper::Delete() {}

#else
bool GlHelper::Make(SDL_Window* window, SDL_GLContext context)
{
    SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 1);
    Hidden = SDL_CreateWindow("Replumbed", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 16, 16, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    // (the new window made another context current, or none)
    SDL_GL_MakeCurrent(window, context);
    Context = Hidden ? SDL_GL_CreateContext(Hidden) : nullptr;
    SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 0);
    SDL_GL_MakeCurrent(window, context);
    if (!Context) Delete();
    return Context != nullptr;
}
bool GlHelper::Enter() { return SDL_GL_MakeCurrent(Hidden, Context) == 0; }
void GlHelper::Leave() { SDL_GL_MakeCurrent(Hidden, nullptr); }
void GlHelper::Delete()
{
    if (Context) SDL_GL_DeleteContext(Context);
    if (Hidden) SDL_DestroyWindow(Hidden);
    Context = nullptr, Hidden = nullptr;
}
#endif
