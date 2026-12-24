// The launcher and the in-game menu (ui.h).
//
// The look follows the game's: a sky-blue world with green hills and a brick ground behind the
// launcher, ? block gold for what is chosen, Mario's red for the page tabs, white text with a
// dark outline as the game's own. Everything is drawn here with ImGui's draw lists (no ImGui
// widgets: the rows, their navigation and their look are this file's).
//
// Copyright (C) 2026 the nsmb-ds-recomp authors. GPL-3.0-or-later.
#include "ui.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <SDL_syswm.h>
#endif

#include "imgui.h"
#include "backends/imgui_impl_opengl3.h"
#include "backends/imgui_impl_sdl2.h"
#include "frontend/glad/glad.h"

#include "controls.h"
#include "hotkeys.h"
#include "hud.h"
#include "savestate.h"

namespace ui
{
namespace
{
// ---------------------------------------------------------------- the look

constexpr ImU32 kSkyTop = IM_COL32(72, 128, 248, 255);
constexpr ImU32 kSkyBottom = IM_COL32(150, 196, 255, 255);
constexpr ImU32 kGold = IM_COL32(252, 188, 20, 255);       // a ? block
constexpr ImU32 kGoldLight = IM_COL32(255, 226, 120, 255);
constexpr ImU32 kGoldDark = IM_COL32(200, 118, 0, 255);
constexpr ImU32 kBrown = IM_COL32(110, 52, 8, 255);
constexpr ImU32 kRed = IM_COL32(226, 40, 32, 255);          // Mario's cap
constexpr ImU32 kRedDark = IM_COL32(140, 16, 16, 255);
constexpr ImU32 kGreen = IM_COL32(40, 184, 40, 255);
constexpr ImU32 kGreenDark = IM_COL32(16, 112, 24, 255);
constexpr ImU32 kInk = IM_COL32(20, 14, 10, 255);           // the outline of the game's text
constexpr ImU32 kWhite = IM_COL32(255, 255, 255, 255);
constexpr ImU32 kDim = IM_COL32(186, 200, 236, 255);
constexpr ImU32 kPanelTop = IM_COL32(28, 54, 150, 255);
constexpr ImU32 kPanelBottom = IM_COL32(10, 22, 78, 255);
constexpr ImU32 kBad = IM_COL32(255, 120, 100, 255);
constexpr ImU32 kGood = IM_COL32(150, 240, 120, 255);

// The program's clock (main.cpp's Now()): seconds.
double Clock() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

ImU32 Alpha(ImU32 c, float a)
{
    const int v = (int)std::clamp(a * (float)((c >> IM_COL32_A_SHIFT) & 0xFF), 0.0f, 255.0f);
    return (c & ~IM_COL32_A_MASK) | ((ImU32)v << IM_COL32_A_SHIFT);
}

SDL_Window* window = nullptr;
bool ready = false;
bool open = false, launcher = false;
float S = 1.0f;   // the scale: 1 at 1080 lines

// Fonts: a rounded heavy face like the game's lettering, from the system (none is shipped).
std::vector<unsigned char> fontData;
std::string fontPath;
ImFont* fBody = nullptr;
ImFont* fSmall = nullptr;
ImFont* fBig = nullptr;
ImFont* fTitle = nullptr;
float fontsFor = 0.0f;

bool LoadFontFile()
{
    std::vector<std::string> list;
    if (const char* f = getenv("NSMB_UI_FONT")) list.push_back(f);
#ifdef _WIN32
    char windir[MAX_PATH] = "C:\\Windows";
    GetWindowsDirectoryA(windir, sizeof windir);
    for (const char* f : {"ARLRDBD.TTF", "seguibl.ttf", "segoeuib.ttf", "arialbd.ttf"})
        list.push_back(std::string(windir) + "\\Fonts\\" + f);
#elif defined(__APPLE__)
    for (const char* f : {"/System/Library/Fonts/Supplemental/Arial Rounded Bold.ttf", "/System/Library/Fonts/Supplemental/Arial Bold.ttf",
                          "/Library/Fonts/Arial Rounded Bold.ttf"})
        list.push_back(f);
#else
    if (char* base = SDL_GetBasePath())
    {
        list.push_back(std::string(base) + "font.ttf");
        list.push_back(std::string(base) + "../share/nsmb-pc/font.ttf");
        SDL_free(base);
    }
    for (const char* f : {"/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
                          "/usr/share/fonts/noto/NotoSans-Black.ttf", "/usr/share/fonts/noto/NotoSans-Bold.ttf",
                          "/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf", "/usr/share/fonts/liberation/LiberationSans-Bold.ttf",
                          "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf"})
        list.push_back(f);
#endif
    for (const std::string& path : list)
    {
        FILE* f = fopen(path.c_str(), "rb");
        if (!f) continue;
        fseek(f, 0, SEEK_END);
        const long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        fontData.resize(n > 0 ? (size_t)n : 0);
        const bool ok = n > 0 && fread(fontData.data(), 1, fontData.size(), f) == fontData.size();
        fclose(f);
        if (ok)
        {
            fontPath = path;
            return true;
        }
    }
    fontData.clear();
    return false;
}

void BuildFonts(float scale)
{
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    auto add = [&](float px) -> ImFont* {
        if (fontData.empty())
        {
            ImFontConfig cfg;
            cfg.SizePixels = px;
            return io.Fonts->AddFontDefault(&cfg);
        }
        ImFontConfig cfg;
        cfg.FontDataOwnedByAtlas = false;
        cfg.OversampleH = 2;
        cfg.OversampleV = 1;
        return io.Fonts->AddFontFromMemoryTTF(fontData.data(), (int)fontData.size(), px, &cfg);
    };
    fBody = add(std::round(34.0f * scale));
    fSmall = add(std::round(25.0f * scale));
    fBig = add(std::round(50.0f * scale));
    fTitle = add(std::round(96.0f * scale));
    fontsFor = scale;
}

// Text with the game's dark outline.
void Text(ImDrawList* dl, ImFont* font, ImVec2 at, ImU32 col, const char* text, float outline = -1.0f, const char* end = nullptr)
{
    const float px = font->FontSize;
    if (outline < 0) outline = std::max(1.0f, px * 0.07f);
    if (outline > 0)
    {
        const ImU32 ink = Alpha(kInk, ((col >> IM_COL32_A_SHIFT) & 0xFF) / 255.0f);
        for (int i = 0; i < 8; i++)
        {
            const float a = i * 3.14159265f / 4.0f;
            dl->AddText(font, px, ImVec2(at.x + std::cos(a) * outline, at.y + std::sin(a) * outline), ink, text, end);
        }
    }
    dl->AddText(font, px, at, col, text, end);
}

ImVec2 Measure(ImFont* font, const char* text, const char* end = nullptr)
{
    return font->CalcTextSizeA(font->FontSize, FLT_MAX, 0.0f, text, end);
}

// Cuts text to fit w pixels ("...").
std::string Fit(ImFont* font, const std::string& text, float w)
{
    if (Measure(font, text.c_str()).x <= w) return text;
    std::string t = text;
    while (!t.empty() && Measure(font, (t + "...").c_str()).x > w) t.pop_back();
    return t + "...";
}

// Wrapped text, lines from the top; returns the height used.
float Wrapped(ImDrawList* dl, ImFont* font, ImVec2 at, float w, ImU32 col, const std::string& text, int maxLines = 99)
{
    const float lh = font->FontSize * 1.18f;
    float y = at.y;
    size_t p = 0;
    int lines = 0;
    while (p < text.size() && lines < maxLines)
    {
        size_t best = p, q = p;
        while (q <= text.size())
        {
            size_t sp = text.find(' ', q);
            if (sp == std::string::npos) sp = text.size();
            if (Measure(font, text.c_str() + p, text.c_str() + sp).x > w && best > p) break;
            best = sp;
            q = sp + 1;
            if (sp >= text.size()) break;
        }
        if (best == p) best = std::min(text.size(), p + 1);
        Text(dl, font, ImVec2(at.x, y), col, text.substr(p, best - p).c_str(), 0.0f);
        y += lh;
        lines++;
        p = best + 1;
    }
    return y - at.y;
}

// A rounded box with a dark rim, as the game's buttons.
void Box(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 top, ImU32 bottom, ImU32 rim, float round, float rimW)
{
    dl->AddRectFilled(ImVec2(a.x - rimW, a.y - rimW), ImVec2(b.x + rimW, b.y + rimW), rim, round + rimW);
    const float mid = a.y + (b.y - a.y) * 0.5f;
    dl->AddRectFilled(a, ImVec2(b.x, mid + round), top, round, ImDrawFlags_RoundCornersTop);
    dl->AddRectFilled(ImVec2(a.x, mid), b, bottom, round, ImDrawFlags_RoundCornersBottom);
}

// A large panel: the same with a smooth gradient (top to bottom) and a gold rim.
void Panel(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 top, ImU32 bottom, ImU32 rim, float round, float rimW)
{
    dl->AddRectFilled(ImVec2(a.x - rimW, a.y - rimW), ImVec2(b.x + rimW, b.y + rimW), rim, round + rimW);
    // (the rounded ends first and taller, so the gradient covers their inner edges: no seam)
    dl->AddRectFilled(a, ImVec2(b.x, a.y + round * 2), top, round, ImDrawFlags_RoundCornersTop);
    dl->AddRectFilled(ImVec2(a.x, b.y - round * 2), b, bottom, round, ImDrawFlags_RoundCornersBottom);
    dl->AddRectFilledMultiColor(ImVec2(a.x, a.y + round), ImVec2(b.x, b.y - round), top, top, bottom, bottom);
}

// A ? block.
void Block(ImDrawList* dl, ImVec2 c, float size, float t)
{
    const float h = size / 2;
    const ImVec2 a(c.x - h, c.y - h), b(c.x + h, c.y + h);
    dl->AddRectFilled(ImVec2(a.x - size * 0.06f, a.y - size * 0.06f), ImVec2(b.x + size * 0.06f, b.y + size * 0.06f), kBrown, size * 0.16f);
    dl->AddRectFilled(a, b, kGold, size * 0.12f);
    dl->AddRectFilled(ImVec2(a.x, b.y - size * 0.16f), b, kGoldDark, size * 0.12f, ImDrawFlags_RoundCornersBottom);
    for (int i = 0; i < 4; i++)
        dl->AddCircleFilled(ImVec2(i % 2 ? b.x - size * 0.14f : a.x + size * 0.14f, i / 2 ? b.y - size * 0.24f : a.y + size * 0.14f),
                            size * 0.045f, kBrown);
    const float pulse = 0.85f + 0.15f * std::sin(t * 3.0f);
    ImFont* f = fBig;
    const float px = size * 0.72f;
    const ImVec2 m = f->CalcTextSizeA(px, FLT_MAX, 0, "?");
    const ImVec2 at(c.x - m.x / 2, c.y - m.y / 2 - size * 0.04f);
    dl->AddText(f, px, ImVec2(at.x + size * 0.05f, at.y + size * 0.05f), kBrown, "?");
    dl->AddText(f, px, at, Alpha(kWhite, pulse), "?");
}

void Cloud(ImDrawList* dl, ImVec2 c, float r)
{
    const ImU32 edge = IM_COL32(40, 60, 120, 255), fill = IM_COL32(255, 255, 255, 255);
    const ImVec2 parts[] = {{-1.1f, 0.25f}, {-0.45f, -0.25f}, {0.3f, -0.35f}, {1.0f, 0.15f}, {0.0f, 0.3f}};
    const float rs[] = {0.62f, 0.8f, 0.9f, 0.66f, 0.8f};
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < 5; i++)
            dl->AddCircleFilled(ImVec2(c.x + parts[i].x * r, c.y + parts[i].y * r), rs[i] * r + (pass ? 0 : r * 0.08f), pass ? fill : edge, 32);
}

void Hill(ImDrawList* dl, ImVec2 base, float w, float h, ImU32 fill, ImU32 edge)
{
    dl->AddEllipseFilled(ImVec2(base.x, base.y), ImVec2(w / 2 + S * 4, h + S * 4), edge, 0.0f, 48);
    dl->AddEllipseFilled(ImVec2(base.x, base.y), ImVec2(w / 2, h), fill, 0.0f, 48);
    // (the game's hills have dark spots)
    dl->AddEllipseFilled(ImVec2(base.x - w * 0.12f, base.y - h * 0.55f), ImVec2(w * 0.035f, h * 0.09f), edge, 0.0f, 16);
    dl->AddEllipseFilled(ImVec2(base.x + w * 0.1f, base.y - h * 0.42f), ImVec2(w * 0.03f, h * 0.08f), edge, 0.0f, 16);
}

// The launcher's world: sky, clouds, hills, the brick ground.
void World(ImDrawList* dl, ImVec2 size, float t)
{
    dl->AddRectFilledMultiColor(ImVec2(0, 0), size, kSkyTop, kSkyTop, kSkyBottom, kSkyBottom);
    const float ground = size.y - 88.0f * S;
    for (int i = 0; i < 5; i++)
    {
        const float speed = 8.0f + i * 3.0f;
        float x = std::fmod(i * size.x * 0.27f + t * speed * S, size.x + 400 * S) - 200 * S;
        Cloud(dl, ImVec2(x, size.y * (0.14f + 0.09f * (i % 3))), (34.0f + 8.0f * (i % 2)) * S);
    }
    Hill(dl, ImVec2(size.x * 0.1f, ground), size.x * 0.34f, 240 * S, kGreen, kGreenDark);
    Hill(dl, ImVec2(size.x * 0.92f, ground), size.x * 0.3f, 300 * S, kGreen, kGreenDark);
    Hill(dl, ImVec2(size.x * 0.75f, ground), size.x * 0.2f, 150 * S, IM_COL32(70, 200, 60, 255), kGreenDark);
    // the ground: bricks
    const float bh = 44.0f * S;
    for (int row = 0; row * bh < size.y - ground; row++)
    {
        const float y = ground + row * bh;
        dl->AddRectFilled(ImVec2(0, y), ImVec2(size.x, y + bh), row == 0 ? IM_COL32(214, 112, 40, 255) : IM_COL32(176, 82, 24, 255));
        dl->AddLine(ImVec2(0, y), ImVec2(size.x, y), kBrown, 3.0f * S);
        for (float x = (row % 2) * bh; x < size.x; x += bh * 2)
            dl->AddLine(ImVec2(x, y), ImVec2(x, y + bh), kBrown, 3.0f * S);
    }
    Block(dl, ImVec2(size.x * 0.07f, ground - 330 * S + std::sin(t * 1.3f) * 6 * S), 70 * S, t);
    Block(dl, ImVec2(size.x * 0.93f, ground - 400 * S + std::sin(t * 1.1f + 1) * 6 * S), 70 * S, t + 1);
}

// ---------------------------------------------------------------- input

enum Nav { Up, Down, Left, Right, Accept, Back, TabPrev, TabNext, NavCount };
bool nav[NavCount];
bool navHeld[NavCount];
double navNext[NavCount];
bool padBlocked = false;      // buttons held when the menu opened: nothing until all are let go
int keysSkip = 0;             // the key that opened the menu (Esc) is not also its Back
bool usingPad = false;        // the last input was a controller's (the hints show its buttons)
SDL_GameController* hintPad = nullptr;
double lastMouse = -100.0;
bool cursorShown = true;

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
            usingPad = true;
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
    set(Back, key(ImGuiKey_Escape, false) || key(ImGuiKey_Backspace, false));
    set(TabPrev, key(ImGuiKey_Q, false) || key(ImGuiKey_PageUp, false) || (key(ImGuiKey_Tab, false) && ImGui::GetIO().KeyShift));
    set(TabNext, key(ImGuiKey_W, false) || key(ImGuiKey_PageDown, false) || (key(ImGuiKey_Tab, false) && !ImGui::GetIO().KeyShift));
    if (kb) usingPad = false;
}

