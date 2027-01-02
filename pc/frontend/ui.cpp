// The launcher and the in-game menu (ui.h).
//
// They look as Reluxe's do, the port of New Super Mario Bros. U Deluxe: a dark start screen with one button to play, and settings on
// a green tab bar with rows in that game's lettering, on the start screen and over the game alike (look.h). Everything is drawn here
// with ImGui's draw lists (no ImGui widgets: the rows, their navigation and their look are this file's).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "clock.h"
#include "ui.h"
#include "pixel_filter.h"
#include "rom_info.h"
#include "gles.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iterator>
#include <set>
#include <tuple>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#endif

#include "imgui.h"
#include "imgui_internal.h"
#include "backends/imgui_impl_opengl3.h"
#include "backends/imgui_impl_sdl2.h"
#include "frontend/glad/glad.h"

#include "PC/Achievements.hpp"
#include "achievements.h"
#include "controls.h"
#include "discord.h"
#include "droid.h"
#include "game_host.h"
#include "hd.h"
#include "mods.h"
#include "previews.h"
#include "hotkeys.h"
#include "hud.h"
#include "look.h"
#include "../render/models.h"
#include "../render/players.h"
#include "retro.h"
#include "savestate.h"
#include "second_screen.h"
#include "touch.h"

namespace ui
{
namespace
{
namespace menu = look::menu;
namespace start = look::start;

const char* const kSupportUrl = "https://buymeacoffee.com/rengar";
const char* const kModsUrl = "https://gamebanana.com/games/6531";     // (New Super Mario Bros. there)

// The program's clock (main.cpp's Now()): seconds.
double Clock() { return recordClock >= 0 ? recordClock : std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

SDL_Window* window = nullptr;
bool ready = false;
bool open = false, launcher = false;
float K = 1.0f, S = 1.0f;           // the settings' scale and the start screen's (1 at 720 lines)
float fontsFor = 0.0f;
float shown = 1.0f;                 // how much of the page being drawn shows (it fades in)

ImU32 C(int rgb, float a = 1.0f) { return look::Faded(look::Color(rgb), a * shown); }
// How far a quick ease goes in this picture (about 90% of the way in a tenth of a second).
float Ease() { return 1.0f - std::exp(-ImGui::GetIO().DeltaTime * 24.0f); }
bool Over(ImVec2 a, ImVec2 b) { return ImGui::IsMouseHoveringRect(a, b, false); }

// What a finger has dragged since the last picture, and how fast that goes on once it is let go.
float dragCame = 0.0f, drag = 0.0f, dragSpeed = 0.0f;
bool dragHeld = false;
void TakeDrag()
{
    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.001f, 0.1f);
    drag = dragCame, dragCame = 0;
    if (dragHeld) dragSpeed += (drag / dt - dragSpeed) * std::min(1.0f, dt * 25.0f);
    else
    {
        drag += dragSpeed * dt;
        dragSpeed *= std::exp(-dt * 4.0f);
        if (std::fabs(dragSpeed) < 20.0f) dragSpeed = 0;
    }
}

// The screens: the start screen's own and the settings (in the game only these).
enum class Screen { Start, Files, Mods, Store, Browse, Update, Settings, Together } screen = Screen::Start;

// ---------------------------------------------------------------- input

enum Nav { Up, Down, Left, Right, Accept, Back, TabPrev, TabNext, NavCount };
bool nav[NavCount];
bool navHeld[NavCount];
double navNext[NavCount];
bool padBlocked = false;      // buttons held when the menu opened: nothing until all are let go
int keysSkip = 0;             // the key that opened the menu (Esc) is not also its Back
bool usingPad = false;        // the last input was a controller's
bool cursor = false;          // it was not the mouse's: where the controller or the keyboard is shows
SDL_GameController* hintPad = nullptr;
double lastMouse = -100.0;
bool cursorShown = true;

// The login to RetroAchievements: what is typed so far, and where the next letter goes.
enum class Field { None, User, Password } typing = Field::None;
std::string typedUser, typedPassword;
unsigned loginAsked = 0;              // (retro::Login's number, until its outcome is known)
bool phoneCode = false;               // the code for a phone is shown

bool AcceptIsRight(SDL_GameController* p, const Settings* s)
{
    // On Nintendo's controllers (and with the DS's layout chosen) the right button accepts.
    const SDL_GameControllerType t = SDL_GameControllerGetType(p);
    const bool nin = t == SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO || t == SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT ||
                     t == SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT || t == SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR;
    if (nin) return true;
    if (s)
    {
        auto it = s->find("input.menu_buttons");
        if (it != s->end() && it->second == "original") return true;
    }
    return false;
}

void ReadNav(const Model& m, double now)
{
    bool held[NavCount] = {};
    bool any = false;
    for (SDL_GameController* p : m.pads)
    {
        auto b = [&](SDL_GameControllerButton x) { return SDL_GameControllerGetButton(p, x) != 0; };
        const float lx = SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_LEFTX) / 32767.0f;
        const float ly = SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_LEFTY) / 32767.0f;
        const bool right = AcceptIsRight(p, m.settings);
        bool h[NavCount] = {};
        h[Up] = b(SDL_CONTROLLER_BUTTON_DPAD_UP) || ly < -0.5f;
        h[Down] = b(SDL_CONTROLLER_BUTTON_DPAD_DOWN) || ly > 0.5f;
        h[Left] = b(SDL_CONTROLLER_BUTTON_DPAD_LEFT) || lx < -0.5f;
        h[Right] = b(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || lx > 0.5f;
        h[Accept] = b(right ? SDL_CONTROLLER_BUTTON_B : SDL_CONTROLLER_BUTTON_A);
        h[Back] = b(right ? SDL_CONTROLLER_BUTTON_A : SDL_CONTROLLER_BUTTON_B);
        h[TabPrev] = b(SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
        h[TabNext] = b(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
        for (int i = 0; i < NavCount; i++)
            if (h[i])
            {
                held[i] = true;
                any = true;
                hintPad = p;
            }
    }
    const bool taken = hotkeys::Capturing() || controls::Capturing();   // (the buttons are the new shortcut's, or the action's)
    if (taken) any = padBlocked = true, memset(held, 0, sizeof held);
    if (padBlocked)
    {
        if (!any) padBlocked = false;
        memset(held, 0, sizeof held);
    }
    for (int i = 0; i < NavCount; i++)
    {
        nav[i] = false;
        if (held[i] && !navHeld[i])
        {
            nav[i] = true;
            navNext[i] = now + 0.4;
            usingPad = cursor = true;
        }
        else if (held[i] && i <= Right && now >= navNext[i])
        {
            nav[i] = true;
            navNext[i] = now + 0.075;
        }
        navHeld[i] = held[i];
    }
    if (taken)
    {
        // (only Esc, which cancels it; for a button of the game's it comes through Event)
        if (hotkeys::Capturing() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) nav[Back] = true;
        return;
    }
    if (typing != Field::None)          // (the keys are the text's: Event)
    {
        for (int i = 0; i < NavCount; i++)
            if (nav[i]) typing = Field::None;
        return;
    }
    if (keysSkip > 0)
    {
        keysSkip--;
        return;
    }
    // The keyboard (through ImGui's events)
    auto key = [&](ImGuiKey k, bool repeat) { return ImGui::IsKeyPressed(k, repeat); };
    bool kb = false;
    auto set = [&](Nav n, bool v) { if (v) { nav[n] = true; kb = true; } };
    set(Up, key(ImGuiKey_UpArrow, true));
    set(Down, key(ImGuiKey_DownArrow, true));
    set(Left, key(ImGuiKey_LeftArrow, true));
    set(Right, key(ImGuiKey_RightArrow, true));
    set(Accept, key(ImGuiKey_Enter, false) || key(ImGuiKey_KeypadEnter, false) || key(ImGuiKey_Space, false));
    set(Back, key(ImGuiKey_Escape, false) || key(ImGuiKey_Backspace, false));     // (F1: the program's own)
    set(TabPrev, key(ImGuiKey_Q, false) || key(ImGuiKey_PageUp, false) || (key(ImGuiKey_Tab, false) && ImGui::GetIO().KeyShift));
    set(TabNext, key(ImGuiKey_E, false) || key(ImGuiKey_PageDown, false) || (key(ImGuiKey_Tab, false) && !ImGui::GetIO().KeyShift));
    if (kb) usingPad = false, cursor = true;
}

// ---------------------------------------------------------------- settings

Settings* settings = nullptr;
MenuText tr;
std::vector<Request> requests;

std::string Get(const char* key, const char* def = "")
{
    if (!settings) return def;
    auto it = settings->find(key);
    return it == settings->end() ? def : it->second;
}

void Set(const char* key, const std::string& value, const char* def)
{
    if (!settings) return;
    if (value == def) settings->erase(key);
    else (*settings)[key] = value;
    requests.push_back({Act::SettingChanged, 0, key});
}

// ---------------------------------------------------------------- the rows

struct Row
{
    enum Kind { Heading, Button, Switch, Choice, Info, Binding, Text, Award } kind = Button;
    std::string label, value;
    std::string value2;               // Binding: the key (value: the controller's button); Heading: over them
    std::string problem;              // what is wrong with it, under the rows while it is selected
    bool on = false;                  // Switch
    bool changed = false;             // not as it was at first
    bool waiting = false;             // Binding: for the new one; Text: for letters
    int award = 0;                    // Award: which achievement
    std::vector<std::string> lines;   // Award: what it is for
    std::string part;                 // Choice: of the packs, for this part of the game (previews.h),
    std::vector<std::string> packs;   // from these ("Original": the game's own),
    int at = 0;                       // this one
    Listening listens;                // Choice: of the music or the effects
    bool enabled = true;
    std::function<void()> activate;   // accepted (or clicked)
    std::function<void(int)> step;    // left / right
    bool Selectable() const { return kind != Heading && kind != Info; }
};

enum Tab { TabPrelaunch, TabGame, TabStates, TabVideo, TabHud, TabAudio, TabControls, TabMods, TabAwards, TabQuit, TabCount };
const char* const kTabNames[TabCount] = {"Prelaunch", "Gameplay", "Save states", "Video", "HUD", "Audio", "Controls", "Mods", "Achievements", "Quit"};
int tab = TabGame;
int sel[TabCount] = {};
float scrollY[TabCount] = {};
bool onTabs = true;                   // the cursor is on the tab bar, not in the page
int quitAsked = 0;                    // the Quit page: 1 to the start screen, 2 to the desktop, 3 to the start screen for the newer version, 4 (also on the Mods page) to start again
double pageSince = 0;                 // when the page came (it slides in)
double changedAt = 0;                 // when a value last changed (its plate pops)
bool bringIntoView = true;
Listening listens;                    // Listens()

// The program has no Quit page before the game, and no Prelaunch page in it; the start screen has its own for the mods. A mod of the
// game earns no achievements, and what has a program of its own doesn't have this one's HUD.
bool modded = false, ownScreens = false, dsMode = false;
bool Shows(int t)
{
    if (launcher) return t != TabQuit && t != TabMods;
    return t != TabPrelaunch && !(modded && t == TabAwards) && !((ownScreens || dsMode) && t == TabHud);
}

// The save state slots: what each holds, its picture as a texture.
struct SlotView
{
    states::Info info;
    GLuint tex = 0;
};
SlotView slots[states::kSlots + 1];
uint32_t slotsGen = ~0u;
bool slotsDirty = true;

void RefreshSlots()
{
    const uint32_t g = states::Generation();
    if (!slotsDirty && g == slotsGen) return;
    slotsGen = g;
    slotsDirty = false;
    for (int i = 1; i <= states::kSlots; i++)
    {
        SlotView& v = slots[i];
        v.info = states::ReadInfo(i);
        if (v.info.thumb.empty())
        {
            if (v.tex) { glDeleteTextures(1, &v.tex); v.tex = 0; }
            continue;
        }
        for (uint32_t& px : v.info.thumb) px |= 0xFF000000u;
        if (!v.tex) glGenTextures(1, &v.tex);
        glBindTexture(GL_TEXTURE_2D, v.tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, v.info.thumbW, v.info.thumbH, 0, GL_BGRA, GL_UNSIGNED_BYTE, v.info.thumb.data());
        glBindTexture(GL_TEXTURE_2D, 0);
        v.info.thumb.clear();
        v.info.thumb.shrink_to_fit();
    }
}

int SlotNow()
{
    const int s = atoi(Get("states.slot", "1").c_str());
    return std::clamp(s, 1, states::kSlots);
}

Row Make(Row::Kind k, std::string label, std::string value = {})
{
    Row r;
    r.kind = k;
    r.label = std::move(label);
    r.value = std::move(value);
    return r;
}

Row Action(std::string label, std::function<void()> activate, std::string value = {})
{
    Row r = Make(Row::Button, std::move(label), std::move(value));
    r.activate = std::move(activate);
    return r;
}

Row SwitchRow(const char* label, const char* key, bool def)
{
    Row r = Make(Row::Switch, label);
    r.on = Get(key, def ? "1" : "0") == "1";
    r.changed = r.on != def;
    const std::string k = key;
    const bool on = r.on;
    r.activate = [k, on, def] { Set(k.c_str(), on ? "0" : "1", def ? "1" : "0"); };
    r.step = [k, on, def](int d) { if ((d > 0) != on) Set(k.c_str(), d > 0 ? "1" : "0", def ? "1" : "0"); };
    return r;
}

Row ChoiceRow(const char* label, const char* key, const std::vector<std::pair<std::string, std::string>>& values,
              const char* current = nullptr)
{
    // values: (setting, label); the first is the default
    const std::string now = current ? current : Get(key, values[0].first.c_str());
    int at = 0;
    for (size_t i = 0; i < values.size(); i++)
        if (values[i].first == now) at = (int)i;
    Row r = Make(Row::Choice, label, values[at].second);
    r.changed = at != 0;
    const std::string k = key, def = values[0].first;
    auto vals = values;
    r.step = [k, def, vals, at](int d) {
        const int n = (int)vals.size();
        Set(k.c_str(), vals[(size_t)((at + d + n) % n)].first, def.c_str());
    };
    r.activate = [r] { r.step(1); };
    return r;
}

// A number from lo to hi, in percent. (Accepted at its end it starts over; left and right stop there.)
Row PercentRow(const char* label, const char* key, int lo, int hi, int by, int def)
{
    const int now = std::clamp(atoi(Get(key, std::to_string(def).c_str()).c_str()), lo, hi);
    Row r = Make(Row::Choice, label, std::to_string(now) + "%");
    r.changed = now != def;
    const std::string k = key;
    const auto set = [k, def](int v) { Set(k.c_str(), std::to_string(v), std::to_string(def).c_str()); };
    r.step = [=](int d) { if (const int v = std::clamp(now + d * by, lo, hi); v != now) set(v); };
    r.activate = [=] { set(now + by > hi ? lo : now + by); };
    return r;
}

std::vector<Row> PrelaunchRows(const Model& m)
{
    std::vector<Row> rows = {Make(Row::Heading, tr("Start screen")), SwitchRow(tr("Skip the start screen"), "launcher.skip", false)};
    if (m.updates) rows.push_back(SwitchRow(tr("Check for updates"), "update.check", true));
    if (cartridge::LanguageCount(m.romSha1) > 1)
    {
        std::vector<std::pair<std::string, std::string>> languages;
        for (const auto& language : cartridge::kLanguages) languages.emplace_back(language.code, language.name);
        rows.push_back(ChoiceRow(tr("Language"), "game.eu_language", languages));
    }
    rows.push_back(Make(Row::Heading, tr("Files")));
    rows.push_back(Action(tr("Open the user folder"), [] { requests.push_back({Act::OpenUserFolder}); }));
    return rows;
}

// Asked before it is done, as quitting is: what wasn't saved is lost.
constexpr int kAskedRestart = 4, kAskedTogether = 5;
std::vector<Row> GameRows(const Model& m)
{
    std::vector<Row> rows;
    if (m.inGame && !m.ownProgram)
    {
        rows.push_back(Make(Row::Heading, tr("Co-op")));
        if (m.coop.phase == coop::Phase::Plays)
        {
            for (int i = 0; i < coop::kPlayers; i++)
                if (const coop::Player& p = m.coop.players[(size_t)i]; p.there)
                    rows.push_back(Make(Row::Info, p.name.empty() ? std::string(tr("Player")) + " " + std::to_string(i + 1) : p.name, !p.character.empty() ? p.character : p.luigi ? "Luigi" : "Mario"));
            rows.push_back(SwitchRow(tr("Names over the players"), "coop.names", true));
        }
        else if (quitAsked == kAskedTogether)
        {
            rows.push_back(Action(tr("Yes, quit to Start Screen"), [] { requests.push_back({Act::OpenTogether}); }));
            rows.push_back(Action(tr("Cancel"), [] { quitAsked = 0; }));
        }
        else rows.push_back(Action(tr("Play together"), [] { quitAsked = kAskedTogether; }));
    }
    // (co-op saves as the first player's setting is, and nobody can go back in it)
    const bool together = m.inGame && m.coop.phase == coop::Phase::Plays;
    if (!m.ownProgram && !together)
    {
        rows.push_back(Make(Row::Heading, tr("Saving")));
        rows.push_back(SwitchRow(tr("Autosave"), "game.autosave", true));
    }
    if (!together || !m.mod.empty()) rows.push_back(Make(Row::Heading, tr("Play")));
    if (!m.mod.empty()) rows.push_back(Make(Row::Info, tr("Mod"), m.mod));
    if (!together) rows.push_back(SwitchRow(tr("Rewind"), "game.rewind", true));
#ifndef __ANDROID__             // (its Discord app takes no status)
    rows.push_back(Make(Row::Heading, "Discord"));
    rows.push_back(SwitchRow(tr("Discord status"), "discord.status", true));
#endif
    if (m.inGame)
    {
        rows.push_back(Make(Row::Heading, tr("Files")));
        rows.push_back(Action(tr("Open the user folder"), [] { requests.push_back({Act::OpenUserFolder}); }));
    }
    return rows;
}

std::vector<Row> StateRows(const Model& m)
{
    RefreshSlots();
    const int slot = SlotNow();
    const states::Info& info = slots[slot].info;
    std::vector<Row> rows = {Make(Row::Heading, tr("Save states"))};
    Row s = Make(Row::Choice, tr("Slot"), std::to_string(slot));
    s.step = [slot](int d) { SetSlot((slot - 1 + d + states::kSlots) % states::kSlots + 1); };
    s.activate = [s] { s.step(1); };
    rows.push_back(s);
    if (m.inGame) rows.push_back(Action(tr("Save state"), [slot] { requests.push_back({Act::SaveState, slot}); }));
    Row load = Action(m.inGame ? tr("Load state") : tr("Play from this state"),
                      [slot, inGame = m.inGame] { requests.push_back({inGame ? Act::LoadState : Act::PlayFromState, slot}); });
    if (info.used && !info.usable) load.problem = tr(info.why);
    load.enabled = info.usable && (m.inGame || (m.romProblem.empty() && !m.romPath.empty()));
    rows.push_back(load);
    return rows;
}

int windowH = 0;                        // in pixels

std::vector<Row> VideoRows(const Model& m)
{
    // ("auto": the first pack there is)
    const auto packRow = [](const char* part, const char* label, const char* key, const std::vector<std::string>& names, const char* first = "auto", const char* none = "off") {
        std::vector<std::pair<std::string, std::string>> packs = {{first, names[0]}};
        for (size_t i = 1; i < names.size(); i++) packs.push_back({names[i], names[i]});
        packs.push_back({none, tr("Original")});
        Row r = ChoiceRow(label, key, packs);
        r.part = part;
        for (const auto& p : packs)
        {
            if (p.first == Get(key, first)) r.at = (int)r.packs.size();
            r.packs.push_back(p.first == none ? "Original" : p.second);
        }
        return r;
    };
    std::vector<Row> rows = {Make(Row::Heading, tr("Display"))};
    if (!m.ownScreens && m.dsMode) rows.push_back(SwitchRow(tr("DS mode"), "display.ds_mode", false));
    const bool two = m.ownScreens || (m.dsMode && Get("display.ds_mode", "0") == "1"), apart = Get("display.screens", "auto") == "two";
    if (two)
    {
        std::vector<std::pair<std::string, std::string>> ways = {{"auto", tr("One large")}, {"same", tr("Same size")}, {"above", tr("One above the other")}};
#ifndef __ANDROID__         // (nothing there would bring the other one)
        if (m.ownScreens) ways.insert(ways.begin() + 1, {"one", tr("Only the one in use")});
#endif
        if (second::There() || apart) ways.push_back({"two", tr("On two displays")});
        rows.push_back(ChoiceRow(tr("Screens"), "display.screens", ways));
    }
    if (!m.ownScreens && (!two || apart))
    {
        rows.push_back(ChoiceRow(tr("Aspect ratio"), "display.aspect", {{"auto", tr("Window")}, {"16:9", "16:9"}, {"21:9", "21:9"}, {"4:3", tr("4:3 (original)")}}));
        rows.push_back(ChoiceRow(tr("Small rooms"), "display.small_rooms", {{"extend", tr("Extend walls")}, {"pillarbox", tr("Pillarbox")}}));
    }
#ifdef _WIN32
    rows.push_back(ChoiceRow(tr("Display mode"), "display.fullscreen",
                             {{"0", tr("Windowed")}, {"borderless", tr("Windowed fullscreen")}, {"1", tr("Fullscreen")}}, m.windowMode));
#elif !defined(__ANDROID__)
    rows.push_back(SwitchRow(tr("Fullscreen"), "display.fullscreen", false));
#endif
    rows.push_back(ChoiceRow(tr("Resolution"), "display.resolution",
                             {{"", tr("Native (") + std::to_string(windowH) + "p)"}, {"2160", "4K (2160p)"}, {"1440", "1440p"}, {"1080", "1080p"}, {"720", "720p"}, {"480", "480p"}}));
    rows.push_back(ChoiceRow(tr("Frame rate"), "display.fps",
                             {{"", tr("Display (") + std::to_string(m.displayHz) + ")"}, {"60", "60"}, {"90", "90"}, {"120", "120"}, {"144", "144"},
                              {"native", tr("59.8 (original)")}}));
    rows.push_back(SwitchRow(tr("V-Sync"), "display.vsync", true));
    if (!m.displayInfo.empty()) rows.push_back(Make(Row::Info, tr("Screen"), m.displayInfo));
#ifdef _WIN32
    rows.push_back(Make(Row::Heading, tr("Texture filtering")));
    std::vector<std::pair<std::string, std::string>> filters;
    for (const auto& f : render::kFilters) filters.emplace_back(f.key, tr(f.label));
    rows.push_back(ChoiceRow((std::string(tr("Upscaling filter")) + "  [F2]").c_str(), "display.filter", filters));
    rows.push_back(SwitchRow(tr("Exclude HUD and text"), "display.filter_protect", true));
#endif
    if (m.texturePacks.empty() && m.elementPacks.empty() && m.modelPacks.empty() && m.scenePacks.empty()) return rows;
    rows.push_back(Make(Row::Heading, tr("Graphics")));
    rows.push_back(SwitchRow(tr("HD graphics"), "display.hd", true));
    if (!m.texturePacks.empty())
    {
        rows.push_back(packRow("Textures", tr("Textures"), "display.textures", m.texturePacks));
        if (Get("display.textures", "auto") != "off") rows.push_back(SwitchRow(tr("Textures in memory"), "display.textures_in_memory", false));
    }
    if (!m.elementPacks.empty())
    {
        rows.push_back(packRow("Ground", tr("Ground"), "display.ground", m.elementPacks));
        rows.push_back(packRow("Coins", tr("Coins, blocks and items"), "display.elements", m.elementPacks));
        rows.push_back(packRow("HUD", tr("HUD and menus"), "display.hud", m.elementPacks));
    }
    if (!m.logoPacks.empty())
    {
        // (the DS's until another is chosen)
        std::vector<std::pair<std::string, std::string>> logos = {{"off", tr("Original")}};
        for (const std::string& name : m.logoPacks) logos.push_back({name, name});
        Row r = ChoiceRow(tr("Title logo"), "display.logo", logos);
        r.part = "Logo";
        for (const auto& l : logos)
        {
            if (l.first == Get("display.logo", "off")) r.at = (int)r.packs.size();
            r.packs.push_back(l.first == "off" ? "Original" : l.second);
        }
        rows.push_back(r);
    }
    if (!m.modelPacks.empty()) rows.push_back(packRow("Enemies", tr("Enemies"), "display.models", m.modelPacks));
    if (!m.scenePacks.empty()) rows.push_back(packRow("Backgrounds", tr("Backgrounds"), "display.scenes", m.scenePacks));
    if (!m.peoplePacks.empty())
    {
        rows.push_back(Make(Row::Heading, tr("HD characters")));
        for (const Person& p : kPeople) rows.push_back(packRow(p.name, p.name, p.key, m.peoplePacks, "1", "0"));
    }
    if (Get("display.hd", "1") == "0")
        for (Row& r : rows)
            if (!r.part.empty()) r.problem = tr("Turn on HD graphics to see this choice in game.");
    return rows;
}

std::vector<Row> AudioRows(const Model& m)
{
    std::vector<Row> rows = {Make(Row::Heading, tr("Sound")), PercentRow(tr("Volume"), "audio.volume", 0, 100, 5, 100), SwitchRow(tr("Mute"), "audio.mute", false)};
    if (m.soundPacks.empty() || m.ownProgram) return rows;
    std::vector<std::pair<std::string, std::string>> packs = {{"off", tr("Original")}};
    for (const std::string& name : m.soundPacks) packs.push_back({name, name});
    rows.push_back(Make(Row::Heading, tr("Music and sound effects")));
    for (const bool effects : {false, true})
    {
        const char* key = effects ? "audio.effects" : "audio.music";
        rows.push_back(ChoiceRow(tr(effects ? "Sound effects" : "Music"), key, packs));
        const auto it = std::find(m.soundPacks.begin(), m.soundPacks.end(), Get(key, "off"));
        rows.back().listens = {it == m.soundPacks.end() ? 0 : (int)(it - m.soundPacks.begin()) + 1, effects};
    }
    return rows;
}

void AskRestart(std::vector<Row>& rows)
{
    rows.push_back(Action(tr("Yes, restart"), [] { requests.push_back({Act::Restart}); }));
    rows.push_back(Action(tr("Cancel"), [] { quitAsked = 0; }));
}

std::vector<Row> QuitRows(const Model& m)
{
#ifdef __ANDROID__
    const char* const kQuit = tr("Quit"), *const kQuitYes = tr("Yes, quit");
#else
    const char* const kQuit = tr("Quit to Desktop"), *const kQuitYes = tr("Yes, quit to Desktop");
#endif
    std::vector<Row> rows = {Make(Row::Heading, tr("Quit"))};
    if (!quitAsked)
    {
        rows.push_back(Action(tr("Quit to Start Screen"), [] { quitAsked = 1; }));
        rows.push_back(Action(kQuit, [] { quitAsked = 2; }));
        if (m.coop.phase != coop::Phase::Plays) rows.push_back(Action(tr("Restart the Game"), [] { quitAsked = kAskedRestart; }));
        if (m.update.state == update::State::Found) rows.push_back(Action(tr("Update to ") + m.update.version, [] { quitAsked = 3; }));
        return rows;
    }
    if (quitAsked == kAskedRestart)
    {
        AskRestart(rows);
        return rows;
    }
    rows.push_back(Action(quitAsked == 1 ? tr("Yes, quit to Start Screen") : quitAsked == 2 ? kQuitYes : tr("Yes, quit and update"),
                          [to = quitAsked] { requests.push_back({to == 1 ? Act::QuitToStart : to == 2 ? Act::Quit : Act::Update}); }));
    rows.push_back(Action(tr("Cancel"), [] { quitAsked = 0; }));
    return rows;
}

// ---------------------------------------------------------------- the HUD's page

// The game's view in small: its corners and the middles of its top and bottom, each with the HUD's pieces placed there, and under
// it the ones left out (the way of 3D New Land's menu). A piece is picked up, then put down where it goes.
struct HudGrid
{
    bool active = false;            // the d-pad moves in it
    int piece = 0;                  // the one chosen
    bool carrying = false;
    int target = 0;                 // while carrying: HudPlace, or -1 the tray
} grid;

nsmb::HudSettings HudNow() { return nsmb::ReadHudSettings(settings ? *settings : Settings()); }

void PlacePiece(int piece, int place)
{
    Set((std::string("hud.") + nsmb::HudPieceKey(piece)).c_str(), nsmb::HudPlaceKey(place),
        nsmb::HudPlaceKey(nsmb::HudDefaultPlace(piece)));
}

std::vector<Row> HudRows(const Model&)
{
    std::vector<Row> rows = {Make(Row::Heading, tr("HUD")), SwitchRow(tr("Show the HUD"), "hud.show", true)};
    rows.push_back(PercentRow(tr("Size"), "hud.size", 50, 200, 10, 100));
    rows.push_back(PercentRow(tr("Opacity"), "hud.opacity", 10, 100, 10, 100));
    rows.push_back(SwitchRow(tr("Within 16:9"), "hud.within_16_9", false));
    rows.push_back(ChoiceRow(tr("Star Coins on the map"), "hud.map_spacing", {{"close", tr("Close together")}, {"ds", tr("Spaced as on the DS")}}));
    rows.push_back(Make(Row::Heading, tr("Places")));
    rows.push_back(Action(tr("Move the pieces"), [] { grid.active = true; grid.carrying = false; }));
    rows.push_back(Action(tr("Standard places"), [] {
        for (int i = 0; i < PC_HUD_PIECE_COUNT; i++) PlacePiece(i, nsmb::HudDefaultPlace(i));
    }));
    return rows;
}

// A box with round corners that gets another color from the top down (ImGui's own has square ones).
void Shaded(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 top, ImU32 low, float round)
{
    const int first = dl->VtxBuffer.Size;
    dl->AddRectFilled(a, b, top, round);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, first, dl->VtxBuffer.Size, a, ImVec2(a.x, b.y), top, low);
}

// What is chosen in the settings: ink and white around yellow.
void Plate(ImDrawList* dl, ImVec2 a, ImVec2 b, float round, float alpha = 1.0f)
{
    dl->AddRectFilled(ImVec2(a.x - 3 * K, a.y - 3 * K), ImVec2(b.x + 3 * K, b.y + 3 * K), C(menu::kInk, alpha), round + 3 * K);
    dl->AddRectFilled(ImVec2(a.x - 1.5f * K, a.y - 1.5f * K), ImVec2(b.x + 1.5f * K, b.y + 1.5f * K), C(menu::kWhite, alpha), round + 1.5f * K);
    Shaded(dl, a, b, C(menu::kYellow, alpha), C(menu::kYellowLow, alpha), round);
}

// A card beside the rows; returns where its contents begin.
float Card(ImDrawList* dl, ImVec2 a, ImVec2 b)
{
    const float r = 10 * K;
    dl->AddRectFilled(a, b, C(menu::kCard, 0.97f), r);
    dl->AddRectFilled(a, ImVec2(b.x, a.y + 6 * K), C(menu::kGreen), r, ImDrawFlags_RoundCornersTop);
    dl->AddRect(a, b, C(menu::kLine), r, 0, std::max(1.0f, 1.3f * K));
    return a.y + 20 * K;
}

// The HUD's page has it in the card, with its input (the controller's while grid.active; the mouse's always).
void DrawHudGrid(ImDrawList* dl, ImVec2 a, ImVec2 b)
{
    const ImGuiIO& io = ImGui::GetIO();
    const nsmb::HudSettings now = HudNow();
    const float px = 18 * K, gap = 5 * K, chipH = 27 * K, trayH = chipH * 2 + gap * 3;
    const ImVec2 va = a, vb(b.x, std::min(b.y - trayH - 12 * K, a.y + (b.x - a.x) * 0.72f)), ta(a.x, vb.y + 12 * K), tb(b.x, ta.y + trayH);

    // The places, and where each piece's label is in them.
    ImVec2 pa[nsmb::HudPlaceCount + 1], pb[nsmb::HudPlaceCount + 1];    // (the last one: the tray)
    const float vw = vb.x - va.x, pw = (vw - gap * 4) / 3, ph = (vb.y - va.y) * 0.44f;
    for (int p = 0; p < nsmb::HudPlaceCount; p++)
    {
        pa[p] = ImVec2(va.x + gap + (p % 3) * (pw + gap), p < 3 ? va.y + gap : vb.y - gap - ph);
        pb[p] = ImVec2(pa[p].x + pw, pa[p].y + ph);
    }
    pa[nsmb::HudPlaceCount] = ta;
    pb[nsmb::HudPlaceCount] = tb;
    dl->AddRectFilled(va, vb, C(menu::kBackdrop), 7 * K);
    dl->AddRect(va, vb, C(grid.active ? menu::kYellow : menu::kLine), 7 * K, 0, std::max(1.0f, (grid.active ? 2.5f : 1.3f) * K));
    dl->AddRectFilled(ta, tb, C(menu::kRowValue), 7 * K);
    const char* hidden = tr("Hidden");
    const float hiddenW = look::Measure(px, hidden).x + gap * 5;
    look::Text(dl, px, ImVec2(ta.x + gap * 2.5f, (ta.y + tb.y - px) / 2), C(menu::kDim), hidden);

    ImVec2 ca[PC_HUD_PIECE_COUNT], cb[PC_HUD_PIECE_COUNT];
    int stacked[nsmb::HudPlaceCount] = {}, trayed = 0;
    const float trayW = (tb.x - ta.x - hiddenW - gap * 4) / 4;
    for (int n = 0; n < PC_HUD_PIECE_COUNT; n++)
    {
        const int i = nsmb::HudOrder(n), p = now.place[i];
        if (p < 0)
        {
            ca[i] = ImVec2(ta.x + hiddenW + (trayed % 4) * (trayW + gap), ta.y + gap + (trayed / 4) * (chipH + gap));
            cb[i] = ImVec2(ca[i].x + trayW, ca[i].y + chipH);
            trayed++;
            continue;
        }
        // (a full place: closer together, so that all fit)
        int count = 0;
        for (int k = 0; k < PC_HUD_PIECE_COUNT; k++) count += now.place[k] == p;
        const float step = std::min(chipH + gap, (ph - gap - chipH) / std::max(1, count - 1));
        const float at = gap + (p < 3 ? stacked[p] : count - 1 - stacked[p]) * step;
        stacked[p]++;
        const float y = p < 3 ? pa[p].y + at : pb[p].y - at - chipH;
        ca[i] = ImVec2(pa[p].x + gap, y);
        cb[i] = ImVec2(pb[p].x - gap, y + chipH);
    }

    // The controller and the keyboard: to the nearest piece (or place) that way.
    const auto middle = [](ImVec2 p, ImVec2 q) { return ImVec2((p.x + q.x) / 2, (p.y + q.y) / 2); };
    const auto nearest = [&](ImVec2 from, int dx, int dy, int count, const ImVec2* p, const ImVec2* q, int self) {
        int best = self;
        float least = 1e9f;
        for (int i = 0; i < count; i++)
        {
            if (i == self) continue;
            const ImVec2 m = middle(p[i], q[i]);
            const float along = (m.x - from.x) * dx + (m.y - from.y) * dy;
            const float aside = std::fabs((m.x - from.x) * dy) + std::fabs((m.y - from.y) * dx);
            if (along > 4 * K && along + aside * 2.5f < least) { least = along + aside * 2.5f; best = i; }
        }
        return best;
    };
    if (grid.active)
    {
        const int dx = nav[Right] - nav[Left], dy = nav[Down] - nav[Up];
        if (grid.carrying)
        {
            int at = grid.target < 0 ? nsmb::HudPlaceCount : grid.target;
            if (dx || dy)
            {
                // (the tray is under all three columns: up from it goes to the piece's own)
                if (at == nsmb::HudPlaceCount) at = dy < 0 ? nsmb::HudBottom : at;
                else if (dy > 0 && at >= 3) at = nsmb::HudPlaceCount;
                else if (dy) at = std::clamp(at + dy * 3, 0, nsmb::HudPlaceCount - 1);
                else if (at % 3 + dx >= 0 && at % 3 + dx < 3) at += dx;
                grid.target = at == nsmb::HudPlaceCount ? nsmb::HudHidden : at;
            }
            if (nav[Accept]) { PlacePiece(grid.piece, grid.target); grid.carrying = false; }
            else if (nav[Back]) grid.carrying = false;
        }
        else
        {
            if (dx || dy) grid.piece = nearest(middle(ca[grid.piece], cb[grid.piece]), dx, dy, PC_HUD_PIECE_COUNT, ca, cb, grid.piece);
            if (nav[Accept]) { grid.carrying = true; grid.target = now.place[grid.piece]; }
            else if (nav[Back]) grid.active = false;
        }
    }
    // The mouse: a press picks up; a release elsewhere, or the next press, puts down.
    static ImVec2 pressedAt;
    static bool pressed = false;
    int hotPlace = -2;
    for (int p = 0; p <= nsmb::HudPlaceCount; p++)
        if (Over(pa[p], pb[p])) hotPlace = p == nsmb::HudPlaceCount ? nsmb::HudHidden : p;
    const bool moved = io.MouseDelta.x != 0 || io.MouseDelta.y != 0;
    if (grid.carrying)
    {
        if (hotPlace != -2 && (moved || io.MouseClicked[0])) grid.target = hotPlace;
        const bool dragged = pressed && io.MouseReleased[0] &&
                             std::fabs(io.MousePos.x - pressedAt.x) + std::fabs(io.MousePos.y - pressedAt.y) > 12 * K;
        if ((io.MouseClicked[0] || dragged) && !usingPad)
        {
            if (hotPlace != -2) PlacePiece(grid.piece, hotPlace);
            grid.carrying = false;
            pressed = false;
        }
        if (io.MouseReleased[0]) pressed = false;
    }
    else
        for (int i = PC_HUD_PIECE_COUNT - 1; i >= 0; i--)
            if (Over(ca[i], cb[i]))
            {
                if (moved && grid.active) grid.piece = i;
                if (!io.MouseClicked[0]) break;
                grid.active = grid.carrying = pressed = true;
                grid.piece = i;
                grid.target = now.place[i];
                pressedAt = io.MousePos;
                break;
            }

    for (int p = 0; p <= nsmb::HudPlaceCount; p++)
    {
        const bool chosen = grid.carrying && (grid.target < 0 ? nsmb::HudPlaceCount : grid.target) == p;
        if (grid.carrying) dl->AddRectFilled(pa[p], pb[p], chosen ? C(menu::kGreen) : C(menu::kWhite, 0.06f), 6 * K);
        dl->AddRect(pa[p], pb[p], chosen ? C(menu::kYellow) : C(menu::kLine, 0.8f), 6 * K, 0, std::max(1.0f, (chosen ? 2.5f : 1.0f) * K));
    }
    for (int i = 0; i < PC_HUD_PIECE_COUNT; i++)
    {
        const bool chosen = grid.active && grid.piece == i;
        const float dim = now.show ? 1.0f : 0.45f;
        if (chosen) Plate(dl, ca[i], cb[i], 5 * K, dim);
        else
        {
            dl->AddRectFilled(ca[i], cb[i], C(menu::kRow, dim), 5 * K);
            dl->AddRect(ca[i], cb[i], C(menu::kLine, dim), 5 * K, 0, std::max(1.0f, K));
        }
        const std::string name = look::Fit(px, tr(nsmb::HudPieceName(i)), cb[i].x - ca[i].x - 8 * K);
        const ImVec2 z = look::Measure(px, name.c_str());
        look::Text(dl, px, ImVec2((ca[i].x + cb[i].x - z.x) / 2, (ca[i].y + cb[i].y - z.y) / 2), C(chosen ? menu::kInk : menu::kWhite, dim), name.c_str());
    }
}

int bindingColumn = 0;              // the controls page's: 0 the controller's button, 1 the key

std::vector<Row> ControlRows(const Model& m, double now)
{
    std::vector<Row> rows;
    SDL_GameController* pad = hintPad ? hintPad : m.pads.empty() ? nullptr : m.pads[0];
    if (touch::Here())
    {
        rows.push_back(Make(Row::Heading, tr("Touchscreen")));
        rows.push_back(SwitchRow(tr("Touch controls"), "touch.on", true));
        rows.push_back(ChoiceRow(tr("Their size"), "touch.size", {{"100", tr("Normal")}, {"115", tr("Large")}, {"130", tr("Very large")}, {"85", tr("Small")}}));
    }
    Row head = Make(Row::Heading, tr("Buttons"), tr("Controller"));
    head.value2 = tr("Keyboard");
    rows.push_back(head);
    for (int a : controls::Order())
    {
        Row r = Make(Row::Binding, tr(controls::Name(a)), controls::PadLabel(a, pad, tr));
        r.value2 = controls::KeyLabel(a, tr);
        if (controls::CaptureAction() == a)
        {
            char left[80];
            snprintf(left, sizeof left, "%s  %d", controls::CapturingKey() ? tr("Press a key...") : tr("Press a button..."), (int)std::ceil(controls::CaptureLeft(now)));
            (controls::CapturingKey() ? r.value2 : r.value) = left;
            r.waiting = true;
        }
        const bool noPad = m.pads.empty();
        r.activate = [a, noPad] {
            if (bindingColumn == 0 && noPad) Toast(tr("No controller is connected"));
            else controls::CaptureStart(a, bindingColumn == 1, Clock());
        };
        r.step = [](int d) { bindingColumn = d < 0 ? 0 : 1; };
        rows.push_back(r);
    }
    rows.push_back(Action(tr("Standard buttons"), [] {
        controls::ResetDefaults();
        if (settings) controls::Store(*settings);
        requests.push_back({Act::SettingChanged, 0, "controls"});
        Toast(tr("The standard buttons are back"));
    }));
    rows.push_back(Make(Row::Heading, tr("Menus")));
    rows.push_back(ChoiceRow(tr("Menu buttons"), "input.menu_buttons", {{"auto", tr("A accepts, B goes back")}, {"original", tr("The DS's places")}}));
    rows.push_back(Make(Row::Heading, tr("Shortcuts")));
    for (int a = 0; a < hotkeys::Count; a++)
    {
        Row r = Action(tr(hotkeys::Name(a)), [a] { hotkeys::CaptureStart(a, Clock()); }, hotkeys::Label(a, pad, tr));
        r.enabled = !m.pads.empty();
        rows.push_back(r);
    }
    rows.push_back(Action(tr("Standard shortcuts"), [] {
        hotkeys::ResetDefaults();
        if (settings) hotkeys::Store(*settings);
        requests.push_back({Act::SettingChanged, 0, "hotkeys"});
        Toast(tr("The standard shortcuts are back"));
    }));
    rows.push_back(Make(Row::Heading, tr("Controllers")));
    if (m.pads.empty()) rows.push_back(Make(Row::Info, tr("Controller"), tr("None connected")));
    for (SDL_GameController* p : m.pads)
    {
        const char* name = SDL_GameControllerName(p);
        rows.push_back(Make(Row::Info, tr("Controller"), name ? name : "?"));
    }
    return rows;
}

// ---------------------------------------------------------------- the achievements' page

void StartLogin()
{
    typing = Field::None;
    if (typedUser.empty() || typedPassword.empty()) return;
    loginAsked = retro::Login(typedUser, typedPassword);
    std::fill(typedPassword.begin(), typedPassword.end(), '\0');
    typedPassword.clear();
}

void Type(Field field)
{
    typing = field;
    if (field != Field::None) SDL_StartTextInput();
}

// A key or letters while one of the login's two is typed.
void TypeEvent(const SDL_Event& e)
{
    std::string& text = typing == Field::User ? typedUser : typedPassword;
    const auto add = [&](const char* from) {
        for (; *from; from++)
            if ((unsigned char)*from >= 0x20 && text.size() < 63) text += *from;
    };
    if (e.type == SDL_TEXTINPUT) add(e.text.text);
    if (e.type != SDL_KEYDOWN) return;
    switch (e.key.keysym.scancode)
    {
    case SDL_SCANCODE_BACKSPACE:
        while (!text.empty() && ((unsigned char)text.back() & 0xC0) == 0x80) text.pop_back();
        if (!text.empty()) text.pop_back();
        break;
    case SDL_SCANCODE_V:
        if (e.key.keysym.mod & KMOD_CTRL)
            if (char* pasted = SDL_GetClipboardText()) add(pasted), SDL_free(pasted);
        break;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
    case SDL_SCANCODE_TAB:
    case SDL_SCANCODE_DOWN:
        if (typing == Field::User) Type(Field::Password), sel[TabAwards]++, bringIntoView = true;
        else if (e.key.keysym.scancode != SDL_SCANCODE_TAB && e.key.keysym.scancode != SDL_SCANCODE_DOWN) StartLogin();
        break;
    case SDL_SCANCODE_UP:
        if (typing == Field::Password) Type(Field::User), sel[TabAwards]--, bringIntoView = true;
        break;
    case SDL_SCANCODE_ESCAPE: typing = Field::None; break;
    default: break;
    }
    keysSkip = 2;
}

// Into at most two lines of this width.
std::vector<std::string> Lines(float px, const std::string& text, float w)
{
    if (look::Measure(px, text.c_str()).x <= w) return {text};
    // Japanese and Chinese don't need spaces between words. Break at a
    // character boundary and keep closing punctuation with the preceding text.
    if (tr.locale == cartridge::Locale::Japanese || tr.locale == cartridge::Locale::Chinese)
    {
        size_t split = 0;
        for (size_t i = 1; i < text.size(); ++i)
        {
            if (((unsigned char)text[i] & 0xC0) == 0x80) continue;
            if (look::Measure(px, text.substr(0, i).c_str()).x > w) break;
            if (text.compare(i, 3, "。") && text.compare(i, 3, "、") && text.compare(i, 3, "，")) split = i;
        }
        if (split) return {text.substr(0, split), look::Fit(px, text.substr(split), w)};
    }
    size_t cut = 0;
    for (size_t at = text.find(' '); at != std::string::npos && look::Measure(px, text.substr(0, at).c_str()).x <= w; at = text.find(' ', at + 1)) cut = at;
    if (!cut) return {look::Fit(px, text, w)};
    return {text.substr(0, cut), look::Fit(px, text.substr(cut + 1), w)};
}

const float kAwardText = 19, kAwardLeft = 66, kAwardPoints = 92;      // of an achievement's row: its text, where it begins, the points' room

std::vector<Row> AwardRows(const Model&)
{
    const retro::Status st = retro::Now();
    const achievements::Sum sum = achievements::Total();
    std::vector<Row> rows = {Make(Row::Heading, tr("Achievements")), SwitchRow(tr("Achievements"), "achievements.on", true)};
    if (rows.back().on) rows.push_back(SwitchRow(tr("Pop-ups"), "achievements.popups", true));
    rows.push_back(Make(Row::Info, tr("Earned"), std::to_string(sum.earned) + tr(" of ") + std::to_string(sum.count)));
    rows.push_back(Make(Row::Info, tr("Points"), std::to_string(sum.points) + tr(" of ") + std::to_string(sum.allPoints)));

    if (st.state != retro::State::Unavailable) rows.push_back(Make(Row::Heading, "RetroAchievements"));
    if (st.loggedIn)
    {
        rows.push_back(Make(Row::Info, tr("Account"), st.user));
        if (st.state == retro::State::Offline) rows.push_back(Make(Row::Info, tr("Connection"), tr("Offline")));
        else if (st.points) rows.push_back(Make(Row::Info, tr("Casual points"), std::to_string(st.points)));
        if (st.waiting) rows.push_back(Make(Row::Info, tr("Not sent yet"), std::to_string(st.waiting)));
        rows.push_back(Action(tr("Log out"), [] { retro::Logout(); }));
    }
    else if (st.state != retro::State::Unavailable)
    {
        const bool busy = st.state == retro::State::Working;
        for (const Field f : {Field::User, Field::Password})
        {
            Row r = Make(Row::Text, f == Field::User ? tr("Username") : tr("Password"), f == Field::User ? typedUser : std::string(typedPassword.size(), '*'));
            r.waiting = typing == f;
            r.enabled = !busy;
            r.problem = tr(st.problem);
            r.activate = [f] { Type(f); };
            rows.push_back(r);
        }
        Row in = Action(tr("Log in"), StartLogin, busy ? tr("Logging in...") : "");
        in.enabled = !busy && !typedUser.empty() && !typedPassword.empty();
        in.problem = tr(st.problem);
        rows.push_back(in);
        Row phone = Action(tr("Log in with your phone"), [] { phoneCode = true; retro::PhoneStart(); });
        phone.enabled = !busy;
        rows.push_back(phone);
    }

    static const struct { int first; const char* name; } kGroups[] = {
        {PC_ACH_W1_TOWER, "World 1"}, {PC_ACH_W2_TOWER, "World 2"}, {PC_ACH_W3_TOWER, "World 3"}, {PC_ACH_W4_TOWER, "World 4"},
        {PC_ACH_W5_TOWER, "World 5"}, {PC_ACH_W6_TOWER, "World 6"}, {PC_ACH_W7_TOWER, "World 7"}, {PC_ACH_W8_TOWER, "World 8"},
        {PC_ACH_ALL_EXITS, "The whole game"}, {PC_ACH_RED_HOUSE, "Toad Houses"}, {PC_ACH_MEGA_METER, "In the levels"},
        {PC_ACH_BOWSER_FIRE, "Bosses"}, {PC_ACH_SECRET_2_1, "Secret rooms"}, {PC_ACH_BEACH, "Feats"}};
    const float room = (1208 - 16 - kAwardLeft - kAwardPoints - 14) * K;
    for (int i = 0; i < achievements::Count(); i++)
    {
        for (const auto& g : kGroups)
            if (g.first == i) rows.push_back(Make(Row::Heading, tr(g.name)));
        const auto award = tr.Award(i);
        Row r = Make(Row::Award, award.title, std::to_string(achievements::Get(i).points));
        r.award = i;
        r.on = achievements::Has(i);
        r.lines = Lines(kAwardText * K, award.description, room);
        r.activate = [] {};
        rows.push_back(r);
    }
    return rows;
}

// A gold medal with a star, or the place for one.
void Medal(ImDrawList* dl, ImVec2 c, float r, bool earned)
{
    dl->AddCircleFilled(c, r, C(earned ? menu::kInk : menu::kLine, earned ? 1.0f : 0.8f), 40);
    dl->AddCircleFilled(c, r * 0.9f, C(earned ? menu::kWhite : menu::kRowValue), 40);
    if (earned) dl->AddCircleFilled(c, r * 0.8f, C(menu::kYellowLow), 40), dl->AddCircleFilled(ImVec2(c.x, c.y - r * 0.03f), r * 0.72f, C(menu::kYellow), 40);
    ImVec2 star[10];
    for (int i = 0; i < 10; i++)
    {
        const float a = -1.5708f + 0.62832f * i, d = r * (i % 2 ? 0.27f : 0.6f);
        star[i] = ImVec2(c.x + std::cos(a) * d, c.y + std::sin(a) * d + r * 0.03f);
    }
    const ImU32 color = C(earned ? menu::kWhite : menu::kLine, earned ? 1.0f : 0.8f);
    for (int i = 0; i < 5; i++) dl->AddTriangleFilled(star[(i * 2 + 9) % 10], star[i * 2], star[i * 2 + 1], color);
    ImVec2 inner[5];
    for (int i = 0; i < 5; i++) inner[i] = star[i * 2 + 1];
    dl->AddConvexPolyFilled(inner, 5, color);
}

std::vector<Row> Rows(const Model& m, double now)
{
    switch (tab)
    {
    case TabPrelaunch: return PrelaunchRows(m);
    case TabGame: return GameRows(m);
    case TabStates: return StateRows(m);
    case TabVideo: return VideoRows(m);
    case TabHud: return HudRows(m);
    case TabAudio: return AudioRows(m);
    case TabControls: return ControlRows(m, now);
    case TabAwards: return AwardRows(m);
    default: return QuitRows(m);
    }
}

// ---------------------------------------------------------------- the settings

bool Capturing() { return hotkeys::Capturing() || controls::Capturing(); }

void SwitchTab(int t)
{
    if (t != tab) pageSince = Clock();
    tab = t;
    if (tab == TabMods) requests.push_back({Act::LookForMods});
    quitAsked = 0;
    bringIntoView = true;
    if (hotkeys::Capturing()) hotkeys::CaptureCancel();
    if (controls::Capturing()) controls::CaptureCancel();
    grid.active = grid.carrying = false;
    typing = Field::None;
}

void StepTab(int d)
{
    int t = tab;
    do t = (t + d + TabCount) % TabCount;
    while (!Shows(t));
    SwitchTab(t);
}

const float kBarHeight = 46;
bool plateThere = false;            // (the open tab's: at once where it belongs, when the settings open)

// The tab bar: green with polka dots, the open tab on a white plate that slides to it.
void DrawTabs(ImDrawList* dl, const Model& m, ImVec2 size)
{
    const float bar = kBarHeight * K, x0 = size.x / 2 - 640 * K, x1 = size.x / 2 + 640 * K;
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(size.x, bar), C(menu::kBar));
    dl->PushClipRect(ImVec2(0, 0), ImVec2(size.x, bar), true);
    int line = 0;
    for (float y = 5 * K; y < bar + 4 * K; y += 22 * K * 0.87f, line++)
        for (float x = std::fmod(size.x / 2, 22 * K) - 22 * K + (line % 2) * 11 * K; x < size.x + 4 * K; x += 22 * K)
            dl->AddCircleFilled(ImVec2(x, y), 3.6f * K, C(menu::kDot, 0.6f), 10);
    dl->PopClipRect();
    dl->AddRectFilled(ImVec2(0, bar), ImVec2(size.x, bar + 3 * K), C(menu::kWhite));

