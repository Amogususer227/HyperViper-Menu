// SPDX-License-Identifier: GPL-3.0-or-later
// The menu itself, made with Dear ImGui. It ends up as a list of triangles that Unity draws in the game.
#pragma once
#include <string>

#include "game.hpp"

struct Settings {
    bool leftHanded = false;  // which hand points
    float tilt = 0;           // degrees the laser is turned up
    float size = 0.7f;        // metres wide
    int openWith = 0;         // Y, B or the left stick
    bool operator==(Settings const&) const = default;
};
struct Pointer { bool on = false; float x = 0, y = 0; bool down = false; float scroll = 0; };
struct UiInfo { RoomState state = RoomState::None; RoomInfo room; std::string code; bool canJoin = true; int fps = 0; float speed = 0; };
struct UiResult { bool join = false, close = false; int pressed = -1; };

namespace ui {
constexpr int kWidth = 1200, kHeight = 780;
struct Picture { unsigned char* pixels; int width, height; };
Picture start();  // the letters, once
UiResult draw(Pointer const& p, UiInfo const& info, Settings& settings, float dt);
// The last thing drawn, one metre wide and centred.
void mesh(PanelMesh& out);
void showPage(int page);
}  // namespace ui