// ---------------------------------------------------------------- settings

Settings* settings = nullptr;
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
    enum Kind { Heading, Button, Toggle, Choice, Slider, Info, Progress, Binding } kind = Button;
    std::string label, value, help;
    std::string value2;               // Binding: the key (value: the controller's button)
    bool waiting = false;             // Binding: for the new one
    bool enabled = true;
    bool big = false;                 // the launcher's Play
    ImU32 valueColor = kWhite;
    float fraction = -1.0f;           // Slider / Progress
    int steps = 20;                   // Slider: from one end to the other
    std::function<void()> activate;   // accepted (or clicked)
    std::function<void(int)> step;    // left / right (Toggle, Choice, Slider)
    bool Selectable() const { return kind != Heading && kind != Info && kind != Progress; }
};

enum Tab { TabGame, TabStates, TabDisplay, TabHud, TabAudio, TabControls, TabCount };
const char* const kTabNames[TabCount] = {"GAME", "SAVE STATES", "DISPLAY", "HUD", "AUDIO", "CONTROLS"};
int tab = TabGame;
int sel[TabCount] = {};
float scrollY[TabCount] = {};
bool quitArmed = false;
const Model* model = nullptr;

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

Row Make(Row::Kind k, std::string label, std::string value = {}, std::string help = {})
{
    Row r;
    r.kind = k;
    r.label = std::move(label);
    r.value = std::move(value);
    r.help = std::move(help);
    return r;
}

Row ToggleRow(const char* label, const char* key, bool def, std::string help)
{
    const bool on = Get(key, def ? "1" : "0") == "1";
    Row r = Make(Row::Toggle, label, on ? "ON" : "OFF", std::move(help));
    const std::string k = key;
    r.activate = [k, on, def] { Set(k.c_str(), on ? "0" : "1", def ? "1" : "0"); };
    r.step = [r](int) { r.activate(); };
    return r;
}

Row ChoiceRow(const char* label, const char* key, const std::vector<std::pair<std::string, std::string>>& values, std::string help)
{
    // values: (setting, label); the first is the default
    const std::string now = Get(key, values[0].first.c_str());
    int at = 0;
    for (size_t i = 0; i < values.size(); i++)
        if (values[i].first == now) at = (int)i;
    Row r = Make(Row::Choice, label, values[at].second, std::move(help));
    const std::string k = key, def = values[0].first;
    auto vals = values;
    r.step = [k, def, vals, at](int d) {
        const int n = (int)vals.size();
        Set(k.c_str(), vals[(size_t)((at + d + n) % n)].first, def.c_str());
    };
    r.activate = [r] { r.step(1); };
    return r;
}

std::string Upper(std::string s)
{
    for (char& c : s)
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    return s;
}