    SDL_GameController* pad = hintPad ? hintPad : m.pads.empty() ? nullptr : m.pads[0];
    const std::string left = usingPad ? hotkeys::ButtonName(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, pad) : "Q";
    const std::string right = usingPad ? hotkeys::ButtonName(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, pad) : "E";
    const float capH = 24 * K, capGap = 16 * K, pad_ = 15 * K, gap = 2 * K, ph = 32 * K;
    const bool fingers = touch::Here() && !usingPad;       // (the tabs themselves are touched)
    const float leftW = fingers ? 0 : look::Cap(dl, ImVec2(), capH, left.c_str(), false), rightW = fingers ? 0 : look::Cap(dl, ImVec2(), capH, right.c_str(), false);
    const float room = x1 - x0 - leftW - rightW - capGap * 2 - 24 * K;
    float px = 27 * K, wide = 0;
    for (;; px -= K)                    // (all of them on the bar: smaller words if need be)
    {
        wide = -gap;
        for (int i = 0; i < TabCount; i++)
            if (Shows(i)) wide += look::Measure(px, tr(kTabNames[i])).x + pad_ * 2 + gap;
        if (wide <= room || px <= 16 * K) break;
    }
    float x = (x0 + x1 - wide) / 2;
    const float y = (bar - ph) / 2, capY = (bar - capH) / 2;
    const ImVec2 capA(x - capGap - leftW, capY), capB(x + wide + capGap, capY);
    if (!fingers) look::Cap(dl, capA, capH, left.c_str()), look::Cap(dl, capB, capH, right.c_str());
    const bool click = ImGui::GetIO().MouseClicked[0] && !Capturing();
    if (click && Over(capA, ImVec2(capA.x + leftW, capY + capH))) StepTab(-1);
    if (click && Over(capB, ImVec2(capB.x + rightW, capY + capH))) StepTab(1);

    // For the mouse and a finger only: a cross at the bar's end.
    if (fingers || (!usingPad && cursorShown && !cursor))
    {
        const float r = 13 * K, reach = fingers ? 23 * K : r;
        const ImVec2 c(x1 - 27 * K, bar / 2);
        const bool over = Over(ImVec2(c.x - reach, c.y - reach), ImVec2(c.x + reach, c.y + reach));
        if (over) dl->AddCircleFilled(c, r, C(menu::kWhite, 0.25f), 32);
        look::DrawIcon(dl, look::Close, c, 17 * K, C(menu::kWhite));
        if (over && click) nav[Back] = true, grid.active = grid.carrying = false;
    }

