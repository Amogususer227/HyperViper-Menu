// SPDX-License-Identifier: GPL-3.0-or-later
// The list of mods, grouped into categories. Every mod affects only your own player or
// things only you can see. None of them target other players.
#pragma once
#include <string>
#include <vector>

#include "game.hpp"

struct Frame {
    game::Input in, was;       // buttons now and last frame
    Pose head, left, right;
    Vec3 vel, pos;             // mods change these, and the result is applied once
    float dt;
    double time;
    bool pressed(bool game::Input::*button) const { return in.*button && !(was.*button); }
};

struct Mod {
    enum Kind { Toggle, Action, Choice };
    std::string name;
    Kind kind = Toggle;
    game::Need need = game::Need::None;
    void (*tick)(Frame&) = nullptr;   // every frame while on; once for an Action
    void (*on)() = nullptr;
    void (*off)() = nullptr;
    int group = 0;                    // turning one on turns off others in the same group
    int* value = nullptr;             // Choice: index into `options`
    std::vector<char const*> options;
    bool enabled = false;             // you switched it on; remembered and saved
    bool running = false;             // it is on and the lobby allows it

    std::string label() const;
};

struct Category {
    std::string name;
    std::vector<Mod> mods;
    bool alwaysAllowed = false;  // menu settings, which work in any lobby
};

std::vector<Category>& categories();
void press(Mod& m, Frame& f);
void turnAllOff();
void pauseMods();            // undoes every mod's effect but remembers which were on
void resumeMods();
// Reads what was saved last time and saves to the same file from then on.
// `oldPath` is used if there is nothing at `path` yet (the menu's name before it was renamed).
void loadMods(std::string const& path, std::string const& oldPath = "");
void tickMods(Frame& f);     // only call when the lobby allows mods

// Predictions: moves your hands ahead of where they are going, by speed. It must happen before
// the game moves you, and is undone straight after so it can't add up.
// Speed and grip. The game sets its own values every frame before it moves you, so these go in just
// before that and come out just after.
void changeMovement(bool rightGrab);
void restoreMovement();
extern bool menuOpen;

bool predictionsOn();
void predictHands(double now);
void restoreHands();

// Seconds to wait before the next frame, to hold the frame rate picked in the Hz setting.
double frameWait(double now);

struct MenuSettings {
    int theme = 0, size = 1, sound = 0, volume = 2, haptics = 1;
    bool rainbow = false, showFps = true, showList = true;
    bool rightHand = false, flip = false, outline = false, checkboxes = false, hidePointer = false, hidePages = false,
         hideTitle = false, hideLeave = false;
    bool rainbowText = false, lower = false, upper = false, underline = false, strike = false, smallCaps = false;
};
extern MenuSettings menuSettings;