std::vector<Row> GameRows(const Model& m)
{
    std::vector<Row> rows;
    if (!m.inGame)
    {
        const bool romOk = !m.romPath.empty() && m.romProblem.empty();
        Row play = Make(Row::Button, "Play");
        play.big = true;
        if (!romOk) play.value = "CHOOSE THE GAME'S ROM FIRST";
        play.help = !romOk ? "The game needs your own copy of New Super Mario Bros. (USA), a .nds file: choose it below, or drop it on this window."
                           : "Starts the game.";
        play.activate = [romOk] { requests.push_back({romOk ? Act::Play : Act::ChooseRom}); };
        rows.push_back(play);
        rows.push_back(Make(Row::Heading, "THE GAME"));
        Row rom = Make(Row::Button, "ROM");
        std::string name = m.romPath;
        const size_t slash = name.find_last_of("/\\");
        if (slash != std::string::npos) name = name.substr(slash + 1);
        rom.value = m.romPath.empty() ? "NOT CHOSEN" : name;
        rom.valueColor = m.romPath.empty() ? kGoldLight : m.romProblem.empty() ? kGood : kBad;
        rom.help = m.romPath.empty() ? "Choose your New Super Mario Bros. (USA) ROM (.nds). You can also drop it on this window, or put it beside the program."
                   : !m.romProblem.empty() ? m.romProblem + " (" + m.romPath + ")"
                                           : "New Super Mario Bros. (USA), as expected: " + m.romPath + ". Choose another one here.";
        rom.activate = [] { requests.push_back({Act::ChooseRom}); };
        rows.push_back(rom);
        rows.push_back(Make(Row::Heading, "STARTING"));
    }
    else
    {
        Row resume = Make(Row::Button, "Resume", "", "Back to the game.");
        resume.big = true;
        resume.activate = [] { requests.push_back({Act::Resume}); };
        rows.push_back(resume);
    }
    rows.push_back(ToggleRow("Autosave", "game.autosave", true,
                             "On: the game saves into your file by itself after every completed level, and wherever else the map would ask "
                             "whether to save. Off: as on the DS, only when it asks, or from the map's menu once the story is over."));
    rows.push_back(ToggleRow("Skip the launcher", "launcher.skip", false,
                             "On: the program starts the game at once, without this launcher (once a ROM is chosen). "
                             "Turn it off again here in the game's menu, or start the program with --launcher."));
    Row folder = Make(Row::Button, "Open the user folder", "SAVES, SETTINGS, LOGS",
                      "Opens the user folder beside the program: your saves, save states, settings and the logs to attach to a bug report.");
    folder.activate = [] { requests.push_back({Act::OpenUserFolder}); };
    rows.push_back(folder);
    Row quit = Make(Row::Button, m.inGame ? "Quit the game" : "Quit", quitArmed ? "CHOOSE AGAIN TO QUIT" : "",
                    m.inGame ? "Closes the program. What the game saved itself is kept; progress since then is not (save a state first)."
                             : "Closes the program.");
    quit.valueColor = kGoldLight;
    quit.activate = [inGame = m.inGame] {
        if (inGame && !quitArmed) quitArmed = true;
        else requests.push_back({Act::Quit});
    };
    rows.push_back(quit);
    return rows;
}

std::vector<Row> StateRows(const Model& m)
{
    RefreshSlots();
    std::vector<Row> rows;
    const int slot = SlotNow();
    const states::Info& info = slots[slot].info;
    Row s = Make(Row::Choice, "Slot", "SLOT " + std::to_string(slot) + "   " + (info.used ? info.when : "EMPTY"),
                 "The slot the menu and the shortcuts save to and load from (8 slots). Left / right changes it.");
    s.step = [slot](int d) { SetSlot((slot - 1 + d + states::kSlots) % states::kSlots + 1); };
    s.activate = [s] { s.step(1); };
    rows.push_back(s);
    if (m.inGame)
    {
        Row save = Make(Row::Button, "Save state", info.used ? "REPLACES SLOT " + std::to_string(slot) : "INTO SLOT " + std::to_string(slot),
                        "Saves the game as it is right now into the slot.");
        save.activate = [slot] { requests.push_back({Act::SaveState, slot}); };
        rows.push_back(save);
        Row load = Make(Row::Button, "Load state", info.usable ? "" : info.used ? "CANNOT BE LOADED" : "EMPTY",
                        info.used && !info.usable ? info.why : "Puts the game back the way it was saved in the slot. The game's own save file is not changed.");
        load.enabled = info.usable;
        load.activate = [slot] { requests.push_back({Act::LoadState, slot}); };
        rows.push_back(load);
    }
    else
    {
        Row play = Make(Row::Button, "Play from this state", info.usable ? "" : info.used ? "CANNOT BE LOADED" : "EMPTY",
                        info.used && !info.usable ? info.why : "Starts the game and puts it back the way it was saved in the slot.");
        play.enabled = info.usable && m.romProblem.empty() && !m.romPath.empty();
        play.activate = [slot] { requests.push_back({Act::PlayFromState, slot}); };
        rows.push_back(play);
    }
    if (info.used)
    {
        rows.push_back(Make(Row::Info, "Saved", info.when));
        if (!info.where.empty()) rows.push_back(Make(Row::Info, "Where", info.where));
        rows.push_back(Make(Row::Info, "By", info.version.empty() ? "?" : info.version));
    }
    rows.push_back(Make(Row::Heading, "SHORTCUTS"));
    SDL_GameController* pad = hintPad ? hintPad : m.pads.empty() ? nullptr : m.pads[0];
    rows.push_back(Make(Row::Info, "Controller", hotkeys::Label(hotkeys::SaveState, pad) + " saves, " +
                                                     hotkeys::Label(hotkeys::LoadState, pad) + " loads"));
    rows.push_back(Make(Row::Info, "Keyboard", "F5 saves, F7 loads, F6 the slot"));
    return rows;
}

std::vector<Row> DisplayRows(const Model& m)
{
    std::vector<Row> rows;
    std::string shapeHelp = "How wide the game's view is. The window's: as wide as the window, up to 21:9. Wider than 4:3, levels, "
                            "the world map and the title screen show more; the game's other menus stay 4:3 in the middle.";

    rows.push_back(ChoiceRow("Screen shape", "display.aspect",
                             {{"auto", "THE WINDOW'S"}, {"16:9", "16:9"}, {"21:9", "21:9"}, {"4:3", "4:3 (THE DS'S)"}}, shapeHelp));
    Row fs = ToggleRow("Fullscreen", "display.fullscreen", false, "Borderless fullscreen on the display the window is on. Also F11 or Alt+Enter.");
    rows.push_back(fs);
    const std::string later = m.inGame ? " Takes effect the next time the game starts." : "";
    rows.push_back(ChoiceRow("Frame rate", "display.fps",
                             {{"", "THE DISPLAY'S (" + std::to_string(m.displayHz) + ")"}, {"60", "60"}, {"90", "90"}, {"120", "120"},
                              {"144", "144"}, {"native", "THE GAME'S OWN (59.8)"}},
                             "Pictures a second. Above the game's own 59.8, pictures are drawn between the game's frames, so motion is "
                             "smooth at your display's refresh rate." + later));
    rows.push_back(ToggleRow("V-Sync", "display.vsync", true,
                             "On: each picture waits for the display (no tearing). Off: a timer paces them (lower latency, may tear)." + later));
    if (!m.texturePacks.empty())
    {
        // ("auto": the first there is)
        std::vector<std::pair<std::string, std::string>> packs = {{"auto", Upper(m.texturePacks[0])}, {"off", "THE GAME'S OWN"}};
        for (size_t i = 1; i < m.texturePacks.size(); i++) packs.push_back({m.texturePacks[i], Upper(m.texturePacks[i])});
        rows.push_back(ChoiceRow("Textures", "display.textures", packs,
                                 "The texture pack to draw the game with, from the textures folder in the user folder, or the game's own pictures."));
        if (Get("display.textures", "auto") != "off")
            rows.push_back(ToggleRow("Textures in memory", "display.textures_in_memory", false,
                                     "On: the whole pack is read when the game starts, for a slow disk. Off: each picture when it is first needed."));
    }
    if (!m.elementPacks.empty())
    {
        std::vector<std::pair<std::string, std::string>> packs = {{"auto", Upper(m.elementPacks[0])}, {"off", "THE GAME'S OWN"}};
        for (size_t i = 1; i < m.elementPacks.size(); i++) packs.push_back({m.elementPacks[i], Upper(m.elementPacks[i])});
        rows.push_back(ChoiceRow("Coins, blocks and HUD", "display.elements", packs,
                                 "What to draw the coins, the blocks, the items and the HUD with: a pack from the elements folder in the user "
                                 "folder, or the game's own look."));
    }
    if (!m.modelPacks.empty())
    {
        std::vector<std::pair<std::string, std::string>> packs = {{"auto", Upper(m.modelPacks[0])}, {"off", "THE GAME'S OWN"}};
        for (size_t i = 1; i < m.modelPacks.size(); i++) packs.push_back({m.modelPacks[i], Upper(m.modelPacks[i])});
        rows.push_back(ChoiceRow("Enemies", "display.models", packs,
                                 "The model pack to draw the enemies with, from the models folder in the user folder, or the game's own models."));
    }
    if (!m.displayInfo.empty()) rows.push_back(Make(Row::Info, "Display", m.displayInfo));
    return rows;
}

