// SPDX-License-Identifier: GPL-3.0-or-later
// Menu layout, touch detection and page navigation. No game calls, so it can be tested on a PC.
// Measurements are from ii's Stupid Menu (Frontend/Menu.cs), converted to metres.
#pragma once
#include <algorithm>
#include <array>

#include "math.hpp"

namespace menu {

// Menu space: +x points out of the panel, +y is left, +z is up.
struct Box { Vec3 pos, size; };
struct Label { Vec3 pos; Vec2 size; };

inline constexpr int kRows = 8;
enum Button { kFirstRow = 0, kPrevious = kRows, kNext, kLeave, kBack, kButtonCount };

inline constexpr Box kPanel{{0.05f, 0, 0}, {0.01f, 0.30f, 0.3825f}};
inline constexpr Label kTitle{{0.06f, 0, 0.1675f}, {0.27f, 0.034f}};
inline constexpr Label kStatus{{0.06f, 0, 0.137f}, {0.27f, 0.018f}};
inline constexpr Label kFooter{{0.06f, 0, -0.1838f}, {0.28f, 0.011f}};

inline constexpr Box box(int b) {
    if (b == kPrevious) return {{0.056f, 0.195f, 0}, {0.009f, 0.06f, 0.344f}};
    if (b == kNext) return {{0.056f, -0.195f, 0}, {0.009f, 0.06f, 0.344f}};
    if (b == kLeave) return {{0.056f, 0, 0.2218f}, {0.009f, 0.27f, 0.0306f}};
    if (b == kBack) return {{0.056f, 0, -0.2218f}, {0.009f, 0.27f, 0.0306f}};
    return {{0.056f, 0, 0.1071f - 0.03825f * static_cast<float>(b)}, {0.009f, 0.27f, 0.0306f}};
}
inline constexpr Label label(int b) {
    Box at = box(b);
    bool arrow = b == kPrevious || b == kNext;
    return {{0.064f, at.pos.y, at.pos.z}, arrow ? Vec2{0.05f, 0.05f} : Vec2{b < kRows ? 0.215f : 0.235f, 0.021f}};
}

inline constexpr float kPanelRadius = 0.026f;
inline constexpr Box kOutline{{0.0485f, 0, 0}, {0.01f, 0.312f, 0.3945f}};  // just behind the panel's front
inline constexpr Box kLine{{0.0555f, 0, 0.1262f}, {0.002f, 0.2f, 0.0016f}};  // under the title
inline constexpr float kDotSize = 0.011f;  // at the end of a row, lit when the mod is on
inline constexpr Vec3 lamp(int row) { return {0.0606f, -0.1195f, box(row).pos.z}; }

// Quaternion.Euler(180, 90, 90), which turns text to face out of the panel.
inline constexpr float kHalf = 0.70710678f;
inline const Quat kTextRot = Quat{0, kHalf, 0, kHalf} * Quat{1, 0, 0, 0} * Quat{0, 0, kHalf, kHalf};
inline constexpr Vec3 kFingertip{0, -0.1f, 0};  // from the hand
inline constexpr float kTouchDepth = 0.015f;
inline constexpr double kCooldown = 0.2;
inline constexpr std::array<float, 3> kScales{0.8f, 1.0f, 1.3f};

// Which button the fingertip is touching, or -1.
inline int touchedButton(Pose menu, float scale, Vec3 fingertip) {
    Vec3 p = rotate(inverse(menu.rot), fingertip - menu.pos) * (1 / scale);
    for (int i = 0; i < kButtonCount; i++) {
        Box b = box(i);
        Vec3 d = p - b.pos;
        if (std::fabs(d.x) <= kTouchDepth && std::fabs(d.y) <= b.size.y / 2 && std::fabs(d.z) <= b.size.z / 2)
            return i;
    }
    return -1;
}

// One press per touch: the finger must leave the buttons before the next one counts.
class Finger {
public:
    bool press(int button, double now) {
        bool fresh = button >= 0 && !touching_ && now - last_ >= kCooldown;
        touching_ = button >= 0;
        if (fresh) last_ = now;
        return fresh;
    }

private:
    bool touching_ = false;
    double last_ = -1;
};

struct Theme { Color panelA, panelB, off, on, text; };
inline constexpr Color rgb(int r, int g, int b) {
    return {static_cast<float>(r) / 255, static_cast<float>(g) / 255, static_cast<float>(b) / 255, 1};
}
inline constexpr std::array<Theme, 9> kThemes{{
    {rgb(140, 40, 230), rgb(0, 0, 0), rgb(72, 58, 104), rgb(176, 70, 255), rgb(245, 235, 255)},  // main: purple to black
    {rgb(255, 128, 0), rgb(255, 102, 0), rgb(170, 85, 0), rgb(85, 42, 0), rgb(255, 190, 125)},  // ii's
    {rgb(24, 24, 30), rgb(34, 34, 44), rgb(50, 50, 64), rgb(110, 90, 220), rgb(235, 235, 245)},
    {rgb(0, 110, 190), rgb(0, 80, 160), rgb(0, 65, 120), rgb(0, 190, 210), rgb(215, 240, 255)},
    {rgb(40, 110, 55), rgb(28, 85, 45), rgb(20, 60, 32), rgb(130, 190, 60), rgb(225, 250, 215)},
    {rgb(255, 130, 195), rgb(245, 100, 175), rgb(205, 70, 140), rgb(120, 30, 90), rgb(255, 235, 245)},
    {rgb(140, 10, 15), rgb(100, 5, 10), rgb(65, 5, 8), rgb(225, 45, 40), rgb(255, 215, 210)},
    {rgb(105, 45, 165), rgb(80, 30, 135), rgb(55, 20, 95), rgb(185, 100, 245), rgb(240, 225, 255)},
    {rgb(5, 12, 5), rgb(8, 22, 8), rgb(10, 35, 12), rgb(0, 130, 35), rgb(70, 255, 100)},
}};

// Which list is showing: the categories (category == -1) or the mods in one of them.
struct Navigator {
    int category = -1, page = 0;

    static int pages(int items) { return std::max(1, (items + kRows - 1) / kRows); }
    int item(int row) const { return page * kRows + row; }
    void turn(int by, int items) { page = (page + by + pages(items)) % pages(items); }
    void open(int c) { mainPage_ = page; category = c; page = 0; }
    void back() { if (category >= 0) { category = -1; page = mainPage_; } }

private:
    int mainPage_ = 0;  // so going back returns to the page you left
};

}  // namespace menu
