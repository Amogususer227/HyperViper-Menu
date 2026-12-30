// SPDX-License-Identifier: GPL-3.0-or-later
// What only the Steam version has: a mouse, a keyboard and a screen. The headset's build doesn't use this file.
#pragma once
#include <cstdint>

#include "game.hpp"
#include "imgui_menu.hpp"

namespace steam {

enum Key : uint32_t { kLeftGrab = 1, kRightGrab = 2, kX = 4, kA = 8, kB = 16, kLeftTrigger = 32, kRightTrigger = 64, kUpKey = 128, kDownKey = 256, kFast = 512 };

// Once per frame from steam/menu/Plugin.cs, which has the same struct
struct Desktop {
    uint32_t keys = 0;             // the ones that are held. All 0 while a headset is used
    int32_t flat = 0;              // 1: played without a headset
    float moveX = 0, moveY = 0, turn = 0;
    Vec3 eye, look;                // a line from the camera through the mouse
    int32_t toggle = 0;            // 1: the menu's key was pressed, which may be a letter you type. 2: F8, which never is
    float mouseX = 0, mouseY = 0;  // on the menu's window, in its own points
    int32_t mouseOn = 0, mouseDown = 0;
    float scroll = 0;
    int32_t typed = 0;             // a letter, or one of menu::kKeys
};
struct Screen {  // the menu as a list of triangles, one wide and centred
    int32_t open, points, corners;
    Vec3 const* at;
    Vec2 const* uv;
    Color const* color;
    int32_t const* triangles;
};
extern Desktop desktop;
extern bool typing, overMenu;      // the keyboard, or the mouse, is for the menu

bool load(char const* assembly);   // asks for a file with scripts
void addKeys(game::Input& in);
void aim(Pose& hand);              // without a headset, your hand points where the mouse is
void keyboardFly(Vec3& velocity, Pose const& head, float speed);

}  // namespace steam

// In mod.cpp
void setSaveFolder(char const* folder);
imgui_menu::Picture const& menuLetters();
game::PanelMesh const* screenMenu();  // null while it is closed
