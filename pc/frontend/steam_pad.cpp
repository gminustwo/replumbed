#include "steam_pad.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

// The reports are as in SDL 3's driver (src/joystick/hidapi/SDL_hidapi_steam_triton.c and steam/controller_structs.h, Zlib license).
namespace steampad
{
namespace
{
constexpr Uint16 kValve = 0x28DE, kSteamsOwn = 0x11FF;                      // (Steam's virtual controller)
constexpr Uint16 kCable = 0x1302, kBluetooth = 0x1303, kReceiver = 0x1304, kReceiver2 = 0x1305;
constexpr int kButtons = SDL_CONTROLLER_BUTTON_MAX, kAxes = SDL_CONTROLLER_AXIS_MAX;
constexpr Uint32 kLookEvery = 1000, kNoMouseEvery = 3000;                   // ms

enum Report : Uint8 { STATE = 0x42, STATE_BLUETOOTH = 0x45, WIRELESS_X = 0x46, STATE_TIMES = 0x47, WIRELESS = 0x79 };
constexpr int kStateSize = 46;

struct Button { Uint32 bit; SDL_GameControllerButton button; };
constexpr Button kMap[] = {
    {0x00000001, SDL_CONTROLLER_BUTTON_A}, {0x00000002, SDL_CONTROLLER_BUTTON_B},
    {0x00000004, SDL_CONTROLLER_BUTTON_X}, {0x00000008, SDL_CONTROLLER_BUTTON_Y},
    {0x00004000, SDL_CONTROLLER_BUTTON_BACK}, {0x00000040, SDL_CONTROLLER_BUTTON_START},
    {0x00010000, SDL_CONTROLLER_BUTTON_GUIDE}, {0x00000010, SDL_CONTROLLER_BUTTON_MISC1},
    {0x00008000, SDL_CONTROLLER_BUTTON_LEFTSTICK}, {0x00000020, SDL_CONTROLLER_BUTTON_RIGHTSTICK},
    {0x00080000, SDL_CONTROLLER_BUTTON_LEFTSHOULDER}, {0x00000200, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER},
    {0x00002000, SDL_CONTROLLER_BUTTON_DPAD_UP}, {0x00000400, SDL_CONTROLLER_BUTTON_DPAD_DOWN},
    {0x00001000, SDL_CONTROLLER_BUTTON_DPAD_LEFT}, {0x00000800, SDL_CONTROLLER_BUTTON_DPAD_RIGHT},
    {0x00000080, SDL_CONTROLLER_BUTTON_PADDLE1}, {0x00020000, SDL_CONTROLLER_BUTTON_PADDLE2},   // R4, L4
    {0x00000100, SDL_CONTROLLER_BUTTON_PADDLE3}, {0x00040000, SDL_CONTROLLER_BUTTON_PADDLE4}    // R5, L5
};

// One of the system's devices that a controller is behind (a receiver has one for each of its four).
struct Device
{
    std::string path;
    Uint16 product = 0;
    SDL_hid_device* hid = nullptr;
    SDL_JoystickID pad = -1;        // the virtual controller, while one is there
    Uint32 noMouse = 0;             // when it was last told not to be a mouse and keyboard
    bool gone = false;
};
std::vector<std::unique_ptr<Device>> devices;
bool looked = false, hidden = false;
Uint32 lookedAt = 0, changes = 0;

bool Ours(const SDL_hid_device_info* d)
{
    if (d->vendor_id != kValve || d->product_id < kCable || d->product_id > kReceiver2) return false;
    if (d->usage_page == 1 && (d->usage == 2 || d->usage == 6)) return false;       // (the mouse and the keyboard that it is too)
    const bool receiver = d->product_id == kReceiver || d->product_id == kReceiver2;
    return !receiver || (d->interface_number >= 2 && d->interface_number <= 5);
}

// Steam started the program and gives it this controller as its own virtual one.
bool SteamHasIt(Uint16 product)
{
    for (int i = 0; i < SDL_NumJoysticks(); i++)
        if (SDL_JoystickGetDeviceVendor(i) == kValve && SDL_JoystickGetDeviceProduct(i) == kSteamsOwn && SDL_IsGameController(i)) return true;
    const auto lists = [product](const char* hint) -> int {
        const char* text = SDL_GetHint(hint);
        if (!text || !*text) return -1;
        std::string all = text;
        for (char& c : all) c = (char)std::tolower((unsigned char)c);
        char id[16];
        snprintf(id, sizeof id, "0x%04x/0x%04x", kValve, product);
        return all.find(id) != std::string::npos;
    };
    if (const int only = lists(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT); only >= 0) return !only;
    return lists(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES) == 1;
}

void Disconnect(Device& d)
{
    if (d.pad < 0) return;
    for (int i = 0; i < SDL_NumJoysticks(); i++)
        if (SDL_JoystickGetDeviceInstanceID(i) == d.pad)
        {
            SDL_JoystickDetachVirtual(i);
            break;
        }
    d.pad = -1;
}

void Connect(Device& d)
{
    SDL_VirtualJoystickDesc desc{};
    desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    desc.naxes = (Uint16)kAxes, desc.nbuttons = (Uint16)kButtons;
    desc.vendor_id = kValve, desc.product_id = d.product;
    desc.button_mask = (1u << kButtons) - 1, desc.axis_mask = (1u << kAxes) - 1;
    desc.name = "Steam Controller";
    const int index = SDL_JoystickAttachVirtualEx(&desc);
    if (index < 0)
    {
        fprintf(stderr, "input: error: a Steam Controller could not be added: %s\n", SDL_GetError());
        d.gone = true;
        return;
    }
    d.pad = SDL_JoystickGetDeviceInstanceID(index);
    d.noMouse = 0;
}

void State(Device& d, const Uint8* p)
{
    SDL_Joystick* const j = SDL_JoystickFromInstanceID(d.pad);
    if (!j) return;                 // (not opened by the program yet)
    const Uint32 bits = p[2] | p[3] << 8 | p[4] << 16 | (Uint32)p[5] << 24;
    Uint8 down[kButtons] = {};
    for (const Button& b : kMap)
        if (bits & b.bit) down[b.button] = 1;
    for (int b = 0; b < kButtons; b++) SDL_JoystickSetVirtualButton(j, b, down[b]);
    const auto at = [p](int i) { return (int)(Sint16)(p[i] | p[i + 1] << 8); };
    const auto axis = [j](int a, int v) { SDL_JoystickSetVirtualAxis(j, a, (Sint16)std::clamp(v, -32768, 32767)); };
    axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, at(6) * 2 - 32768);
    axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, at(8) * 2 - 32768);
    axis(SDL_CONTROLLER_AXIS_LEFTX, at(10));
    axis(SDL_CONTROLLER_AXIS_LEFTY, -at(12));
    axis(SDL_CONTROLLER_AXIS_RIGHTX, at(14));
    axis(SDL_CONTROLLER_AXIS_RIGHTY, -at(16));
}

