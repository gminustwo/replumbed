// Where the program is (place.h).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "place.h"

#include <SDL.h>

#include <climits>
#include <cstdint>
#include <cstdlib>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <filesystem>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#elif !defined(_WIN32)
#include <unistd.h>
#endif

namespace place
{
std::string Program()
{
#ifdef __APPLE__
    char given[PATH_MAX], real[PATH_MAX];
    uint32_t size = sizeof given;
    return _NSGetExecutablePath(given, &size) == 0 && realpath(given, real) ? real : "";
#elif defined(_WIN32)
    wchar_t path[4096];
    const DWORD n = GetModuleFileNameW(nullptr, path, 4096);
    return n > 0 && n < 4096 ? std::filesystem::path(path).u8string() : "";
#elif defined(__ANDROID__)
    return "";
#else
    char path[PATH_MAX];
    const ssize_t n = readlink("/proc/self/exe", path, sizeof path);
    return n > 0 && n < (ssize_t)sizeof path ? std::string(path, (size_t)n) : "";
#endif
}

std::string App()
{
#ifdef __APPLE__
    const std::string own = Program(), inside = ".app/Contents/MacOS/";
    const size_t at = own.rfind(inside);
    if (at != std::string::npos) return own.substr(0, at + 4);
#endif
    return "";
}

std::string Folder()
{
#ifdef __ANDROID__
    return UserFolder();
#endif
    if (const std::string app = App(); !app.empty()) return app.substr(0, app.find_last_of('/'));
    char* base = SDL_GetBasePath();
    std::string dir = base ? base : "./";
    if (base) SDL_free(base);
    while (dir.size() > 1 && (dir.back() == '/' || dir.back() == '\\')) dir.pop_back();
#ifndef _WIN32
    // An AppImage's folder, not the one it is mounted at.
    if (const char* appimage = getenv("APPIMAGE"))
    {
        std::string a = appimage;
        size_t slash = a.find_last_of('/');
        if (slash != std::string::npos) dir = a.substr(0, slash);
    }
#endif
    return dir;
}

std::string UserFolder()
{
#if defined(__ANDROID__)
    // (where a file manager or a PC can put files too; the app's own memory when there is no such place)
    const char* folder = SDL_AndroidGetExternalStorageState() & SDL_ANDROID_EXTERNAL_STORAGE_WRITE ? SDL_AndroidGetExternalStoragePath() : nullptr;
    if (!folder) folder = SDL_AndroidGetInternalStoragePath();
    return folder ? folder : "/data/local/tmp";
#elif defined(__APPLE__)
    const char* home = getenv("HOME");
    return home && *home ? std::string(home) + "/Library/Application Support/Replumbed" : Folder() + "/user";
#else
    return Folder() + "/user";
#endif
}
}