    float xs[TabCount] = {}, ws[TabCount] = {};
    for (int i = 0; i < TabCount; i++)
    {
        if (!Shows(i)) continue;
        xs[i] = x;
        ws[i] = look::Measure(px, tr(kTabNames[i])).x + pad_ * 2;
        x += ws[i] + gap;
        if (click && Over(ImVec2(xs[i], y), ImVec2(xs[i] + ws[i], y + ph))) SwitchTab(i);
    }
    static float pillX = 0, pillW = 0, pillFor = 0;
    if (!plateThere || pillFor != size.x) pillX = xs[tab], pillW = ws[tab], pillFor = size.x, plateThere = true;
    pillX += (xs[tab] - pillX) * Ease();
    pillW += (ws[tab] - pillW) * Ease();
    dl->AddRectFilled(ImVec2(pillX, y), ImVec2(pillX + pillW, y + ph), C(menu::kWhite), ph / 2);
    for (int i = 0; i < TabCount; i++)
    {
        if (!Shows(i)) continue;
        if (i != tab && Over(ImVec2(xs[i], y), ImVec2(xs[i] + ws[i], y + ph)))
            dl->AddRectFilled(ImVec2(xs[i], y), ImVec2(xs[i] + ws[i], y + ph), C(menu::kWhite, 0.18f), ph / 2);
        const bool onPlate = i == tab && std::fabs(pillX - xs[i]) < ws[i] / 2;
        look::Text(dl, px, ImVec2(xs[i] + pad_, y + (ph - px) / 2), C(onPlate ? menu::kGreen : menu::kWhite), tr(kTabNames[i]));
        if (i == tab && onTabs && cursor)
            dl->AddRectFilled(ImVec2(xs[i] + pad_, y + ph + 3 * K), ImVec2(xs[i] + ws[i] - pad_, y + ph + 7 * K), C(menu::kYellow), 2 * K);
    }
}

void Arrow(ImDrawList* dl, ImVec2 c, float s, int dir, ImU32 color)
{
    dl->AddTriangleFilled(ImVec2(c.x + dir * s, c.y), ImVec2(c.x - dir * s * 0.6f, c.y - s), ImVec2(c.x - dir * s * 0.6f, c.y + s), color);
}

// What the packs look like in the game: for the row of a part each that it can be from, one below the other; for the other rows each
// part as it is now. Returns how many further than the one in use the one clicked is.
int DrawPictures(ImDrawList* dl, const std::vector<Row>& rows, int cur, bool onTabs, ImVec2 a, ImVec2 b, bool click)
{
    const bool hd = Get("display.hd", "1") != "0";
    std::string textures;               // (the game's own look is with these)
    if (hd && Get("display.textures", "auto") != "off")
        for (const Row& r : rows)
            if (r.part == "Textures" && r.packs[(size_t)r.at] != "Original") textures = "/" + r.packs[(size_t)r.at];
    const float line = std::max(1.0f, 1.3f * K);
    const auto draw = [&](const std::string& part, const std::string& pack, ImVec2 at, ImVec2 size, bool lit) {
        const ImVec2 end(at.x + size.x, at.y + size.y);
        const previews::Picture p = previews::Get(part, pack != "Original" ? pack : part == "Textures" ? "" : textures);
        if (lit) dl->AddRectFilled(ImVec2(at.x - 4 * K, at.y - 4 * K), ImVec2(end.x + 4 * K, end.y + 4 * K), C(menu::kYellow), 4 * K);
        dl->AddRectFilled(at, end, C(menu::kBackdrop));
        if (p.texture) dl->AddImage((ImTextureID)(intptr_t)p.texture, at, end, ImVec2(0, 0), ImVec2(1, 1), C(0xFFFFFF));
        if (!lit) dl->AddRect(at, end, C(menu::kLine), 0, 0, line);
    };
    const float w = b.x - a.x, h = b.y - a.y;
    const Row* here = !onTabs && cur >= 0 && cur < (int)rows.size() && !rows[(size_t)cur].part.empty() ? &rows[(size_t)cur] : nullptr;
    if (!here)
    {
        std::vector<const Row*> parts;
        for (const Row& r : rows)
            if (!r.part.empty() && r.part != "Textures") parts.push_back(&r);
        if (parts.empty()) return 0;
        const int across = parts.size() > 6 ? 3 : 2, down = ((int)parts.size() + across - 1) / across;
        const float gap = 12 * K, text = 19 * K, under = text + 12 * K;
        const float pw = std::min((w - gap * (across - 1)) / across, (h / down - under) * 16 / 9), ph = pw * 9 / 16, left = a.x + (w - pw * across - gap * (across - 1)) / 2;
        for (size_t i = 0; i < parts.size(); i++)
        {
            const Row& r = *parts[i];
            const ImVec2 at(left + (pw + gap) * (float)(i % across), a.y + (ph + under) * (float)(i / across));
            draw(r.part, hd ? r.packs[(size_t)r.at] : "Original", at, ImVec2(pw, ph), false);
            const std::string name = look::Fit(text, tr(r.part), pw);
            look::Text(dl, text, ImVec2(at.x + (pw - look::Measure(text, name.c_str()).x) / 2, at.y + ph + 3 * K), C(menu::kWhite, 0.92f), name.c_str());
        }
        return 0;
    }
    const int n = (int)here->packs.size(), seen = std::min(n, 4), first = std::clamp(here->at - seen / 2, 0, n - seen);
    const float gap = 16 * K, text = 23 * K;
    const float ph = std::min((h - gap * (float)(std::max(seen, 3) - 1)) / (float)std::max(seen, 3), w * 0.62f * 9 / 16), pw = ph * 16 / 9;
    int out = 0;
    for (int i = first; i < first + seen; i++)
    {
        const ImVec2 at(a.x + 4 * K, a.y + 4 * K + (ph + gap) * (float)(i - first)), end(b.x, at.y + ph);
        const bool lit = i == here->at;
        draw(here->part, here->packs[(size_t)i], at, ImVec2(pw, ph), lit);
        const std::string name = look::Fit(text, tr(here->packs[(size_t)i]), w - pw - 22 * K);
        look::Text(dl, text, ImVec2(at.x + pw + 16 * K, at.y + (ph - text) / 2), C(lit ? menu::kYellow : menu::kWhite), name.c_str());
        if (click && Over(at, end)) out = i - here->at;
    }
    return out;
}

// ---------------------------------------------------------------- the running game's page with the mods

// Which characters can be played: all but those in game.characters_off (their names, with "/" between them). Mario or one of them is played.
bool CharacterOn(const std::string& name) { return ("/" + Get("game.characters_off") + "/").find("/" + name + "/") == std::string::npos; }
void SetCharacterOn(const std::string& name, bool on)
{
    if (on == CharacterOn(name)) return;
    std::string off = "/" + Get("game.characters_off") + "/";
    if (on) off.erase(off.find("/" + name + "/"), name.size() + 1);
    else off += name + "/";
    const size_t from = off.find_first_not_of('/');
    Set("game.characters_off", from == std::string::npos ? "" : off.substr(from, off.find_last_not_of('/') + 1 - from), "");
}
void PlayAs(const std::string& name)        // "": Mario
{
    if (!name.empty() && name != "luigi") SetCharacterOn(name, true);
    Set("game.player", name, "");
}

const char* KindName(const std::string& kind) { return tr(kind == "character" ? "Character" : kind == "level" ? "Levels and games" : "Texture packs"); }
std::string Megabytes(uint64_t bytes)
{
    char text[24];
    snprintf(text, sizeof text, "%.1f MB", std::max(0.1, (double)bytes / 1048576.0));
    return text;
}

// The pictures of those on the site, and the heads of the characters that are here (0: there is none).
std::map<std::string, std::pair<std::shared_ptr<const std::string>, ImTextureID>> storePictures;
std::map<std::string, ImTextureID> faces, turnedFaces;               // (those in other colors: co-op)
bool facesOld = false;

ImTextureID StorePicture(const store::Mod& n)
{
    auto& [png, picture] = storePictures[n.id];
    if (n.picture != png)
    {
        look::Drop(picture);
        png = n.picture;
        picture = png ? look::Picture(*png) : (ImTextureID)0;
    }
    return picture;
}
ImTextureID Face(const std::string& userDir, const std::string& name)
{
    const auto [at, fresh] = faces.try_emplace(name, (ImTextureID)0);
    int side = 0;
    std::vector<uint8_t> px;
    if (fresh && render::Models::ReadFace(userDir + "/characters/" + name + ".nsmbcharacter", side, px)) at->second = look::Picture(side, side, px.data());
    return at->second;
}
void DropFaces()
{
    for (const auto* all : {&faces, &turnedFaces})
        for (const auto& [name, picture] : *all) look::Drop(picture);
    faces.clear();
    turnedFaces.clear();
    facesOld = false;
}

struct ModCard
{
    std::string key, name, kind;        // key: "characters/Bolt", or its name on the site
    std::string folder, file;           // of what is here, a mod of the site too: "characters", "Bolt" ("": it isn't)
    const store::Mod* mod = nullptr;    // on the site
};
// Those that are here, by kind and name; then what else the site has, as it has them.
std::vector<ModCard> Cards(const Model& m, size_t& here)
{
    const struct { const char *folder, *kind; const std::vector<std::string>& names; } parts[] = {
        {"characters", "character", m.characters}, {"mods", "level", m.mods}, {"textures", "textures", m.texturePacks}};
    std::vector<ModCard> cards, others;
    std::set<std::string> taken;        // (by one of the site's)
    for (const store::Mod& n : m.store.mods)
    {
        ModCard c{n.id, n.name, n.kind, "", "", &n};
        for (const std::string& path : n.files)
        {
            const size_t slash = path.find('/'), dot = path.rfind('.');
            if (slash == std::string::npos || dot == std::string::npos || dot < slash) continue;
            const std::string folder = path.substr(0, slash), file = path.substr(slash + 1, dot - slash - 1);
            for (const auto& p : parts)
                if (folder == p.folder && std::find(p.names.begin(), p.names.end(), file) != p.names.end())
                {
                    if (c.file.empty()) c.folder = folder, c.file = file;
                    taken.insert(folder + "/" + file);
                }
        }
        (c.file.empty() ? others : cards).push_back(std::move(c));
    }
    for (const auto& p : parts)
        for (const std::string& name : p.names)
            if (!taken.count(p.folder + std::string("/") + name)) cards.push_back({p.folder + std::string("/") + name, name, p.kind, p.folder, name, nullptr});
    std::sort(cards.begin(), cards.end(), [](const ModCard& a, const ModCard& b) { return std::tie(a.folder, a.name) < std::tie(b.folder, b.name); });
    here = cards.size();
    cards.insert(cards.end(), std::make_move_iterator(others.begin()), std::make_move_iterator(others.end()));
    return cards;
}
bool CardOn(const Model& m, const ModCard& c)
{
    if (c.folder == "characters") return CharacterOn(c.file);
    if (c.folder == "mods") return Get("game.mod") == c.file;
    const std::string used = Get("display.textures", "auto");       // (the first is in use until another is chosen)
    return used == c.file || (used == "auto" && !m.texturePacks.empty() && m.texturePacks[0] == c.file);
}
// Any of the characters can be on, and who is turned on plays at once. Of the others one can be.
void TurnCard(const ModCard& c, bool on)
{
    if (c.folder == "mods") return Set("game.mod", on ? c.file : "", "");
    if (c.folder == "textures") return Set("display.textures", on ? c.file : "off", "auto");
    if (on) return PlayAs(c.file);
    SetCharacterOn(c.file, false);
    if (Get("game.player") == c.file) PlayAs("");
}

// Its picture: the site's, a character's head (of one that is here), or a texture pack in the game (previews.h). What is too high for it is cut.
void DrawCover(ImDrawList* dl, const Model& m, const ModCard& c, ImVec2 a, ImVec2 b, float round)
{
    dl->AddRectFilled(a, b, C(menu::kBackdrop), round, ImDrawFlags_RoundCornersTop);
    const ImTextureID head = c.folder == "characters" ? Face(m.userDir, c.file) : (ImTextureID)0;
    ImTextureID picture = c.mod && !head ? StorePicture(*c.mod) : (ImTextureID)0;
    if (!picture && c.folder == "textures") picture = (ImTextureID)(intptr_t)previews::Get("Textures", c.file).texture;
    const float cut = std::max(0.0f, 0.5f - (b.y - a.y) / (b.x - a.x) * 16 / 9 / 2);
    if (picture) return dl->AddImageRounded(picture, a, b, ImVec2(0, cut), ImVec2(1, 1 - cut), C(0xFFFFFF), round, ImDrawFlags_RoundCornersTop);
    const ImVec2 mid((a.x + b.x) / 2, (a.y + b.y) / 2);
    const float h = b.y - a.y;
    if (head)
    {
        dl->AddCircleFilled(mid, h * 0.47f, C(menu::kRow), 64);
        dl->AddImage(head, ImVec2(mid.x - h * 0.41f, mid.y - h * 0.41f), ImVec2(mid.x + h * 0.41f, mid.y + h * 0.41f), ImVec2(0, 0), ImVec2(1, 1), C(0xFFFFFF));
    }
    else if (!c.mod || c.mod->picture) look::DrawIcon(dl, c.kind == "level" ? look::Star : look::Box, mid, h * 0.4f, C(menu::kLine));
}

// What can be pressed there.
struct Stop
{
    enum Look { Button, Quiet, Cross, Switch, Choice } look = Button;
    std::string key;                    // a card's, or "/..."
    int part = 0;                       // of a card: 0 its button, 1 the one at the right of that
    ImVec2 a, b;                        // in the page, which may be longer than the screen
    std::string text, value;
    bool on = false;
    std::function<void(int)> press;     // 0: accepted. Switch and Choice: -1 or 1 for the left or the right of it. (None: it can't be pressed now.)
};

// As the site shows them: a card for each, with its picture. What is here can be turned on and off and removed; the rest is downloaded.
void DrawModCards(ImDrawList* dl, const Model& m, ImVec2 size, double now)
{
    static std::string at, asks;        // where the cursor is; the card that asks whether to remove its mod
    static int part = 0, last = 0;
    static float scroll = 0, want = 0;
    if (facesOld) DropFaces();
    ImGuiIO& io = ImGui::GetIO();
    const float slide = std::pow(1.0f - (float)std::clamp((now - pageSince) / 0.16, 0.0, 1.0), 3.0f);
    shown = 1 - slide * 0.8f;
    const float px0 = size.x / 2 - 604 * K + slide * 40 * K, px1 = size.x / 2 + 604 * K + slide * 40 * K, x = px0 + 16 * K, w = px1 - x;
    const float py0 = (kBarHeight + 26) * K, py1 = size.y - 20 * K, page = py1 - py0;
    constexpr int kAcross = 4;
    const float gap = 16 * K, cw = (w - gap * (kAcross - 1)) / kAcross, pad = 12 * K, strip = 36 * K, round = 9 * K, h = 38 * K;
    const float text = 25 * K, small = 19 * K, value = 23 * K, line = std::max(1.0f, 1.3f * K);

    // ---- where everything is
    size_t here = 0;
    const std::vector<ModCard> cards = Cards(m, here);
    struct Box { const ModCard* card; ImVec2 a, b; float picture; };
    struct Words { float y; std::string text; float line; };         // line: how far the one beside a heading goes (0: it is none)
    std::vector<Box> boxes;
    std::vector<Words> words;
    std::vector<Stop> stops;
    float y = 0, restartY = -1;
    const float half = cw * 2 + gap;
    const auto stop = [&](Stop::Look look, const std::string& key, int part, ImVec2 a, ImVec2 b, std::string text, std::function<void(int)> press) -> Stop& {
        Stop s;
        s.look = look, s.key = key, s.part = part, s.a = a, s.b = b, s.text = std::move(text), s.press = std::move(press);
        stops.push_back(std::move(s));
        return stops.back();
    };
    if (!m.ownProgram && !m.characters.empty())
    {
        const std::string plays = Get("game.player");
        std::vector<std::string> names = {""};
        if (plays == "luigi") names.push_back(plays);           // (he is chosen beside the files)
        for (const std::string& n : m.characters) if (CharacterOn(n)) names.push_back(n);
        const int count = (int)names.size(), now_ = (int)(std::find(names.begin(), names.end(), plays) - names.begin()) % count;
        stop(Stop::Choice, "/player", 0, ImVec2(w - half, y), ImVec2(w, y + h), tr("Play as"), [names, now_, count](int d) { PlayAs(names[(size_t)((now_ + (d ? d : 1) + count) % count)]); })
            .value = plays.empty() || !now_ ? "Mario" : plays == "luigi" ? "Luigi" : plays;
        words.push_back({(h - text) / 2, tr("Installed"), w - half - 14 * K});
        y += h + 9 * K;
    }
    if (Get("game.mod") == m.mod) quitAsked = 0;
    else
    {
        restartY = y;
        const float bw = 150 * K;
        const bool sure = quitAsked == kAskedRestart;
        if (sure) stop(Stop::Button, "/restart", 0, ImVec2(w - 2 * bw - 12 * K, y + 3 * K), ImVec2(w - bw - 12 * K, y + h - 3 * K), tr("Yes, restart"), [](int) { requests.push_back({Act::Restart}); });
        stop(sure ? Stop::Quiet : Stop::Button, "/restart", sure ? 1 : 0, ImVec2(w - (sure ? bw : 200 * K) - 4 * K, y + 3 * K), ImVec2(w - 4 * K, y + h - 3 * K),
             sure ? tr("Cancel") : tr("Restart Now"), [sure](int) { quitAsked = sure ? 0 : kAskedRestart; });
        y += h + 9 * K;
    }
    const auto heading = [&](const char* name) {
        if (y > 0) y += 9 * K;
        words.push_back({y, name, w});
        y += text + 10 * K;
    };
    const auto grid = [&](size_t first, size_t end) {
        const bool more = first >= here;        // (what isn't here says more about itself)
        const float ph = std::floor(cw * (more ? 0.5f : 0.36f)), high = ph + 9 * K + small + text + (more ? 2 * 21 * K + 4 * K : 0) + 12 * K + strip + pad;
        for (size_t i = first; i < end; i++)
        {
            const ModCard& c = cards[i];
            const size_t n = i - first;
            const ImVec2 a((float)(n % kAcross) * (cw + gap), y + (float)(n / kAcross) * (high + gap)), b(a.x + cw, a.y + high);
            boxes.push_back({&c, a, b, ph});
            const ImVec2 sa(a.x + pad, b.y - pad - strip), sb(b.x - pad, b.y - pad);
            const store::State state = !c.mod ? store::State::Installed : c.mod->state;
            const auto send = [](Act act, const std::string& key) { return [act, key](int) { requests.push_back({act, 0, key}); }; };
            if (state == store::State::Loading) stop(Stop::Quiet, c.key, 0, ImVec2(sb.x - 84 * K, sa.y), sb, tr("Stop"), send(Act::StopMod, c.key));
            else if (state == store::State::Installing) stop(Stop::Quiet, c.key, 0, sa, sb, tr("Installing..."), {});
            else if (c.file.empty()) stop(Stop::Button, c.key, 0, sa, sb, tr("Download") + ("  " + Megabytes(c.mod->size)), send(Act::DownloadMod, c.key));
            else if (asks == c.key)
            {
                const float mid = (sa.x + sb.x) / 2;
                const bool site = c.mod != nullptr;
                stop(Stop::Button, c.key, 0, sa, ImVec2(mid - 4 * K, sb.y), tr("Remove"), [site, key = site ? c.key : c.folder + "/" + c.file](int) {
                    asks.clear();
                    requests.push_back({site ? Act::TakeOffMod : Act::RemoveMod, 0, key});
                });
                stop(Stop::Quiet, c.key, 1, ImVec2(mid + 4 * K, sa.y), sb, tr("Keep"), [](int) { asks.clear(); });
            }
            else
            {
                const ImVec2 to(sb.x - strip - 8 * K, sb.y);
                if (state == store::State::Old) stop(Stop::Button, c.key, 0, sa, to, tr("Update"), send(Act::DownloadMod, c.key));
                else
                {
                    const bool on = CardOn(m, c);
                    stop(Stop::Switch, c.key, 0, sa, to, "", [c, on](int d) { if (!d || (d > 0) != on) TurnCard(c, !on); }).on = on;
                }
                stop(Stop::Cross, c.key, 1, ImVec2(to.x + 8 * K, sa.y), sb, "", [key = c.key](int) { asks = key; });
            }
        }
        if (end > first) y += (float)((end - first + kAcross - 1) / kAcross) * (high + gap);
    };
    if (here)
    {
        if (words.empty()) heading(tr("Installed"));
        grid(0, here);
    }
    heading(tr("Get mods"));
    if (cards.size() > here) grid(here, cards.size());
    else
    {
        const bool failed = !m.store.looking && !m.store.problem.empty();
        words.push_back({y, failed ? tr(m.store.problem) : m.store.looking || m.store.mods.empty() ? tr(m.store.looking ? "Loading..." : "None yet") : tr("Everything on the site is installed."), 0});
        y += 26 * K + 10 * K;
        if (failed) stop(Stop::Button, "/again", 0, ImVec2(0, y), ImVec2(cw, y + h), tr("Try again"), [](int) { requests.push_back({Act::LookForMods}); }), y += h + gap;
    }
    stop(Stop::Quiet, "/site", 0, ImVec2(0, y), ImVec2(cw, y + h), tr("Website"), [](int) { requests.push_back({Act::GetMods, 0, store::kSite}); });
    y += h;
    const float all = y + 3 * K;

    // ---- where the cursor goes
    int cur = -1;
    for (size_t i = 0; i < stops.size() && cur < 0; i++) if (stops[i].key == at && stops[i].part == part) cur = (int)i;
    for (size_t i = 0; i < stops.size() && cur < 0; i++) if (stops[i].key == at) cur = (int)i;
    if (cur < 0) cur = std::clamp(last, 0, (int)stops.size() - 1);
    const auto go = [&](int dx, int dy) {
        const auto mid = [](const Stop& s) { return ImVec2((s.a.x + s.b.x) / 2, (s.a.y + s.b.y) / 2); };
        const ImVec2 from = mid(stops[(size_t)cur]);
        const float same = 8 * K;
        float row = from.y, near_ = 1e9f;
        int to = -1;
        if (dy)
            for (const Stop& s : stops)
                if (const float d = (mid(s).y - from.y) * (float)dy; d > same && d < near_) near_ = d, row = mid(s).y;
        near_ = 1e9f;
        for (size_t i = 0; i < stops.size(); i++)
        {
            const ImVec2 c = mid(stops[i]);
            if ((int)i == cur || std::fabs(c.y - row) > same || (dx && (c.x - from.x) * (float)dx <= 0)) continue;
            if (const float d = std::fabs(c.x - from.x); (dx || row != from.y) && d < near_) near_ = d, to = (int)i;
        }
        return to;
    };
    static bool follow = false;         // (the page moves to where the cursor went)
    bool entered = false;
    int press = 0;                      // 1: accepted; 2, 3: to the left, to the right
    if (onTabs)
    {
        if (nav[Down] || nav[Accept]) onTabs = false, cur = 0, entered = follow = true;
    }
    else
    {
        const bool steps = stops[(size_t)cur].look == Stop::Choice;
        int to = -1;
        if (nav[Up] && (to = go(0, -1)) < 0) onTabs = true;
        else if (nav[Down]) to = go(0, 1);
        else if (steps && (nav[Left] || nav[Right])) press = nav[Left] ? 2 : 3;
        else if (nav[Left] || nav[Right]) to = go(nav[Left] ? -1 : 1, 0);
        if (to >= 0) cur = to;
        if (nav[Up] || nav[Down] || nav[Left] || nav[Right]) follow = true;
        if (nav[Accept] && !entered) press = 1;
    }

    // ---- the page moves
    const float most = std::max(0.0f, all - page);
    if (follow)
    {
        ImVec2 a = stops[(size_t)cur].a, b = stops[(size_t)cur].b;
        for (const Box& box : boxes) if (box.card->key == stops[(size_t)cur].key) a = box.a, b = box.b;
        const bool first = std::none_of(stops.begin(), stops.end(), [&](const Stop& s) { return s.b.y < stops[(size_t)cur].a.y - K; });
        want = std::clamp(want, b.y + 6 * K - page, std::max(b.y + 6 * K - page, first ? 0.0f : a.y - 42 * K));
        follow = false;
    }
    const bool inside = Over(ImVec2(px0, py0), ImVec2(px1, py1));
    if (io.MouseWheel != 0 && inside) want -= io.MouseWheel * 90 * K;
    want = std::clamp(want - drag, 0.0f, most);
    if (drag != 0) scroll = want;
    scroll += (want - scroll) * (slide > 0.9f ? 1.0f : Ease());
    if (std::fabs(want - scroll) < 0.5f) scroll = want;
    const float ox = x, oy = std::floor(py0 - scroll);

    // ---- the mouse
    const bool moved = io.MouseDelta.x != 0 || io.MouseDelta.y != 0, click = io.MouseClicked[0] && !usingPad;
    int hovered = -1;
    for (size_t i = 0; i < stops.size() && inside; i++)
        if (Over(ImVec2(ox + stops[i].a.x, oy + stops[i].a.y), ImVec2(ox + stops[i].b.x, oy + stops[i].b.y))) hovered = (int)i;
    if (hovered >= 0 && (moved || click))
    {
        cur = hovered;
        onTabs = cursor = false;
        if (click)
        {
            const Stop& s = stops[(size_t)cur];
            const float sx = (io.MousePos.x - ox - s.a.x) / (s.b.x - s.a.x);
            press = s.look == Stop::Switch ? (sx < 0.5f ? 2 : 3) : s.look == Stop::Choice && sx > 0.45f ? (sx < 0.68f ? 2 : 3) : 1;
        }
    }
    if (at != stops[(size_t)cur].key && !asks.empty()) asks.clear();        // (it went elsewhere: the mod stays)
    at = stops[(size_t)cur].key, part = stops[(size_t)cur].part, last = cur;

    // ---- the picture
    dl->PushClipRect(ImVec2(px0, py0 - 4 * K), ImVec2(px1 + 8 * K, py1 + 4 * K), true);
    const auto seen = [&](float a, float b) { return oy + b > py0 - 4 * K && oy + a < py1 + 4 * K; };
    for (const Words& t : words)
    {
        if (!seen(t.y, t.y + text)) continue;
        look::Text(dl, t.line ? text : value, ImVec2(ox + 4 * K, oy + t.y), C(t.line ? menu::kYellow : menu::kWhite), t.text.c_str());
        const float from = ox + 18 * K + look::Measure(text, t.text.c_str()).x, ly = oy + t.y + text * 0.55f;
        if (from < ox + t.line) dl->AddLine(ImVec2(from, ly), ImVec2(ox + t.line, ly), C(menu::kLine, 0.7f), std::max(1.0f, 1.2f * K));
    }
    if (restartY >= 0)
    {
        const ImVec2 a(ox, oy + restartY), b(ox + w, a.y + h);
        dl->AddRectFilled(a, b, C(menu::kRow), 7 * K);
        dl->AddRect(a, b, C(menu::kYellow), 7 * K, 0, line);
        look::Text(dl, text, ImVec2(a.x + 18 * K, a.y + (h - text) / 2), C(menu::kWhite), look::Fit(text, tr("Levels and games") + std::string(": ") + tr("Restart required"), w - 350 * K).c_str());
    }
    for (const Box& box : boxes)
    {
        if (!seen(box.a.y, box.b.y)) continue;
        const ModCard& c = *box.card;
        const ImVec2 a(ox + box.a.x, oy + box.a.y), b(ox + box.b.x, oy + box.b.y);
        const bool lit = !onTabs && at == c.key, plays = c.folder == "characters" && Get("game.player") == c.file && !m.ownProgram;
        const float tx = a.x + pad, tw = cw - 2 * pad;
        dl->AddRectFilled(a, b, C(lit ? menu::kRowHot : menu::kRow), round);
        DrawCover(dl, m, c, a, ImVec2(b.x, a.y + box.picture), round);
        dl->AddRect(a, b, C(lit ? menu::kYellow : menu::kLine), round, 0, lit ? 2.5f * K : line);
        float ty = a.y + box.picture + 9 * K;
        look::Text(dl, small, ImVec2(tx, ty), C(menu::kYellow), KindName(c.kind));
        // (beside that who plays, or who made it)
        const float room = tw - look::Measure(small, KindName(c.kind)).x - 14 * K;
        const std::string side = plays ? tr("Playing") : c.mod && room > 0 ? look::Fit(small, c.mod->author, room) : "";
        look::Text(dl, small, ImVec2(tx + tw - look::Measure(small, side.c_str()).x, ty), C(plays ? menu::kWhite : menu::kDim), side.c_str());
        ty += small;
        look::Text(dl, text, ImVec2(tx, ty), C(menu::kWhite), look::Fit(text, c.name, tw).c_str());
        ty += text + 2 * K;
        if (c.file.empty() && c.mod)
            for (const std::string& s : Lines(small, c.mod->about, tw)) look::Text(dl, small, ImVec2(tx, ty), C(menu::kDim), s.c_str()), ty += 21 * K;
        if (c.mod && c.mod->state == store::State::Loading)
        {
            const float by = b.y - pad - strip / 2 - 5 * K, bw = tw - 96 * K;
            dl->AddRectFilled(ImVec2(tx, by), ImVec2(tx + bw, by + 10 * K), C(menu::kRowValue), 5 * K);
            dl->AddRectFilled(ImVec2(tx, by), ImVec2(tx + std::max(10 * K, bw * std::min(c.mod->progress, 1.0f)), by + 10 * K), C(menu::kYellow), 5 * K);
        }
    }
    for (size_t i = 0; i < stops.size(); i++)
    {
        const Stop& s = stops[i];
        if (!seen(s.a.y, s.b.y)) continue;
        const ImVec2 a(ox + s.a.x, oy + s.a.y), b(ox + s.b.x, oy + s.b.y);
        const bool lit = !onTabs && (int)i == cur, over = (int)i == hovered;
        const float cy = (a.y + b.y) / 2, r = 7 * K;
        const auto middle = [&](const std::string& t, float from, float to, ImU32 color) {
            const std::string f = look::Fit(value, t, to - from - 12 * K);
            look::Text(dl, value, ImVec2((from + to - look::Measure(value, f.c_str()).x) / 2, cy - value / 2), color, f.c_str());
        };
        if (s.look == Stop::Choice)
        {
            const float vx = a.x + (b.x - a.x) * 0.36f;
            dl->AddRectFilled(a, b, C(over && !lit ? menu::kRowHot : menu::kRow), r);
            dl->AddRectFilled(ImVec2(vx, a.y), b, C(menu::kRowValue), r, ImDrawFlags_RoundCornersRight);
            dl->AddRect(a, b, C(menu::kLine), r, 0, line);
            if (lit) dl->AddRectFilled(a, ImVec2(vx, b.y), C(menu::kGreen), r, ImDrawFlags_RoundCornersLeft), Plate(dl, ImVec2(vx, a.y), b, r);
            look::Text(dl, text, ImVec2(a.x + 18 * K, cy - text / 2), C(menu::kWhite), look::Fit(text, s.text, vx - a.x - 26 * K).c_str());
            const ImU32 color = C(lit ? menu::kInk : menu::kWhite);
            Arrow(dl, ImVec2(vx + 14 * K, cy), 6 * K, -1, color);
            Arrow(dl, ImVec2(b.x - 14 * K, cy), 6 * K, 1, color);
            middle(s.value, vx + 20 * K, b.x - 20 * K, color);
            continue;
        }
        if (lit) Plate(dl, a, b, r);
        else
        {
            dl->AddRectFilled(a, b, C(s.look == Stop::Button ? (over ? menu::kBar : menu::kGreen) : over ? menu::kRowHot : menu::kRowValue), r);
            if (s.look != Stop::Button) dl->AddRect(a, b, C(menu::kLine), r, 0, line);
        }
        const ImU32 color = C(lit ? menu::kInk : menu::kWhite, s.press ? 1.0f : 0.6f);
        if (s.look == Stop::Cross) look::DrawIcon(dl, look::Close, ImVec2((a.x + b.x) / 2, cy), 18 * K, color);
        else if (s.look != Stop::Switch) middle(s.text, a.x, b.x, color);
        else
            for (int v = 0; v < 2; v++)
            {
                const float hw = (b.x - a.x) / 2;
                const ImVec2 va(a.x + hw * (float)v + 4 * K, a.y + 4 * K), vb(va.x + hw - 8 * K, b.y - 4 * K);
                const bool chosen = s.on == (v == 1);
                if (chosen) dl->AddRectFilled(va, vb, C(v || lit ? menu::kGreen : menu::kGreenDark), 5 * K);
                middle(v ? tr("On") : tr("Off"), va.x - 6 * K, vb.x + 6 * K, chosen ? C(menu::kWhite) : lit ? C(menu::kInk, 0.55f) : C(menu::kDim));
            }
    }
    dl->PopClipRect();
    if (most > 1)
    {
        const float t0 = py0 + 4 * K, len = page - 8 * K, vis = page / all, to = t0 + len * (1 - vis) * scroll / most;
        dl->AddRectFilled(ImVec2(px0 + 4 * K, t0), ImVec2(px0 + 7 * K, t0 + len), C(menu::kLine, 0.5f), 2 * K);
        dl->AddRectFilled(ImVec2(px0 + 4 * K, to), ImVec2(px0 + 7 * K, to + len * vis), C(menu::kYellow), 2 * K);
    }
    shown = 1.0f;

    if (press && stops[(size_t)cur].press) stops[(size_t)cur].press(press == 1 ? 0 : press == 2 ? -1 : 1);
    if (nav[Back])
    {
        if (!asks.empty()) asks.clear();
        else if (quitAsked) quitAsked = 0;
        else requests.push_back({Act::Resume});
    }
}

void DrawSettings(ImDrawList* dl, const Model& m, ImVec2 size, double now)
{
    ImGuiIO& io = ImGui::GetIO();
    // Over the game: green, less of it at the right.
    dl->AddRectFilledMultiColor(ImVec2(0, 0), size, C(menu::kBackdrop, launcher ? 1.0f : 0.82f), C(menu::kBackdrop, launcher ? 0.85f : 0.49f),
                                C(menu::kBackdrop, launcher ? 0.85f : 0.49f), C(menu::kBackdrop, launcher ? 1.0f : 0.82f));
    if (nav[TabPrev]) StepTab(-1);
    if (nav[TabNext]) StepTab(1);
    const bool capturing = Capturing();
    if (onTabs && !capturing && (nav[Left] || nav[Right])) StepTab(nav[Left] ? -1 : 1);
    DrawTabs(dl, m, size);
    if (tab == TabMods) return DrawModCards(dl, m, size, now);

    std::vector<Row> rows = Rows(m, now);
    int& cur = sel[tab];
    const auto selectable = [&](int i) { return i >= 0 && i < (int)rows.size() && rows[(size_t)i].Selectable(); };
    const auto next = [&](int from, int d) {
        for (int i = from + d; i >= 0 && i < (int)rows.size(); i += d)
            if (selectable(i)) return i;
        return -1;
    };
    if (!selectable(cur)) cur = std::max(0, next(-1, 1));
    const bool inGrid = tab == TabHud && grid.active;
    bool entered = false;               // (this press was used up by going to the page or the tabs)
    if (!capturing && !inGrid)
    {
        if (onTabs && (nav[Down] || nav[Accept]))
        {
            cur = std::max(0, next(-1, 1));
            onTabs = false;
            entered = bringIntoView = true;
        }
        else if (!onTabs && nav[Up])
        {
            const int to = next(cur, -1);
            if (to >= 0) cur = to;
            else onTabs = true;
            bringIntoView = true;
        }
        else if (!onTabs && nav[Down])
        {
            const int to = next(cur, 1);
            if (to >= 0) cur = to;
            bringIntoView = true;
        }
    }

    // The page slides in from the right.
    const float slide = std::pow(1.0f - (float)std::clamp((now - pageSince) / 0.16, 0.0, 1.0), 3.0f);
    shown = 1 - slide * 0.8f;
    const float px0 = size.x / 2 - 604 * K + slide * 40 * K, px1 = size.x / 2 + 604 * K + slide * 40 * K;
    const std::string problem = !onTabs && cur < (int)rows.size() ? rows[(size_t)cur].problem : "";
    const float py0 = (kBarHeight + 26) * K, py1 = size.y - (problem.empty() ? 36 : 70) * K;
    const bool pictures = tab == TabVideo && !m.ownProgram && previews::Any();
    const bool beside = tab == TabStates || tab == TabHud || pictures;          // (a card beside the rows)
    const float gutter = 16 * K, x = px0 + gutter, w = (beside ? (px1 - px0) * 0.56f : px1 - px0) - gutter;
    const float h = 38 * K, gap = 7 * K, label = 25 * K, value = 23 * K, padX = 18 * K, round = 7 * K;
    const bool table = tab == TabControls;
    const float side = std::max(w * 0.36f, 150 * K), pair = w * 0.56f;      // the values' (with two of them: Binding)

    const auto high = [&](const Row& r) { return r.kind == Row::Award ? (38 + 22 * (float)r.lines.size()) * K : h; };
    const auto across = [&](const Row& r) { return r.kind == Row::Binding ? pair : r.kind == Row::Award ? kAwardPoints * K : side; };
    std::vector<float> ys;
    float y = 0;
    for (size_t i = 0; i < rows.size(); i++)
    {
        const bool heading = rows[i].kind == Row::Heading;
        if (heading && i) y += 15 * K;
        ys.push_back(y);
        y += (heading ? label : high(rows[i])) + gap;
    }
    const float total = y - gap, page = py1 - py0;
    float& scroll = scrollY[tab];
    static float scrollTo[TabCount] = {};
    float& want = scrollTo[tab];
    if (bringIntoView && !rows.empty())
    {
        const bool first = next(cur, -1) < 0;
        const float top = first ? 0 : ys[(size_t)cur] - (cur > 0 && rows[(size_t)cur - 1].kind == Row::Heading ? label + gap : 0) - 4 * K;
        const float bottom = ys[(size_t)cur] + high(rows[(size_t)cur]) + 4 * K;
        if (bottom - want > page) want = bottom - page;
        if (top < want) want = top;
    }
    bringIntoView = false;
    if (io.MouseWheel != 0 && Over(ImVec2(px0, py0), ImVec2(px0 + gutter + w, py1))) want -= io.MouseWheel * (h + gap) * 2;
    if (drag != 0) want -= drag;
    want = std::clamp(want, 0.0f, std::max(0.0f, total - page));
    if (drag != 0) scroll = want;
    scroll += (want - scroll) * (slide > 0.9f ? 1.0f : Ease());
    if (std::fabs(want - scroll) < 0.5f) scroll = want;

    dl->PushClipRect(ImVec2(px0, py0 - 4 * K), ImVec2(px0 + gutter + w + 8 * K, py1 + 4 * K), true);
    const auto top = [&](size_t i) { return std::floor(py0 + ys[i] - scroll); };
    // The mouse: the row under it is the one selected.
    const bool moved = io.MouseDelta.x != 0 || io.MouseDelta.y != 0, inside = Over(ImVec2(px0, py0), ImVec2(px0 + gutter + w, py1));
    int hovered = -1;
    for (size_t i = 0; i < rows.size(); i++)
        if (inside && !capturing && rows[i].Selectable() && Over(ImVec2(x, top(i)), ImVec2(x + w, top(i) + high(rows[i])))) hovered = (int)i;
    const bool click = io.MouseClicked[0] && !usingPad;
    if (hovered >= 0 && (moved || click) && !grid.carrying)
    {
        cur = hovered;
        onTabs = false;
        cursor = false;
        if (!click || tab != TabHud) grid.active = false;
        if (rows[(size_t)cur].kind == Row::Binding) bindingColumn = io.MousePos.x >= x + w - pair / 2;
    }
    const bool lit = !onTabs && !inGrid && selectable(cur);
    if (lit) listens = rows[(size_t)cur].listens;

    // Under the words: the rows, then the selection, which eases from row to row.
    for (size_t i = 0; i < rows.size(); i++)
    {
        const Row& r = rows[i];
        const ImVec2 a(x, top(i)), b(x + w, a.y + high(r));
        if (r.kind == Row::Heading || b.y < py0 || a.y > py1) continue;
        const float dim = r.enabled ? 1.0f : 0.45f, vx = b.x - across(r);
        dl->AddRectFilled(a, b, C((int)i == hovered && !(lit && (int)i == cur) ? menu::kRowHot : menu::kRow, dim), round);
        dl->AddRectFilled(ImVec2(vx, a.y), b, C(menu::kRowValue, dim), round, ImDrawFlags_RoundCornersRight);
        dl->AddLine(ImVec2(vx, a.y + 1), ImVec2(vx, b.y - 1), C(menu::kLine, 0.8f * dim), std::max(1.0f, K));
        if (r.kind == Row::Binding) dl->AddLine(ImVec2(vx + pair / 2, a.y + 1), ImVec2(vx + pair / 2, b.y - 1), C(menu::kLine, 0.8f * dim), std::max(1.0f, K));
        dl->AddRect(a, b, C(menu::kLine, dim), round, 0, std::max(1.0f, 1.3f * K));
    }
    static float litY = 0, litH = 0, litShown = 0;
    static int litTab = -1;
    if (lit)
    {
        const float tall = high(rows[(size_t)cur]);
        if (litTab != tab || litShown < 0.02f) litY = ys[(size_t)cur], litH = tall;
        litTab = tab;
        litY += (ys[(size_t)cur] - litY) * Ease();
        litH += (tall - litH) * Ease();
    }
    else if (litTab != tab) litShown = 0;
    litShown += ((lit ? 1.0f : 0.0f) - litShown) * Ease();
    if (litShown > 0.02f && cur < (int)rows.size())
    {
        const bool two = rows[(size_t)cur].kind == Row::Binding;
        const float ly = std::floor(py0 + litY - scroll), all = across(rows[(size_t)cur]), one = two ? pair / 2 : all;
        const float vx = x + w - all, plateX = two ? vx + bindingColumn * one : vx;
        dl->AddRectFilled(ImVec2(x, ly), ImVec2(vx, ly + litH), C(menu::kGreen, litShown), round, ImDrawFlags_RoundCornersLeft);
        const float pop = 1 + 0.07f * std::pow(1.0f - (float)std::clamp((now - changedAt) / 0.14, 0.0, 1.0), 2.0f);
        const ImVec2 c(plateX + one / 2, ly + litH / 2), half(one / 2 * pop + K, litH / 2 * pop + K);
        Plate(dl, ImVec2(c.x - half.x, c.y - half.y), ImVec2(c.x + half.x, c.y + half.y), round, litShown);
    }

    // The words.
    const Row* pressed = nullptr;
    int step = 0;
    for (size_t i = 0; i < rows.size(); i++)
    {
        const Row& r = rows[i];
        const float ry = top(i);
        const ImVec2 b(x + w, ry + high(r));
        if (b.y < py0 || ry > py1) continue;
        if (r.kind == Row::Heading)
        {
            look::Text(dl, label, ImVec2(x + 4 * K, ry), C(menu::kYellow), r.label.c_str());
            float end = b.x;
            if (!r.value2.empty())      // (over the two values of the rows under it: Row::Binding)
            {
                end = b.x - pair - 14 * K;
                const float cpx = 21 * K;
                for (int c = 0; c < 2; c++)
                {
                    const char* name = c ? r.value2.c_str() : r.value.c_str();
                    look::Text(dl, cpx, ImVec2(b.x - pair * (0.75f - 0.5f * c) - look::Measure(cpx, name).x / 2, ry + (label - cpx) / 2), C(menu::kYellow), name);
                }
            }
            const float from = x + 18 * K + look::Measure(label, r.label.c_str()).x, ly = ry + label * 0.55f;
            if (from < end) dl->AddLine(ImVec2(from, ly), ImVec2(end, ly), C(menu::kLine, 0.7f), std::max(1.0f, 1.2f * K));
            continue;
        }
        const bool here = lit && (int)i == cur;
        const float dim = r.enabled ? 1.0f : 0.45f, cy = (ry + b.y) / 2, sw = across(r), vx = b.x - sw;
        if (r.kind == Row::Award)
        {
            Medal(dl, ImVec2(x + kAwardLeft * K / 2, cy), 20 * K, r.on);
            const float tx = x + kAwardLeft * K, room = vx - tx - 12 * K, small = kAwardText * K;
            float ty = ry + 5 * K;
            look::Text(dl, label, ImVec2(tx, ty), C(r.on ? menu::kYellow : menu::kWhite), look::Fit(label, r.label, room).c_str());
            ty += label + 2 * K;
            for (const std::string& line : r.lines) look::Text(dl, small, ImVec2(tx, ty), C(here ? menu::kWhite : menu::kDim), line.c_str()), ty += 22 * K;
            look::Text(dl, label, ImVec2(vx + (sw - look::Measure(label, r.value.c_str()).x) / 2, cy - label / 2), C(here ? menu::kInk : r.on ? menu::kYellow : menu::kWhite), r.value.c_str());
            continue;
        }
        if (here) dl->AddCircleFilled(ImVec2(x + 10 * K, cy), 4 * K, C(menu::kYellow, dim), 12);
        look::Text(dl, label, ImVec2(x + padX, cy - label / 2), C(menu::kWhite, dim), look::Fit(label, r.label, vx - x - padX - 12 * K).c_str());
        const ImU32 vc = here ? C(menu::kInk, dim) : C(r.changed ? menu::kYellow : menu::kWhite, dim);
        const auto middle = [&](const std::string& text, float at, float room, ImU32 color) {
            const std::string t = look::Fit(value, text, room);
            look::Text(dl, value, ImVec2(at - look::Measure(value, t.c_str()).x / 2, cy - value / 2), color, t.c_str());
        };
        const ImU32 arrow = here ? C(menu::kInk, dim) : C(menu::kWhite, 0.8f * dim);
        switch (r.kind)
        {
        case Row::Switch:
            for (int s = 0; s < 2; s++)
            {
                const ImVec2 sa(vx + sw * 0.5f * s + 4 * K, ry + 4 * K), sb(vx + sw * 0.5f * (s + 1) - 4 * K, b.y - 4 * K);
                const bool chosen = r.on == (s == 1);
                if (chosen) dl->AddRectFilled(sa, sb, C(here ? menu::kGreen : menu::kGreenDark, dim), 5 * K);
                middle(s ? tr("On") : tr("Off"), (sa.x + sb.x) / 2, sb.x - sa.x, chosen ? C(menu::kWhite, dim) : here ? C(menu::kInk, 0.55f * dim) : C(menu::kDim, dim));
            }
            break;
        case Row::Choice:
            Arrow(dl, ImVec2(vx + 14 * K, cy), 6 * K, -1, arrow);
            Arrow(dl, ImVec2(b.x - 14 * K, cy), 6 * K, 1, arrow);
            middle(r.value, vx + sw / 2, sw - 52 * K, vc);
            break;
        case Row::Text:
        {
            if (r.waiting) dl->AddRectFilled(ImVec2(vx + 4 * K, ry + 4 * K), ImVec2(b.x - 4 * K, b.y - 4 * K), C(menu::kGreen), 5 * K);
            std::string text = r.value;             // (its end shows)
            while (!text.empty() && look::Measure(value, text.c_str()).x > sw - 36 * K) text.erase(0, 1);
            const float tw = look::Measure(value, text.c_str()).x, tx = vx + (sw - tw) / 2;
            look::Text(dl, value, ImVec2(tx, cy - value / 2), r.waiting ? C(menu::kWhite) : vc, text.c_str());
            if (r.waiting && std::fmod(now, 1.0) < 0.6) dl->AddRectFilled(ImVec2(tx + tw + 2 * K, cy - 11 * K), ImVec2(tx + tw + 4 * K, cy + 11 * K), C(menu::kYellow));
            break;
        }
        case Row::Binding:
            for (int c = 0; c < 2; c++)
            {
                const float at = vx + sw * (0.25f + 0.5f * c);
                const bool chosen = here && bindingColumn == c, waits = r.waiting && controls::CapturingKey() == (c == 1);
                if (waits) dl->AddRectFilled(ImVec2(at - sw / 4 + 4 * K, ry + 4 * K), ImVec2(at + sw / 4 - 4 * K, b.y - 4 * K), C(menu::kGreen), 5 * K);
                middle(c ? r.value2 : r.value, at, sw / 2 - 20 * K, C(waits ? menu::kWhite : chosen ? menu::kInk : menu::kWhite, dim));
            }
            break;
        default:
            if (!r.value.empty()) middle(r.value, vx + sw / 2, sw - 30 * K, here ? vc : C(menu::kDim, dim));
            else if (r.kind == Row::Button) Arrow(dl, ImVec2(b.x - 14 * K, cy), 6 * K, 1, arrow);
            break;
        }
        // A click: on the value's side its arrow or its half there.
        if (click && (int)i == hovered && r.enabled)
        {
            pressed = &r;
            const float at = io.MousePos.x - vx;
            if (r.kind == Row::Choice && at >= 0) step = at < sw * 0.33f ? -1 : 1;
            if (r.kind == Row::Switch && at >= 0) step = at < sw * 0.5f ? -1 : 1;
        }
    }
    dl->PopClipRect();
    // The scroll bar, at the rows' left.
    if (total > page + 1)
    {
        const float t0 = py0 + 4 * K, len = page - 8 * K, vis = page / total, at = t0 + len * (1 - vis) * scroll / (total - page);
        dl->AddRectFilled(ImVec2(px0 + 4 * K, t0), ImVec2(px0 + 7 * K, t0 + len), C(menu::kLine, 0.5f), 2 * K);
        dl->AddRectFilled(ImVec2(px0 + 4 * K, at), ImVec2(px0 + 7 * K, at + len * vis), C(menu::kYellow), 2 * K);
    }
    if (!problem.empty())
        look::Text(dl, 21 * K, ImVec2(x + 4 * K, py1 + 14 * K), C(menu::kYellow), look::Fit(21 * K, problem, px1 - x - 8 * K).c_str());

    // The card beside the rows: where the HUD's pieces are, or the save state in the slot.
    const ImVec2 ca(px0 + gutter + w + 26 * K, py0 + 32 * K), cb(px1, py1);
    const float cp = 22 * K;
    if (tab == TabHud) DrawHudGrid(dl, ImVec2(ca.x + cp, Card(dl, ca, cb)), ImVec2(cb.x - cp, cb.y - cp));
    int chosen = 0;                     // (a picture was clicked: so many further than the one in use)
    if (pictures) chosen = DrawPictures(dl, rows, cur, onTabs, ImVec2(ca.x + cp, Card(dl, ca, cb)), ImVec2(cb.x - cp, cb.y - cp), click);
    if (tab == TabStates)
    {
        const SlotView& v = slots[SlotNow()];
        float cy = Card(dl, ca, cb);
        const float cw = cb.x - ca.x - 2 * cp;
        const std::string name = v.info.used ? v.info.when : tr("Empty");
        look::Text(dl, 28 * K, ImVec2(ca.x + cp, cy), C(menu::kWhite), look::Fit(28 * K, name, cw).c_str());
        cy += 40 * K;
        if (v.tex && v.info.thumbH)
        {
            const float aspect = (float)v.info.thumbW / v.info.thumbH;
            float iw = cw, ih = iw / aspect;
            if (ih > cb.y - cy - 90 * K) ih = cb.y - cy - 90 * K, iw = ih * aspect;
            const ImVec2 ia(ca.x + cp + (cw - iw) / 2, cy), ib(ia.x + iw, ia.y + ih);
            dl->AddImage((ImTextureID)(intptr_t)v.tex, ia, ib, ImVec2(0, 0), ImVec2(1, 1), C(0xFFFFFF));
            dl->AddRect(ia, ib, C(menu::kLine), 0, 0, std::max(1.0f, 1.3f * K));
            cy = ib.y + 14 * K;
        }
        if (v.info.used)
            for (std::string s : {tr(v.info.where), v.info.version})
                if (!s.empty())
                {
                    if (s[0] >= 'a' && s[0] <= 'z' && s != v.info.version) s[0] = (char)(s[0] - 'a' + 'A');
                    look::Text(dl, 21 * K, ImVec2(ca.x + cp, cy), C(menu::kWhite, 0.92f), look::Fit(21 * K, s, cw).c_str());
                    cy += 27 * K;
                }
    }
    shown = 1.0f;

    // What was chosen.
    if (!pressed && lit && !capturing && !entered && rows[(size_t)cur].enabled)
    {
        const Row& r = rows[(size_t)cur];
        if (nav[Accept]) pressed = &r;
        else if ((nav[Left] || nav[Right]) && r.step) pressed = &r, step = nav[Left] ? -1 : 1;
    }
    if (chosen) pressed = &rows[(size_t)cur], step = chosen;
    if (pressed)
    {
        if (step && pressed->step) pressed->step(step);
        else if (pressed->activate) pressed->activate();
        if (pressed->kind == Row::Switch || pressed->kind == Row::Choice) changedAt = now;
        if (tab == TabQuit && pressed->kind == Row::Button) sel[tab] = 1;
    }
    if (nav[Back] && !inGrid)
    {
        if (hotkeys::Capturing()) hotkeys::CaptureCancel();
        else if (controls::Capturing()) controls::CaptureCancel();
        else if (quitAsked) quitAsked = 0;
        else if (launcher) screen = Screen::Start;
        else requests.push_back({Act::Resume});
    }
}

// ---------------------------------------------------------------- the start screen

enum Item { ItemPlay, ItemTogether, ItemFiles, ItemMods, ItemHd, ItemUpdate, ItemDiscord, ItemCoffee, ItemSettings, ItemQuit, ItemInstall, ItemRom, ItemDeluxe, ItemWiiU, ItemWii, ItemWiiTextures, ItemPacks, ItemSave, ItemFolder, ItemBack, ItemGetMods, ItemAddMod, ItemAdd, ItemAddTextures, ItemSite, ItemOthers, ItemGameMod = 1000, ItemCharacter = 2000, ItemTextures = 3000, ItemStore = 4000, ItemRemove = 10000 };  // (the last ones: the first of them; ItemRemove and one of those: its cross)
const int kTogetherFirst = 20002;    // (TogetherHostOnline)
int item = ItemPlay;                // where the controller or the keyboard is
bool itemClicked = false;           // the mouse's button went down on it

// Whether it is pressed; hot: the mouse is over it, or the cursor on it.
bool Pressable(int id, ImVec2 a, ImVec2 b, bool& hot)
{
    const bool over = Over(a, b);
    if (over && ImGui::GetIO().MouseClicked[0]) item = id, itemClicked = true;
    hot = over || (cursor && item == id);
    if (over && itemClicked && item == id && ImGui::GetIO().MouseReleased[0]) return true;
    return item == id && nav[Accept];
}

void Ring(ImDrawList* dl, int id, ImVec2 a, ImVec2 b, float round)
{
    if (!cursor || item != id) return;
    const float g = 3 * S;
    dl->AddRect(ImVec2(a.x - g, a.y - g), ImVec2(b.x + g, b.y + g), C(start::kGold), round + g, 0, std::max(1.5f, 2 * S));
}

enum class Kind { Primary, Secondary, Ghost };

bool DrawButton(ImDrawList* dl, int id, const char* label, ImVec2 a, ImVec2 size, Kind kind, look::Icon icon, float px)
{
    const ImVec2 b(a.x + size.x, a.y + size.y);
    bool hot = false;
    const bool hit = Pressable(id, a, b, hot);
    const float round = std::min(10 * S, size.y / 2);
    int color = start::kText;
    if (kind == Kind::Primary) dl->AddRectFilled(a, b, C(hot ? start::kAccentHigh : start::kAccent), round), color = 0xFFFFFF;
    else if (kind == Kind::Secondary)
    {
        dl->AddRectFilled(a, b, C(hot ? start::kSurfaceHigh : start::kSurface), round);
        dl->AddRect(a, b, C(hot ? 0x545963 : start::kBorder), round, 0, std::max(1.0f, S));
    }
    else
    {
        if (hot) dl->AddRectFilled(a, b, C(start::kSurfaceHigh), round);
        else color = start::kTextDim;
    }
    Ring(dl, id, a, b, round);
    const ImVec2 z = look::Measure(look::SemiBold, px, label);
    const float iw = icon == look::None ? 0 : px * 1.05f, gap = icon == look::None ? 0 : px * 0.5f;
    const float x = (a.x + b.x - z.x - iw - gap) / 2, y = (a.y + b.y) / 2;
    look::DrawIcon(dl, icon, ImVec2(x + iw / 2, y), iw, C(color));
    look::Text(dl, look::SemiBold, px, ImVec2(x + iw + gap, y - z.y / 2), C(color), label);
    return hit;
}

// A round one with an icon; its name comes under it with the cursor.
bool DrawRound(ImDrawList* dl, int id, look::Icon icon, ImVec2 a, float size, const char* name, float right)
{
    const ImVec2 b(a.x + size, a.y + size), c(a.x + size / 2, a.y + size / 2);
    bool hot = false;
    const bool hit = Pressable(id, a, b, hot);
    dl->AddCircleFilled(c, size / 2, C(hot ? start::kSurfaceHigh : start::kSurface), 48);
    if (cursor && item == id) dl->AddCircle(c, size / 2 + 3 * S, C(start::kGold), 48, std::max(1.5f, 2 * S));
    look::DrawIcon(dl, icon, c, size * 0.46f, C(hot ? start::kText : start::kTextDim));
    if (hot)
    {
        const float px = 12.5f * S;
        const ImVec2 z = look::Measure(look::SemiBold, px, name);
        ImVec2 ta(c.x - z.x / 2 - 8 * S, b.y + 8 * S);
        const float w = z.x + 16 * S;
        ta.x = std::min(ta.x, right - 8 * S - w);
        const ImVec2 tb(ta.x + w, ta.y + z.y + 8 * S);
        dl->AddRectFilled(ta, tb, C(start::kSurfaceHigh), 6 * S);
        dl->AddRect(ta, tb, C(start::kBorder), 6 * S, 0, std::max(1.0f, S));
        look::Text(dl, look::SemiBold, px, ImVec2(ta.x + 8 * S, ta.y + 4 * S), C(start::kText), name);
    }
    return hit;
}

// How far something is.
void Bar(ImDrawList* dl, ImVec2 a, float w, float part)
{
    const float h = 5 * S;
    dl->AddRectFilled(a, ImVec2(a.x + w, a.y + h), C(start::kSurfaceHigh), h / 2);
    if (part > 0) dl->AddRectFilled(a, ImVec2(a.x + std::max(h, w * std::min(part, 1.0f)), a.y + h), C(start::kGold), h / 2);
}

const float kIconEdge = 0.098f;       // (free around the icon)

void DrawBrand(ImDrawList* dl)
{
    const float x = 28 * S, y = 21 * S, z = 30 * S, px = 17 * S;
    const float e = z * kIconEdge;
    dl->AddImage(look::ProgramIcon(), ImVec2(x + e, y + e), ImVec2(x + z - e, y + z - e));
    look::Text(dl, look::Bold, px, ImVec2(x + z + 10 * S, y + (z - px) / 2), C(start::kText), "Replumbed");
}

// ---------------------------------------------------------------- choosing a file or a folder

#ifdef __ANDROID__
const bool kAddsPacks = true;
#else
const bool kAddsPacks = false;
#endif

// Folder by folder, so that it works with a controller and over a game's full screen: for the DS's game (its .nds file), a character or the
// folder that Deluxe's, the Wii U's or the Wii game's files or its textures are in, which is marked where it is seen.
namespace fs = std::filesystem;

enum class Pick { Rom, Deluxe, WiiU, Wii, WiiTextures, Character, Mod, Save, Textures };
struct
{
    const char* title;
    hd::Finder files;                       // what is in the folder that is looked for
    Act use;
    Item item;                              // on the page with the files
} const kPicks[] = {{"New Super Mario Bros. (Nintendo DS)", nullptr, Act::UseRom, ItemRom}, {"New Super Mario Bros. U Deluxe", hd::GameFiles, Act::UseDeluxe, ItemDeluxe},
                    {"New Super Mario Bros. U (Wii U)", hd::WiiUFiles, Act::UseWiiU, ItemWiiU}, {"New Super Mario Bros. Wii", hd::WiiFiles, Act::UseWii, ItemWii},
                    {"New Super Mario Bros. Wii: HD textures", hd::WiiTextures, Act::UseWiiTextures, ItemWiiTextures},
                    {"Characters", nullptr, Act::AddFile, ItemAdd}, {"Levels and games", nullptr, Act::AddFile, ItemAddMod},
                    {"Save file", nullptr, Act::AddFile, ItemSave}, {"Texture packs", nullptr, Act::AddFile, ItemAddTextures}};

struct Browser
{
    struct Entry
    {
        std::string name;
        fs::path path;
        bool folder, good;                  // good: what is looked for
    };
    Pick what = Pick::Rom;
    Screen from = Screen::Start;
    fs::path at;                            // (empty: the drives and other places to start from)
    std::vector<Entry> entries;             // the first one leads up, if there is one
    int chosen = 0;
    float scroll = 0;
    double since = 0;
    bool canMake = false;                   // (characters from other files)
};
Browser browser;
std::string characterFrom, modFrom, saveFrom, texturesFrom;         // the file the last one was made from

std::string Lower(std::string s)
{
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

fs::path Home()
{
#ifdef _WIN32
    const wchar_t* home = _wgetenv(L"USERPROFILE");
#else
    const char* home = getenv("HOME");
#endif
    return home ? fs::path(home) : fs::path();
}

// The folder's list, with the cursor on what the last one was (going up) or at the top.
void Enter(const fs::path& to, const fs::path& on = {})
{
    std::error_code e;
    std::vector<Browser::Entry> list;
    const auto add = [&](const fs::path& p, std::string name) {
        if (fs::is_directory(p, e)) list.push_back({std::move(name), p, true, kPicks[(int)browser.what].files && !kPicks[(int)browser.what].files(p.u8string()).empty()});
    };
    browser.at = to;
    browser.scroll = 0;
    browser.chosen = 0;
    if (to.empty())
    {
        if (!Home().empty()) add(Home(), Home().filename().u8string());
#ifdef _WIN32
        const DWORD drives = GetLogicalDrives();
        for (int i = 0; i < 26; i++)
            if (drives >> i & 1) add(fs::path(std::string(1, (char)('A' + i)) + ":\\"), std::string(1, (char)('A' + i)) + ":");
#else
        for (const char* place : {"/run/media", "/media", "/mnt", "/Volumes"})      // (memory cards and other disks)
            for (const auto& d : fs::directory_iterator(place, fs::directory_options::skip_permission_denied, e))
            {
                if (d.path().filename() != Home().filename()) add(d.path(), d.path().filename().u8string());
                else                                                    // (.../the user's name/the disk)
                    for (const auto& p : fs::directory_iterator(d.path(), fs::directory_options::skip_permission_denied, e))
                        add(p.path(), p.path().filename().u8string());
            }
        add("/", "/");
#endif
        browser.entries = std::move(list);
        return;
    }
    for (const auto& d : fs::directory_iterator(to, fs::directory_options::skip_permission_denied, e))
    {
        const std::string name = d.path().filename().u8string();
        if (name.empty() || name[0] == '.' || name[0] == '$') continue;
#ifdef _WIN32
        if (const DWORD kind = GetFileAttributesW(d.path().c_str()); kind != INVALID_FILE_ATTRIBUTES && kind & FILE_ATTRIBUTE_HIDDEN) continue;
#endif
        if (d.is_directory(e)) add(d.path(), name);
        const std::string kind = Lower(d.path().extension().u8string());
        const auto wanted = [&] {
            switch (browser.what)
            {
            case Pick::Rom: return kind == ".nds";
            case Pick::Mod: return mods::IsMod(name);
            case Pick::Save: return mods::IsSave(name);
            case Pick::Character: return kind == ".nsmbcharacter" || added::IsArchive(name) || (browser.canMake && hd::IsCharacter(name));
            case Pick::Textures: return kind == ".nsmbhd" || added::IsArchive(name);
            case Pick::WiiU: return hd::IsWiiUFile(name);
            default: return false;
            }
        };
        if (wanted() && !d.is_directory(e))
            list.push_back({name, d.path(), false, true});
    }
    // (a disc's tracks: the file that names them is enough)
    const auto is = [](const Browser::Entry& n, const char* kind) { return !n.folder && Lower(n.path.extension().u8string()) == kind; };
    if (std::any_of(list.begin(), list.end(), [&](const Browser::Entry& n) { return is(n, ".cue"); }))
        list.erase(std::remove_if(list.begin(), list.end(), [&](const Browser::Entry& n) { return is(n, ".bin"); }), list.end());
    std::sort(list.begin(), list.end(), [](const Browser::Entry& a, const Browser::Entry& b) {
        return a.folder != b.folder ? a.folder : Lower(a.name) < Lower(b.name);
    });
    const fs::path up = to == to.root_path() ? fs::path() : to.parent_path();
    list.insert(list.begin(), {"..", up, true, false});
    browser.entries = std::move(list);
    for (size_t i = 1; i < browser.entries.size(); i++)
        if (browser.entries[i].path == on) browser.chosen = (int)i;
    if (on.empty() && browser.entries.size() > 1) browser.chosen = 1;
}

void Browse(const Model& m, Pick what)
{
#ifdef __ANDROID__
    if (const char* const game = what == Pick::Deluxe ? "deluxe" : what == Pick::WiiU ? "wiiu" : what == Pick::Wii ? "wii" : what == Pick::WiiTextures ? "wii_textures" : nullptr)
        requests.push_back({Act::PickGame, 0, game});
    else requests.push_back({Act::PickFiles, what == Pick::Rom ? 0 : 1, {}});
    return;
#endif
    browser.what = what;
    browser.from = screen;
    browser.since = Clock();
    screen = Screen::Browse;
    std::error_code e;
    browser.canMake = m.canMakeHd;
    const std::string& had = what == Pick::Character ? characterFrom : what == Pick::Textures ? texturesFrom : what == Pick::Mod ? modFrom : what == Pick::Save ? saveFrom : what == Pick::Rom ? m.romPath : what == Pick::Deluxe ? m.deluxe : what == Pick::WiiU ? m.wiiu : what == Pick::Wii ? m.wii : m.wiiTextures;
    std::string there = had;
    if (had.empty() && what == Pick::WiiTextures) there = hd::DolphinsTextures();
    if (there.empty() && kPicks[(int)what].files) there = hd::Nearby(m.programDir, kPicks[(int)what].files);
    fs::path on = fs::u8path(there);
    if (on.empty() || !fs::exists(on, e)) on.clear();
    Enter(on.empty() ? Home() : on.parent_path(), on);
}

void DrawBrowser(ImDrawList* dl, const Model& m, ImVec2 size)
{
    DrawBrand(dl);
    const float bz = 36 * S;
    const auto leave = [&] {
        screen = browser.from;
        item = browser.from != Screen::Start ? kPicks[(int)browser.what].item : browser.what == Pick::Rom ? ItemPlay : ItemHd;
    };
    item = ItemBack;
    const bool accept = nav[Accept];
    nav[Accept] = false;                    // (it is the list's)
    const bool had = cursor;
    cursor = false;
    const bool back = DrawRound(dl, ItemBack, look::Back, ImVec2(size.x - 28 * S - bz, 18 * S), bz, tr("Back"), size.x);
    cursor = had;
    if (back || nav[Back]) return leave();

    const float w = std::min(size.x - 112 * S, 820 * S), x = (size.x - w) / 2, top = 164 * S, row = 44 * S;
    look::Text(dl, look::Bold, 26 * S, ImVec2(x, 84 * S), C(start::kText), tr(kPicks[(int)browser.what].title));
    look::Text(dl, look::Regular, 13 * S, ImVec2(x, 124 * S), C(start::kTextDim),
               look::Fit(look::Regular, 13 * S, browser.at.empty() ? std::string() : browser.at.u8string(), w).c_str());
    const int count = (int)browser.entries.size(), fit = std::max(1, (int)((size.y - 40 * S - top) / row));
    int& chosen = browser.chosen;
    if (nav[Up]) chosen = std::max(0, chosen - 1);
    if (nav[Down]) chosen = std::min(count - 1, chosen + 1);
    if (nav[TabPrev]) chosen = std::max(0, chosen - fit);
    if (nav[TabNext]) chosen = std::min(count - 1, chosen + fit);
    const float most = (float)std::max(0, count - fit);
    const float wheel = ImGui::GetIO().MouseWheel;
    static float want = 0;
    if (wheel != 0 || drag != 0) want = std::clamp(want - wheel * 3 - drag / row, 0.0f, most);
    else if (cursor || browser.scroll == 0) want = std::clamp(want, (float)std::max(0, chosen - fit + 1), (float)chosen);
    want = std::clamp(want, 0.0f, most);
    browser.scroll += (want - browser.scroll) * (std::fabs(want - browser.scroll) > (float)fit ? 1.0f : Ease());
    if (std::fabs(want - browser.scroll) < 0.01f) browser.scroll = want;

    const ImVec2 a(x, top), b(x + w, top + fit * row);
    dl->AddRectFilled(a, b, C(start::kSurface), 10 * S);
    dl->AddRect(a, b, C(start::kBorder), 10 * S, 0, std::max(1.0f, S));
    dl->PushClipRect(ImVec2(a.x - 8 * S, a.y), ImVec2(b.x + 8 * S, b.y), true);
    int picked = accept ? chosen : -1;
    for (int i = std::max(0, (int)browser.scroll - 1); i < std::min(count, (int)browser.scroll + fit + 2); i++)
    {
        const Browser::Entry& n = browser.entries[i];
        const ImVec2 p(x + 6 * S, top + (i - browser.scroll) * row + 3 * S), q(x + w - 6 * S, p.y + row - 6 * S);
        const bool over = Over(p, q) && Over(a, b), on = over || (cursor && i == chosen);
        if (over && ImGui::GetIO().MouseClicked[0]) picked = chosen = i;
        if (on) dl->AddRectFilled(p, q, C(start::kSurfaceHigh), 7 * S);
        if (cursor && i == chosen) dl->AddRect(p, q, C(start::kGold), 7 * S, 0, std::max(1.5f, 2 * S));
        const float iz = 20 * S, cy = (p.y + q.y) / 2, px = 15 * S;
        look::DrawIcon(dl, i == 0 && n.name == ".." ? look::Back : n.folder && !n.good ? look::Folder : look::Box, ImVec2(p.x + 14 * S + iz / 2, cy), iz,
                       C(n.good ? start::kGold : start::kTextDim));
        look::Text(dl, n.good ? look::SemiBold : look::Regular, px, ImVec2(p.x + 28 * S + iz, cy - px * 0.6f), C(on || n.good ? start::kText : start::kTextDim),
                   look::Fit(n.good ? look::SemiBold : look::Regular, px, n.name, w - 90 * S - iz).c_str());
    }
    dl->PopClipRect();
    if (most > 0)
    {
        const float h = b.y - a.y - 16 * S, t = std::max(24 * S, h * fit / count), y = a.y + 8 * S + (h - t) * (browser.scroll / most);
        dl->AddRectFilled(ImVec2(b.x + 7 * S, y), ImVec2(b.x + 11 * S, y + t), C(start::kBorder), 2 * S);
    }
    if (nav[Left] && !browser.at.empty()) picked = 0;
    if (picked < 0 || picked >= count) return;
    const Browser::Entry n = browser.entries[picked];
    if (n.good)
    {
        requests.push_back({kPicks[(int)browser.what].use, 0, n.path.u8string()});
        if (browser.what == Pick::Character) characterFrom = n.path.u8string();
        if (browser.what == Pick::Mod) modFrom = n.path.u8string();
        if (browser.what == Pick::Textures) texturesFrom = n.path.u8string();
        if (browser.what == Pick::Save) saveFrom = n.path.u8string();
        leave();
    }
    else want = 0, Enter(n.path, picked == 0 && n.name == ".." ? browser.at : fs::path());
}

void DrawStart(ImDrawList* dl, const Model& m, ImVec2 size)
{
    const bool game = !m.romPath.empty() && m.romProblem.empty();
    // The HD graphics: a way to them until there are some.
    const bool offerHd = game && m.canMakeHd && m.elementPacks.empty() && m.hdProgress < 0 && m.bringProgress < 0;
    const bool newer = m.update.state != update::State::None;
    if ((item == ItemHd && !offerHd) || ((item == ItemMods || item == ItemTogether) && !game) || (item == ItemUpdate && !newer)) item = ItemPlay;
    // Where each direction leads.
    static const struct { int from; Nav way; int to; } kWays[] = {
        {ItemPlay, Up, ItemSettings}, {ItemPlay, Down, ItemTogether}, {ItemPlay, Down, ItemFiles}, {ItemFiles, Up, ItemPlay},
        {ItemTogether, Up, ItemPlay}, {ItemTogether, Right, ItemFiles}, {ItemFiles, Left, ItemTogether},
        {ItemCoffee, Right, ItemSettings}, {ItemSettings, Left, ItemCoffee}, {ItemSettings, Right, ItemQuit}, {ItemQuit, Left, ItemSettings},
        {ItemCoffee, Left, ItemDiscord}, {ItemDiscord, Right, ItemCoffee}, {ItemDiscord, Left, ItemUpdate}, {ItemUpdate, Right, ItemDiscord}, {ItemDiscord, Down, ItemPlay},
        {ItemUpdate, Down, ItemPlay}, {ItemCoffee, Down, ItemPlay}, {ItemSettings, Down, ItemPlay}, {ItemQuit, Down, ItemPlay},
        {ItemFiles, Right, ItemMods}, {ItemMods, Left, ItemFiles}, {ItemMods, Up, ItemPlay}, {ItemMods, Right, ItemHd}, {ItemHd, Left, ItemMods}, {ItemHd, Up, ItemPlay}};
    if (item > ItemQuit) item = ItemPlay;
    for (const auto& w : kWays)
        if (item == w.from && nav[w.way] && (w.to != ItemHd || offerHd) && ((w.to != ItemMods && w.to != ItemTogether) || game) && (w.to != ItemUpdate || newer)) { item = w.to; break; }

    const float hero = 168 * S, title = 30 * S, sub = 15 * S, bw = 240 * S, bh = 52 * S;
    const float total = hero + 30 * S + title * 1.25f + 10 * S + sub + 30 * S + bh + 14 * S + 30 * S;
    const float top = 70 * S, bottom = size.y - 44 * S, cx = size.x / 2;
    float y = top + std::max(0.0f, (bottom - top - total) / 2);
    const float glow = hero * 1.7f;
    dl->AddImage(look::Glow(), ImVec2(cx - glow, y + hero / 2 - glow), ImVec2(cx + glow, y + hero / 2 + glow));
    DrawBrand(dl);
    const float e = hero * kIconEdge;
    const ImVec2 ia(std::floor(cx - hero / 2 + e), std::floor(y + e));
    dl->AddImage(look::ProgramIcon(), ia, ImVec2(ia.x + hero - 2 * e, ia.y + hero - 2 * e));
    y += hero + 30 * S;
    look::TextCentered(dl, look::Bold, title, cx, y, C(start::kText), tr("New Super Mario Bros."));
    y += title * 1.25f + 10 * S;
    const std::string mod = Get("game.mod");
    if (game && std::find(m.mods.begin(), m.mods.end(), mod) != m.mods.end())
        look::TextCentered(dl, look::SemiBold, sub, cx, y, C(start::kGold), look::Fit(look::SemiBold, sub, std::string(tr("Mod")) + ": " + mod, size.x - 80 * S).c_str());
    else
    {
        const auto* edition = cartridge::Identify(m.romSha1);
        const std::string detail = !game || !edition ? "Choose your Nintendo DS .nds file." :
                                   tr.Region("Running from your own copy (Nintendo DS, {region}).", *edition);
        look::TextCentered(dl, look::Regular, sub, cx, y, C(start::kTextDim), detail.c_str());
    }
    y += sub + 30 * S;
    if (DrawButton(dl, ItemPlay, game ? tr("Play") : "Choose the game", ImVec2(cx - bw / 2, y), ImVec2(bw, bh), Kind::Primary, game ? look::Play : look::Folder, 17 * S))
    {
        if (game) requests.push_back({Act::Play});
        else return Browse(m, Pick::Rom);
    }
    y += bh + 12 * S;
    struct Way { Item item; const char* name; look::Icon icon; bool there; };
    const Way ways[] = {{ItemTogether, tr("Play together"), look::People, game}, {ItemFiles, tr("Game files"), look::Folder, true}, {ItemMods, tr("Mods"), look::Star, game}, {ItemHd, tr("HD graphics"), look::Box, offerHd}};
    const auto wide = [&](const Way& w) { return look::Measure(look::SemiBold, 13.5f * S, w.name).x + 48 * S; };
    float x = cx + 6 * S;
    for (const Way& w : ways)
        if (w.there) x -= (wide(w) + 12 * S) / 2;
    for (const Way& w : ways)
    {
        if (!w.there) continue;
        if (DrawButton(dl, w.item, w.name, ImVec2(x, y), ImVec2(wide(w), 30 * S), Kind::Ghost, w.icon, 13.5f * S))
        {
            // (Android's picker says nothing of what is wanted: the page with the games does)
            if (w.item == ItemHd && !kAddsPacks) return Browse(m, Pick::Deluxe);
            screen = w.item == ItemMods ? Screen::Mods : w.item == ItemTogether ? Screen::Together : Screen::Files;
            item = w.item == ItemTogether ? (int)kTogetherFirst : w.item == ItemMods ? ItemAddMod : w.item == ItemHd ? ItemDeluxe : ItemRom;
            return;
        }
        x += wide(w) + 12 * S;
    }
    const float share = m.bringProgress >= 0 ? m.bringProgress : m.hdProgress;
    if (share >= 0)
    {
        y += 30 * S + 14 * S;
        const std::string text = tr(m.bringProgress >= 0 ? "Copying the game's files: " : "HD graphics: ") + std::to_string((int)(share * 100)) + "%";
        look::TextCentered(dl, look::Regular, 13 * S, cx, y, C(start::kTextDim), text.c_str());
        Bar(dl, ImVec2(cx - bw / 2, y + 22 * S), bw, share);
    }

    const float bz = 36 * S, by = 18 * S;
    float bx = size.x - 28 * S - bz;
    if (DrawRound(dl, ItemQuit, look::Close, ImVec2(bx, by), bz, tr("Quit"), size.x)) requests.push_back({Act::Quit});
    bx -= bz + 10 * S;
    if (DrawRound(dl, ItemSettings, look::Gear, ImVec2(bx, by), bz, tr("Settings"), size.x))
    {
        screen = Screen::Settings;
        onTabs = true;
        plateThere = false;
        pageSince = Clock();
    }
    bx -= bz + 10 * S;
    if (DrawRound(dl, ItemCoffee, look::Heart, ImVec2(bx, by), bz, "Buy Me a Coffee", size.x)) SDL_OpenURL(kSupportUrl);
    bx -= bz + 10 * S;
    if (DrawRound(dl, ItemDiscord, look::Discord, ImVec2(bx, by), bz, "Discord", size.x)) SDL_OpenURL(discord::kInvite);
    if (newer)
    {
        const std::string name = tr("Update to ") + m.update.version;
        const float uw = look::Measure(look::SemiBold, 14 * S, name.c_str()).x + 52 * S;
        if (DrawButton(dl, ItemUpdate, name.c_str(), ImVec2(bx - 14 * S - uw, by), ImVec2(uw, bz), Kind::Secondary, look::Download, 14 * S)) ShowUpdate();
    }
    const std::string version = "Replumbed " + m.version;
    look::Text(dl, look::Regular, 12.5f * S, ImVec2(size.x - 28 * S - look::Measure(look::Regular, 12.5f * S, version.c_str()).x, size.y - 24 * S - 12.5f * S),
               C(start::kTextFaint), version.c_str());
}

void DrawFiles(ImDrawList* dl, const Model& m, ImVec2 size)
{
    if (item < ItemRom) item = ItemRom;
    const bool game = !m.romPath.empty() && m.romProblem.empty();
    // (from the button to go back at the top down the list)
    const auto next = [&](int i, bool down) {
        do i = down ? (i == ItemBack ? ItemRom : std::min(i + 1, (int)ItemFolder)) : i == ItemBack || i == ItemRom ? ItemBack : i - 1;
        while ((!m.canMakeHd && (i == ItemDeluxe || i == ItemWiiU || i == ItemWii || i == ItemWiiTextures)) || (i == ItemPacks && !kAddsPacks) || (i == ItemSave && !game));
        return i;
    };
    if (nav[Down]) item = next(item, true);
    if (nav[Up]) item = next(item, false);
    DrawBrand(dl);
    const float bz = 36 * S;
    if (DrawRound(dl, ItemBack, look::Back, ImVec2(size.x - 28 * S - bz, 18 * S), bz, tr("Back"), size.x) || nav[Back])
    {
        screen = Screen::Start;
        item = ItemFiles;
        return;
    }
    const float w = std::min(size.x - 112 * S, 820 * S), x = (size.x - w) / 2;
    float y = 92 * S;
    look::Text(dl, look::Bold, 26 * S, ImVec2(x, y), C(start::kText), tr("Your game files"));
    y += 54 * S;
    // (all of them are on the page: they are lower where it has less room, on a small screen)
    const int cards = 2 + (m.canMakeHd ? 4 : 0) + (kAddsPacks ? 1 : 0) + (game ? 1 : 0);
    const float step = std::clamp((size.y - y - 14 * S) / (float)cards, 46 * S, 78 * S), h = step - std::min(10 * S, step * 0.13f);
    const auto card = [&](int id, look::Icon icon, const char* name, const std::string& line, bool good, const char* button) {
        const float cw = 120 * S, ch = std::min(38 * S, h - 8 * S), iz = 24 * S, tx = x + 20 * S + iz + 16 * S, mid = y + h / 2;
        const ImVec2 a(x, y), b(x + w, y + h);
        dl->AddRectFilled(a, b, C(start::kSurface), 10 * S);
        dl->AddRect(a, b, C(start::kBorder), 10 * S, 0, std::max(1.0f, S));
        look::DrawIcon(dl, icon, ImVec2(x + 20 * S + iz / 2, y + h / 2), iz, C(start::kTextDim));
        look::Text(dl, look::SemiBold, 15 * S, ImVec2(tx, mid - 20 * S), C(start::kText), name);
        float lx = tx, lw = b.x - 20 * S - cw - 16 * S - tx;
        if (good)
        {
            look::DrawIcon(dl, look::Check, ImVec2(lx + 7 * S, mid + 10 * S), 15 * S, C(start::kGood));
            lx += 20 * S;
            lw -= 20 * S;
        }
        look::Text(dl, look::Regular, 13 * S, ImVec2(lx, mid + 2 * S), C(good ? start::kText : start::kTextDim), look::Fit(look::Regular, 13 * S, line, lw).c_str());
        y += step;
        return DrawButton(dl, id, button, ImVec2(b.x - 20 * S - cw, a.y + (h - ch) / 2), ImVec2(cw, ch), Kind::Secondary, look::None, 15 * S);
    };
    // (below the line; on a low card, on a phone, beside it)
    const auto bar = [&](float at, float share) {
        const float left = h >= 56 * S ? 60 * S : 300 * S;
        Bar(dl, ImVec2(x + left, h >= 56 * S ? at + h - 11 * S : at + h / 2 + 8 * S), w - left - 156 * S, share);
    };
    const auto* edition = cartridge::Identify(m.romSha1);
    const std::string label = !game || !edition ? tr("New Super Mario Bros. (Nintendo DS)") :
                              tr.Region("New Super Mario Bros. ({region})", *edition);
    if (card(ItemRom, look::Box, label.c_str(), game ? m.romPath : m.romProblem, game, game ? tr("Change") : tr("Choose")))
        return Browse(m, Pick::Rom);
    if (m.canMakeHd)
    {
        // (how far the packs are is on the first one's card)
        const bool making = m.hdProgress >= 0, brings = m.bringProgress >= 0;
        const std::tuple<int, Pick, const char*, const std::string*, const char*> games[] = {
            {ItemDeluxe, Pick::Deluxe, tr("New Super Mario Bros. U Deluxe (optional)"), &m.deluxe, hd::kDeluxeName},
            {ItemWiiU, Pick::WiiU, tr("New Super Mario Bros. U, Wii U (optional)"), &m.wiiu, hd::kWiiUName},
            {ItemWii, Pick::Wii, tr("New Super Mario Bros. Wii (optional)"), &m.wii, hd::kWiiName}};
        bool first = true;
        for (const auto& [id, pick, title, folder, pack] : games)
        {
            const bool made = std::find(m.elementPacks.begin(), m.elementPacks.end(), pack) != m.elementPacks.end();
            const bool shows = first && !folder->empty(), makes = shows && making, fails = shows && !m.hdProblem.empty();
            const float at = y;
            if (shows) first = false;
            const bool hit = card(id, look::Box, title, makes ? tr("HD graphics: ") + std::to_string((int)(m.hdProgress * 100)) + "%" : fails ? tr(m.hdProblem) : made && kAddsPacks ? tr("HD graphics: ready.")
                                  : !folder->empty() ? *folder : made ? tr("HD graphics: ready.") : tr("Not chosen yet."), made && !makes && !fails, makes ? tr("Stop") : folder->empty() ? tr("Choose") : tr("Change"));
            if (makes) bar(at, m.hdProgress);
            if (hit && !makes && brings) continue;
            if (hit && !makes) return Browse(m, pick);
            if (hit) requests.push_back({Act::StopHd});
        }
        if (card(ItemWiiTextures, look::Box, tr("New Super Mario Bros. Wii: HD textures (optional)"), m.wiiTextures.empty() ? tr("Not chosen yet.") : m.wiiTextures, !m.wiiTextures.empty(),
                 m.wiiTextures.empty() ? tr("Choose") : tr("Change")) && !brings)
            return Browse(m, Pick::WiiTextures);
    }
#ifdef __ANDROID__
    {
        // (the packs that are here, and those that were made on a PC or a Mac)
        const bool brings = m.bringProgress >= 0, adds = m.addProgress >= 0;
        const float at = y, share = brings ? m.bringProgress : m.addProgress;
        std::string there;
        for (const auto& [name, packs] : {std::pair{tr("Textures"), &m.texturePacks}, {tr("Blocks and HUD"), &m.elementPacks}, {tr("Enemies"), &m.modelPacks}, {tr("Backgrounds"), &m.scenePacks}, {tr("Music and sound effects"), &m.soundPacks}})
            if (!packs->empty()) there += (there.empty() ? "" : ", ") + std::string(name);
        const std::string line = share >= 0 ? tr(brings ? "Copying the game's files: " : "Adding: ") + std::to_string((int)(share * 100)) + "%" : there.empty() ? tr("None yet.") : there;
        const bool hit = card(ItemPacks, look::Box, tr("HD graphics (packs)"), line, !there.empty() && share < 0, brings ? tr("Stop") : tr("Add"));
        if (share >= 0) bar(at, share);
        if (hit && brings) requests.push_back({Act::StopHd});
        else if (hit && !adds) return Browse(m, Pick::Textures);
    }
#endif
    if (game && card(ItemSave, look::Box, tr("Save file"), m.saveFile.empty() ? tr("None yet.") : m.saveFile, !m.saveFile.empty(), tr("Import"))) return Browse(m, Pick::Save);
    if (card(ItemFolder, look::Folder, tr("Saves, settings and logs"), m.userDir, false, tr("Open"))) requests.push_back({Act::OpenUserFolder});
}

// The newer version: what is new in it, and the button for it; then how far it is.
void DrawUpdate(ImDrawList* dl, const Model& m, ImVec2 size)
{
    using update::State;
    const update::View& u = m.update;
    const bool loading = u.state == State::Loading, installing = u.state == State::Installing || u.state == State::Installed;
    if (u.state == State::None) { screen = Screen::Start; return; }
    if (nav[Up]) item = ItemBack;
    if (nav[Down] || (item != ItemBack && item != ItemInstall) || installing) item = ItemInstall;
    DrawBrand(dl);
    const float bz = 36 * S;
    if (!installing && (DrawRound(dl, ItemBack, look::Back, ImVec2(size.x - 28 * S - bz, 18 * S), bz, tr("Back"), size.x) || nav[Back]))
    {
        if (loading) requests.push_back({Act::StopUpdate});
        screen = Screen::Start;
        item = ItemUpdate;
        return;
    }
    const float w = std::min(size.x - 112 * S, 820 * S), x = (size.x - w) / 2, bw = 200 * S, bh = 48 * S, row = 30 * S;
    look::Text(dl, look::Bold, 26 * S, ImVec2(x, 92 * S), C(start::kText), ("Replumbed " + u.version).c_str());
    float y = 146 * S;
    const int fit = std::max(0, (int)((size.y - 130 * S - y) / row)), count = std::min((int)u.news.size(), fit);
    if (count)
    {
        const ImVec2 a(x, y), b(x + w, y + (float)count * row + 24 * S);
        dl->AddRectFilled(a, b, C(start::kSurface), 10 * S);
        dl->AddRect(a, b, C(start::kBorder), 10 * S, 0, std::max(1.0f, S));
        for (int i = 0; i < count; i++)
        {
            const float cy = y + 12 * S + ((float)i + 0.5f) * row;
            dl->AddCircleFilled(ImVec2(x + 25 * S, cy), 3 * S, C(start::kGold), 16);
            look::Text(dl, look::Regular, 15 * S, ImVec2(x + 40 * S, cy - 9 * S), C(start::kText), look::Fit(look::Regular, 15 * S, u.news[(size_t)i], w - 60 * S).c_str());
        }
        y = b.y;
    }
    y += 24 * S;
    if (!installing && DrawButton(dl, ItemInstall, loading ? tr("Stop") : u.state == State::Failed ? tr("Try again") : tr("Update"), ImVec2(x, y), ImVec2(bw, bh),
                                  loading ? Kind::Secondary : Kind::Primary, loading ? look::None : look::Download, 16 * S))
        requests.push_back({loading ? Act::StopUpdate : Act::Update});
    const float tx = installing ? x : x + bw + 24 * S;
    if (loading || installing)
    {
        const std::string text = installing ? tr("Installing...") : std::to_string((int)(u.progress * 100)) + "%";
        look::Text(dl, look::SemiBold, 14 * S, ImVec2(tx, y + 8 * S), C(start::kText), text.c_str());
        Bar(dl, ImVec2(tx, y + 33 * S), x + w - tx, installing ? 1.0f : u.progress);
    }
    else if (u.state == State::Failed)
        look::Text(dl, look::Regular, 15 * S, ImVec2(tx, y + 15 * S), C(start::kBad), look::Fit(look::Regular, 15 * S, tr(u.problem), x + w - tx).c_str());
}

// What is added to the game: patches of it (mods.h), one of which is played at a time, characters that play in Mario's place, and packs of
// larger textures.
void DrawMods(ImDrawList* dl, const Model& m, ImVec2 size)
{
    struct Part { const char* name; int add, first; const std::vector<std::string>& names; const char* key; const char* on; const char* off; Pick pick; };
    const Part parts[] = {{"Levels and games", ItemAddMod, ItemGameMod, m.mods, "game.mod", "Playing", "Play", Pick::Mod},
                          {"Characters", ItemAdd, ItemCharacter, m.characters, "game.player", "Playing", "Play as", Pick::Character},
                          {"Texture packs", ItemAddTextures, ItemTextures, m.texturePacks, "display.textures", "In use", "Use", Pick::Textures}};
    // (from the button to go back at the top down the page)
    std::vector<int> order = {ItemBack, ItemGetMods};
    for (const Part& p : parts)
    {
        order.push_back(p.add);
        for (size_t i = 0; i < p.names.size(); i++) order.push_back(p.first + (int)i);
    }
    // (a cross takes one off: then it asks, in the button's place)
    static int asks = 0;
    const int was = item;
    auto at = std::find(order.begin(), order.end(), item >= ItemRemove ? item - ItemRemove : item);
    if (at == order.end()) at = order.begin() + 2, item = *at;
    if (nav[Down] && at + 1 != order.end()) item = *++at;
    if (nav[Up] && at != order.begin()) item = *--at;
    if (nav[Left] && *at >= ItemGameMod) item = *at + ItemRemove;
    if (nav[Right]) item = *at;
    const int row_ = *at;                   // where the cursor is, on the cross too
    if (item != was && asks && row_ != asks) asks = 0;
    DrawBrand(dl);
    const float bz = 36 * S;
    if (DrawRound(dl, ItemBack, look::Back, ImVec2(size.x - 28 * S - bz, 18 * S), bz, tr("Back"), size.x) || nav[Back])
    {
        screen = Screen::Start;
        item = ItemMods;
        asks = 0;
        return;
    }
    const float w = std::min(size.x - 112 * S, 820 * S), x = (size.x - w) / 2, cw = 120 * S, ch = 38 * S;
    look::Text(dl, look::Bold, 26 * S, ImVec2(x, 84 * S), C(start::kText), tr("Mods"));
    const float gw = 170 * S;
    if (DrawButton(dl, ItemGetMods, tr("Get mods"), ImVec2(x + w - 20 * S - gw, 80 * S), ImVec2(gw, ch), Kind::Secondary, look::Download, 15 * S))
    {
        requests.push_back({Act::LookForMods});
        screen = Screen::Store;
        item = ItemStore;
        asks = 0;
        return;
    }

    const float top = 132 * S, below = size.y - 24 * S, head = 54 * S, row = 62 * S, gap = 22 * S;
    const auto high = [&](const Part& p) { return head + (float)std::max<size_t>(1, p.names.size()) * row + gap; };
    float all = 6 * S - gap;
    for (const Part& p : parts) all += high(p);
    const float most = std::max(0.0f, all - (below - top)), wheel = ImGui::GetIO().MouseWheel;
    static float scroll = 0, want = 0;
    if (wheel != 0 || drag != 0) want -= wheel * row + drag;
    else if (cursor && item != ItemBack && item != ItemGetMods)
    {
        // (where the cursor is stays in sight)
        float y = 0;
        for (const Part& p : parts)
        {
            if (row_ == p.add) want = std::clamp(want, y + head + row - (below - top), y);
            if (row_ >= p.first && row_ < p.first + (int)p.names.size())
                want = std::clamp(want, y + head + (float)(row_ - p.first + 1) * row + 6 * S - (below - top), y + head + (float)(row_ - p.first) * row - 6 * S);
            y += high(p);
        }
    }
    want = std::clamp(want, 0.0f, most);
    scroll += (want - scroll) * Ease();
    if (std::fabs(want - scroll) < 0.5f) scroll = want;

    dl->PushClipRect(ImVec2(x - 8 * S, top), ImVec2(x + w + 8 * S, below), true);
    // (what is scrolled away is not pressed)
    const auto button = [&](int id, const char* name, ImVec2 p) {
        const bool seen = p.y + ch / 2 > top && p.y + ch / 2 < below;
        return seen && DrawButton(dl, id, name, p, ImVec2(cw, ch), Kind::Secondary, look::None, 15 * S);
    };
    float y = top - scroll;
    for (const Part& p : parts)
    {
        const bool adds = m.adds || (p.pick == Pick::Character && m.makesCharacter), textures = p.pick == Pick::Textures;
        look::Text(dl, look::SemiBold, 17 * S, ImVec2(x, y + 15 * S), C(start::kText), tr(p.name));
        const bool add = button(p.add, adds ? tr("Adding...") : tr("Add"), ImVec2(x + w - 20 * S - cw, y + 6 * S));
        y += head;
        const int count = (int)p.names.size();
        const ImVec2 a(x, y), b(x + w, y + (float)std::max(1, count) * row);
        dl->AddRectFilled(a, b, C(start::kSurface), 10 * S);
        dl->AddRect(a, b, C(start::kBorder), 10 * S, 0, std::max(1.0f, S));
        if (!count) look::Text(dl, look::Regular, 15 * S, ImVec2(x + 20 * S, y + row / 2 - 9 * S), C(start::kTextDim), tr("None yet"));
        // (of the textures the first are in use until others are chosen)
        const std::string want = Get(p.key, textures ? "auto" : ""), plays = textures && want == "auto" && count ? p.names[0] : want;
        for (int i = 0; i < count; i++, y += row)
        {
            if (y + row < top || y > below) continue;
            const std::string& name = p.names[(size_t)i];
            const float iz = 24 * S;
            const bool on = plays == name;
            if (i) dl->AddLine(ImVec2(x + 20 * S, y), ImVec2(b.x - 20 * S, y), C(start::kBorder), std::max(1.0f, S));
            look::DrawIcon(dl, on ? look::Check : look::Star, ImVec2(x + 20 * S + iz / 2, y + row / 2), iz * (on ? 0.8f : 1), C(on ? start::kGood : start::kTextDim));
            look::Text(dl, look::SemiBold, 16 * S, ImVec2(x + 36 * S + iz, y + row / 2 - 10 * S), C(start::kText), look::Fit(look::SemiBold, 16 * S, name, w - 146 * S - iz - cw).c_str());
            const ImVec2 to(b.x - 20 * S - cw, y + (row - ch) / 2);
            const bool sure = asks == p.first + i, seen = to.y + ch / 2 > top && to.y + ch / 2 < below;
            const float cz = 30 * S;
            if (seen && DrawRound(dl, p.first + i + ItemRemove, look::Close, ImVec2(to.x - 12 * S - cz, y + (row - cz) / 2), cz, tr(sure ? "Keep" : "Remove"), size.x)) asks = sure ? 0 : p.first + i;
            else if (sure)
            {
                if (!seen || !DrawButton(dl, p.first + i, tr("Remove"), to, ImVec2(cw, ch), Kind::Primary, look::None, 15 * S)) continue;
                asks = 0;
                requests.push_back({Act::RemoveMod, 0, std::string(p.first == ItemGameMod ? "mods/" : textures ? "textures/" : "characters/") + name});
            }
            else if (button(p.first + i, tr(on ? p.on : p.off), to)) p.pick == Pick::Character ? PlayAs(on ? "" : name) : Set(p.key, !on ? name : textures ? "off" : "", textures ? "auto" : "");
        }
        y = b.y + gap;
        if (add && !adds)
        {
            dl->PopClipRect();
            return Browse(m, p.pick);
        }
    }
    dl->PopClipRect();
    if (most > 0)
    {
        const float h = below - top - 8 * S, t = std::max(24 * S, h * (below - top) / all), from = top + 4 * S + (h - t) * (scroll / most);
        dl->AddRectFilled(ImVec2(x + w + 12 * S, from), ImVec2(x + w + 16 * S, from + t), C(start::kBorder), 2 * S);
    }
}

// The mods on the project's own site (store.h), as it shows them: each is loaded, added and taken off again with one button.
void DrawStore(ImDrawList* dl, const Model& m, ImVec2 size)
{
    using store::State;
    constexpr int kAcross = 3;
    const std::vector<store::Mod>& mods = m.store.mods;
    const int count = (int)mods.size();
    // (the two buttons at the top are beside each other; below them the cards, or the button to try again)
    const int last = ItemStore + std::max(count, 1) - 1;
    if (item != ItemBack && item != ItemSite && item != ItemOthers) item = std::clamp(item, (int)ItemStore, last);
    const int n_ = item - ItemStore;
    if (nav[Down]) item = item == ItemBack ? ItemSite : n_ < 0 ? (int)ItemStore : n_ / kAcross < (last - ItemStore) / kAcross ? std::min(item + kAcross, last) : item;
    else if (nav[Up]) item = n_ >= kAcross ? item - kAcross : n_ >= 0 ? ItemSite : ItemBack;
    else if (nav[Right] && item == ItemOthers) item = ItemSite;
    else if (nav[Left] && item == ItemSite) item = ItemOthers;
    else if (nav[Right] && n_ >= 0 && n_ % kAcross < kAcross - 1) item = std::min(item + 1, last);
    else if (nav[Left] && n_ >= 0 && n_ % kAcross) item--;
    DrawBrand(dl);
    const float bz = 36 * S;
    if (DrawRound(dl, ItemBack, look::Back, ImVec2(size.x - 28 * S - bz, 18 * S), bz, tr("Back"), size.x) || nav[Back])
    {
        screen = Screen::Mods;
        item = ItemGetMods;
        return;
    }
    const float w = std::min(size.x - 112 * S, 1040 * S), x = (size.x - w) / 2, ch = 38 * S, gw = 130 * S, gap = 20 * S, pad = 16 * S;
    look::Text(dl, look::Bold, 26 * S, ImVec2(x, 84 * S), C(start::kText), tr("Get mods"));
    if (DrawButton(dl, ItemOthers, "GameBanana", ImVec2(x + w - 2 * gw - 10 * S, 80 * S), ImVec2(gw, ch), Kind::Secondary, look::None, 15 * S)) requests.push_back({Act::GetMods, 0, kModsUrl});
    if (DrawButton(dl, ItemSite, tr("Website"), ImVec2(x + w - gw, 80 * S), ImVec2(gw, ch), Kind::Secondary, look::None, 15 * S)) requests.push_back({Act::GetMods, 0, store::kSite});

    const float top = 140 * S, below = size.y - 24 * S, cw = (w - gap * (kAcross - 1)) / kAcross, ph = std::floor(cw * 9 / 16), high = ph + 190 * S, row = high + gap;
    if (!count)
    {
        const std::string text = m.store.looking ? tr("Loading...") : m.store.problem.empty() ? tr("None yet") : tr(m.store.problem);
        look::Text(dl, look::Regular, 16 * S, ImVec2(x, top + 12 * S), C(m.store.problem.empty() ? start::kTextDim : start::kText), text.c_str());
        if (!m.store.looking && !m.store.problem.empty() && DrawButton(dl, ItemStore, tr("Try again"), ImVec2(x, top + 48 * S), ImVec2(160 * S, ch), Kind::Secondary, look::None, 15 * S))
            requests.push_back({Act::LookForMods});
        return;
    }
    const float all = (float)((count + kAcross - 1) / kAcross) * row - gap, most = std::max(0.0f, all - (below - top)), wheel = ImGui::GetIO().MouseWheel;
    static float scroll = 0, want = 0;
    if (wheel != 0 || drag != 0) want -= wheel * 90 * S + drag;
    else if (cursor && item >= ItemStore)
    {
        const float y = (float)((item - ItemStore) / kAcross) * row;
        want = std::clamp(want, y + high - (below - top), std::max(y, y + high - (below - top)));
    }
    want = std::clamp(want, 0.0f, most);
    scroll += (want - scroll) * Ease();
    if (std::fabs(want - scroll) < 0.5f) scroll = want;

    dl->PushClipRect(ImVec2(x - 8 * S, top - 4 * S), ImVec2(x + w + 8 * S, below), true);
    for (int i = 0; i < count; i++)
    {
        const store::Mod& n = mods[(size_t)i];
        const ImVec2 a(x + (float)(i % kAcross) * (cw + gap), top - scroll + (float)(i / kAcross) * row), b(a.x + cw, a.y + high);
        if (b.y < top || a.y > below) continue;
        dl->AddRectFilled(a, b, C(start::kSurface), 12 * S);
        const ImVec2 pb(b.x, a.y + ph);
        if (const ImTextureID picture = StorePicture(n)) dl->AddImageRounded(picture, a, pb, ImVec2(0, 0), ImVec2(1, 1), C(0xFFFFFF), 12 * S, ImDrawFlags_RoundCornersTop);
        else dl->AddRectFilled(a, pb, C(start::kSurfaceHigh), 12 * S, ImDrawFlags_RoundCornersTop);
        dl->AddRect(a, b, C(start::kBorder), 12 * S, 0, std::max(1.0f, S));
        const bool loads = n.state == State::Loading, adds = n.state == State::Installing, here = n.state == State::Installed || n.state == State::Old;
        const float tx = a.x + pad, tw = cw - 2 * pad;
        float ty = pb.y + 12 * S;
        look::Text(dl, look::SemiBold, 13 * S, ImVec2(tx, ty), C(start::kGold), KindName(n.kind));
        if (here)
        {
            const float iw = look::Measure(look::Regular, 13 * S, tr("Installed")).x;
            look::DrawIcon(dl, look::Check, ImVec2(tx + tw - iw - 12 * S, ty + 8 * S), 14 * S, C(start::kGood));
            look::Text(dl, look::Regular, 13 * S, ImVec2(tx + tw - iw, ty), C(start::kText), tr("Installed"));
        }
        ty += 19 * S;
        look::Text(dl, look::SemiBold, 18 * S, ImVec2(tx, ty), C(start::kText), look::Fit(look::SemiBold, 18 * S, n.name, tw).c_str());
        ty += 27 * S;
        // (in two lines, if it is longer than one)
        size_t cut = look::Measure(look::Regular, 13.5f * S, n.about.c_str()).x <= tw ? n.about.size() : 0;
        for (size_t to = 0; cut < n.about.size() && (to = n.about.find(' ', to + 1)) != std::string::npos && look::Measure(look::Regular, 13.5f * S, n.about.substr(0, to).c_str()).x <= tw;) cut = to;
        look::Text(dl, look::Regular, 13.5f * S, ImVec2(tx, ty), C(start::kTextDim), look::Fit(look::Regular, 13.5f * S, cut ? n.about.substr(0, cut) : n.about, tw).c_str());
        if (cut && cut < n.about.size()) look::Text(dl, look::Regular, 13.5f * S, ImVec2(tx, ty + 18 * S), C(start::kTextDim), look::Fit(look::Regular, 13.5f * S, n.about.substr(cut + 1), tw).c_str());
        ty += 41 * S;
        if (loads) Bar(dl, ImVec2(tx, ty + 7 * S), tw, n.progress);
        else look::Text(dl, look::Regular, 13 * S, ImVec2(tx, ty), C(start::kTextFaint), look::Fit(look::Regular, 13 * S, n.author + "  \xC2\xB7  " + Megabytes(n.size), tw).c_str());
        // (what is scrolled away is not pressed)
        const ImVec2 to(tx, b.y - pad - ch);
        if (to.y + ch / 2 < top || to.y + ch / 2 > below) continue;
        const char* const name = loads ? "Stop" : adds ? "Installing..." : n.state == State::Installed ? "Remove" : n.state == State::Old ? "Update" : "Download";
        const bool get = n.state == State::Not || n.state == State::Old;
        if (DrawButton(dl, ItemStore + i, tr(name), to, ImVec2(tw, ch), get ? Kind::Primary : Kind::Secondary, look::None, 15 * S) && !adds)
            requests.push_back({loads ? Act::StopMod : get ? Act::DownloadMod : Act::TakeOffMod, 0, n.id});
    }
    dl->PopClipRect();
    if (most > 0)
    {
        const float h = below - top - 8 * S, t = std::max(24 * S, h * (below - top) / all), from = top + 4 * S + (h - t) * (scroll / most);
        dl->AddRectFilled(ImVec2(x + w + 12 * S, from), ImVec2(x + w + 16 * S, from + t), C(start::kBorder), 2 * S);
    }
}

// ---------------------------------------------------------------- over everything

struct Message
{
    std::string text;
    double since, until;
};
std::vector<Message> messages;

// "Press any button to start" under the title's logo, as Deluxe has its "Press L + R to start" (Layout/TitleMarioPlusLuigi: InText,
// Loop and OutText, in frames of 60 a second; a screen is 720 high): it comes and goes over 10 frames, a little larger, and
// breathes while it waits. After a button the title goes to black, and the file select comes out of it.
void DrawTitlePrompt(ImDrawList* dl, const Model& m, ImVec2 size, double now)
{
    constexpr float kChange = 10.0f, kLoop = 40.0f, kLarger = 0.0538f, kBreath = 0.07f, kBlackIn = 15.0f, kBlackOut = 15.0f;
    static nsmb::TitlePrompt was = nsmb::TitlePrompt::None;
    static double since = 0.0, pressedAt = -1.0, uncoverAt = -1.0;      // uncoverAt: the black goes from then on
    const auto smooth = [](float t) { return t * t * (3 - 2 * t); };
    if (m.prompt != was)
    {
        const nsmb::TitlePrompt before = was;
        was = m.prompt;
        if (m.prompt == nsmb::TitlePrompt::Pressed) pressedAt = now, uncoverAt = -1.0;
        else if (before == nsmb::TitlePrompt::Pressed && pressedAt >= 0.0)
            uncoverAt = std::max(now + 2 / 60.0, pressedAt + (kChange + kBlackIn + 3) / 60.0);
        if (before != nsmb::TitlePrompt::Waiting) since = now;
    }
    static bool back = false;
    if (const bool cameBack = nsmb::TitleCameBack(); cameBack != back)
    {
        back = cameBack;
        if (back) pressedAt = now - 1.0, uncoverAt = now + 5 / 60.0;
    }
    if (open || m.pictureH <= 0.0f) return;
    const float k = m.pictureH / 720.0f;
    if (m.prompt != nsmb::TitlePrompt::None)
    {
        const float t = (float)((now - since) * 60.0), left = m.prompt == nsmb::TitlePrompt::Pressed ? (float)((now - pressedAt) * 60.0) : 0.0f;
        const float in = std::clamp(t / kChange, 0.0f, 1.0f), out = std::clamp(left / kChange, 0.0f, 1.0f);
        const float round = std::fmod(t / kLoop + 0.5f, 1.0f), breath = smooth(1 - std::fabs(round * 2 - 1));
        const float scale = (1 + kLarger * ((1 - smooth(in)) + smooth(out))) * (1 + kBreath * breath), shown = in * (1 - out);
        const float px = 62.4f * k * scale, wider = -k * scale;
        const ImVec2 at(m.pictureX, m.pictureY + 525.0f * k);
        const char* text = tr("Press any button to start");
        if (shown > 0.0f)
        {
            const ImU32 color = IM_COL32((int)(242 + 13 * breath + 0.5f), (int)(195 + 22.5f * breath + 0.5f), 0, (int)(shown * 255 + 0.5f));
            // (its shadow: soft, a little below)
            const int around = 12;
            bool have = true;
            for (int i = 0; i < around && have; i++)
            {
                const float a = 6.2831853f * i / around, r = (i % 2 ? 4.5f : 2.0f) * k;
                have = look::Outlined(dl, px, wider, ImVec2(at.x + std::cos(a) * r, at.y + std::sin(a) * r + 4.0f * k),
                                      IM_COL32(0, 0, 0, (int)(shown * 11 + 0.5f)), text);
            }
            if (!look::Outlined(dl, px, wider, at, color, text))
            {
                const ImVec2 z = look::Measure(px, text), to(at.x - z.x / 2, at.y - z.y / 2);       // (no elements pack)
                for (int i = 0; i < 24; i++)
                {
                    const float r = 6.2831853f * i / 24;
                    look::Text(dl, px, ImVec2(to.x + std::cos(r) * 4.5f * k, to.y + std::sin(r) * 4.5f * k), look::Color(0, shown), text);
                }
                look::Text(dl, px, to, color, text);
            }
        }
    }
    if (pressedAt < 0.0) return;
    float black = std::clamp(((float)((now - pressedAt) * 60.0) - kChange) / kBlackIn, 0.0f, 1.0f);
    if (uncoverAt >= 0.0 && now >= uncoverAt) black = 1 - std::clamp((float)((now - uncoverAt) * 60.0) / kBlackOut, 0.0f, 1.0f);
    if (black > 0.0f) dl->AddRectFilled(ImVec2(0, 0), size, IM_COL32(0, 0, 0, (int)(black * 255 + 0.5f)));
    else if (uncoverAt >= 0.0) pressedAt = -1.0;
}

void DrawMessages(ImDrawList* dl, ImVec2 size, double now)
{
    messages.erase(std::remove_if(messages.begin(), messages.end(), [&](const Message& t) { return now > t.until; }), messages.end());
    const bool plain = open && screen != Screen::Settings;          // (the start screen's look)
    // (over the settings at the bottom, away from the rows)
    const bool below = open && !plain;
    float y = plain ? 74 * S : below ? size.y - 24 * K : 24 * K;
    for (const Message& t : messages)
    {
        shown = (float)std::clamp(std::min((now - t.since) * 6.0, (t.until - now) * 3.0), 0.0, 1.0);
        const float k = plain ? S : K, px = (plain ? 13.5f : 23.0f) * k, room = size.x - 96 * k;
        const std::string text = plain ? look::Fit(look::SemiBold, px, t.text, room) : look::Fit(px, t.text, room);
        const ImVec2 z = plain ? look::Measure(look::SemiBold, px, text.c_str()) : look::Measure(px, text.c_str());
        const float w = z.x + (plain ? 32 : 44) * k, h = z.y + (plain ? 20 : 13) * k;
        if (below) y -= h;
        const ImVec2 a(std::floor((size.x - w) / 2), y - (1 - shown) * (below ? -14 : 14) * k), b(a.x + w, a.y + h);
        if (plain)
        {
            dl->AddRectFilled(a, b, C(start::kSurfaceHigh), 10 * k);
            dl->AddRect(a, b, C(start::kBorder), 10 * k, 0, std::max(1.0f, k));
            look::Text(dl, look::SemiBold, px, ImVec2(a.x + 16 * k, a.y + 10 * k), C(start::kText), text.c_str());
        }
        else
        {
            Plate(dl, a, b, 7 * k);
            look::Text(dl, px, ImVec2(a.x + 22 * k, a.y + 6.5f * k), C(menu::kInk), text.c_str());
        }
        y += below ? -12 * k : h + 12 * k;
    }
    shown = 1.0f;
}

// While rewinding: how far it still goes, in the middle of the lower edge (between the level's progress and the item).
void DrawRewind(ImDrawList* dl, const Model& m, ImVec2 size)
{
    if (open || m.rewind < 0.0f) return;
    char text[16];
    const int seconds = (int)m.rewind;
    snprintf(text, sizeof text, "%d:%02d", seconds / 60, seconds % 60);
    const float px = 30 * K, arrow = 17 * K, h = 46 * K, tw = look::Measure(px, "0:00").x, w = tw + 2 * arrow + 58 * K;
    const ImVec2 a(std::floor((size.x - w) / 2), std::floor(size.y - h - 24 * K)), b(a.x + w, a.y + h);
    Plate(dl, a, b, 9 * K);
    const float mid = (a.y + b.y) / 2;
    for (int i = 0; i < 2; i++)
    {
        const float x = a.x + 21 * K + i * arrow;
        dl->AddTriangleFilled(ImVec2(x, mid), ImVec2(x + arrow, mid - 11 * K), ImVec2(x + arrow, mid + 11 * K), C(menu::kInk));
    }
    const ImVec2 z = look::Measure(px, text);
    look::Text(dl, px, ImVec2(b.x - 20 * K - z.x, mid - z.y / 2), C(menu::kInk), text);
}

// The achievements that were earned, one after the other: a plate that comes down from the top.
const float kAwardTop = 206;        // below the score, the time and Mega Mario's meter (where that isn't further down: PC_HUD_METER_DROP)
const float kMegaMeterBottom = 20, kDSPixel = 1080 / 192.0f;
struct EarnedPlate { int achievement; double since; };
std::vector<EarnedPlate> awards;
constexpr double kAwardStays = 5.5;

void DrawAwards(ImDrawList* dl, ImVec2 size, double now)
{
    if (awards.empty()) return;
    EarnedPlate& a = awards.front();
    if (open)                       // (it waits for the menu to close)
    {
        a.since = 0;
        return;
    }
    if (a.since == 0) a.since = now;
    const double t = now - a.since;
    if (t > kAwardStays)
    {
        awards.erase(awards.begin());
        return;
    }
    const std::string title = tr.Award(a.achievement).title, points = std::to_string(achievements::Get(a.achievement).points);
    const char* head = tr("Achievement earned!");
    const float h = 74 * K, small = 20 * K, px = 29 * K, left = 74 * K, pw = 50 * K, right = pw + 32 * K;
    const std::string name = look::Fit(px, title, size.x * 0.62f - left - right);
    const float w = left + right + std::max(look::Measure(px, name.c_str()).x, look::Measure(small, head).x);
    const float top = std::max(kAwardTop, (kMegaMeterBottom + (float)game::GetValue(PC_HUD_METER_DROP)) * kDSPixel + 14);
    const auto ease = [](double v) { v = std::clamp(v, 0.0, 1.0); return 1.0f - (float)std::pow(1.0 - v, 3.0); };
    const float in = std::min(ease(t / 0.35), ease((kAwardStays - t) / 0.35)), y = -h - 12 * K + (h + 12 * K + top * K) * in;
    const ImVec2 p(std::floor((size.x - w) / 2), std::floor(y)), q(p.x + w, p.y + h);
    const float round = 16 * K;
    dl->AddRectFilled(ImVec2(p.x - 5 * K, p.y - 5 * K), ImVec2(q.x + 5 * K, q.y + 5 * K), C(menu::kInk), round + 5 * K);
    dl->AddRectFilled(ImVec2(p.x - 3 * K, p.y - 3 * K), ImVec2(q.x + 3 * K, q.y + 3 * K), C(menu::kWhite), round + 3 * K);
    dl->AddRectFilled(p, q, C(menu::kBar), round);
    dl->PushClipRect(ImVec2(p.x + round * 0.3f, p.y), ImVec2(q.x - round * 0.3f, q.y), true);
    int line = 0;
    for (float dy = 4 * K; dy < h + 4 * K; dy += 22 * K * 0.87f, line++)
        for (float dx = (line % 2) * 11 * K; dx < w + 4 * K; dx += 22 * K)
        {
            const float corner = std::min(std::min(dx, w - dx), std::min(dy, h - dy));
            if (corner > 5 * K) dl->AddCircleFilled(ImVec2(p.x + dx, p.y + dy), 3.6f * K, C(menu::kDot, 0.6f), 10);
        }
    dl->PopClipRect();
    Medal(dl, ImVec2(p.x + left / 2 + 1 * K, (p.y + q.y) / 2), 27 * K, true);
    look::Text(dl, small, ImVec2(p.x + left, p.y + 11 * K), C(menu::kYellow), head);
    look::Text(dl, px, ImVec2(p.x + left, p.y + 33 * K), C(menu::kWhite), name.c_str());
    const ImVec2 pa(q.x - pw - 16 * K, (p.y + q.y) / 2 - 17 * K), pb(pa.x + pw, pa.y + 34 * K);
    Plate(dl, pa, pb, 7 * K);
    look::Text(dl, 26 * K, ImVec2((pa.x + pb.x - look::Measure(26 * K, points.c_str()).x) / 2, pa.y + 4 * K), C(menu::kInk), points.c_str());
}

// (Where the login was is "Log out" now: the selection doesn't stay there.)
void LoggedIn()
{
    Toast(tr("Logged in to RetroAchievements"));
    sel[TabAwards] = 0;
    bringIntoView = true;
}

// The code that a phone's camera reads, to log in to RetroAchievements there.
void DrawPhoneCode(ImDrawList* dl, ImVec2 size)
{
    if (!phoneCode) return;
    const retro::Phone p = retro::PhoneNow();
    if (p.state == retro::Phone::Done || p.state == retro::Phone::Off)
    {
        phoneCode = false;
        if (p.state == retro::Phone::Done) LoggedIn();
        return;
    }
    const float side = 340 * K, w = 460 * K, h = side + (p.problem.empty() ? 130 : 164) * K;
    const ImVec2 a((size.x - w) / 2, (size.y - h) / 2), b(a.x + w, a.y + h);
    dl->AddRectFilled(ImVec2(0, 0), size, C(0x000000, 0.55f));
    float y = Card(dl, a, b);
    const auto middle = [&](float px, const std::string& text, int color) {
        const std::string t = look::Fit(px, text, w - 32 * K);
        look::Text(dl, px, ImVec2((size.x - look::Measure(px, t.c_str()).x) / 2, y), C(color), t.c_str());
    };
    middle(27 * K, tr("Log in with your phone"), menu::kWhite);
    y += 40 * K;
    const ImVec2 ca((size.x - side) / 2, y);
    dl->AddRectFilled(ca, ImVec2(ca.x + side, ca.y + side), C(menu::kWhite), 8 * K);
    if (p.size && p.state == retro::Phone::Waiting)
    {
        // (whole pixels, with the free edge that readers need)
        const float one = std::max(1.0f, std::floor(side / (p.size + 8))), at = (side - one * p.size) / 2;
        const ImVec2 o(std::floor(ca.x + at), std::floor(ca.y + at));
        for (int r = 0; r < p.size; r++)
            for (int c = 0; c < p.size; c++)
            {
                int end = c;
                while (end < p.size && p.dark[(size_t)(r * p.size + end)]) end++;
                if (end > c) dl->AddRectFilled(ImVec2(o.x + c * one, o.y + r * one), ImVec2(o.x + end * one, o.y + (r + 1) * one), C(0x000000));
                c = end;
            }
    }
    y += side + 12 * K;
    if (!p.problem.empty()) middle(21 * K, tr(p.problem), menu::kYellow), y += 34 * K;
    char left[32];
    snprintf(left, sizeof left, "%d:%02d", p.secondsLeft / 60, p.secondsLeft % 60);
    if (p.state != retro::Phone::Failed) middle(27 * K, p.state == retro::Phone::LoggingIn ? tr("Logging in...") : left, menu::kYellow);
}

// Its buttons, before the page under it gets them.
void PhoneCodeInput()
{
    if (!phoneCode) return;
    if (nav[Back] || ImGui::GetIO().MouseClicked[0]) phoneCode = false, retro::PhoneStop();
    else if (nav[Accept]) retro::PhoneStart();
    memset(nav, 0, sizeof nav);
    ImGui::GetIO().MouseClicked[0] = false;
}

// While a shortcut is being changed: the countdown, big, over everything.
void DrawCountdown(ImDrawList* dl, ImVec2 size, double now)
{
    if (!hotkeys::Capturing()) return;
    const double left = hotkeys::CaptureLeft(now);
    const std::string number = std::to_string((int)std::ceil(left));
    const std::string what = std::string(tr("Hold the buttons for ")) + tr(hotkeys::Name(hotkeys::CaptureAction()));
    const float px = 25 * K, big = 70 * K, w = std::max(look::Measure(px, what.c_str()).x + 60 * K, 360 * K), h = 210 * K;
    const ImVec2 a((size.x - w) / 2, (size.y - h) / 2), b(a.x + w, a.y + h);
    dl->AddRectFilled(ImVec2(0, 0), size, C(0x000000, 0.55f));
    const float y = Card(dl, a, b);
    look::Text(dl, px, ImVec2((size.x - look::Measure(px, what.c_str()).x) / 2, y), C(menu::kWhite), what.c_str());
    const ImVec2 middle(size.x / 2, y + px + 72 * K);
    look::Text(dl, big, ImVec2(middle.x - look::Measure(big, number.c_str()).x / 2, middle.y - big / 2), C(menu::kYellow), number.c_str());
    // (a ring that empties)
    dl->PathArcTo(middle, 54 * K, -1.5708f, -1.5708f + 6.2832f * (float)(left / 5.0), 48);
    dl->PathStroke(C(menu::kYellow, 0.8f), 0, 5 * K);
}

// ---------------------------------------------------------------- playing together

// Over the running game: how to play Mario vs. Luigi or the minigames with others, who can come into the host's room, and the
// room to join: one of the open ones, or by its code.
enum class Sheet { None, Way, Who, Code } sheet = Sheet::None;
double sheetSince = 0;
int wayChosen = 0;                      // 0: local, 1: online
int whoChosen = 0;                      // 0: with the code, 1: everybody
bool byCode = false;                    // joining: the letters are there in place of the list (co-op's page too)
std::string roomOn;                     // in the list: the code of the one that the cursor is on, "": on "Enter a code"
size_t roomTop = 0;                     // the first one that is shown
std::string codeTyped;                  // (stays for the next time)
int codeAt = 0;                         // of the letters, then Paste and Delete
bool codeBusy = false;                  // that room is looked for
const char* const kCodeLetters = "ABCDEFGHJKMNPQRSTUVWXYZ23456789";
const int kCodeAcross = 8, kCodeCount = 31, kCodePaste = kCodeCount, kCodeDelete = kCodeCount + 1;

bool OpensRoom() { return Get("online.open", "0") == "1"; }
void SetOpensRoom(bool open_) { Set("online.open", open_ ? "1" : "0", "0"); }

// The list of the open rooms: where the cursor is (rooms.size(): "Enter a code"), and which of them are shown.
size_t RoomAt(const std::vector<together::OpenRoom>& rooms, size_t fit)
{
    size_t at = 0;
    while (at < rooms.size() && rooms[at].code != roomOn) at++;
    if (at == rooms.size()) roomOn.clear();
    if (at < rooms.size()) roomTop = std::clamp(roomTop, at + 1 > fit ? at + 1 - fit : 0, at);
    roomTop = std::min(roomTop, rooms.size() > fit ? rooms.size() - fit : 0);
    return at;
}
size_t MoveInRooms(const std::vector<together::OpenRoom>& rooms, size_t fit, bool up, bool down)
{
    size_t at = RoomAt(rooms, fit);
    if (up && at) at--;
    else if (down && at < rooms.size()) at++;
    else return at;
    roomOn = at < rooms.size() ? rooms[at].code : "";
    return RoomAt(rooms, fit);
}
// What there is to say in place of the rooms, or below them.
std::string RoomsText(const together::OnlineView& v)
{
    if (v.list == together::OnlineView::Asking) return tr("Looking for open rooms...");
    if (v.list == together::OnlineView::NoList) return tr("The room service can't be reached.");
    if (v.others) return tr(v.rooms.empty() ? "The open rooms are all for another version or mode." : "Other open rooms are for another version or mode.");
    return v.rooms.empty() ? tr("No open rooms right now.") : "";
}
std::string Dots(const char* text, double now) { return std::string(tr(text)) + std::string(1 + (size_t)(now * 2.5) % 3, '.'); }

void CodeAdd(const std::string& more)
{
    if (codeBusy) return;
    const std::string clean = together::CleanCode(more);
    if (codeTyped.size() >= together::kCodeLength && !clean.empty()) codeTyped.clear();     // (another one)
    codeTyped = together::CleanCode(codeTyped + clean);
    if (codeTyped.size() == together::kCodeLength && !clean.empty()) requests.push_back({Act::EnterCode, 0, codeTyped});
}
void CodePaste()
{
    if (char* pasted = SDL_GetClipboardText())
    {
        if (together::CleanCode(pasted).size() == together::kCodeLength) codeTyped.clear();
        CodeAdd(pasted);
        SDL_free(pasted);
    }
}
void CodeDelete() { if (!codeBusy && !codeTyped.empty()) codeTyped.pop_back(); }

// The keyboard's letters. true: that key was one.
bool CodeKey(const SDL_Event& e)
{
    const SDL_Keycode key = e.key.keysym.sym;
    if (key == SDLK_BACKSPACE && !codeTyped.empty()) CodeDelete();
    else if (key == SDLK_v && (e.key.keysym.mod & KMOD_CTRL)) CodePaste();
    else if (key > 0x20 && key < 0x7F && !together::CleanCode(std::string(1, (char)key)).empty() && !(e.key.keysym.mod & (KMOD_CTRL | KMOD_ALT))) CodeAdd(std::string(1, (char)key));
    else return false;
    keysSkip = 2;
    return true;
}

void Middle(ImDrawList* dl, float px, float x, float y, ImU32 color, const std::string& text)
{
    const ImVec2 z = look::Measure(px, text.c_str());
    look::Text(dl, px, ImVec2(x - z.x / 2, y - z.y / 2), color, text.c_str());
}

// One of a sheet's buttons: true when it was clicked. over: the mouse is on it and has moved.
bool SheetButton(ImDrawList* dl, ImVec2 a, ImVec2 b, float px, const std::string& text, bool chosen, bool& over)
{
    const float r = 7 * K;
    over = cursorShown && ImGui::GetIO().MouseDelta.x * ImGui::GetIO().MouseDelta.x + ImGui::GetIO().MouseDelta.y * ImGui::GetIO().MouseDelta.y > 0 && Over(a, b);
    if (chosen) Plate(dl, a, b, r);
    else dl->AddRectFilled(a, b, C(menu::kRowHot), r), dl->AddRect(a, b, C(menu::kLine), r, 0, std::max(1.0f, 1.3f * K));
    Middle(dl, px, (a.x + b.x) / 2, (a.y + b.y) / 2, C(chosen ? menu::kInk : menu::kWhite), text);
    return Over(a, b) && ImGui::GetIO().MouseClicked[0];
}

// It comes with a little jump.
void SheetBack(ImDrawList* dl, ImVec2 size, double now)
{
    shown = (float)std::clamp((now - sheetSince) / 0.12, 0.0, 1.0);
    dl->AddRectFilled(ImVec2(0, 0), size, C(0x000000, 0.5f));
}

// One of two. Gives the one that was picked, -1: none yet.
int DrawTwo(ImDrawList* dl, ImVec2 size, double now, const char* title, const char* first, const char* second, int& chosen)
{
    SheetBack(dl, size, now);
    const float w = 560 * K, h = 218 * K, slide = (1 - shown) * 18 * K;
    const ImVec2 a((size.x - w) / 2, (size.y - h) / 2 + slide), b(a.x + w, a.y + h);
    const float y = Card(dl, a, b);
    Middle(dl, 34 * K, size.x / 2, y + 22 * K, C(menu::kYellow), tr(title));
    int picked = -1;
    if (nav[Left] || nav[Up]) chosen = 0;
    if (nav[Right] || nav[Down]) chosen = 1;
    if (nav[Accept]) picked = chosen;
    const float gap = 20 * K, bw = (w - 60 * K - gap) / 2, by = y + 68 * K, bh = 78 * K;
    for (int i = 0; i < 2; i++)
    {
        const ImVec2 ba(a.x + 30 * K + i * (bw + gap), by), bb(ba.x + bw, by + bh);
        const std::string text = tr(i ? second : first);
        const float px = std::min(36 * K, 36 * K * (bw - 24 * K) / std::max(1.0f, look::Measure(36 * K, text.c_str()).x));
        bool over = false;
        if (SheetButton(dl, ba, bb, px, text, chosen == i, over)) picked = chosen = i;
        if (over) chosen = i;
    }
    shown = 1.0f;
    return picked;
}

void DrawWay(ImDrawList* dl, const Model& m, ImVec2 size, double now)
{
    const int picked = DrawTwo(dl, size, now, m.ask.c_str(), "Local", "Online", wayChosen);
    if (nav[Back]) requests.push_back({Act::PlayTogether, 0, {}});
    else if (picked >= 0) requests.push_back({Act::PlayTogether, 1 + picked, {}});
}

void DrawWhoCan(ImDrawList* dl, ImVec2 size, double now)
{
    const int picked = DrawTwo(dl, size, now, "Who can join?", "With the code", "Everybody", whoChosen);
    if (nav[Back]) return requests.push_back({Act::LeaveCode, 0, {}});
    if (picked < 0) return;
    SetOpensRoom(picked == 1);
    requests.push_back({Act::ChooseRoom, picked, {}});
}

// The open rooms, and below them the way to the letters.
void DrawRooms(ImDrawList* dl, const Model& m, ImVec2 size, double now)
{
    SheetBack(dl, size, now);
    const together::OnlineView& v = m.online;
    const bool busy = v.phase == together::OnlineView::Connecting;
    constexpr size_t kFit = 5;
    const float w = 620 * K, h = 442 * K, rh = 48 * K, gap = 6 * K;
    const ImVec2 a((size.x - w) / 2, (size.y - h) / 2 + (1 - shown) * 18 * K), b(a.x + w, a.y + h);
    float y = Card(dl, a, b);
    Middle(dl, 32 * K, size.x / 2, y + 16 * K, C(menu::kYellow), tr("Open rooms"));
    y += 42 * K;
    size_t at = MoveInRooms(v.rooms, kFit, !busy && nav[Up], !busy && nav[Down]);
    std::string join;
    if (!busy && nav[Accept] && at < v.rooms.size()) join = v.rooms[at].code;
    bool letters = !busy && nav[Accept] && at == v.rooms.size();
    const float before = shown;
    if (busy) shown *= 0.45f;
    for (size_t i = roomTop; i < std::min(v.rooms.size(), roomTop + kFit); i++)
    {
        const together::OpenRoom& r = v.rooms[i];
        const ImVec2 ra(a.x + 30 * K, y + (float)(i - roomTop) * (rh + gap)), rb(b.x - 30 * K, ra.y + rh);
        bool over = false;
        const bool click = SheetButton(dl, ra, rb, 27 * K, "", at == i, over);
        const ImU32 color = C(at == i ? menu::kInk : menu::kWhite);
        const std::string many = std::to_string(r.players) + "/" + std::to_string(r.most);
        const float mw = look::Measure(27 * K, many.c_str()).x;
        look::Text(dl, 27 * K, ImVec2(ra.x + 18 * K, ra.y + (rh - 27 * K) / 2), color, look::Fit(27 * K, r.name.empty() ? tr("Player") : r.name, w - 120 * K - mw).c_str());
        look::Text(dl, 27 * K, ImVec2(rb.x - 18 * K - mw, ra.y + (rh - 27 * K) / 2), color, many.c_str());
        if (busy) continue;
        if (over || click) roomOn = r.code;
        if (click) join = r.code;
    }
    shown = before;
    if (v.rooms.empty()) Middle(dl, 25 * K, size.x / 2, y + 2.5f * (rh + gap) - gap, C(menu::kWhite), look::Fit(25 * K, RoomsText(v), w - 60 * K));
    y += kFit * (rh + gap);
    std::string line = v.rooms.empty() ? "" : RoomsText(v);
    if (busy) line = Dots("Connecting", now);
    else if (!v.trouble.empty()) line = tr(v.trouble);
    if (!line.empty()) Middle(dl, 22 * K, size.x / 2, y + 12 * K, C(busy || v.trouble.empty() ? menu::kWhite : menu::kYellow), look::Fit(22 * K, line, w - 60 * K));
    y += 30 * K;
    bool over = false;
    if (SheetButton(dl, ImVec2(a.x + 30 * K, y), ImVec2(b.x - 30 * K, y + rh), 27 * K, tr("Enter a code"), !busy && at == v.rooms.size(), over)) letters = !busy;
    if (over) roomOn.clear();
    if (nav[Back]) requests.push_back({Act::LeaveCode, 0, {}});
    else if (!join.empty()) requests.push_back({Act::EnterCode, 0, join});
    else if (letters) byCode = true, codeTyped.clear(), codeAt = 0;
    shown = 1.0f;
}

// Six places for the letters.
void DrawCodeLetters(ImDrawList* dl, float x, float y, float across, const std::string& code, bool caret)
{
    const float gap = 10 * K, h = across * 1.18f, w = 6 * across + 5 * gap;
    for (size_t i = 0; i < together::kCodeLength; i++)
    {
        const ImVec2 a(x - w / 2 + i * (across + gap), y), b(a.x + across, y + h);
        dl->AddRectFilled(a, b, C(menu::kRowValue), 7 * K);
        dl->AddRect(a, b, C(caret && i == code.size() ? menu::kYellow : menu::kLine), 7 * K, 0, std::max(1.0f, 1.8f * K));
        if (i < code.size()) Middle(dl, h * 0.74f, (a.x + b.x) / 2, (a.y + b.y) / 2, C(menu::kWhite), std::string(1, code[i]));
    }
}

void DrawCode(ImDrawList* dl, const Model& m, ImVec2 size, double now)
{
    SheetBack(dl, size, now);
    codeBusy = m.online.phase == together::OnlineView::Connecting;
    const float w = 620 * K, h = 442 * K;
    const ImVec2 a((size.x - w) / 2, (size.y - h) / 2 + (1 - shown) * 18 * K), b(a.x + w, a.y + h);
    float y = Card(dl, a, b);
    Middle(dl, 32 * K, size.x / 2, y + 16 * K, C(menu::kYellow), tr("Room code"));
    y += 44 * K;
    DrawCodeLetters(dl, size.x / 2, y, 54 * K, codeTyped, !codeBusy);
    y += 78 * K;
    if (codeBusy) Middle(dl, 23 * K, size.x / 2, y + 10 * K, C(menu::kWhite), std::string(tr("Connecting")) + std::string(1 + (size_t)(now * 2.5) % 3, '.'));
    else if (!m.online.trouble.empty()) Middle(dl, 23 * K, size.x / 2, y + 10 * K, C(menu::kYellow), look::Fit(23 * K, tr(m.online.trouble), w - 40 * K));
    y += 34 * K;

    // The letters, eight in a row; the last row ends with Paste and Delete.
    const int rows = 4;
    int row = codeAt >= kCodeCount ? rows : codeAt / kCodeAcross, column = codeAt >= kCodeCount ? (codeAt - kCodeCount) * 4 : codeAt % kCodeAcross;
    if (!codeBusy)
    {
        if (nav[Up]) row = (row + rows) % (rows + 1);
        if (nav[Down]) row = (row + 1) % (rows + 1);
        const int step = nav[Right] ? 1 : nav[Left] ? -1 : 0;
        if (step && row == rows) column = column < 4 ? 4 : 0;
        else if (step)
        {
            const int count = std::min(kCodeAcross, kCodeCount - row * kCodeAcross);
            column = (column + step + count) % count;
        }
        codeAt = row == rows ? kCodeCount + (column >= 4) : std::min(row * kCodeAcross + column, kCodeCount - 1);
    }
    int pressed = !codeBusy && nav[Accept] ? codeAt : -1;
    const float gap = 7 * K, bw = (w - 60 * K - 7 * gap) / 8, bh = 42 * K;
    const float before = shown;
    if (codeBusy) shown *= 0.45f;
    for (int i = 0; i < kCodeCount + 2; i++)
    {
        const bool wide = i >= kCodeCount;
        const float bx = a.x + 30 * K + (wide ? (i - kCodeCount) * (4 * bw + 4 * gap) : (i % kCodeAcross) * (bw + gap));
        const float by = y + (wide ? rows : i / kCodeAcross) * (bh + gap);
        const ImVec2 ba(bx, by), bb(bx + (wide ? 4 * bw + 3 * gap : bw), by + bh);
        bool over = false;
        const bool click = SheetButton(dl, ba, bb, 27 * K, i == kCodePaste ? tr("Paste") : i == kCodeDelete ? tr("Delete") : std::string(1, kCodeLetters[i]), codeAt == i, over);
        if (codeBusy) continue;
        if (over || click) codeAt = i;
        if (click) pressed = i;
    }
    shown = before;
    if (pressed == kCodePaste) CodePaste();
    else if (pressed == kCodeDelete) CodeDelete();
    else if (pressed >= 0) CodeAdd(std::string(1, kCodeLetters[pressed]));
    if (nav[Back])
    {
        if (!codeBusy && !codeTyped.empty() && usingPad) CodeDelete();
        else if (codeBusy) requests.push_back({Act::LeaveCode, 0, {}});
        else byCode = false;            // (to the open rooms)
    }
    shown = 1.0f;
}

// The host's: what the other player needs. Over the game's screen, which goes on.
void DrawRoom(ImDrawList* dl, const Model& m)
{
    const together::OnlineView& v = m.online;
    if (!v.host || !m.looksForOther || m.pictureH <= 0 || (v.phase != together::OnlineView::Opening && v.phase != together::OnlineView::Waiting && v.phase != together::OnlineView::Failed)) return;
    // (in the minigames' menu it is between two other plates)
    struct Smaller
    {
        const float before = K;
        ~Smaller() { K = before; }
    } smaller;
    if (m.twoPictures) K = m.pictureH / 720.0f * 1.22f;
    const float w = 500 * K, h = 172 * K, x = m.pictureX;
    const ImVec2 a(x - w / 2, m.pictureY + m.pictureH * (m.twoPictures ? 0.46f : 0.42f)), b(a.x + w, a.y + h);
    const float y = Card(dl, a, b);
    if (v.phase != together::OnlineView::Waiting)
    {
        const std::string text = v.phase == together::OnlineView::Failed ? tr(v.trouble) : tr("Opening a room...");
        Middle(dl, 25 * K, x, (a.y + b.y) / 2 + 4 * K, C(menu::kWhite), look::Fit(25 * K, text, w - 40 * K));
        return;
    }
    Middle(dl, 28 * K, x, y + 12 * K, C(menu::kYellow), look::Fit(28 * K, tr(v.open ? "Everybody can join." : "Room code"), w - 40 * K));
    DrawCodeLetters(dl, x, y + 40 * K, 60 * K, v.code, false);
}

// What the game says while it connects (in the look with HD graphics; else its own letters are there).
void DrawGameMessage(ImDrawList* dl, const Model& m)
{
    if (m.message.empty() || m.pictureH <= 0) return;
    const auto message = tr(m.message);
    const float k = m.pictureH / 720.0f, px = 40 * k, w = std::max(look::Measure(px, message.c_str()).x + 90 * k, 560 * k), h = 96 * k;
    const ImVec2 a(m.pictureX - w / 2, m.pictureY + (m.lost ? 312 : 78) * k), b(a.x + w, a.y + h);
    dl->AddRectFilled(a, b, IM_COL32(255, 255, 255, 255), 14 * k);
    dl->AddRectFilled(ImVec2(a.x + 5 * k, a.y + 5 * k), ImVec2(b.x - 5 * k, b.y - 5 * k), IM_COL32(16, 18, 24, 255), 10 * k);
    if (!look::Outlined(dl, px, 0, ImVec2(m.pictureX, (a.y + b.y) / 2), IM_COL32(255, 255, 255, 255), message.c_str()))
        Middle(dl, px, m.pictureX, (a.y + b.y) / 2, IM_COL32(255, 255, 255, 255), message);
}

// Co-op: the players' names above them, and numbers that there are no pictures for.
void DrawTexts(ImDrawList* dl, const Model& m)
{
    // Names of players who stand close together go above each other: this player's own stays lowest.
    static float risen[8] = {};
    float rise[8] = {};
    std::vector<std::pair<ImVec2, ImVec2>> taken;
    std::vector<const nsmb::HudText*> order;
    for (const nsmb::HudText& t : m.texts) order.push_back(&t);
    std::stable_sort(order.begin(), order.end(), [](const nsmb::HudText* a, const nsmb::HudText* b) { return a->mine > b->mine; });
    for (const nsmb::HudText* t : order)
    {
        if (t->name <= 0 || t->name >= 8) continue;
        const ImVec2 z = look::Measure(t->size * m.textsScale, t->text.c_str());
        const float x = std::max(m.textsX + t->x * m.textsScale - z.x / 2, m.textsX + 2 * m.textsScale), high = z.y * 0.92f, gap = z.y * 0.25f;
        float y = m.textsY + t->y * m.textsScale;
        for (bool again = true; again;)
        {
            again = false;
            for (const auto& [a, b] : taken)
                if (x - gap < b.x && x + z.x + gap > a.x && y < b.y - 0.5f && y + high > a.y + 0.5f) y = a.y - high, again = true;
        }
        taken.push_back({ImVec2(x, y), ImVec2(x + z.x, y + high)});
        rise[t->name] = m.textsY + t->y * m.textsScale - y;
    }
    for (int i = 0; i < 8; i++) risen[i] += (rise[i] - risen[i]) * Ease();
    for (const nsmb::HudText& t : m.texts)
    {
        const float k = m.textsScale, px = t.size * k;
        const ImVec2 middle(m.textsX + t.x * k, m.textsY + t.y * k);
        const int alpha = (int)(t.opacity * 255.0f);
        const ImVec2 z = look::Measure(px, t.text.c_str());
        const ImVec2 at(std::max(middle.x - z.x / 2, m.textsX + 2 * k), middle.y - z.y / 2 - (t.name > 0 && t.name < 8 ? risen[t.name] : px * 0.07f));
        const float e = std::max(1.0f, px * 0.085f);
        for (int i = 0; i < 8; i++) look::Text(dl, px, ImVec2(at.x + e * std::cos(i * 0.7854f), at.y + e * std::sin(i * 0.7854f)), IM_COL32(12, 14, 20, alpha), t.text.c_str());
        // (so that it can be read, the color is a light one)
        const auto light = [&](int shift) { const int c = (int)(t.color >> shift & 255); return c + (255 - c) * 35 / 100; };
        const ImU32 color = IM_COL32(light(16), light(8), light(0), alpha);
        look::Text(dl, px, at, color, t.text.c_str());
        if (!t.mine) continue;
        const float w = px * 0.32f, y = at.y + z.y + px * 0.02f;
        dl->AddTriangleFilled(ImVec2(middle.x - w - e, y - e * 0.6f), ImVec2(middle.x + w + e, y - e * 0.6f), ImVec2(middle.x, y + w * 0.9f + e), IM_COL32(12, 14, 20, alpha));
        dl->AddTriangleFilled(ImVec2(middle.x - w, y), ImVec2(middle.x + w, y), ImVec2(middle.x, y + w * 0.9f), color);
    }
}

void DrawTogether(ImDrawList* dl, const Model& m, ImVec2 size, double now)
{
    const bool joining = !m.online.host && (m.online.phase == together::OnlineView::AskCode || m.online.phase == together::OnlineView::Connecting);
    const bool asksWho = m.online.host && m.online.phase == together::OnlineView::AskWho && m.looksForOther;
    const Sheet wanted = open ? Sheet::None : !m.ask.empty() ? Sheet::Way : joining ? Sheet::Code : asksWho ? Sheet::Who : Sheet::None;
    if (wanted != sheet)
    {
        sheet = wanted;
        sheetSince = now;
        padBlocked = true;              // (what is held isn't for it)
        keysSkip = 1;
        memset(navHeld, 0, sizeof navHeld);
        memset(nav, 0, sizeof nav);
        if (sheet == Sheet::Code) codeTyped.clear(), codeAt = 0, byCode = false, roomOn.clear(), roomTop = 0;
        if (sheet == Sheet::Who) whoChosen = OpensRoom();
    }
    if (open) return;
    if (sheet != Sheet::Code) DrawGameMessage(dl, m);
    DrawRoom(dl, m);
    if (sheet == Sheet::Way) DrawWay(dl, m, size, now);
    if (sheet == Sheet::Who) DrawWhoCan(dl, size, now);
    if (sheet == Sheet::Code) byCode ? DrawCode(dl, m, size, now) : DrawRooms(dl, m, size, now);
}
// ---------------------------------------------------------------- co-op: the start screen's page for it

// Who plays, how to find each other, and the room they gather in (coop.h). The first player starts the game from there.
bool naming = false;                    // the name is being typed
bool typesCode = false;                 // the room's code is
int padAt = 0;                          // of the letters to choose, then the buttons below them
const char* const kNameLetters = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
enum { TogetherBack = ItemBack, TogetherName = 20000, TogetherWho, TogetherHostOnline, TogetherJoinOnline, TogetherHostLocal, TogetherJoinLocal, TogetherCopy, TogetherGo, TogetherLeave, TogetherOpen, TogetherByCode,
       TogetherLetter = 20100, TogetherRoom = 20200 };

std::string PlayerName() { return Get("coop.name"); }
void SetPlayerName(const std::string& name) { Set("coop.name", name.substr(0, coop::kNameLength), ""); }
void NameAdd(const std::string& more)
{
    std::string name = PlayerName();
    for (size_t i = 0; i < more.size();)
    {
        // (whole letters only)
        size_t n = 1;
        while (i + n < more.size() && ((unsigned char)more[i + n] & 0xC0) == 0x80) n++;
        if ((unsigned char)more[i] >= 0x20 && name.size() + n <= coop::kNameLength) name += more.substr(i, n);
        i += n;
    }
    SetPlayerName(name);
}
void NameDelete()
{
    std::string name = PlayerName();
    while (!name.empty() && ((unsigned char)name.back() & 0xC0) == 0x80) name.pop_back();
    if (!name.empty()) name.pop_back();
    SetPlayerName(name);
}
void NameDone()
{
    naming = false;
    std::string name = PlayerName();
    const size_t from = name.find_first_not_of(' ');
    SetPlayerName(from == std::string::npos ? "" : name.substr(from, name.find_last_not_of(' ') + 1 - from));
    item = TogetherName;
    if (SDL_HasScreenKeyboardSupport() && SDL_IsTextInputActive()) SDL_StopTextInput();
}
// The keyboard's, while the name is typed. true: it was for it.
bool NameKey(const SDL_Event& e)
{
    if (e.type == SDL_TEXTINPUT) return NameAdd(e.text.text), true;
    switch (e.key.keysym.sym)
    {
    case SDLK_BACKSPACE: NameDelete(); break;
    case SDLK_RETURN: case SDLK_KP_ENTER: NameDone(); break;
    case SDLK_v:
        if (e.key.keysym.mod & KMOD_CTRL)
            if (char* pasted = SDL_GetClipboardText()) NameAdd(pasted), SDL_free(pasted);
        break;
    case SDLK_UP: case SDLK_DOWN: case SDLK_LEFT: case SDLK_RIGHT: case SDLK_ESCAPE: return false;
    default: break;
    }
    keysSkip = 2;
    return true;
}

// Letters to choose with the controller or the mouse, 9 or 8 in a row, and buttons below them. Gives the one that was pressed, -1: none.
int DrawLetters(ImDrawList* dl, float cx, float y, const char* letters, int across, bool small, const std::vector<std::string>& below, bool busy)
{
    const int count = (int)strlen(letters), rows = (count + across - 1) / across, wide = (int)below.size();
    const float cell = 48 * S, gap = 8 * S, w = across * cell + (across - 1) * gap, bw = (w - (wide - 1) * gap) / wide, h = 42 * S;
    if (item < TogetherLetter || item >= TogetherLetter + count + wide) item = TogetherLetter + std::clamp(padAt, 0, count + wide - 1);
    int at = item - TogetherLetter, row = at < count ? at / across : rows, column = at < count ? at % across : (at - count) * across / wide;
    if (!busy && (nav[Up] || nav[Down] || nav[Left] || nav[Right]))
    {
        if (nav[Up]) row = (row + rows) % (rows + 1);
        if (nav[Down]) row = (row + 1) % (rows + 1);
        const int step = nav[Right] ? 1 : nav[Left] ? -1 : 0;
        if (row == rows) at = count + (at >= count && step ? (at - count + step + wide) % wide : std::min(column * wide / across, wide - 1));
        else
        {
            const int here = std::min(across, count - row * across);
            at = row * across + (step ? (column + step + here) % here : std::min(column, here - 1));
        }
        item = TogetherLetter + at;
    }
    padAt = at;
    int pressed = -1;
    const float x = cx - w / 2, before = shown;
    if (busy) shown *= 0.45f;
    for (int i = 0; i < count + wide; i++)
    {
        const ImVec2 a = i < count ? ImVec2(x + (i % across) * (cell + gap), y + (i / across) * (h + gap)) : ImVec2(x + (i - count) * (bw + gap), y + rows * (h + gap));
        const std::string label = i < count ? std::string(1, small ? (char)tolower(letters[i]) : letters[i]) : below[(size_t)(i - count)];
        if (DrawButton(dl, TogetherLetter + i, label.c_str(), a, ImVec2(i < count ? cell : bw, h), Kind::Secondary, look::None, (i < count ? 19 : 15) * S) && !busy) pressed = i;
    }
    shown = before;
    return pressed;
}

// Somebody's head: the character's own picture, else a circle in the colors that this player gets.
void DrawHead(ImDrawList* dl, const Model& m, const std::string& character, bool luigi, int look_, ImVec2 c, float size)
{
    if (!character.empty())
    {
        ImTextureID face = 0;
        if (!look_) face = Face(m.userDir, character);
        else
        {
            const auto [at, fresh] = turnedFaces.try_emplace(character + "/" + std::to_string(look_), (ImTextureID)0);
            int side = 0;
            std::vector<uint8_t> px;
            if (fresh && render::Models::ReadFace(m.userDir + "/characters/" + character + ".nsmbcharacter", side, px))
            {
                for (size_t i = 0; i + 3 < px.size(); i += 4)
                {
                    const uint32_t to = render::Recolor((uint32_t)px[i] << 16 | (uint32_t)px[i + 1] << 8 | px[i + 2], look_);
                    px[i] = (uint8_t)(to >> 16), px[i + 1] = (uint8_t)(to >> 8), px[i + 2] = (uint8_t)to;
                }
                at->second = look::Picture(side, side, px.data());
            }
            face = at->second;
        }
        if (face) return dl->AddImage(face, ImVec2(c.x - size / 2, c.y - size / 2), ImVec2(c.x + size / 2, c.y + size / 2), ImVec2(0, 0), ImVec2(1, 1), C(0xFFFFFF));
    }
    const uint32_t color = render::Recolor(luigi ? 0x2FB140 : 0xE8281E, look_);
    dl->AddCircleFilled(c, size * 0.42f, C((int)color), 48);
    dl->AddCircle(c, size * 0.42f, C(0xFFFFFF), 48, std::max(1.5f, size * 0.05f));
    look::TextCentered(dl, look::Bold, size * 0.44f, c.x, c.y - size * 0.3f, C(0xFFFFFF), luigi ? "L" : "M");
}

void DrawPlayers(ImDrawList* dl, const Model& m, float x, float y, float w, float h)
{
    const float gap = 14 * S, cw = (w - 3 * gap) / 4;
    std::string is[coop::kPlayers];
    for (int i = 0; i < coop::kPlayers; i++)
    {
        const coop::Player& p = m.coop.players[(size_t)i];
        const ImVec2 a(x + i * (cw + gap), y), b(a.x + cw, y + h);
        const float cx = (a.x + b.x) / 2;
        dl->AddRectFilled(a, b, C(start::kSurface, p.there ? 1.0f : 0.45f), 12 * S);
        dl->AddRect(a, b, C(p.there && i == m.coop.me ? start::kGold : start::kBorder), 12 * S, 0, std::max(1.0f, (p.there && i == m.coop.me ? 2 : 1) * S));
        if (!p.there)
        {
            look::TextCentered(dl, look::Regular, 14 * S, cx, y + h / 2 - 9 * S, C(start::kTextFaint), tr("Free"));
            continue;
        }
        // (as in the game: one that this PC has no file of is Mario here)
        const bool has = !p.character.empty() && std::find(m.characters.begin(), m.characters.end(), p.character) != m.characters.end();
        is[i] = has ? "/" + p.character : p.luigi ? "Luigi" : "Mario";
        const int same = (int)std::count(is, is + i, is[i]);
        DrawHead(dl, m, has ? p.character : "", p.luigi, render::LookAmong(same, has, p.luigi), ImVec2(cx, y + 50 * S), 64 * S);
        const std::string name = p.name.empty() ? std::string(tr("Player")) + " " + std::to_string(i + 1) : p.name;
        look::TextCentered(dl, look::SemiBold, 17 * S, cx, y + 90 * S, C(start::kText), look::Fit(look::SemiBold, 17 * S, name, cw - 20 * S).c_str());
        const std::string who = !p.character.empty() ? p.character : p.luigi ? "Luigi" : "Mario";
        look::TextCentered(dl, look::Regular, 14 * S, cx, y + 114 * S, C(start::kTextDim), look::Fit(look::Regular, 14 * S, who, cw - 20 * S).c_str());
        if (!p.character.empty() && !has) look::TextCentered(dl, look::Regular, 12 * S, cx, y + 134 * S, C(start::kTextFaint), look::Fit(look::Regular, 12 * S, tr("Not on this device"), cw - 16 * S).c_str());
    }
}

// "Play as": Mario, Luigi and the characters that are here, one after the other.
void DrawWho(ImDrawList* dl, const Model& m, float x, float y, float w)
{
    std::vector<std::string> names = {"", "luigi"};
    names.insert(names.end(), m.characters.begin(), m.characters.end());
    const std::string now_ = Get("game.player");
    const int count = (int)names.size(), at = (int)(std::find(names.begin(), names.end(), now_) - names.begin()) % count;
    const float h = 58 * S, iz = 34 * S, az = 34 * S;
    const ImVec2 a(x, y), b(x + w, y + h);
    dl->AddRectFilled(a, b, C(start::kSurface), 10 * S);
    dl->AddRect(a, b, C(start::kBorder), 10 * S, 0, std::max(1.0f, S));
    look::Text(dl, look::SemiBold, 15 * S, ImVec2(x + 18 * S, y + h / 2 - 9 * S), C(start::kTextDim), tr("Play as"));
    int step = 0;
    const float right = b.x - 12 * S, left = x + w * 0.42f;
    const auto arrow = [&](float px, int way) {
        const ImVec2 aa(px, y + (h - az) / 2), ab(px + az, y + (h + az) / 2);
        const bool over = Over(aa, ab);
        if (over || (cursor && item == TogetherWho)) dl->AddRectFilled(aa, ab, C(start::kSurfaceHigh), 8 * S);
        const ImVec2 c((aa.x + ab.x) / 2, y + h / 2);
        const float r = 6 * S;
        dl->AddTriangleFilled(ImVec2(c.x + way * r, c.y), ImVec2(c.x - way * r * 0.7f, c.y - r), ImVec2(c.x - way * r * 0.7f, c.y + r), C(over ? start::kText : start::kTextDim));
        if (over && ImGui::GetIO().MouseClicked[0]) item = TogetherWho, step = way;
    };
    arrow(left, -1), arrow(right - az, 1);
    if (item == TogetherWho && (nav[Left] || nav[Right] || nav[Accept])) step = nav[Left] ? -1 : 1;
    Ring(dl, TogetherWho, a, b, 10 * S);
    const std::string shown_ = at == 0 ? "Mario" : at == 1 ? "Luigi" : names[(size_t)at];
    const float room = right - left - 2 * az - iz - 30 * S;
    const std::string text = look::Fit(look::SemiBold, 17 * S, shown_, room);
    const float tw = look::Measure(look::SemiBold, 17 * S, text.c_str()).x, tx = (left + right - tw - iz - 10 * S) / 2;
    DrawHead(dl, m, at > 1 ? names[(size_t)at] : "", at == 1, 0, ImVec2(tx + iz / 2, y + h / 2), iz);
    look::Text(dl, look::SemiBold, 17 * S, ImVec2(tx + iz + 10 * S, y + h / 2 - 11 * S), C(start::kText), text.c_str());
    if (step) PlayAs(names[(size_t)((at + step + count) % count)]);
}

void DrawTogetherPage(ImDrawList* dl, const Model& m, ImVec2 size, double now)
{
    using coop::Phase;
    const coop::View& v = m.coop;
    const bool inRoom = v.phase == Phase::Room || v.phase == Phase::Starting || v.phase == Phase::Begins, starting = inRoom && v.phase != Phase::Room;
    const bool lobby = v.phase == Phase::Off || v.phase == Phase::Failed, coding = !lobby && !inRoom && v.online && !v.host;
    if (coding != typesCode)
    {
        typesCode = coding;
        codeTyped.clear();
        padAt = 0;
        byCode = false;
        roomOn.clear(), roomTop = 0;
        item = coding ? (int)TogetherByCode : (int)TogetherJoinOnline;
    }
    if (naming && !lobby) naming = false;
    const float w = std::min(size.x - 112 * S, 860 * S), x = (size.x - w) / 2, cx = size.x / 2, bh = 48 * S;

    // Where each direction leads.
    const bool ready_ = inRoom && v.host && v.Count() >= 2 && !starting;
    if (!naming && !coding)
    {
        std::vector<std::vector<int>> rows = {{TogetherBack}};
        if (lobby) rows.push_back({TogetherName, TogetherWho}), rows.push_back({TogetherOpen}), rows.push_back({TogetherHostOnline, TogetherJoinOnline, TogetherHostLocal, TogetherJoinLocal});
        else if (inRoom)
        {
            if (v.host && v.online) rows.push_back({TogetherCopy});
            rows.push_back({TogetherWho});
            if (ready_) rows.push_back({TogetherLeave, TogetherGo});
            else rows.push_back({TogetherLeave});
        }
        else rows.push_back({TogetherLeave});
        size_t r = 0, c = 0;
        bool found = false;
        for (size_t i = 0; i < rows.size(); i++)
            for (size_t k = 0; k < rows[i].size(); k++)
                if (rows[i][k] == item) r = i, c = k, found = true;
        if (!found) r = rows.size() - 1, c = lobby ? 0 : rows[r].size() - 1;
        // (once everybody can begin, the cursor goes to it)
        static bool wasReady = false;
        if (ready_ && !wasReady) r = rows.size() - 1, c = 1;
        wasReady = ready_;
        // (in the lobby who can come in belongs to the left half only)
        if (nav[Up] && r)
        {
            const bool right = lobby && r == 3 && c >= 2;
            r -= right ? 2 : 1;
            c = right ? 1 : lobby && r <= 2 ? 0 : std::min(c, rows[r].size() - 1);
        }
        else if (nav[Down] && r + 1 < rows.size())
        {
            const bool right = lobby && r == 1 && c == 1;
            r += right ? 2 : 1;
            c = right ? 2 : lobby ? 0 : rows[r].size() - 1;
        }
        else if (rows[r][c] == TogetherOpen)
        {
            if (nav[Left] || nav[Right]) SetOpensRoom(!OpensRoom());
        }
        else if (rows[r][c] != TogetherWho || !inRoom)
        {
            // (in the lobby the character is beside the name: left and right change it, and lead out of it with nothing before it)
            if (nav[Left] && c && rows[r][c] != TogetherWho) c--;
            else if (nav[Right] && c + 1 < rows[r].size()) c++, nav[Right] = false;
        }
        if (found || nav[Up] || nav[Down] || r + 1 == rows.size()) item = rows[r][c];
    }
    DrawBrand(dl);
    const float bz = 36 * S;
    const bool back = DrawRound(dl, ItemBack, look::Back, ImVec2(size.x - 28 * S - bz, 18 * S), bz, tr("Back"), size.x) || nav[Back];
    if (back && naming) return NameDone();
    if (back && coding && byCode && !codeBusy)
    {
        byCode = false;                 // (to the open rooms)
        item = TogetherByCode;
        return;
    }
    if (back && !lobby) { requests.push_back({Act::CoopLeave}); return; }
    if (back)
    {
        screen = Screen::Start;
        item = ItemTogether;
        return;
    }
    look::Text(dl, look::Bold, 26 * S, ImVec2(x, 84 * S), C(start::kText), tr("Play together"));
    float y = 124 * S;

    if (naming)
    {
        look::TextCentered(dl, look::SemiBold, 17 * S, cx, y + 20 * S, C(start::kTextDim), tr("Your name"));
        const std::string name = PlayerName();
        const ImVec2 a(cx - 190 * S, y + 52 * S), b(cx + 190 * S, y + 104 * S);
        dl->AddRectFilled(a, b, C(start::kSurface), 10 * S);
        dl->AddRect(a, b, C(start::kGold), 10 * S, 0, std::max(1.0f, 1.5f * S));
        const float tw = look::Measure(look::SemiBold, 22 * S, name.c_str()).x;
        look::Text(dl, look::SemiBold, 22 * S, ImVec2(cx - tw / 2, y + 65 * S), C(start::kText), name.c_str());
        if (std::fmod(now, 1.0) < 0.6) dl->AddRectFilled(ImVec2(cx + tw / 2 + 3 * S, y + 64 * S), ImVec2(cx + tw / 2 + 5 * S, y + 92 * S), C(start::kGold));
        // (large at the beginning of a word)
        const int count = (int)strlen(kNameLetters), i = DrawLetters(dl, cx, y + 128 * S, kNameLetters, 9, !name.empty() && name.back() != ' ', {tr("Space"), tr("Delete"), tr("Done")}, false);
        if (i >= 0 && i < count) NameAdd(std::string(1, !name.empty() && name.back() != ' ' ? (char)tolower(kNameLetters[i]) : kNameLetters[i]));
        else if (i == count) NameAdd(" ");
        else if (i == count + 1) NameDelete();
        else if (i == count + 2) NameDone();
        return;
    }
    if (coding && !byCode)
    {
        const together::OnlineView& o = m.online;
        codeBusy = v.phase == Phase::Joining || o.phase == together::OnlineView::Connecting;
        look::TextCentered(dl, look::SemiBold, 17 * S, cx, y + 8 * S, C(start::kTextDim), tr("Open rooms"));
        y += 42 * S;
        const float rh = 52 * S, gap = 8 * S, below = 34 * S + bh + 30 * S, rw = std::min(w, 620 * S), rx = cx - rw / 2;
        const size_t fit = (size_t)std::clamp((size.y - y - below) / (rh + gap), 1.0f, 8.0f);
        // (the cursor stays on its room when the list changes; with the mouse item is what was pressed)
        static std::vector<std::string> were;
        if (item >= TogetherRoom && item < TogetherRoom + (int)were.size()) roomOn = were[(size_t)(item - TogetherRoom)];
        else if (item == TogetherByCode) roomOn.clear();
        const size_t at = MoveInRooms(o.rooms, fit, !codeBusy && nav[Up] && item != ItemBack, !codeBusy && nav[Down] && item != ItemBack);
        if (item != ItemBack || nav[Down]) item = at < o.rooms.size() ? TogetherRoom + (int)at : (int)TogetherByCode;
        were.clear();
        for (const together::OpenRoom& r : o.rooms) were.push_back(r.code);
        const float before = shown;
        if (codeBusy) shown *= 0.45f;
        std::string join;
        for (size_t i = roomTop; i < std::min(o.rooms.size(), roomTop + fit); i++)
        {
            const together::OpenRoom& r = o.rooms[i];
            const ImVec2 a(rx, y + (float)(i - roomTop) * (rh + gap)), b(rx + rw, a.y + rh);
            bool hot = false;
            const bool hit = Pressable(TogetherRoom + (int)i, a, b, hot);
            dl->AddRectFilled(a, b, C(hot ? start::kSurfaceHigh : start::kSurface), 10 * S);
            dl->AddRect(a, b, C(start::kBorder), 10 * S, 0, std::max(1.0f, S));
            Ring(dl, TogetherRoom + (int)i, a, b, 10 * S);
            const std::string many = std::to_string(r.players) + "/" + std::to_string(r.most);
            const float mw = look::Measure(look::SemiBold, 17 * S, many.c_str()).x;
            look::Text(dl, look::SemiBold, 17 * S, ImVec2(a.x + 20 * S, a.y + rh / 2 - 11 * S), C(start::kText), look::Fit(look::SemiBold, 17 * S, r.name.empty() ? tr("Player") : r.name, rw - 70 * S - mw).c_str());
            look::Text(dl, look::SemiBold, 17 * S, ImVec2(b.x - 20 * S - mw, a.y + rh / 2 - 11 * S), C(start::kTextDim), many.c_str());
            if (hit && !codeBusy) join = r.code;
        }
        shown = before;
        const size_t lines = std::max<size_t>(std::min(o.rooms.size(), fit), std::min<size_t>(fit, 3));
        if (o.rooms.empty()) look::TextCentered(dl, look::Regular, 16 * S, cx, y + (float)lines * (rh + gap) / 2 - 14 * S, C(start::kTextDim), look::Fit(look::Regular, 16 * S, RoomsText(o), w).c_str());
        y += (float)lines * (rh + gap);
        std::string line = o.rooms.empty() ? "" : RoomsText(o);
        if (codeBusy) line = Dots("Connecting", now);
        else if (!o.trouble.empty()) line = tr(o.trouble);
        if (!line.empty()) look::TextCentered(dl, look::Regular, 15 * S, cx, y, C(codeBusy ? start::kText : o.trouble.empty() ? start::kTextFaint : start::kBad), look::Fit(look::Regular, 15 * S, line, w).c_str());
        y += 34 * S;
        if (DrawButton(dl, TogetherByCode, tr("Enter a code"), ImVec2(cx - 115 * S, y), ImVec2(230 * S, bh), Kind::Secondary, look::None, 15.5f * S) && !codeBusy)
        {
            byCode = true;
            codeTyped.clear();
            padAt = 0;
            item = TogetherLetter;
        }
        else if (!join.empty()) requests.push_back({Act::EnterCode, 0, join});
        return;
    }
    if (coding)
    {
        codeBusy = v.phase == Phase::Joining || m.online.phase == together::OnlineView::Connecting;
        look::TextCentered(dl, look::SemiBold, 17 * S, cx, y + 8 * S, C(start::kTextDim), tr("Room code"));
        const float across = 52 * S, gap = 10 * S, all = 6 * across + 5 * gap;
        for (size_t i = 0; i < together::kCodeLength; i++)
        {
            const ImVec2 a(cx - all / 2 + i * (across + gap), y + 38 * S), b(a.x + across, a.y + 60 * S);
            dl->AddRectFilled(a, b, C(start::kSurface), 8 * S);
            dl->AddRect(a, b, C(!codeBusy && i == codeTyped.size() ? start::kGold : start::kBorder), 8 * S, 0, std::max(1.0f, 1.5f * S));
            if (i < codeTyped.size()) look::TextCentered(dl, look::Bold, 34 * S, (a.x + b.x) / 2, a.y + 10 * S, C(start::kText), std::string(1, codeTyped[i]).c_str());
        }
        y += 112 * S;
        if (codeBusy) look::TextCentered(dl, look::Regular, 15 * S, cx, y, C(start::kText), (std::string(tr("Connecting")) + std::string(1 + (size_t)(now * 2.5) % 3, '.')).c_str());
        else if (!m.online.trouble.empty()) look::TextCentered(dl, look::Regular, 15 * S, cx, y, C(start::kBad), look::Fit(look::Regular, 15 * S, tr(m.online.trouble), w).c_str());
        const int i = DrawLetters(dl, cx, y + 34 * S, kCodeLetters, kCodeAcross, false, {tr("Paste"), tr("Delete")}, codeBusy);
        if (i >= 0 && i < kCodeCount) CodeAdd(std::string(1, kCodeLetters[i]));
        else if (i == kCodeCount) CodePaste();
        else if (i == kCodeCount + 1) CodeDelete();
        return;
    }
    if (lobby)
    {
        look::Text(dl, look::Regular, 15 * S, ImVec2(x, y), C(start::kTextDim), look::Fit(look::Regular, 15 * S, tr("The whole game for 2 to 4 players, each on their own device."), w).c_str());
        y += 44 * S;
        const float half = (w - 16 * S) / 2, h = 58 * S;
        const ImVec2 a(x, y), b(x + half, y + h);
        bool hot = false;
        const bool hit = Pressable(TogetherName, a, b, hot);
        dl->AddRectFilled(a, b, C(hot ? start::kSurfaceHigh : start::kSurface), 10 * S);
        dl->AddRect(a, b, C(start::kBorder), 10 * S, 0, std::max(1.0f, S));
        Ring(dl, TogetherName, a, b, 10 * S);
        look::Text(dl, look::SemiBold, 15 * S, ImVec2(x + 18 * S, y + h / 2 - 9 * S), C(start::kTextDim), tr("Your name"));
        const std::string name = PlayerName().empty() ? tr("Choose") : PlayerName();
        const std::string fits = look::Fit(look::SemiBold, 17 * S, name, half * 0.56f);
        look::Text(dl, look::SemiBold, 17 * S, ImVec2(b.x - 18 * S - look::Measure(look::SemiBold, 17 * S, fits.c_str()).x, y + h / 2 - 11 * S), C(PlayerName().empty() ? start::kTextFaint : start::kText), fits.c_str());
        if (hit)
        {
            naming = true;
            padAt = 0;
            item = TogetherLetter;
            SDL_StartTextInput();
            return;
        }
        DrawWho(dl, m, x + half + 16 * S, y, half);
        y += h + 22 * S;
        struct Way { const char *name, *about; int host, join; const char* joins; };
        const Way ways[] = {{tr("Online"), tr("From anywhere."), TogetherHostOnline, TogetherJoinOnline, tr("Join a room")},
                            {tr("Local network"), tr("Everybody on the same network."), TogetherHostLocal, TogetherJoinLocal, tr("Join a room")}};
        const float ph = 206 * S;
        for (int i = 0; i < 2; i++)
        {
            const Way& o = ways[i];
            const float px = x + i * (half + 16 * S), in = 20 * S, bw = (half - 2 * in - 12 * S) / 2;
            dl->AddRectFilled(ImVec2(px, y), ImVec2(px + half, y + ph), C(start::kSurface), 12 * S);
            dl->AddRect(ImVec2(px, y), ImVec2(px + half, y + ph), C(start::kBorder), 12 * S, 0, std::max(1.0f, S));
            look::Text(dl, look::Bold, 20 * S, ImVec2(px + in, y + 20 * S), C(start::kText), o.name);
            look::Text(dl, look::Regular, 14 * S, ImVec2(px + in, y + 52 * S), C(start::kTextDim), look::Fit(look::Regular, 14 * S, o.about, half - 2 * in).c_str());
            if (!i)
            {
                // Who can come into the room: a press or left and right change it.
                const ImVec2 a(px + in - 8 * S, y + 82 * S), b(px + half - in + 8 * S, a.y + 38 * S);
                bool hot = false;
                if (Pressable(TogetherOpen, a, b, hot)) SetOpensRoom(!OpensRoom());
                if (hot) dl->AddRectFilled(a, b, C(start::kSurfaceHigh), 8 * S);
                Ring(dl, TogetherOpen, a, b, 8 * S);
                const std::string label = tr("Who can join?"), value = tr(OpensRoom() ? "Everybody" : "With the code");
                const float vw = look::Measure(look::SemiBold, 15 * S, value.c_str()).x, ty = a.y + 9 * S, my = (a.y + b.y) / 2, right = b.x - 8 * S;
                look::Text(dl, look::Regular, 15 * S, ImVec2(a.x + 8 * S, ty), C(start::kTextDim), look::Fit(look::Regular, 15 * S, label, b.x - a.x - vw - 70 * S).c_str());
                look::Text(dl, look::SemiBold, 15 * S, ImVec2(right - 16 * S - vw, ty), C(start::kText), value.c_str());
                dl->AddTriangleFilled(ImVec2(right - 7 * S, my - 5 * S), ImVec2(right - 7 * S, my + 5 * S), ImVec2(right, my), C(start::kGold));
                const float lx = right - 25 * S - vw;
                dl->AddTriangleFilled(ImVec2(lx, my - 5 * S), ImVec2(lx, my + 5 * S), ImVec2(lx - 7 * S, my), C(start::kGold));
            }
            const float by = y + ph - in - bh;
            if (DrawButton(dl, o.host, tr("Create a room"), ImVec2(px + in, by), ImVec2(bw, bh), Kind::Primary, look::None, 15.5f * S)) requests.push_back({Act::CoopHost, i == 0});
            if (DrawButton(dl, o.join, o.joins, ImVec2(px + in + bw + 12 * S, by), ImVec2(bw, bh), Kind::Secondary, look::None, 15.5f * S)) requests.push_back({Act::CoopJoin, i == 0});
        }
        y += ph + 22 * S;
        if (v.phase == Phase::Failed) look::Text(dl, look::SemiBold, 15 * S, ImVec2(x, y), C(start::kBad), look::Fit(look::SemiBold, 15 * S, tr(v.trouble), w).c_str()), y += 28 * S;
        look::Text(dl, look::Regular, 14 * S, ImVec2(x, y), C(start::kTextFaint), look::Fit(look::Regular, 14 * S, tr("Whoever creates the room plays on with their own save file."), w).c_str());
        look::Text(dl, look::Regular, 14 * S, ImVec2(x, y + 22 * S), C(start::kTextFaint), look::Fit(look::Regular, 14 * S, tr("Everybody needs the same version of Replumbed, the same game and the same level mod."), w).c_str());
        return;
    }
    if (!inRoom)
    {
        // (on the way: a room is being opened, or one is looked for on the network)
        const std::string text = std::string(tr(v.host ? "Opening a room..." : v.phase == Phase::Joining ? "Connecting" : "Looking for a room on this network..."));
        look::TextCentered(dl, look::SemiBold, 20 * S, cx, size.y * 0.42f, C(start::kText), text.c_str());
        if (DrawButton(dl, TogetherLeave, tr("Cancel"), ImVec2(cx - 90 * S, size.y * 0.42f + 60 * S), ImVec2(180 * S, bh), Kind::Secondary, look::None, 16 * S)) requests.push_back({Act::CoopLeave});
        return;
    }
    // ---- the room
    if (v.online && v.host)
    {
        look::Text(dl, look::SemiBold, 16 * S, ImVec2(x, y + 22 * S), C(start::kTextDim), tr("Room code"));
        const float across = 42 * S, gap = 8 * S, from = x + look::Measure(look::SemiBold, 16 * S, tr("Room code")).x + 24 * S;
        for (size_t i = 0; i < together::kCodeLength; i++)
        {
            const ImVec2 a(from + i * (across + gap), y + 6 * S), b(a.x + across, a.y + 50 * S);
            dl->AddRectFilled(a, b, C(start::kSurfaceHigh), 8 * S);
            if (i < v.room.code.size()) look::TextCentered(dl, look::Bold, 28 * S, (a.x + b.x) / 2, a.y + 8 * S, C(start::kGold), std::string(1, v.room.code[i]).c_str());
        }
        static double copied = -10;
        if (DrawButton(dl, TogetherCopy, tr(now - copied < 2.0 ? "Copied" : "Copy"), ImVec2(from + 6 * (across + gap) + 12 * S, y + 9 * S), ImVec2(130 * S, 44 * S), Kind::Secondary, now - copied < 2.0 ? look::Check : look::None, 15 * S))
        {
            SDL_SetClipboardText(v.room.code.c_str());
            copied = now;
        }
        if (v.room.open)
        {
            const float fx = from + 6 * (across + gap) + 158 * S;
            look::Text(dl, look::Regular, 15 * S, ImVec2(fx, y + 23 * S), C(start::kTextDim), look::Fit(look::Regular, 15 * S, tr("Everybody can join."), x + w - fx).c_str());
        }
    }
    else look::Text(dl, look::Regular, 16 * S, ImVec2(x, y + 22 * S), C(start::kTextDim), tr(!v.host ? "You're in the room." : "Others on this network can join now."));
    y += 78 * S;
    const float ph = 158 * S;
    DrawPlayers(dl, m, x, y, w, ph);
    y += ph + 18 * S;
    DrawWho(dl, m, x, y, w);
    y += 58 * S + 24 * S;
    if (starting)
    {
        look::Text(dl, look::SemiBold, 16 * S, ImVec2(x, y), C(start::kText), tr("The game starts..."));
        Bar(dl, ImVec2(x, y + 32 * S), w, v.phase == Phase::Begins ? 1.0f : v.progress);
        return;
    }
    if (DrawButton(dl, TogetherLeave, tr("Leave the room"), ImVec2(x, y), ImVec2(190 * S, bh), Kind::Secondary, look::None, 15.5f * S)) requests.push_back({Act::CoopLeave});
    if (ready_)
    {
        if (DrawButton(dl, TogetherGo, tr("Start the game"), ImVec2(x + w - 230 * S, y), ImVec2(230 * S, bh), Kind::Primary, look::Play, 17 * S)) requests.push_back({Act::CoopStart});
        return;
    }
    const std::string wait = v.host ? tr("Waiting for other players...") : tr("The first player starts the game.");
    look::Text(dl, look::Regular, 15.5f * S, ImVec2(x + w - look::Measure(look::Regular, 15.5f * S, wait.c_str()).x, y + bh / 2 - 10 * S), C(start::kTextDim), wait.c_str());
}

}

// ---------------------------------------------------------------- interface

bool Init(SDL_Window* w, SDL_GLContext context)
{
    window = w;
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags &= ~(ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad);
    // (the pointer is this file's: hidden after 10 seconds without moving)
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    if (!ImGui_ImplSDL2_InitForOpenGL(window, context) || !ImGui_ImplOpenGL3_Init(gles::Active() ? "#version 300 es" : "#version 330 core"))
    {
        fprintf(stderr, "menu: error: Dear ImGui did not start: no menu\n");
        ImGui::DestroyContext();
        return false;
    }
    // (the backend opens controllers for ImGui's own navigation: not used)
    ImGui_ImplSDL2_SetGamepadMode(ImGui_ImplSDL2_GamepadMode_Manual, nullptr, 0);
    look::Init();
    fprintf(stderr, "menu: ready (Dear ImGui %s)\n", IMGUI_VERSION);
    ready = true;
    return true;
}

void Shutdown()
{
    if (!ready) return;
    for (SlotView& v : slots)
        if (v.tex) glDeleteTextures(1, &v.tex), v.tex = 0;
    for (const auto& [id, p] : storePictures) look::Drop(p.second);
    storePictures.clear();
    DropFaces();
    look::Shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    ready = false;
}

bool Ready() { return ready; }

void UseElements(const std::string& pack)
{
    if (ready) look::UseLettering(pack);
}

bool Event(const SDL_Event& e)
{
    if (!ready) return false;
    if (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEWHEEL)
    {
        lastMouse = Clock();
        if (!cursorShown) { SDL_ShowCursor(SDL_ENABLE); cursorShown = true; }
        if (open || Asks()) usingPad = cursor = false;
    }
    if (open && e.type == SDL_KEYDOWN && !e.key.repeat && controls::CaptureKey(e.key.keysym.scancode))
    {
        keysSkip = 2;
        return true;
    }
    if (open && typing != Field::None && (e.type == SDL_KEYDOWN || e.type == SDL_TEXTINPUT))
    {
        TypeEvent(e);
        return true;
    }
    if (Asks() && sheet == Sheet::Code && e.type == SDL_KEYDOWN && (byCode || !codeBusy) && CodeKey(e)) return byCode = true;   // (from the list too)
    if (open && screen == Screen::Together && naming && (e.type == SDL_KEYDOWN || e.type == SDL_TEXTINPUT) && NameKey(e)) return true;
    if (open && screen == Screen::Together && typesCode && e.type == SDL_KEYDOWN && (byCode || !codeBusy) && CodeKey(e)) return byCode = true;
    ImGui_ImplSDL2_ProcessEvent(&e);
    if (!open && !Asks()) return false;
    switch (e.type)
    {
    case SDL_KEYDOWN:
    case SDL_KEYUP:
    case SDL_TEXTINPUT:
    case SDL_MOUSEMOTION:
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
    case SDL_MOUSEWHEEL: return true;
    default: return false;
    }
}

void Drag(float y, bool held)
{
    if (held && !dragHeld) dragSpeed = 0;
    dragCame += y;
    dragHeld = held;
}

void Open(bool asLauncher)
{
    open = true;
    launcher = asLauncher;
    screen = asLauncher ? Screen::Start : Screen::Settings;
    item = ItemPlay;
    if (!Shows(tab)) tab = asLauncher ? TabPrelaunch : TabGame;
    onTabs = true;
    plateThere = false;
    quitAsked = 0;
    pageSince = Clock();
    padBlocked = true;
    keysSkip = 1;
    slotsDirty = true;
    if (!launcher && tab == TabMods) requests.push_back({Act::LookForMods});
    memset(navHeld, 0, sizeof navHeld);
}

void Close()
{
    open = false;
    if (hotkeys::Capturing()) hotkeys::CaptureCancel();
    if (controls::Capturing()) controls::CaptureCancel();
    grid.active = grid.carrying = false;
    typing = Field::None;
    naming = typesCode = false;
    if (phoneCode) phoneCode = false, retro::PhoneStop();
}

bool IsOpen() { return open; }
bool IsLauncher() { return open && launcher; }
bool Asks() { return !open && sheet != Sheet::None; }

void Toast(const std::string& text, double seconds)
{
    const double now = Clock();
    if (messages.size() >= 3) messages.erase(messages.begin());
    messages.push_back({text, now, now + seconds});
}

void Award(int achievement) { awards.push_back({achievement, 0}); }

int Slot() { return SlotNow(); }

void SetSlot(int slot)
{
    Set("states.slot", std::to_string(std::clamp(slot, 1, states::kSlots)), "1");
}

void Frame(Model& m, int dw, int dh, double now)
{
    if (!ready) return;
    settings = m.settings;
    const bool localeChanged = tr.locale != m.text.locale;
    tr = m.text;
    modded = !m.mod.empty(), ownScreens = m.ownScreens, dsMode = m.dsMode && Get("display.ds_mode", "0") == "1";
    windowH = dh;
    // Rebuild the atlas when switching cartridges or resizing the window.
    // (on a phone's small screen all of it is a little larger)
    const float larger = touch::Here() ? 1.25f : 1.0f;
    const float want = std::clamp(std::min(std::max(1, dh) * larger / 720.0f, std::max(1, dw) / 1100.0f), 0.4f, 6.0f);
    if (localeChanged || std::fabs(want - fontsFor) > fontsFor * 0.01f)
    {
        look::BuildFonts(want, tr.locale);
        ImGui_ImplOpenGL3_DestroyFontsTexture();
        ImGui_ImplOpenGL3_CreateFontsTexture();
        fontsFor = want;
    }
    if (const std::string r = hotkeys::TakeCaptureResult(); !r.empty())
    {
        if (!open) Toast(r, 3.5);
        if (settings) hotkeys::Store(*settings);
        requests.push_back({Act::SettingChanged, 0, "hotkeys"});
    }
    controls::CapturePads(m.pads, now);
    if (std::string r; controls::TakeChanged(r))
    {
        if (!r.empty() && !open) Toast(r, 3.5);         // (in the settings its row shows it)
        if (settings) controls::Store(*settings);
        requests.push_back({Act::SettingChanged, 0, "controls"});
    }
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    if (recordClock >= 0) ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame();
    ImGuiIO& io = ImGui::GetIO();
    const ImVec2 size = io.DisplaySize;
    S = std::min(size.y * larger / 720.0f, size.x / 1100.0f);
    K = std::min(size.y * larger / 720.0f, size.x / 1280.0f);
    TakeDrag();
    if (typing == Field::None && !naming && SDL_HasScreenKeyboardSupport() && SDL_IsTextInputActive()) SDL_StopTextInput();
    // The pointer hides after 10 seconds without moving.
    if (cursorShown && now - lastMouse > 10.0)
    {
        SDL_ShowCursor(SDL_DISABLE);
        cursorShown = false;
    }
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    listens = {};
    DrawTexts(dl, m);
    if (open)
    {
        ReadNav(m, now);
        PhoneCodeInput();
        if (std::string why; const int came = retro::Outcome(loginAsked, why))
        {
            loginAsked = 0;
            if (came > 0) LoggedIn();
        }
        if (launcher) dl->AddRectFilled(ImVec2(0, 0), size, C(start::kBack));
        switch (screen)
        {
        case Screen::Start: DrawStart(dl, m, size); break;
        case Screen::Files: DrawFiles(dl, m, size); break;
        case Screen::Mods: DrawMods(dl, m, size); break;
        case Screen::Store: DrawStore(dl, m, size); break;
        case Screen::Browse: DrawBrowser(dl, m, size); break;
        case Screen::Update: DrawUpdate(dl, m, size); break;
        case Screen::Settings: DrawSettings(dl, m, size, now); break;
        case Screen::Together: DrawTogetherPage(dl, m, size, now); break;
        }
        if (io.MouseReleased[0]) itemClicked = false;
    }
    else if (Asks()) ReadNav(m, now);
    if (!open) touch::Draw(dl);
    DrawTitlePrompt(dl, m, size, now);
    DrawTogether(dl, m, size, now);
    DrawPhoneCode(dl, size);
    DrawRewind(dl, m, size);
    DrawAwards(dl, size, now);
    DrawMessages(dl, size, now);
    DrawCountdown(dl, size, now);
    ImGui::Render();
}

void Render()
{
    if (ready && ImGui::GetDrawData()) ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

std::vector<Request> Take()
{
    std::vector<Request> r;
    r.swap(requests);
    return r;
}

bool WantsMouse() { return open || Asks(); }

// (tests) Before the game: the start screen's three, then the settings'.
int PageCount() { return launcher ? 3 + TabCount - 2 : TabCount - 1; }

bool AddsMods() { return open && launcher && screen == Screen::Mods; }
bool ShowsStore() { return open && (launcher ? screen == Screen::Store : screen == Screen::Settings && tab == TabMods); }
void ForgetFaces() { facesOld = true; }
Listening Listens() { return listens; }

void ShowPage(int page)
{
    page = std::clamp(page, 0, PageCount() - 1);
    onTabs = false;
    if (launcher && page < 3)
    {
        screen = page == 2 ? Screen::Mods : page ? Screen::Files : Screen::Start;
        return;
    }
    screen = Screen::Settings;
    int left = launcher ? page - 3 : page;
    for (int t = 0; t < TabCount; t++)
        if (Shows(t) && left-- == 0) SwitchTab(t);
}

void ShowUpdate()
{
    if (!launcher) return;
    screen = Screen::Update;
    item = ItemInstall;
}

void ShowTogether()
{
    if (!launcher) return;
    screen = Screen::Together;
    item = kTogetherFirst;
}

void OpenFolder(const std::string& path)
{
#ifdef _WIN32
    const int n = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    std::wstring wpath((size_t)std::max(0, n - 1), L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, wpath.data(), n);
    ShellExecuteW(nullptr, L"open", wpath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#elif defined(__ANDROID__)
    if (!droid::OpenFolder()) Toast(tr("The phone's file manager can't show it"));
#elif defined(__APPLE__)
    const std::string cmd = "open '" + path + "' &";
    if (system(cmd.c_str()) != 0) Toast(std::string(tr("Could not open ")) + path);
#else
    const std::string cmd = "xdg-open '" + path + "' >/dev/null 2>&1 &";
    if (system(cmd.c_str()) != 0) Toast(std::string(tr("Could not open ")) + path);
#endif
}
}
