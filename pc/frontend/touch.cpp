// The touchscreen (touch.h).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "touch.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <vector>

#include "controls.h"
#include "imgui.h"
#include "look.h"
#include "ui.h"

namespace touch
{
namespace
{
enum Id { A, B, X, Y, L, R, Select, Start_, Menu, Count, Pad = 50, Item_, None = -1 };
struct Button { int action; const char* label; float x, y, hw, hh; ImU32 ink; };

bool here = false, on = true;
float scale = 1.0f;
Place place = Place::Menu;
float W = 0, H = 0, U = 0;                      // the window's pixels, the layout's unit
Button buttons[Count];
float padX = 0, padY = 0;                       // the d-pad's middle: at rest, or under its finger
float restX = 0, restY = 0;
uint32_t padBits = 0;
float itemX = 0, itemY = 0, itemR = 0;
bool away = false;                              // a controller or a keyboard is used
bool menuAsked = false;
struct Finger { SDL_FingerID id; int owner; };
std::vector<Finger> fingers;
std::deque<SDL_Event> queue;                    // the events to hand out before SDL's next
Uint32 windowId = 0;

// The finger that is a mouse: in the program's menu it taps, or drags up and down (Scroll) or sideways (Press).
struct { bool there = false; SDL_FingerID id = 0; float x = 0, y = 0, fromX = 0, fromY = 0; enum { Waits, Scroll, Press } way = Waits; } mouse;

const float kPadReach = 2.0f, kFace = 0.88f, kFaceStep = 1.72f;

void Layout()
{
    // (as large as on a phone on a tablet too: by the screen's inches where they are known)
    float u = std::min(W, H) / 13.5f;
    [[maybe_unused]] float dpi = 0;
#ifdef __ANDROID__
    if (SDL_GetDisplayDPI(0, &dpi, nullptr, nullptr) == 0 && dpi > 100) u = std::min(u, dpi * 0.235f);
#endif
    U = u *= scale;
    const float cx = W - 3.4f * u, cy = H - 3.5f * u, row = H - 7.3f * u, top = 0.95f * u;
    const float face = kFace * u, step = kFaceStep * u;
    const ImU32 light = IM_COL32(255, 255, 255, 255);
    buttons[A] = {controls::A, "A", cx + step, cy, face, face, IM_COL32(255, 122, 110, 255)};
    buttons[B] = {controls::B, "B", cx, cy + step, face, face, IM_COL32(255, 214, 38, 255)};
    buttons[X] = {controls::X, "X", cx, cy - step, face, face, IM_COL32(122, 184, 255, 255)};
    buttons[Y] = {controls::Y, "Y", cx - step, cy, face, face, IM_COL32(112, 228, 134, 255)};
    buttons[L] = {controls::L, "L", 2.1f * u, row, 1.35f * u, 0.55f * u, light};
    buttons[R] = {controls::R, "R", W - 2.1f * u, row, 1.35f * u, 0.55f * u, light};
    // (the game's own menus have their heading in the middle)
    const bool aside = place == Place::Other;
    buttons[Select] = {controls::Select, "SELECT", aside ? 3.6f * u : W / 2 - 2.35f * u, top, 1.2f * u, 0.45f * u, light};
    buttons[Start_] = {controls::Start, "START", aside ? W - 1.8f * u : W / 2 + 2.35f * u, top, 1.2f * u, 0.45f * u, light};
    buttons[Menu] = {-1, "", aside ? 1.4f * u : W / 2, top, 0.62f * u, 0.62f * u, light};
    restX = 3.2f * u, restY = H - 3.4f * u;
}

bool There(int id) { return place != Place::Minigames || id == Menu; }

int Hit(float x, float y)
{
    for (int i = 0; i < Count; i++)
    {
        const Button& b = buttons[i];
        const float dx = std::fabs(x - b.x), dy = std::fabs(y - b.y);
        if (There(i) && (b.hw != b.hh ? dx <= b.hw * 1.1f && dy <= b.hh * 1.5f : dx * dx + dy * dy <= b.hw * b.hw * 1.45f)) return i;
    }
    if (place == Place::Minigames) return None;
    if (itemR > 0 && std::hypot(x - itemX, y - itemY) <= itemR * 1.3f) return Item_;
    if (place == Place::Level ? x < W * 0.42f && y > H * 0.3f : std::hypot(x - restX, y - restY) <= kPadReach * U * 1.25f) return Pad;
    return None;
}

// A d-pad's direction for where its finger is from its middle: more sideways than up and down, as one runs with it.
void PadMove(float x, float y)
{
    const float reach = kPadReach * U;
    float dx = x - padX, dy = y - padY;
    const float far = std::hypot(dx, dy);
    if (place == Place::Level && far > reach)           // (it goes along with a finger that leaves it)
    {
        padX = std::max(reach, padX + dx * (far - reach) / far), padY = std::min(H - reach * 0.6f, padY + dy * (far - reach) / far);
        dx = x - padX, dy = y - padY;
    }
    padBits = 0;
    if (far < reach * 0.22f) return;
    if (std::fabs(dx) > far * 0.45f) padBits |= 1u << (dx > 0 ? controls::Right : controls::Left);
    if (std::fabs(dy) > far * 0.58f) padBits |= 1u << (dy > 0 ? controls::Down : controls::Up);
}

void LetGo()
{
    fingers.clear();
    padBits = 0;
    padX = restX, padY = restY;
}

void Mouse(Uint32 type, float x, float y)
{
    SDL_Event e{};
    e.type = type;
    if (type == SDL_MOUSEMOTION)
    {
        e.motion.windowID = windowId, e.motion.which = SDL_TOUCH_MOUSEID;
        e.motion.x = (int)x, e.motion.y = (int)y;
        e.motion.state = mouse.way == mouse.Press ? SDL_BUTTON_LMASK : 0;
    }
    else
    {
        e.button.windowID = windowId, e.button.which = SDL_TOUCH_MOUSEID;
        e.button.button = SDL_BUTTON_LEFT, e.button.clicks = 1;
        e.button.state = type == SDL_MOUSEBUTTONDOWN ? SDL_PRESSED : SDL_RELEASED;
        e.button.x = (int)x, e.button.y = (int)y;
    }
    queue.push_back(e);
}

void MouseFinger(const SDL_TouchFingerEvent& f, float x, float y)
{
    const bool menu = place == Place::Menu;
    if (f.type == SDL_FINGERDOWN)
    {
        if (mouse.there) return;
        mouse.there = true, mouse.id = f.fingerId;
        mouse.x = mouse.fromX = x, mouse.y = mouse.fromY = y;
        mouse.way = menu ? mouse.Waits : mouse.Press;
        ui::Drag(0, true);
        Mouse(SDL_MOUSEMOTION, x, y);
        if (!menu) Mouse(SDL_MOUSEBUTTONDOWN, x, y);
        return;
    }
    if (!mouse.there || f.fingerId != mouse.id) return;
    if (mouse.way == mouse.Waits)
    {
        const float dx = x - mouse.fromX, dy = y - mouse.fromY, far = std::min(W, H) / 40;
        if (std::fabs(dy) > far && std::fabs(dy) >= std::fabs(dx)) mouse.way = mouse.Scroll, mouse.y = y;
        else if (std::fabs(dx) > far)
        {
            mouse.way = mouse.Press;
            Mouse(SDL_MOUSEBUTTONDOWN, mouse.fromX, mouse.fromY);
        }
    }
    if (f.type == SDL_FINGERMOTION)
    {
        if (mouse.way == mouse.Scroll) ui::Drag(y - mouse.y, true);
        if (mouse.way == mouse.Press) Mouse(SDL_MOUSEMOTION, x, y);
    }
    else
    {
        if (mouse.way == mouse.Waits) Mouse(SDL_MOUSEBUTTONDOWN, x, y);
        if (mouse.way != mouse.Scroll) Mouse(SDL_MOUSEBUTTONUP, x, y);
        else ui::Drag(0, false);
        mouse.there = false;
    }
    mouse.x = x, mouse.y = y;
}

void FingerEvent(const SDL_TouchFingerEvent& f)
{
    const float x = f.x * W, y = f.y * H;
    if (f.windowID) windowId = f.windowID;
    if (f.type == SDL_FINGERDOWN)
    {
        // (the first touch after a controller only brings them back)
        const bool back = away && on && place != Place::Menu;
        away = false;
        if (back) return;
        const int owner = Controls() ? Hit(x, y) : None;
        if (owner == None) return MouseFinger(f, x, y);
        if (owner == Pad)
        {
            for (const Finger& o : fingers)
                if (o.owner == Pad) return;
            if (place == Place::Level) padX = std::max(x, kPadReach * U), padY = std::min(y, H - kPadReach * U * 0.6f);
            PadMove(x, y);
        }
        if (owner == Menu) menuAsked = true;
        fingers.push_back({f.fingerId, owner});
        return;
    }
    const auto it = std::find_if(fingers.begin(), fingers.end(), [&](const Finger& o) { return o.id == f.fingerId; });
    if (it == fingers.end()) return MouseFinger(f, x, y);
    if (f.type == SDL_FINGERUP)
    {
        if (it->owner == Pad) padBits = 0, padX = restX, padY = restY;
        fingers.erase(it);
    }
    else if (it->owner == Pad) PadMove(x, y);
    else if (it->owner <= Y)
    {
        for (int i : {A, B, X, Y})
            if (std::hypot(x - buttons[i].x, y - buttons[i].y) <= buttons[i].hw) it->owner = i;
    }
}
}

void Start(bool is)
{
    here = is;
    if (!here) return;
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");      // (they are made here)
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
}

bool Here() { return here; }

void Set(bool isOn, float size)
{
    on = isOn;
    if (size != scale) scale = size, W = 0;
    if (!on) LetGo();
}

void Show(Place now, int w, int h)
{
    if (!here) return;
    if (w != W || h != H)
    {
        W = (float)w, H = (float)h;
        Layout();
        LetGo();
    }
    if (now == place) return;
    place = now;
    Layout();
    if (place == Place::Menu || place == Place::Minigames) LetGo();
    else if (!padBits) padX = restX, padY = restY;
}

void Item(float x, float y, float r) { itemX = x, itemY = y, itemR = r; }

bool Poll(SDL_Event* e)
{
    for (;;)
    {
        if (!queue.empty())
        {
            *e = queue.front();
            queue.pop_front();
            return true;
        }
        if (!SDL_PollEvent(e)) return false;
        if (!here) return true;
        switch (e->type)
        {
        case SDL_FINGERDOWN:
        case SDL_FINGERMOTION:
        case SDL_FINGERUP: FingerEvent(e->tfinger); continue;
        case SDL_CONTROLLERBUTTONDOWN: if (!away) away = true, LetGo(); return true;
        case SDL_KEYDOWN:
        case SDL_KEYUP:
            if (e->key.keysym.scancode == SDL_SCANCODE_AC_BACK) e->key.keysym.scancode = SDL_SCANCODE_ESCAPE, e->key.keysym.sym = SDLK_ESCAPE;
            else if (e->type == SDL_KEYDOWN && !away && !SDL_IsTextInputActive()) away = true, LetGo();
            return true;
        default: return true;
        }
    }
}

bool Controls() { return here && on && !away && place != Place::Menu && W > 0; }

uint32_t Bits()
{
    if (!Controls()) return 0;
    uint32_t bits = padBits;
    for (const Finger& f : fingers)
        if (f.owner == Item_) bits |= 1u << controls::Item;
        else if (f.owner < Count && buttons[f.owner].action >= 0) bits |= 1u << buttons[f.owner].action;
    return bits;
}

bool TakeMenu()
{
    const bool asked = menuAsked;
    menuAsked = false;
    return asked;
}

float Left() { return Controls() && place != Place::Minigames ? restX + kPadReach * U : 0; }
float Right() { return Controls() && place != Place::Minigames ? W - (buttons[Y].x - buttons[Y].hw) : 0; }

void Draw(ImDrawList* dl)
{
    if (!Controls()) return;
    const auto faded = [](ImU32 c, float a) { return (c & 0x00FFFFFFu) | (ImU32)(a * 255.0f) << IM_COL32_A_SHIFT; };
    const ImU32 black = IM_COL32(0, 0, 0, 255), white = IM_COL32(255, 255, 255, 255);
    const float line = std::max(1.5f, U * 0.07f);
    const auto holds = [](int id) { return std::any_of(fingers.begin(), fingers.end(), [&](const Finger& f) { return f.owner == id; }); };
    for (int i = 0; i < Count; i++)
    {
        if (!There(i)) continue;
        const Button& b = buttons[i];
        const bool held = holds(i);
        const ImVec2 p(b.x - b.hw, b.y - b.hh), q(b.x + b.hw, b.y + b.hh);
        dl->AddRectFilled(p, q, faded(held ? b.ink : black, held ? 0.6f : 0.42f), b.hh);
        dl->AddRect(p, q, faded(held ? white : b.ink, held ? 0.9f : 0.6f), b.hh, 0, line);
        if (i == Menu) look::DrawIcon(dl, look::Gear, ImVec2(b.x, b.y), b.hh * 1.15f, faded(white, 0.8f));
        else
        {
            const float px = b.hh * (b.label[1] ? 0.95f : i <= Y ? 1.05f : 1.15f);
            look::TextCentered(dl, look::Bold, px, b.x, b.y - px * 0.62f, faded(held ? white : b.ink, 1.0f), b.label);
        }
    }
    if (place == Place::Minigames) return;
    // The d-pad: a cross with an arrow on each arm.
    const float arm = 1.72f * U, half = 0.58f * U;
    const ImVec2 cross[] = {{padX - half, padY - arm}, {padX + half, padY - arm}, {padX + half, padY - half}, {padX + arm, padY - half}, {padX + arm, padY + half}, {padX + half, padY + half},
                            {padX + half, padY + arm}, {padX - half, padY + arm}, {padX - half, padY + half}, {padX - arm, padY + half}, {padX - arm, padY - half}, {padX - half, padY - half}};
    dl->AddConcavePolyFilled(cross, 12, faded(black, 0.34f));
    dl->AddPolyline(cross, 12, faded(white, 0.5f), ImDrawFlags_Closed, line);
    static const struct { int action; float x, y; } ways[] = {{controls::Up, 0, -1}, {controls::Down, 0, 1}, {controls::Left, -1, 0}, {controls::Right, 1, 0}};
    for (const auto& w : ways)
    {
        const bool held = padBits >> w.action & 1;
        const float x = padX + w.x * arm * 0.7f, y = padY + w.y * arm * 0.7f, s = 0.3f * U;
        if (held)
        {
            const ImVec2 c(padX + w.x * (arm + half) / 2, padY + w.y * (arm + half) / 2);
            const float hx = w.x ? (arm - half) / 2 : half, hy = w.y ? (arm - half) / 2 : half;
            dl->AddRectFilled(ImVec2(c.x - hx, c.y - hy), ImVec2(c.x + hx, c.y + hy), faded(white, 0.4f));
        }
        dl->AddTriangleFilled(ImVec2(x + w.x * s, y + w.y * s), ImVec2(x - w.x * s * 0.6f - w.y * s, y - w.y * s * 0.6f + w.x * s),
                              ImVec2(x - w.x * s * 0.6f + w.y * s, y - w.y * s * 0.6f - w.x * s), faded(white, held ? 1.0f : 0.7f));
    }
}
}