std::vector<Row> AudioRows(const Model&)
{
    std::vector<Row> rows;
    const int vol = std::clamp(atoi(Get("audio.volume", "100").c_str()), 0, 100);
    Row v = Make(Row::Slider, "Volume", std::to_string(vol) + "%", "The game's sound and music.");
    v.fraction = vol / 100.0f;
    v.step = [vol](int d) { Set("audio.volume", std::to_string(std::clamp(vol + d * 5, 0, 100)), "100"); };
    rows.push_back(v);
    rows.push_back(ToggleRow("Mute", "audio.mute", false, "No sound at all."));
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
    std::vector<Row> rows;
    Row move = Make(Row::Button, "Move the pieces", grid.active ? "" : "CHOOSE",
                    grid.carrying ? "Choose where it goes: a corner, the middle of the top or bottom, or the tray under the picture, which leaves "
                                    "it out. Back puts it back."
                    : grid.active ? "Choose a piece to pick it up. Back returns to the list."
                                  : "Where each part of the HUD is in levels: the top screen's counters and what the DS shows on its bottom screen. "
                                    "Choose this, or click a piece in the picture.");
    move.activate = [] { grid.active = true; grid.carrying = false; };
    rows.push_back(move);
    rows.push_back(ToggleRow("Show the HUD", "hud.show", true, "Off: nothing over the level at all."));
    const int size = std::clamp(atoi(Get("hud.size", "100").c_str()), 50, 200);
    Row s = Make(Row::Slider, "Size", std::to_string(size) + "%", "How large the pieces are.");
    s.fraction = (size - 50) / 150.0f;
    s.steps = 15;
    s.step = [size](int d) { Set("hud.size", std::to_string(std::clamp(size + d * 10, 50, 200)), "100"); };
    rows.push_back(s);
    const int opacity = std::clamp(atoi(Get("hud.opacity", "100").c_str()), 10, 100);
    Row o = Make(Row::Slider, "Opacity", std::to_string(opacity) + "%", "How solid the pieces are: less lets the level show through them.");
    o.fraction = (opacity - 10) / 90.0f;
    o.steps = 9;
    o.step = [opacity](int d) { Set("hud.opacity", std::to_string(std::clamp(opacity + d * 10, 10, 100)), "100"); };
    rows.push_back(o);
    rows.push_back(ToggleRow("Within 16:9", "hud.within_16_9", false,
                             "On a screen wider than 16:9: keeps the pieces no further out than on a 16:9 one, nearer the middle."));
    Row reset = Make(Row::Button, "Standard places", "PUT BACK", "Every piece where it is at first.");
    reset.activate = [] {
        for (int i = 0; i < PC_HUD_PIECE_COUNT; i++) PlacePiece(i, nsmb::HudDefaultPlace(i));
        Toast("The HUD's standard places are back");
    };
    rows.push_back(reset);
    return rows;
}

