// The minigames' pointer (minigames.h).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "minigames.h"
#include "state.h"

#include <algorithm>
#include <cmath>

namespace nsmb
{
namespace
{
enum : uint32_t
{
    kA = 1 << 0, kB = 1 << 1, kRight = 1 << 4, kLeft = 1 << 5, kUp = 1 << 6, kDown = 1 << 7, kDirections = kRight | kLeft | kUp | kDown,
    kBlow = 1 << 8 | 1 << 9 | 1 << 10 | 1 << 11     // R, L, X, Y
};
const float kStickSpeed = 330.0f, kPadSpeed = 170.0f;       // DS pixels a second
const float kDeadZone = 0.12f;
const double kShown = 10.0;                                 // seconds after it was last used
const double kUsed = 2.5;                                   // (Used)
}

void MinigamePointer::Update(bool isOn, bool back, double now, uint32_t& keys, float x, float y)
{
    const float dt = (float)std::clamp(now - last, 0.0, 0.05);
    last = now;
    if (isOn && !on) px = 128.0f, py = 96.0f, shownUntil = 0;
    on = isOn;
    down = goesBack = blows = false;
    if (!on) return;

    const float length = std::sqrt(x * x + y * y);
    float speed = 0.0f;
    if (length > kDeadZone)
    {
        // (slowly near the middle, to aim)
        const float far = std::min((length - kDeadZone) / (1.0f - kDeadZone), 1.0f);
        speed = kStickSpeed * far * far;
        x /= length, y /= length;
    }
    else if (keys & kDirections)
    {
        x = (float)((keys & kRight) != 0) - (float)((keys & kLeft) != 0);
        y = (float)((keys & kDown) != 0) - (float)((keys & kUp) != 0);
        speed = x != 0 && y != 0 ? kPadSpeed * 0.7071f : kPadSpeed;
    }
    px = std::clamp(px + x * speed * dt, 0.0f, 255.0f);
    py = std::clamp(py + y * speed * dt, 0.0f, 191.0f);
    down = (keys & kA) != 0;
    blows = (keys & kBlow) != 0;
    goesBack = back && !down && (keys & kB);
    if (speed > 0.0f || down) shownUntil = now + kShown;
    keys &= ~(kA | kDirections | kBlow);
}

bool MinigamePointer::Used(double now) const { return on && now < shownUntil - kShown + kUsed; }

TwoScreens PlaceOneScreen(int w, int h, int which)
{
    TwoScreens t{};
    const int wide = std::min(w, h * 4 / 3), high = wide * 3 / 4;
    for (int s = 0; s < 2; s++) t.w[s] = wide, t.h[s] = high, t.x[s] = s == which ? (w - wide) / 2 : -1000000, t.y[s] = s == which ? (h - high) / 2 : -1000000;
    return t;
}

TwoScreens PlaceScreens(int w, int h, int large, bool above)
{
    TwoScreens t{};
    if (above || w < h * 1.15f)
    {
        const int high = std::min(h / 2, w * 3 / 4), wide = high * 4 / 3;
        for (int s = 0; s < 2; s++) t.x[s] = (w - wide) / 2, t.y[s] = s ? h / 2 : h / 2 - high, t.w[s] = wide, t.h[s] = high;
        return t;
    }
    const int most = h * 4 / 3, first = large < 0 ? std::min(most, w / 2) : std::min(most, w * 3 / 4), other = large < 0 ? first : std::min(first, w - first);
    // (the large one on the left; of two alike, the upper one)
    const int l = std::max(0, large), left = (w - first - other) / 2;
    t.w[l] = first, t.w[1 - l] = other;
    t.x[l] = left, t.x[1 - l] = left + first;
    for (int s = 0; s < 2; s++) t.h[s] = t.w[s] * 3 / 4, t.y[s] = (h - t.h[s]) / 2;
    return t;
}

uint32_t OwnKeys(const GameState& last, uint32_t keys, uint32_t& touch)
{
    constexpr uint32_t kSelect = 1 << 2, kItemX = 216, kItemY = 152;
    static uint32_t before = 0;
    static int left = 0;
    if ((keys & ~before & kSelect) && last.scene == (uint16_t)Scene::Stage && !last.paused) left = 6;       // (frames)
    before = keys;
    if (left > 0 && !(touch & 0x80000000u)) touch = 0x80000000u | kItemX << 8 | kItemY, left--;
    return keys;
}

void MinigamePointer::Draw(render::Overlay& overlay, const render::Rect& screen, double now) const
{
    if (!on || now >= shownUntil) return;
    // A ring, smaller while it touches: what is under it stays in sight.
    const float k = screen.w / 256.0f, r = (down ? 5.5f : 7.5f) * k, line = 2.2f * k, rim = 1.0f * k;
    const float x = screen.x + (px + 0.5f) * k, y = screen.y + (py + 0.5f) * k;
    const float fade = (float)std::clamp((shownUntil - now) / 0.3, 0.0, 1.0);
    const float none[4] = {0.0f, 0.0f, 0.0f, 0.0f}, dark[4] = {0.05f, 0.05f, 0.1f, 0.9f * fade};
    const float inside[4] = {1.0f, 1.0f, 1.0f, (down ? 0.35f : 0.0f) * fade}, color[4] = {1.0f, 0.86f, 0.1f, fade};
    overlay.Box({x - r - rim, y - r - rim, 2 * (r + rim), 2 * (r + rim)}, r + rim, none, line + 2 * rim, dark);
    overlay.Box({x - r, y - r, 2 * r, 2 * r}, r, inside, line, color);
}
}
