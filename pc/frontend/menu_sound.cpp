// World 1-1's music and a switch's ticking of the version that is chosen, in the menu (menu_sound.h).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "menu_sound.h"
#include "sounds.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <future>

#include <SDL.h>
#ifdef _WIN32
#include <objbase.h>
#endif

namespace menu_sound
{
namespace
{
constexpr int kRate = 48000;
constexpr double kStays = 0.2;          // seconds that the cursor is there before it begins: not when it only passes by
constexpr double kKeeps = 3.0;          // seconds that the device stays open for the next one

std::atomic<float> loud{1};
std::atomic<FILE*> written{nullptr};
std::future<SDL_AudioDeviceID> next;    // being opened, or closed (0): that can take longer than a picture has
SDL_AudioDeviceID device = 0;
bool failed = false;
std::vector<std::string> wanted;
bool wantedEffect = false, wantedOwn = false;
double since = 0, begins = 0;

void SDLCALL Fill(void*, Uint8* bytes, int size)
{
    memset(bytes, 0, (size_t)size);
    int16_t* out = (int16_t*)bytes;
    const int count = size / 4;
    if (sounds::MixMenu(out, count, kRate))
    {
        const float volume = loud;
        if (volume < 1)
            for (int i = 0; i < count * 2; i++) out[i] = (int16_t)((float)out[i] * volume);
    }
    if (FILE* f = written) fwrite(bytes, 1, (size_t)size, f);
}

SDL_AudioDeviceID Open()
{
#ifdef _WIN32
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
#endif
    const Uint64 start = SDL_GetPerformanceCounter();
    SDL_AudioSpec want{}, have{};
    want.freq = kRate;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 1024;
    want.callback = Fill;
    const SDL_AudioDeviceID d = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (d)
    {
        fprintf(stderr, "audio: a device for the menu's sound, opened in %.0f ms\n", (double)(SDL_GetPerformanceCounter() - start) * 1000 / (double)SDL_GetPerformanceFrequency());
        SDL_PauseAudioDevice(d, 0);
    }
    else fprintf(stderr, "audio: error: no sound device for the menu: %s\n", SDL_GetError());
#ifdef _WIN32
    if (SUCCEEDED(com)) CoUninitialize();
#endif
    return d;
}

void Take()                             // the one that was being opened, if it is
{
    if (!next.valid() || next.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    device = next.get();
}
}

void Update(const std::vector<std::string>& packs, bool effect, bool own, float volume, double now)
{
    loud = volume;
    if (written && !SDL_WasInit(SDL_INIT_AUDIO))        // (a test without a sound device: by the clock)
    {
        static double done = now;
        std::vector<int16_t> out((size_t)((now - done) * kRate) * 2);
        done += (double)(out.size() / 2) / kRate;
        if (!out.empty()) Fill(nullptr, (Uint8*)out.data(), (int)out.size() * 2);
    }
    const bool opening = next.valid();
    Take();
    if (opening && !next.valid() && !device && !wanted.empty()) failed = true;
    if (packs != wanted || effect != wantedEffect || own != wantedOwn)
    {
        const bool other = effect && wantedEffect && !wanted.empty() && !packs.empty();         // (another choice: its ticking comes at once)
        wanted = packs, wantedEffect = effect, wantedOwn = own, since = now, begins = now + (other ? 0 : kStays);
        sounds::Listen({}, false, false);
    }
    if (wanted.empty())
    {
        if (device && now - since > kKeeps)
            next = std::async(std::launch::async, [d = device] { SDL_CloseAudioDevice(d); return (SDL_AudioDeviceID)0; }), device = 0;
        return;
    }
    if (failed) return;
    if (!SDL_WasInit(SDL_INIT_AUDIO))
    {
        if (!written) return;
    }
    else if (!device && !next.valid()) next = std::async(std::launch::async, Open);
    if (now >= begins) sounds::Listen(wanted, effect, own);
}

void Stop()
{
    if (next.valid()) device = next.get();
    if (device) SDL_CloseAudioDevice(device);
    device = 0;
    wanted.clear();
    sounds::Listen({}, false, false);
}

void WriteTo(FILE* file) { written = file; }
}
