// SPDX-License-Identifier: GPL-3.0-or-later
// The Projectiles tab: the game's own throwables, thrown by the menu.
// Three a second are the game's own throws, which everyone in the lobby sees. The rest are only made on your side. The
// note that menu users share (others.hpp) says that you are throwing, so their menus make all of them.
#pragma once
#include <string>

#include "mods.hpp"

struct Firing {
    enum { Drop = 1, Launch = 2, Gun = 4 };
    int kinds = 0;      // which of them are going
    bool left = false;  // the gun's hand
    unsigned what = 0;  // codeOf its id, or 0 for random ones
};
Firing yourFiring(double now);
// Someone else's, every frame
void showFiring(int who, Firing const& how, game::Body const& body, double now);

Category projectileCategory();
std::string projectileName(std::string name);  // the game's name, made readable
// The one you picked, to save it
std::string const& pickedProjectile();
void pickProjectile(std::string const& id);
