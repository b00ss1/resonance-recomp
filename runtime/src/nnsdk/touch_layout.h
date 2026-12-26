#pragma once
// On-screen gamepad layout, shared by the loader (hit testing) and the HUD (drawing).
#include <stdint.h>

namespace touchpad {
enum Anchor { kFromLeft, kFromRight, kFromCenter };
enum Kind { kButton, kLeftStick, kRightStick };
struct Control {
    Kind kind;
    Anchor anchor;
    int x, y, r;        // in pixels of a 1080p-high screen
    uint64_t bit;       // nn::hid::NpadButton (0 for sticks)
    const char* label;  // "<" ">" "^" "v" are d-pad arrows
};
inline constexpr Control kControls[] = {
    {kLeftStick, kFromLeft, 230, 780, 130, 0, "L"},
    {kRightStick, kFromRight, 500, 910, 120, 0, "R"},
    {kButton, kFromRight, 125, 720, 58, 1u << 0, "A"},
    {kButton, kFromRight, 230, 825, 58, 1u << 1, "B"},
    {kButton, kFromRight, 230, 615, 58, 1u << 2, "X"},
    {kButton, kFromRight, 335, 720, 58, 1u << 3, "Y"},
    {kButton, kFromLeft, 430, 910, 50, 1u << 12, "<"},
    {kButton, kFromLeft, 520, 820, 50, 1u << 13, "^"},
    {kButton, kFromLeft, 610, 910, 50, 1u << 14, ">"},
    {kButton, kFromLeft, 520, 1000, 50, 1u << 15, "v"},
    {kButton, kFromLeft, 170, 270, 65, 1u << 6, "L"},
    {kButton, kFromRight, 170, 270, 65, 1u << 7, "R"},
    {kButton, kFromLeft, 170, 110, 65, 1u << 8, "ZL"},
    {kButton, kFromRight, 170, 110, 65, 1u << 9, "ZR"},
    {kButton, kFromCenter, 90, 60, 45, 1u << 10, "+"},
    {kButton, kFromCenter, -90, 60, 45, 1u << 11, "-"},
    {kButton, kFromLeft, 420, 720, 50, 1u << 4, "L3"},
    {kButton, kFromRight, 500, 710, 50, 1u << 5, "R3"},
};
inline constexpr int kCount = sizeof kControls / sizeof kControls[0];

struct Circle {
    int x, y, r;
};
inline Circle place(const Control& c, int width, int height) {
    const float s = height / 1080.0f;
    const int dx = static_cast<int>(c.x * s);
    const int x = c.anchor == kFromLeft ? dx : c.anchor == kFromRight ? width - dx : width / 2 + dx;
    return {x, static_cast<int>(c.y * s), static_cast<int>(c.r * s)};
}
// L3 and R3 only exist when switched on in the settings panel.
inline bool enabled(const Control& c, bool clicks) { return clicks || !(c.bit & (1u << 4 | 1u << 5)); }
// The control under a finger (with some slack around it), or -1.
inline int hit(float px, float py, int width, int height, bool clicks) {
    int best = -1;
    float best_d = 1.25f * 1.25f;
    for (int k = 0; k < kCount; k++) {
        if (!enabled(kControls[k], clicks)) continue;
        const Circle c = place(kControls[k], width, height);
        const float dx = px - c.x, dy = py - c.y, d = (dx * dx + dy * dy) / static_cast<float>(c.r * c.r);
        if (d <= best_d) best = k, best_d = d;
    }
    return best;
}
}  // namespace touchpad