// Without this it moves the system's pointer and types too. It goes back to that by itself a few seconds after the last time.
void NoMouse(Device& d, Uint32 now)
{
    if (d.pad < 0 || !SDL_GetKeyboardFocus() || (d.noMouse && now - d.noMouse < kNoMouseEvery)) return;
    d.noMouse = now ? now : 1;
    Uint8 report[64] = {1, 0x87, 3, 9, 0, 0};       // set settings, 3 bytes: the setting's number, its value
    SDL_hid_send_feature_report(d.hid, report, sizeof report);
}

void Read(Device& d)
{
    // (so many at once at most: it sends 250 a second)
    for (int i = 0; i < 64; i++)
    {
        Uint8 p[64];
        const int n = SDL_hid_read(d.hid, p, sizeof p);
        if (n == 0) return;
        if (n < 0)
        {
            d.gone = true;
            return;
        }
        switch (p[0])
        {
        case STATE:
        case STATE_BLUETOOTH:
        case STATE_TIMES:
            if (n < kStateSize) break;
            if (d.pad < 0) Connect(d);
            if (d.pad >= 0) State(d, p);
            break;
        case WIRELESS:
        case WIRELESS_X:
            if (n < 2) break;
            if (p[1] == 1) Disconnect(d);
            else if (p[1] == 2 && d.pad < 0) Connect(d);
            break;
        default: break;
        }
    }
}

void Look(Uint32 now)
{
    if (looked && now - lookedAt < kLookEvery) return;
    lookedAt = now;
    for (auto& d : devices)
        if (SteamHasIt(d->product)) d->gone = true;
    const Uint32 count = SDL_hid_device_change_count();
    if (looked && count == changes) return;
    looked = true, changes = count;
    const Uint64 start = SDL_GetPerformanceCounter();
    int found = 0, refused = 0;
    bool steams = false;
    SDL_hid_device_info* const all = SDL_hid_enumerate(kValve, 0);
    for (const SDL_hid_device_info* i = all; i; i = i->next)
    {
        if (!i->path || !Ours(i)) continue;
        if (SteamHasIt(i->product_id))
        {
            steams = true;
            continue;
        }
        found++;
        if (std::any_of(devices.begin(), devices.end(), [i](const auto& d) { return d->path == i->path; })) continue;
        SDL_hid_device* const hid = SDL_hid_open_path(i->path, 0);
        if (!hid)
        {
            refused++;
            continue;
        }
        SDL_hid_set_nonblocking(hid, 1);
        auto d = std::make_unique<Device>();
        d->path = i->path, d->product = i->product_id, d->hid = hid;
        devices.push_back(std::move(d));
    }
    SDL_hid_free_enumeration(all);
    if (steams && !hidden) fprintf(stderr, "input: a Steam Controller is here, and Steam Input gives it to the game\n");
    hidden = steams;
    if (found)
        fprintf(stderr, "input: looked for Steam Controllers in %.1f ms: %d devices of theirs%s\n",
                (double)(SDL_GetPerformanceCounter() - start) * 1000.0 / (double)SDL_GetPerformanceFrequency(), found,
                refused ? (", " + std::to_string(refused) + " that the system doesn't let the program open").c_str() : "");
}
}

void AskSdl()
{
#ifndef __ANDROID__
    SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_HIDAPI_STEAM, "1", SDL_HINT_DEFAULT);
#endif
}

void Poll()
{
#ifndef __ANDROID__
    if (!SDL_WasInit(SDL_INIT_GAMECONTROLLER)) return;
    const Uint32 now = SDL_GetTicks();
    Look(now);
    for (auto& d : devices)
    {
        if (!d->gone) Read(*d);
        if (!d->gone) NoMouse(*d, now);
        if (!d->gone) continue;
        Disconnect(*d);
        SDL_hid_close(d->hid);
        d->hid = nullptr;
    }
    devices.erase(std::remove_if(devices.begin(), devices.end(), [](const auto& d) { return !d->hid; }), devices.end());
#endif
}

void Stop()
{
    for (auto& d : devices)
    {
        Disconnect(*d);
        SDL_hid_close(d->hid);
    }
    devices.clear();
}

Kind KindOf(SDL_GameController* pad)
{
    if (!pad || SDL_GameControllerGetVendor(pad) != kValve) return Kind::None;
    const Uint16 p = SDL_GameControllerGetProduct(pad);
    if (p >= kCable && p <= kReceiver2) return Kind::Second;
    return p >= 0x1101 && p <= 0x1142 ? Kind::First : Kind::None;
}

}