// The picture at the page's right side, with its input (the controller's while grid.active; the mouse's always).
void DrawHudGrid(ImDrawList* dl, ImVec2 a, ImVec2 b)
{
    const ImGuiIO& io = ImGui::GetIO();
    const nsmb::HudSettings now = HudNow();
    const float gap = 6 * S, chipH = fSmall->FontSize * 1.32f, trayH = chipH * 2 + gap * 3;
    const ImVec2 va = a, vb(b.x, b.y - trayH - 14 * S), ta(a.x, b.y - trayH), tb = b;
    const auto over = [&](ImVec2 p, ImVec2 q) { return ImGui::IsMouseHoveringRect(p, q, false); };

    // the view: a level's sky, hills and ground
    dl->AddRectFilled(ImVec2(va.x - 6 * S, va.y - 6 * S), ImVec2(vb.x + 6 * S, vb.y + 6 * S), kInk, 10 * S);
    dl->AddRectFilled(ImVec2(va.x - 3 * S, va.y - 3 * S), ImVec2(vb.x + 3 * S, vb.y + 3 * S), grid.active ? kGold : kBrown, 8 * S);
    dl->PushClipRect(va, vb, true);
    dl->AddRectFilledMultiColor(va, vb, kSkyTop, kSkyTop, kSkyBottom, kSkyBottom);
    const float ground = vb.y - 26 * S, vw = vb.x - va.x;
    Hill(dl, ImVec2(va.x + vw * 0.26f, ground), vw * 0.3f, 110 * S, kGreen, kGreenDark);
    Hill(dl, ImVec2(va.x + vw * 0.7f, ground), vw * 0.36f, 150 * S, kGreen, kGreenDark);
    dl->AddRectFilled(ImVec2(va.x, ground), vb, IM_COL32(214, 112, 40, 255));
    dl->AddRectFilled(ImVec2(va.x, ground), ImVec2(vb.x, ground + 8 * S), kGreen);
    dl->PopClipRect();
    if (grid.carrying)
    {
        const char* text = "Where does it go?";
        const ImVec2 ts = Measure(fBody, text);
        Text(dl, fBody, ImVec2((va.x + vb.x - ts.x) / 2, (va.y + vb.y - ts.y) / 2), kWhite, text);
    }

    // The places, and where each piece's label is in them.
    ImVec2 pa[nsmb::HudPlaceCount + 1], pb[nsmb::HudPlaceCount + 1];    // (the last one: the tray)
    const float pw = (vw - gap * 4) / 3, ph = (vb.y - va.y) * 0.42f;
    for (int p = 0; p < nsmb::HudPlaceCount; p++)
    {
        pa[p] = ImVec2(va.x + gap + (p % 3) * (pw + gap), p < 3 ? va.y + gap : vb.y - gap - ph);
        pb[p] = ImVec2(pa[p].x + pw, pa[p].y + ph);
    }
    pa[nsmb::HudPlaceCount] = ta;
    pb[nsmb::HudPlaceCount] = tb;
    dl->AddRectFilled(ta, tb, IM_COL32(8, 14, 50, 200), 8 * S);
    const char* hidden = "Hidden";
    const float hiddenW = Measure(fSmall, hidden).x + gap * 4;
    Text(dl, fSmall, ImVec2(ta.x + gap * 2, (ta.y + tb.y - fSmall->FontSize) / 2), kDim, hidden, 0.0f);

    ImVec2 ca[PC_HUD_PIECE_COUNT], cb[PC_HUD_PIECE_COUNT];
    int stacked[nsmb::HudPlaceCount] = {}, trayed = 0;
    const float trayW = (tb.x - ta.x - hiddenW - gap * 4) / 4;
    for (int i = 0; i < PC_HUD_PIECE_COUNT; i++)
    {
        const int p = now.place[i];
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
        const float step = std::min(chipH + gap * 0.6f, (ph - gap - chipH) / std::max(1, count - 1));
        const float at = gap * 0.6f + stacked[p]++ * step;
        const float y = p < 3 ? pa[p].y + at : pb[p].y - at - chipH;
        ca[i] = ImVec2(pa[p].x + gap * 0.6f, y);
        cb[i] = ImVec2(pb[p].x - gap * 0.6f, y + chipH);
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
            if (along > 4 * S && along + aside * 2.5f < least) { least = along + aside * 2.5f; best = i; }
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
        if (over(pa[p], pb[p])) hotPlace = p == nsmb::HudPlaceCount ? nsmb::HudHidden : p;
    const bool moved = io.MouseDelta.x != 0 || io.MouseDelta.y != 0;
    if (grid.carrying)
    {
        if (hotPlace != -2 && (moved || io.MouseClicked[0])) grid.target = hotPlace;
        const bool dragged = pressed && io.MouseReleased[0] &&
                             std::fabs(io.MousePos.x - pressedAt.x) + std::fabs(io.MousePos.y - pressedAt.y) > 12 * S;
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
            if (over(ca[i], cb[i]))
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
        if (grid.carrying) dl->AddRectFilled(pa[p], pb[p], chosen ? Alpha(kGold, 0.45f) : IM_COL32(255, 255, 255, 36), 8 * S);
        dl->AddRect(pa[p], pb[p], chosen ? kWhite : IM_COL32(255, 255, 255, 110), 8 * S, 0, chosen ? 4 * S : 1.5f * S);
    }
    for (int i = 0; i < PC_HUD_PIECE_COUNT; i++)
    {
        const bool chosen = grid.active && grid.piece == i;
        const float dim = now.show ? 1.0f : 0.45f;
        Box(dl, ca[i], cb[i], Alpha(chosen ? kGoldLight : IM_COL32(60, 100, 210, 255), dim), Alpha(chosen ? kGold : IM_COL32(40, 70, 170, 255), dim),
            chosen ? kBrown : kInk, chipH * 0.3f, chosen ? 3 * S : 2 * S);
        const std::string name = Fit(fSmall, nsmb::HudPieceName(i), cb[i].x - ca[i].x - 8 * S);
        const ImVec2 ts = Measure(fSmall, name.c_str());
        Text(dl, fSmall, ImVec2((ca[i].x + cb[i].x - ts.x) / 2, (ca[i].y + cb[i].y - ts.y) / 2), Alpha(kWhite, dim), name.c_str(),
             chosen ? -1.0f : 0.0f);
    }
}

int bindingColumn = 0;              // the controls page's: 0 the controller's button, 1 the key

std::vector<Row> ControlRows(const Model& m, double now)
{
    std::vector<Row> rows;
    SDL_GameController* pad = hintPad ? hintPad : m.pads.empty() ? nullptr : m.pads[0];
    Row head = Make(Row::Heading, "BUTTONS", "CONTROLLER");
    head.value2 = "KEYBOARD";
    rows.push_back(head);
    for (int a : controls::Order())
    {
        Row r = Make(Row::Binding, controls::Name(a), controls::PadLabel(a, pad),
                     a == controls::Item ? "Uses the item stored on the bottom screen, as a touch on it does on the DS. Choose it, then press the new button."
                                         : "Choose it, then press the new button (or key). If something else is on it, that one gets this one's old button. "
                                           "In menus A accepts and B goes back whatever they do here, and the left stick always moves.");
        r.value2 = controls::KeyLabel(a);
        if (controls::CaptureAction() == a)
        {
            char left[48];
            snprintf(left, sizeof left, "%s %d", controls::CapturingKey() ? "PRESS A KEY..." : "PRESS A BUTTON...", (int)std::ceil(controls::CaptureLeft(now)));
            (controls::CapturingKey() ? r.value2 : r.value) = left;
            r.waiting = true;
        }
        const bool noPad = m.pads.empty();
        r.activate = [a, noPad] {
            if (bindingColumn == 0 && noPad) Toast("No controller is connected");
            else controls::CaptureStart(a, bindingColumn == 1, Clock());
        };
        r.step = [](int d) { bindingColumn = d < 0 ? 0 : 1; };
        rows.push_back(r);
    }
    Row standard = Make(Row::Button, "Standard buttons", "PUT BACK", "The DS's layout: A right, B bottom, X top, Y left, the triggers as L and R, Back for the stored item; and the first keys.");
    standard.activate = [] {
        controls::ResetDefaults();
        if (settings) controls::Store(*settings);
        requests.push_back({Act::SettingChanged, 0, "controls"});
        Toast("The standard buttons are back");
    };
    rows.push_back(standard);
    rows.push_back(ChoiceRow("Menu buttons", "input.menu_buttons",
                             {{"auto", "A ACCEPTS, B GOES BACK"}, {"original", "THE DS'S (RIGHT BUTTON ACCEPTS)"}},
                             "In menus (the game's and this one): on controllers other than Nintendo's, the bottom button (A, Cross) "
                             "accepts and the right one (B, Circle) goes back."));
    rows.push_back(Make(Row::Heading, "CONTROLLER SHORTCUTS"));
    for (int a = 0; a < hotkeys::Count; a++)
    {
        const bool capturing = hotkeys::CaptureAction() == a;
        char left[64];
        snprintf(left, sizeof left, "HOLD THE NEW BUTTONS... %d", (int)std::ceil(hotkeys::CaptureLeft(now)));
        Row r = Make(Row::Button, hotkeys::Name(a), capturing ? std::string(left) : hotkeys::Label(a, pad),
                     "Choose it, then hold the buttons for this shortcut together: after 5 seconds, what is held is the new one "
                     "(two buttons or more). Back plays the DS's Select when it is tapped on its own.");
        r.valueColor = capturing ? kGoldLight : kWhite;
        r.enabled = !m.pads.empty();
        r.activate = [a] { hotkeys::CaptureStart(a, Clock()); };
        rows.push_back(r);
    }
    Row reset = Make(Row::Button, "Standard shortcuts", "PUT BACK", "Back + RB saves, Back + LB loads, Back + d-pad right / left changes the slot, Back + Start opens the menu.");
    reset.activate = [] {
        hotkeys::ResetDefaults();
        if (settings) hotkeys::Store(*settings);
        requests.push_back({Act::SettingChanged, 0, "hotkeys"});
        Toast("The standard shortcuts are back");
    };
    rows.push_back(reset);
    if (m.pads.empty()) rows.push_back(Make(Row::Info, "Controllers", "none connected"));
    for (SDL_GameController* p : m.pads)
    {
        const char* name = SDL_GameControllerName(p);
        rows.push_back(Make(Row::Info, "Controller", name ? name : "?"));
    }
    rows.push_back(Make(Row::Heading, "KEYBOARD"));
    rows.push_back(Make(Row::Info, "Menu", "F1 or Esc"));
    rows.push_back(Make(Row::Info, "Save states", "F5 saves, F7 loads, F6 / Shift+F6 the slot"));
    rows.push_back(Make(Row::Info, "Fullscreen", "F11 or Alt+Enter"));
    rows.push_back(Make(Row::Info, "A marker in the log", "F8 (for bug reports)"));
    return rows;
}

// ---------------------------------------------------------------- the menu

struct Toast_
{
    std::string text;
    double start, until;
};
std::vector<Toast_> toasts;
std::string hintText;   // (Hint)
float hintAlpha = 0.0f;

// A short line at the bottom center (a button's use in the game: Hint).
void DrawHint(ImDrawList* dl, ImVec2 size)
{
    if (open || hintText.empty() || hintAlpha <= 0.0f) return;
    const float a = std::min(hintAlpha, 1.0f);
    const ImVec2 ts = Measure(fSmall, hintText.c_str());
    const float w = ts.x + 40 * S, h = ts.y + 16 * S;
    const ImVec2 pa((size.x - w) / 2, size.y - h - 24 * S), pb(pa.x + w, pa.y + h);
    Box(dl, pa, pb, Alpha(kGoldLight, a), Alpha(kGold, a), Alpha(kBrown, a), h * 0.3f, 2 * S);
    Text(dl, fSmall, ImVec2(pa.x + 20 * S, pa.y + 8 * S), Alpha(kWhite, a), hintText.c_str());
}

// A controller button as a round glyph with its name (the device's own).
float ButtonGlyph(ImDrawList* dl, ImVec2 at, const char* name, ImU32 col)
{
    ImFont* f = fSmall;
    const ImVec2 ts = Measure(f, name);
    const float h = f->FontSize * 1.25f, w = std::max(h, ts.x + h * 0.6f);
    dl->AddRectFilled(ImVec2(at.x, at.y), ImVec2(at.x + w, at.y + h), kInk, h / 2);
    dl->AddRectFilled(ImVec2(at.x + 2 * S, at.y + 2 * S), ImVec2(at.x + w - 2 * S, at.y + h - 2 * S), col, h / 2);
    Text(dl, f, ImVec2(at.x + (w - ts.x) / 2, at.y + (h - ts.y) / 2), kWhite, name, 0.0f);
    return w;
}

float Hint(ImDrawList* dl, ImVec2 at, const char* glyph, ImU32 col, const char* what)
{
    float x = at.x + ButtonGlyph(dl, at, glyph, col) + 8 * S;
    Text(dl, fSmall, ImVec2(x, at.y + fSmall->FontSize * 0.1f), kWhite, what);
    return x + Measure(fSmall, what).x + 30 * S - at.x;
}

void DrawHints(ImDrawList* dl, ImVec2 at, float w)
{
    (void)w;
    float x = at.x;
    const char* choose = grid.active ? (grid.carrying ? "Put it there" : "Pick up") : "Choose";
    const char* back = grid.active ? (grid.carrying ? "Leave it where it was" : "Done") : launcher ? "Back" : "Back to the game";
    if (usingPad && hintPad)
    {
        const SDL_GameControllerType t = SDL_GameControllerGetType(hintPad);
        const bool ps = t == SDL_CONTROLLER_TYPE_PS3 || t == SDL_CONTROLLER_TYPE_PS4 || t == SDL_CONTROLLER_TYPE_PS5;
        const bool right = AcceptIsRight(hintPad, settings);
        const bool nin = right && !ps && (t == SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO || t == SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR ||
                                          t == SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT || t == SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT);
        // (the accepting button: bottom or right; its name and color on this kind of controller)
        const char* acc = ps ? (right ? "O" : "X") : nin ? "A" : (right ? "B" : "A");
        const char* bck = ps ? (right ? "X" : "O") : nin ? "B" : (right ? "A" : "B");
        const ImU32 accCol = ps ? (right ? IM_COL32(220, 60, 60, 255) : IM_COL32(70, 120, 230, 255)) : nin ? IM_COL32(90, 90, 90, 255)
                           : right ? IM_COL32(210, 50, 40, 255) : IM_COL32(40, 160, 60, 255);
        const ImU32 bckCol = ps ? (right ? IM_COL32(70, 120, 230, 255) : IM_COL32(220, 60, 60, 255)) : nin ? IM_COL32(90, 90, 90, 255)
                           : right ? IM_COL32(40, 160, 60, 255) : IM_COL32(210, 50, 40, 255);
        x += Hint(dl, ImVec2(x, at.y), acc, accCol, choose);
        x += Hint(dl, ImVec2(x, at.y), bck, bckCol, back);
        x += Hint(dl, ImVec2(x, at.y), ps ? "L1 R1" : nin ? "L R" : "LB RB", IM_COL32(70, 70, 80, 255), "Pages");
    }
    else
    {
        x += Hint(dl, ImVec2(x, at.y), "Enter", IM_COL32(70, 70, 80, 255), choose);
        x += Hint(dl, ImVec2(x, at.y), "Esc", IM_COL32(70, 70, 80, 255), back);
        x += Hint(dl, ImVec2(x, at.y), "Q W", IM_COL32(70, 70, 80, 255), "Pages");
    }
}

void SwitchTab(int t)
{
    tab = (t + TabCount) % TabCount;
    quitArmed = false;
    if (hotkeys::Capturing()) hotkeys::CaptureCancel();
    if (controls::Capturing()) controls::CaptureCancel();
    grid.active = grid.carrying = false;
}

float panelBottom = 0.0f;   // (the menu's panel, this pass: the messages go under it)

void DrawMenu(ImDrawList* dl, const Model& m, ImVec2 size, double now)
{
    ImGuiIO& io = ImGui::GetIO();
    const float t = (float)now;
    // The panel: below the title in the launcher, in the middle over the game.
    const float titleH = launcher ? std::min(220.0f * S, size.y * 0.24f) : 0.0f;
    const float pw = std::min(size.x - 48 * S, 1400 * S);
    const float ph = std::min(size.y - titleH - 150 * S, 780 * S);
    const ImVec2 p0((size.x - pw) / 2, launcher ? titleH + 36 * S : (size.y - ph) / 2 - 20 * S), p1(p0.x + pw, p0.y + ph);
    if (launcher)
    {
        const char* t1 = "NEW SUPER MARIO BROS.";
        const ImVec2 ts = Measure(fTitle, t1);
        const float tx = (size.x - ts.x) / 2, ty = std::max(16 * S, titleH - ts.y - 40 * S);
        Text(dl, fTitle, ImVec2(tx + 6 * S, ty + 6 * S), kRedDark, t1, fTitle->FontSize * 0.06f);
        Text(dl, fTitle, ImVec2(tx, ty), kWhite, t1, fTitle->FontSize * 0.06f);
        const std::string t2 = "PC   " + m.version;
        const ImVec2 t2s = Measure(fBody, t2.c_str());
        Text(dl, fBody, ImVec2((size.x - t2s.x) / 2, ty + ts.y + 2 * S), kGold, t2.c_str());
    }
    Panel(dl, p0, p1, kPanelTop, kPanelBottom, kGold, 22 * S, 5 * S);
    dl->AddRect(ImVec2(p0.x - 5 * S, p0.y - 5 * S), ImVec2(p1.x + 5 * S, p1.y + 5 * S), kBrown, 27 * S, 0, 3 * S);

    // The tabs: Mario's red pills along the top.
    float tx = p0.x + 26 * S;
    const float tabH = fBody->FontSize * 1.5f, tabY = p0.y + 20 * S;
    for (int i = 0; i < TabCount; i++)
    {
        const char* name = i == TabGame && !m.inGame ? "PLAY" : kTabNames[i];
        const ImVec2 ns = Measure(fBody, name);
        const ImVec2 a(tx, tabY), b(tx + ns.x + 40 * S, tabY + tabH);
        const bool on = i == tab;
        const bool hot = ImGui::IsMouseHoveringRect(a, b, false);
        if (on) Box(dl, a, b, kRed, kRedDark, kInk, tabH / 2, 3 * S);
        else if (hot) dl->AddRectFilled(a, b, IM_COL32(255, 255, 255, 40), tabH / 2);
        Text(dl, fBody, ImVec2(a.x + 20 * S, a.y + (tabH - ns.y) / 2), on ? kWhite : kDim, name);
        if (hot && io.MouseClicked[0] && !hotkeys::Capturing() && !controls::Capturing()) SwitchTab(i);
        tx = b.x + 12 * S;
    }
    if (nav[TabPrev]) SwitchTab(tab - 1);
    if (nav[TabNext]) SwitchTab(tab + 1);

    std::vector<Row> rows = tab == TabGame      ? GameRows(m)
                          : tab == TabStates    ? StateRows(m)
                          : tab == TabDisplay   ? DisplayRows(m)
                          : tab == TabHud       ? HudRows(m)
                          : tab == TabAudio     ? AudioRows(m)
                                                : ControlRows(m, now);
    // The selection: on a row that can be chosen.
    int& cur = sel[tab];
    auto selectable = [&](int i) { return i >= 0 && i < (int)rows.size() && rows[(size_t)i].Selectable(); };
    if (!selectable(cur))
    {
        int best = -1;
        for (int i = 0; i < (int)rows.size() && best < 0; i++)
            if (selectable(i)) best = i;
        cur = std::max(0, best);
    }
    const bool inGrid = tab == TabHud && grid.active;
    const bool capturing = hotkeys::Capturing() || controls::Capturing();
    if (!capturing && !inGrid)
    {
        if (nav[Up])
            for (int i = cur - 1; i >= 0; i--)
                if (selectable(i)) { cur = i; quitArmed = false; break; }
        if (nav[Down])
            for (int i = cur + 1; i < (int)rows.size(); i++)
                if (selectable(i)) { cur = i; quitArmed = false; break; }
    }

    // The rows, with the selected one's help under them (and a picture beside them on the states page).
    const float listX = p0.x + 30 * S, listY = tabY + tabH + 24 * S;
    const float helpH = fSmall->FontSize * 1.18f * 3 + 24 * S;
    const float listW = tab == TabStates ? pw * 0.56f : tab == TabHud ? pw * 0.4f : pw - 60 * S;
    const float listH = p1.y - listY - helpH - 10 * S;
    const float rowH = fBody->FontSize * 1.55f, headH = fSmall->FontSize * 1.9f, bigH = fBig->FontSize * 1.5f;
    std::vector<float> ys;
    float y = 0;
    for (const Row& r : rows)
    {
        ys.push_back(y);
        y += r.kind == Row::Heading ? headH : r.big ? bigH + 10 * S : rowH;
    }
    const float total = y;
    float& scroll = scrollY[tab];
    if (!rows.empty())
    {
        const float top = ys[(size_t)cur], bottom = top + (rows[(size_t)cur].big ? bigH : rowH);
        if (top - scroll < 0) scroll = top - (cur > 0 && rows[(size_t)cur - 1].kind == Row::Heading ? headH : 0);
        if (bottom - scroll > listH) scroll = bottom - listH;
    }
    if (ImGui::IsMouseHoveringRect(ImVec2(listX, listY), ImVec2(listX + listW, listY + listH), false) && io.MouseWheel != 0)
        scroll -= io.MouseWheel * rowH * 2;
    scroll = std::clamp(scroll, 0.0f, std::max(0.0f, total - listH));

    dl->PushClipRect(ImVec2(listX - 10 * S, listY), ImVec2(listX + listW + 10 * S, listY + listH), true);
    const bool mouseMoved = io.MouseDelta.x != 0 || io.MouseDelta.y != 0;
    for (size_t i = 0; i < rows.size(); i++)
    {
        Row& r = rows[i];
        const float ry = listY + ys[i] - scroll;
        const float h = r.kind == Row::Heading ? headH : r.big ? bigH : rowH;
        if (ry + h < listY || ry > listY + listH) continue;
        const ImVec2 a(listX, ry), b(listX + listW, ry + h);
        if (r.kind == Row::Heading)
        {
            Text(dl, fSmall, ImVec2(a.x + 6 * S, ry + headH - fSmall->FontSize * 1.35f), kGold, r.label.c_str());
            if (!r.value2.empty())  // (over the two boxes of the rows under it: Row::Binding)
                for (int c = 0; c < 2; c++)
                {
                    const std::string& v = c ? r.value2 : r.value;
                    const float w = listW * 0.29f, x = b.x - 22 * S - (2 - c) * w - (1 - c) * 14 * S;
                    Text(dl, fSmall, ImVec2(x + (w - Measure(fSmall, v.c_str()).x) / 2, ry + headH - fSmall->FontSize * 1.35f), kGold, v.c_str());
                }
            dl->AddLine(ImVec2(a.x + 6 * S, ry + headH - 6 * S), ImVec2(b.x, ry + headH - 6 * S), Alpha(kGold, 0.5f), 2 * S);
            continue;
        }
        const bool hot = r.Selectable() && ImGui::IsMouseHoveringRect(a, b, false) && !capturing;
        if (hot && mouseMoved && !grid.carrying) { if (cur != (int)i) quitArmed = false; cur = (int)i; grid.active = false; }
        const bool on = (int)i == cur && r.Selectable();
        ImFont* lf = r.big ? fBig : fBody;
        if (on)
        {
            Box(dl, a, b, kGoldLight, kGold, kBrown, h * 0.3f, 3 * S);
            dl->AddRectFilled(ImVec2(a.x + 4 * S, b.y - h * 0.18f), ImVec2(b.x - 4 * S, b.y - 2 * S), Alpha(kGoldDark, 0.55f), h * 0.2f,
                              ImDrawFlags_RoundCornersBottom);
        }
        else if (r.big) Box(dl, a, b, IM_COL32(60, 100, 210, 255), IM_COL32(40, 70, 170, 255), kInk, h * 0.3f, 3 * S);
        const ImU32 lc = !r.enabled ? Alpha(on ? kBrown : kDim, 0.6f) : on ? kWhite : kWhite;
        const float ly = a.y + (h - lf->FontSize) / 2;
        if (on) Text(dl, lf, ImVec2(a.x + 22 * S, ly), lc, r.label.c_str(), lf->FontSize * 0.08f);
        else Text(dl, lf, ImVec2(a.x + 22 * S, ly), lc, r.label.c_str());
        // The value at the right: arrows for choices, a pill for toggles, a bar for sliders.
        const float vr = b.x - 22 * S;
        const float labelEnd = a.x + 22 * S + Measure(lf, r.label.c_str()).x + 30 * S;
        ImU32 vc = r.enabled ? r.valueColor : Alpha(kDim, 0.7f);
        if (on && vc == kWhite) vc = kWhite;
        if (r.kind == Row::Toggle)
        {
            const bool v = r.value == "ON";
            const float w = 110 * S, ph2 = rowH * 0.62f;
            const ImVec2 ta(vr - w, a.y + (h - ph2) / 2), tb(vr, a.y + (h + ph2) / 2);
            dl->AddRectFilled(ImVec2(ta.x - 3 * S, ta.y - 3 * S), ImVec2(tb.x + 3 * S, tb.y + 3 * S), kInk, ph2);
            dl->AddRectFilled(ta, tb, v ? kGreen : IM_COL32(90, 90, 110, 255), ph2);
            const float knob = ph2 * 0.42f;
            dl->AddCircleFilled(ImVec2(v ? tb.x - ph2 / 2 : ta.x + ph2 / 2, (ta.y + tb.y) / 2), knob, kWhite, 24);
            const ImVec2 vs = Measure(fSmall, r.value.c_str());
            Text(dl, fSmall, ImVec2(v ? ta.x + 12 * S : tb.x - vs.x - 12 * S, (ta.y + tb.y - vs.y) / 2), kWhite, r.value.c_str());
            if (hot && io.MouseClicked[0] && r.enabled && r.activate) r.activate();
        }
        else if (r.kind == Row::Slider)
        {
            const float w = std::min(360 * S, listW * 0.38f), bh = rowH * 0.28f;
            const ImVec2 sa(vr - w, a.y + (h - bh) / 2), sb(vr, a.y + (h + bh) / 2);
            dl->AddRectFilled(ImVec2(sa.x - 3 * S, sa.y - 3 * S), ImVec2(sb.x + 3 * S, sb.y + 3 * S), kInk, bh);
            dl->AddRectFilled(sa, sb, IM_COL32(60, 60, 90, 255), bh);
            dl->AddRectFilled(sa, ImVec2(sa.x + (sb.x - sa.x) * std::clamp(r.fraction, 0.0f, 1.0f), sb.y), kGreen, bh);
            const ImVec2 vs = Measure(fBody, r.value.c_str());
            Text(dl, fBody, ImVec2(sa.x - vs.x - 20 * S, a.y + (h - vs.y) / 2), kWhite, r.value.c_str());
            if (hot && io.MouseDown[0] && ImGui::IsMouseHoveringRect(ImVec2(sa.x - 10 * S, a.y), ImVec2(sb.x + 10 * S, b.y), false) && r.step)
            {
                const float want = std::clamp((io.MousePos.x - sa.x) / (sb.x - sa.x), 0.0f, 1.0f);
                const int d = (int)std::lround((want - r.fraction) * r.steps);
                if (d) r.step(d);
            }
        }
        else if (r.kind == Row::Progress)
        {
            const float w = std::min(520 * S, listW * 0.55f), bh = rowH * 0.36f;
            const ImVec2 sa(vr - w, a.y + (h - bh) / 2), sb(vr, a.y + (h + bh) / 2);
            dl->AddRectFilled(ImVec2(sa.x - 3 * S, sa.y - 3 * S), ImVec2(sb.x + 3 * S, sb.y + 3 * S), kInk, bh);
            dl->AddRectFilled(sa, sb, IM_COL32(60, 60, 90, 255), bh);
            float f = r.fraction;
            if (f < 0)   // (not known: a block that goes back and forth)
            {
                const float u = 0.5f + 0.5f * std::sin(t * 2.5f);
                dl->AddRectFilled(ImVec2(sa.x + (sb.x - sa.x) * u * 0.75f, sa.y), ImVec2(sa.x + (sb.x - sa.x) * (u * 0.75f + 0.25f), sb.y), kGold, bh);
            }
            else dl->AddRectFilled(sa, ImVec2(sa.x + (sb.x - sa.x) * std::clamp(f, 0.0f, 1.0f), sb.y), kGold, bh);
            const std::string v = Fit(fSmall, r.value, std::max(10.0f, sa.x - labelEnd - 10 * S));
            const ImVec2 vs = Measure(fSmall, v.c_str());
            Text(dl, fSmall, ImVec2(sa.x - vs.x - 16 * S, a.y + (h - vs.y) / 2), kWhite, v.c_str());
        }
        else if (r.kind == Row::Binding)
        {
            // Two boxes: the controller's button, the key.
            const float w = listW * 0.29f, bh = rowH * 0.72f;
            for (int c = 0; c < 2; c++)
            {
                const ImVec2 ba(vr - (2 - c) * w - (1 - c) * 14 * S, a.y + (h - bh) / 2), bb(ba.x + w, ba.y + bh);
                const bool here = on && bindingColumn == c;
                const bool wait = r.waiting && controls::CapturingKey() == (c == 1);
                dl->AddRectFilled(ImVec2(ba.x - 3 * S, ba.y - 3 * S), ImVec2(bb.x + 3 * S, bb.y + 3 * S), here ? kWhite : kInk, bh * 0.4f);
                dl->AddRectFilled(ba, bb, wait ? kRed : here ? IM_COL32(40, 70, 170, 255) : IM_COL32(24, 38, 96, 255), bh * 0.36f);
                const std::string v = Fit(fSmall, c ? r.value2 : r.value, w - 16 * S);
                const ImVec2 vs = Measure(fSmall, v.c_str());
                Text(dl, fSmall, ImVec2((ba.x + bb.x - vs.x) / 2, (ba.y + bb.y - vs.y) / 2), v == "None" ? kGoldLight : kWhite, v.c_str(), 0.0f);
                if (hot && ImGui::IsMouseHoveringRect(ba, bb, false))
                {
                    if (mouseMoved || io.MouseClicked[0]) bindingColumn = c;
                    if (io.MouseClicked[0] && r.activate) r.activate();
                }
            }
        }
        else if (!r.value.empty())
        {
            ImFont* vf = r.kind == Row::Info ? fBody : fSmall;
            const bool arrows = r.kind == Row::Choice;
            const float arrowW = arrows ? 34 * S : 0;
            const std::string v = Fit(vf, r.value, std::max(10.0f, vr - labelEnd - 2 * arrowW));
            const ImVec2 vs = Measure(vf, v.c_str());
            const float vx = vr - arrowW - vs.x;
            Text(dl, vf, ImVec2(vx, a.y + (h - vs.y) / 2), r.kind == Row::Info ? kDim : vc, v.c_str());
            if (arrows)
            {
                const float cy = a.y + h / 2, s2 = 10 * S;
                const ImU32 ac = on ? kRed : kGold;
                auto tri = [&](float cx, int dir) {
                    dl->AddTriangleFilled(ImVec2(cx + dir * s2, cy), ImVec2(cx - dir * s2, cy - s2 * 1.2f), ImVec2(cx - dir * s2, cy + s2 * 1.2f), ac);
                };
                tri(vx - arrowW / 2 - 4 * S, -1);
                tri(vr - arrowW / 2 + 6 * S, 1);
                if (hot && io.MouseClicked[0] && r.step) r.step(io.MousePos.x < vx + vs.x / 2 ? -1 : 1);
            }
        }
        if (r.kind == Row::Button && hot && io.MouseClicked[0] && r.enabled && r.activate) r.activate();
    }
    dl->PopClipRect();
    // keyboard / controller
    if (inGrid) {}                  // (the grid's: DrawHudGrid)
    else if (!capturing && !rows.empty() && selectable(cur))
    {
        Row& r = rows[(size_t)cur];
        if (nav[Accept] && r.enabled && r.activate) r.activate();
        else if ((nav[Left] || nav[Right]) && r.enabled && r.step && r.kind != Row::Button) r.step(nav[Left] ? -1 : 1);
    }
    if (nav[Back] && !inGrid)
    {
        if (hotkeys::Capturing()) hotkeys::CaptureCancel();
        else if (quitArmed) quitArmed = false;
        else if (!launcher) requests.push_back({Act::Resume});
    }
    // A scroll bar when the rows do not fit.
    if (total > listH)
    {
        const float bx = listX + listW + 14 * S, bh = listH * listH / total, by = listY + (listH - bh) * scroll / std::max(1.0f, total - listH);
        dl->AddRectFilled(ImVec2(bx, listY), ImVec2(bx + 6 * S, listY + listH), IM_COL32(255, 255, 255, 30), 3 * S);
        dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + 6 * S, by + bh), Alpha(kGold, 0.8f), 3 * S);
    }
    if (tab == TabHud)
    {
        const float gx = listX + listW + 40 * S;
        DrawHudGrid(dl, ImVec2(gx, listY + 8 * S), ImVec2(p1.x - 36 * S, listY + listH - 6 * S));
    }
    // The states page's picture: the chosen slot's.
    if (tab == TabStates)
    {
        const int slot = SlotNow();
        const SlotView& v = slots[slot];
        const float px0 = listX + listW + 40 * S, pwid = p1.x - 30 * S - px0;
        const float aspect = v.tex && v.info.thumbH ? (float)v.info.thumbW / v.info.thumbH : 4.0f / 3.0f;
        float iw = pwid, ih = iw / aspect;
        if (ih > listH - 50 * S) { ih = listH - 50 * S; iw = ih * aspect; }
        const ImVec2 ia(px0 + (pwid - iw) / 2, listY + 8 * S), ib(ia.x + iw, ia.y + ih);
        dl->AddRectFilled(ImVec2(ia.x - 6 * S, ia.y - 6 * S), ImVec2(ib.x + 6 * S, ib.y + 6 * S), kInk, 10 * S);
        dl->AddRectFilled(ImVec2(ia.x - 3 * S, ia.y - 3 * S), ImVec2(ib.x + 3 * S, ib.y + 3 * S), kGold, 8 * S);
        if (v.tex) dl->AddImage((ImTextureID)(intptr_t)v.tex, ia, ib);
        else
        {
            dl->AddRectFilled(ia, ib, IM_COL32(20, 30, 70, 255));
            Block(dl, ImVec2((ia.x + ib.x) / 2, (ia.y + ib.y) / 2), std::min(iw, ih) * 0.3f, t);
        }
        char cap[64];
        snprintf(cap, sizeof cap, "SLOT %d", slot);
        const ImVec2 cs = Measure(fBody, cap);
        Text(dl, fBody, ImVec2((ia.x + ib.x - cs.x) / 2, ib.y + 14 * S), kWhite, cap);
    }
    // The help line.
    if (!rows.empty() && cur < (int)rows.size())
    {
        const float hy = p1.y - helpH + 4 * S;
        dl->AddLine(ImVec2(p0.x + 26 * S, hy - 8 * S), ImVec2(p1.x - 26 * S, hy - 8 * S), Alpha(kGold, 0.35f), 2 * S);
        Wrapped(dl, fSmall, ImVec2(p0.x + 30 * S, hy + 4 * S), pw - 60 * S, kDim, rows[(size_t)cur].help, 3);
    }
    DrawHints(dl, ImVec2(p0.x + 10 * S, p1.y + 22 * S), pw);
    panelBottom = p1.y;
}

