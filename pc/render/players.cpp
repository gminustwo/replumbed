// The colors of players who play as the same character (players.h).
//
// Mario's clothes are told from the rest of him by their color, in the DS's textures as in a pack's: red and blue. His skin and hair
// are orange, and stay. Luigi's are green and blue.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#include "players.h"

#include <algorithm>
#include <cmath>

namespace render
{
// (keep in step with Recolor below)
const char* const kRecolor = R"(
vec3 Hue(float h, float s, float v)
{
    vec3 k = clamp(abs(mod(h / 60.0 + vec3(0.0, 4.0, 2.0), 6.0) - 3.0) - 1.0, 0.0, 1.0);
    return clamp(v, 0.0, 1.0) * mix(vec3(1.0), k, clamp(s, 0.0, 1.0));
}
float Apart(float a, float b) { return abs(mod(a - b + 540.0, 360.0) - 180.0); }
vec3 Recolor(vec3 c, int look)
{
    float v = max(c.r, max(c.g, c.b)), span = v - min(c.r, min(c.g, c.b));
    if (look == 0 || span < 0.02) return c;
    float s = span / v, h = 60.0 * (v == c.r ? (c.g - c.b) / span : v == c.g ? (c.b - c.r) / span + 2.0 : (c.r - c.g) / span + 4.0);
    if (look >= 7)
    {
        float skin = (1.0 - smoothstep(14.0, 22.0, Apart(h, 28.0))) * (1.0 - smoothstep(0.65, 0.8, s));
        return mix(Hue(h + (look == 7 ? 135.0 : look == 8 ? 250.0 : 180.0), s, v), c, skin);
    }
    bool mario = look <= 3;
    float shirt = mario ? (1.0 - smoothstep(12.0, 20.0, Apart(h, 356.0))) * smoothstep(0.45, 0.65, s)
                        : (1.0 - smoothstep(42.0, 56.0, Apart(h, 132.0))) * smoothstep(0.22, 0.4, s);
    float below = (1.0 - smoothstep(28.0, 40.0, Apart(h, 228.0))) * smoothstep(0.22, 0.4, s);
    vec3 a = look == 1 ? Hue(48.0, s * 0.95, v * 1.15) : look == 2 ? Hue(192.0, s * 0.8, v * 1.12) : look == 3 ? Hue(322.0, s * 0.65, v * 1.15)
           : look == 4 ? Hue(282.0, s * 0.8, v * 1.1) : look == 5 ? Hue(26.0, s, v * 1.3) : Hue(196.0, s * 0.6, v * 1.35);
    vec3 b = look == 1 ? Hue(276.0, s * 0.75, v) : look == 2 ? Hue(228.0, s * 0.35, v * 0.42) : look == 3 ? Hue(168.0, s * 0.85, v * 0.8)
           : look == 4 ? Hue(255.0, s * 0.35, v * 0.4) : look == 5 ? Hue(182.0, s * 0.75, v * 0.75) : Hue(215.0, s * 0.12, v * 1.15);
    return mix(mix(c, a, shirt), b, below);
}
)";

namespace
{
struct Color { float r, g, b; };

float Smooth(float a, float b, float x)
{
    x = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}
float Mod(float a, float b) { return a - b * std::floor(a / b); }
Color Mix(Color a, Color b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
Color Hue(float h, float s, float v)
{
    s = std::clamp(s, 0.0f, 1.0f), v = std::clamp(v, 0.0f, 1.0f);
    const auto one = [&](float more) { return v * (1.0f + (std::clamp(std::fabs(Mod(h / 60.0f + more, 6.0f) - 3.0f) - 1.0f, 0.0f, 1.0f) - 1.0f) * s); };
    return {one(0), one(4), one(2)};
}
float Apart(float a, float b) { return std::fabs(Mod(a - b + 540.0f, 360.0f) - 180.0f); }
}

uint32_t Recolor(uint32_t color, int look)
{
    const Color c{(color >> 16 & 255) / 255.0f, (color >> 8 & 255) / 255.0f, (color & 255) / 255.0f};
    const float v = std::max({c.r, c.g, c.b}), span = v - std::min({c.r, c.g, c.b});
    if (!look || span < 0.02f) return color;
    const float s = span / v, h = 60.0f * (v == c.r ? (c.g - c.b) / span : v == c.g ? (c.b - c.r) / span + 2.0f : (c.r - c.g) / span + 4.0f);
    Color out;
    if (look >= LookOther2)
        out = Mix(Hue(h + (look == LookOther2 ? 135.0f : look == LookOther3 ? 250.0f : 180.0f), s, v), c, (1.0f - Smooth(14, 22, Apart(h, 28))) * (1.0f - Smooth(0.65f, 0.8f, s)));
    else
    {
        struct To { float h, s, v; };
        static const To shirts[] = {{48, 0.95f, 1.15f}, {192, 0.8f, 1.12f}, {322, 0.65f, 1.15f}, {282, 0.8f, 1.1f}, {26, 1, 1.3f}, {196, 0.6f, 1.35f}};
        static const To belows[] = {{276, 0.75f, 1}, {228, 0.35f, 0.42f}, {168, 0.85f, 0.8f}, {255, 0.35f, 0.4f}, {182, 0.75f, 0.75f}, {215, 0.12f, 1.15f}};
        const To a = shirts[look - 1], b = belows[look - 1];
        const float shirt = look <= LookMario4 ? (1.0f - Smooth(12, 20, Apart(h, 356))) * Smooth(0.45f, 0.65f, s) : (1.0f - Smooth(42, 56, Apart(h, 132))) * Smooth(0.22f, 0.4f, s);
        const float below = (1.0f - Smooth(28, 40, Apart(h, 228))) * Smooth(0.22f, 0.4f, s);
        out = Mix(Mix(c, Hue(a.h, s * a.s, v * a.v), shirt), Hue(b.h, s * b.s, v * b.v), below);
    }
    const auto byte = [](float x) { return (uint32_t)std::lround(std::clamp(x, 0.0f, 1.0f) * 255.0f); };
    return byte(out.r) << 16 | byte(out.g) << 8 | byte(out.b);
}
}
