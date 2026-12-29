// SPDX-License-Identifier: GPL-3.0-or-later
// The mods. They change only your own movement and what you see yourself, never other players.
#pragma once
#include <string>
#include <vector>

#include "game.hpp"

// What the mods get to see each step, and the movement they hand back.
struct Frame {
    double now = 0;
    float dt = 0.014f;
    Input in, was;
    Pose head, left, right;
    Vec3 at, velocity;
    bool busy = false;  // pointing at the menu, so buttons belong to it
    Pose const& hand(bool l) const { return l ? left : right; }
    float grip(bool l) const { return busy ? 0 : l ? in.leftGrip : in.rightGrip; }
    float trigger(bool l) const { return busy ? 0 : l ? in.leftTrigger : in.rightTrigger; }
    bool held(bool Input::*b) const { return !busy && in.*b; }
    bool pressed(bool Input::*b) const { return !busy && in.*b && !(was.*b); }
};

struct Mod {
    char const* category;
    char const* name;
    char const* hint;
    game::Need need = game::Need::None;
    void (*tick)(Frame&, float value) = nullptr;
    void (*off)() = nullptr;  // puts things back
    char const* slider = nullptr;
    float value = 0, low = 0, high = 1;
    char const* format = "%.1f";
    void (*press)(Frame&) = nullptr;  // a button instead of a switch
    float standard = 0;
    bool on = false, running = false;
};

inline constexpr char const* kCategories[]{"Movement", "Air", "Gravity", "Travel", "Player", "View", "Fun"};
std::vector<Mod>& mods();
Mod* findMod(std::string const& name);
int enabledMods();
// Long Arms moves the real hands just before the game reads them, and puts them back after.
void reachOut(Vec3 head);
void reachBack();
void runMods(Frame& f);
void stopMods();  // everything back to normal, but remembers what was on
