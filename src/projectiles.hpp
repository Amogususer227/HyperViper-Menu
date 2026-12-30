// SPDX-License-Identifier: GPL-3.0-or-later
// The Projectiles tab: the game's own throwables, thrown by the menu.
// They are the game's own throws, so everyone in the lobby sees them.
#pragma once
#include <string>

#include "mods.hpp"

Category projectileCategory();
std::string projectileName(std::string name);  // the game's name, made readable
// The one you picked, to save it
std::string const& pickedProjectile();
void pickProjectile(std::string const& id);