void DrawToasts(ImDrawList* dl, ImVec2 size, double now)
{
    toasts.erase(std::remove_if(toasts.begin(), toasts.end(), [&](const Toast_& t) { return now > t.until; }), toasts.end());
    float y = open ? panelBottom + 70 * S : 30 * S;
    for (const Toast_& t : toasts)
    {
        const float a = (float)std::clamp(std::min((now - t.start) * 6.0, (t.until - now) * 3.0), 0.0, 1.0);
        const ImVec2 ts = Measure(fBody, t.text.c_str());
        const float w = ts.x + 60 * S, h = ts.y + 26 * S;
        const ImVec2 pa((size.x - w) / 2, y - (1 - a) * 20 * S), pb(pa.x + w, pa.y + h);
        Box(dl, pa, pb, Alpha(kGoldLight, a), Alpha(kGold, a), Alpha(kBrown, a), h * 0.3f, 3 * S);
        Text(dl, fBody, ImVec2(pa.x + 30 * S, pa.y + 13 * S), Alpha(kWhite, a), t.text.c_str());
        y += h + 14 * S;
    }
}

// While a shortcut is being changed: the countdown, big, over everything.
void DrawCountdown(ImDrawList* dl, ImVec2 size, double now)
{
    if (!hotkeys::Capturing()) return;
    const double left = hotkeys::CaptureLeft(now);
    char num[16];
    snprintf(num, sizeof num, "%d", (int)std::ceil(left));
    const std::string what = std::string("Hold the buttons for ") + hotkeys::Name(hotkeys::CaptureAction());
    const float w = std::max(Measure(fBody, what.c_str()).x + 80 * S, 520 * S), h = 260 * S;
    const ImVec2 a((size.x - w) / 2, (size.y - h) / 2), b(a.x + w, a.y + h);
    Panel(dl, a, b, kPanelTop, kPanelBottom, kGold, 24 * S, 5 * S);
    Text(dl, fBody, ImVec2((size.x - Measure(fBody, what.c_str()).x) / 2, a.y + 26 * S), kWhite, what.c_str());
    const ImVec2 ns = Measure(fTitle, num);
    Text(dl, fTitle, ImVec2((size.x - ns.x) / 2, a.y + 70 * S), kGold, num);
    const char* sub = "Esc cancels";
    Text(dl, fSmall, ImVec2((size.x - Measure(fSmall, sub).x) / 2, b.y - 46 * S), kDim, sub);
    // (a ring that empties)
    const float frac = (float)(left / 5.0);
    dl->PathArcTo(ImVec2(size.x / 2, a.y + 70 * S + ns.y / 2), ns.y * 0.75f, -1.5708f, -1.5708f + 6.2832f * frac, 48);
    dl->PathStroke(Alpha(kGold, 0.7f), 0, 6 * S);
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
    if (!ImGui_ImplSDL2_InitForOpenGL(window, context) || !ImGui_ImplOpenGL3_Init("#version 330 core"))
    {
        fprintf(stderr, "menu: error: Dear ImGui did not start: no menu\n");
        ImGui::DestroyContext();
        return false;
    }
    // (the backend opens controllers for ImGui's own navigation: not used)
    ImGui_ImplSDL2_SetGamepadMode(ImGui_ImplSDL2_GamepadMode_Manual, nullptr, 0);
    const bool font = LoadFontFile();
    fprintf(stderr, "menu: ready (Dear ImGui %s), its font %s\n", IMGUI_VERSION, font ? fontPath.c_str() : "ImGui's own (no system font found)");
    ready = true;
    return true;
}

