// SPDX-License-Identifier: GPL-3.0-or-later
// The Visual tab: things that only you and other menu users near you see. The smooth shapes are in models.hpp.
#pragma once
#include <array>

#include "projectiles.hpp"
#include "effects.hpp"
#include "mods.hpp"

Category visualCategory();

// ---- Seen by other menu users ----
// What someone has on. The numbers that aren't here are worked out from how their monkey moves.
struct Visuals {
    enum Kind { Weight, Workout, NoLimbs, Watch, Velocity, Voice, Pointers, kCount };
    static constexpr std::array<char const*, kCount> kNames{"Weight Monkey", "Workout Monkey", "No Limb Mode", "Info Watch", "Velocity Label", "Audio Visualizer", "Show Pointers"};
    static constexpr unsigned kRainbowTrails = 1u << 31;
    unsigned on = 0;        // the first bits are these, and then the ones in Effects::kNames
    int theme = 0;
    int reps = 0, held = -1;  // the dumbbell: how many times it was lifted, and the hand it's in (0 left, 1 right)
    Vec3 bell;                // where it hovers when it isn't in a hand
    float shape = 0;          // Workout Monkey: from -1, round, to 1, strong
    int fps = 72;
    Firing firing;            // projectiles
    bool has(int k) const { return on >> k & 1; }
};
Visuals yourVisuals();
// Another player's, every frame. Forget them when they leave or stop.
void showVisuals(int who, Visuals const& v, Body const& body, Vec3 yourHead, float dt, double now);
void forgetVisuals(int who);