void Shutdown()
{
    if (!ready) return;
    for (SlotView& v : slots)
        if (v.tex) glDeleteTextures(1, &v.tex), v.tex = 0;
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    ready = false;
}

bool Ready() { return ready; }

bool Event(const SDL_Event& e)
{
    if (!ready) return false;
    if (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEWHEEL)
    {
        lastMouse = Clock();
        if (!cursorShown) { SDL_ShowCursor(SDL_ENABLE); cursorShown = true; }
        if (open) usingPad = false;
    }
    if (open && e.type == SDL_KEYDOWN && !e.key.repeat && controls::CaptureKey(e.key.keysym.scancode))
    {
        keysSkip = 2;
        return true;
    }
    ImGui_ImplSDL2_ProcessEvent(&e);
    if (!open) return false;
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

void Open(bool asLauncher)
{
    open = true;
    launcher = asLauncher;
    quitArmed = false;
    padBlocked = true;
    keysSkip = 1;
    slotsDirty = true;
    if (!asLauncher && tab == TabGame) sel[TabGame] = 0;   // (Resume)
    memset(navHeld, 0, sizeof navHeld);
}

void Close()
{
    open = false;
    quitArmed = false;
    if (hotkeys::Capturing()) hotkeys::CaptureCancel();
    if (controls::Capturing()) controls::CaptureCancel();
    grid.active = grid.carrying = false;
}

bool IsOpen() { return open; }
bool IsLauncher() { return open && launcher; }

void Toast(const std::string& text, double seconds)
{
    const double now = Clock();
    if (toasts.size() >= 3) toasts.erase(toasts.begin());
    toasts.push_back({text, now, now + seconds});
}

int Slot() { return SlotNow(); }

void SetSlot(int slot)
{
    Set("states.slot", std::to_string(std::clamp(slot, 1, states::kSlots)), "1");
}

void Frame(Model& m, int dw, int dh, double now)
{
    if (!ready) return;
    settings = m.settings;
    model = &m;
    (void)dw;
    // The fonts for this window's size (made again when it changes much).
    int ww = 1, wh = 1;
    SDL_GetWindowSize(window, &ww, &wh);
    const float want = std::clamp((float)std::max(1, dh) / 1080.0f, 0.5f, 3.0f);
    const float pointScale = (float)wh / (float)std::max(1, dh);   // (window points a pixel: 1 on Windows and Linux)
    if (std::fabs(want - fontsFor) > fontsFor * 0.08f || !fBody)
    {
        BuildFonts(want * pointScale);
        ImGui_ImplOpenGL3_DestroyFontsTexture();
        ImGui_ImplOpenGL3_CreateFontsTexture();
    }
    S = fontsFor;
    if (const std::string r = hotkeys::TakeCaptureResult(); !r.empty())
    {
        Toast(r, 3.5);
        if (settings) hotkeys::Store(*settings);
        requests.push_back({Act::SettingChanged, 0, "hotkeys"});
    }
    controls::CapturePads(m.pads, now);
    if (std::string r; controls::TakeChanged(r))
    {
        if (!r.empty()) Toast(r, 3.5);
        if (settings) controls::Store(*settings);
        requests.push_back({Act::SettingChanged, 0, "controls"});
    }
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGui::NewFrame();
    ImGuiIO& io = ImGui::GetIO();
    const ImVec2 size = io.DisplaySize;
    // The pointer hides after 10 seconds without moving.
    if (cursorShown && now - lastMouse > 10.0)
    {
        SDL_ShowCursor(SDL_DISABLE);
        cursorShown = false;
    }
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    if (open)
    {
        ReadNav(m, now);
        if (launcher) World(dl, size, (float)now);
        else dl->AddRectFilled(ImVec2(0, 0), size, IM_COL32(0, 0, 20, 150));
        DrawMenu(dl, m, size, now);
    }
    DrawToasts(dl, size, now);
    DrawHint(dl, size);
    DrawCountdown(dl, size, now);
    ImGui::Render();
}

void Hint(const std::string& text, float alpha)
{
    hintText = text;
    hintAlpha = alpha;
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

bool WantsMouse() { return open; }

int PageCount() { return TabCount; }

void ShowPage(int page) { SwitchTab(std::clamp(page, 0, TabCount - 1)); }

std::string ChooseRomFile(SDL_Window* w)
{
#ifdef _WIN32
    SDL_SysWMinfo wm;
    SDL_VERSION(&wm.version);
    HWND owner = SDL_GetWindowWMInfo(w, &wm) ? wm.info.win.window : nullptr;
    wchar_t file[4096] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"Nintendo DS ROM (*.nds)\0*.nds\0All files\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = 4096;
    ofn.lpstrTitle = L"Choose your New Super Mario Bros. (USA) ROM";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn)) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, file, -1, nullptr, 0, nullptr, nullptr);
    std::string out((size_t)std::max(0, n - 1), '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, file, -1, out.data(), n, nullptr, nullptr);
    return out;
#else
    (void)w;
    // zenity (GNOME, SteamOS's desktop) or kdialog (KDE)
    for (const char* cmd : {"zenity --file-selection --title='Choose your New Super Mario Bros. (USA) ROM' --file-filter='*.nds' 2>/dev/null",
                            "kdialog --getopenfilename . '*.nds' 2>/dev/null"})
    {
        FILE* p = popen(cmd, "r");
        if (!p) continue;
        char buf[4096] = "";
        const bool got = fgets(buf, sizeof buf, p) != nullptr;
        const int rc = pclose(p);
        if (rc == 127 * 256) continue;   // (not installed)
        std::string out = got ? buf : "";
        while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
        return out;
    }
    Toast("No file dialog here: drop the ROM on this window, or put it beside the program", 5.0);
    return {};
#endif
}

void OpenFolder(const std::string& path)
{
#ifdef _WIN32
    const int n = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    std::wstring wpath((size_t)std::max(0, n - 1), L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, wpath.data(), n);
    ShellExecuteW(nullptr, L"open", wpath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#elif defined(__APPLE__)
    const std::string cmd = "open '" + path + "' &";
    if (system(cmd.c_str()) != 0) Toast("Could not open " + path);
#else
    const std::string cmd = "xdg-open '" + path + "' >/dev/null 2>&1 &";
    if (system(cmd.c_str()) != 0) Toast("Could not open " + path);
#endif
}
}
