// SPDX-License-Identifier: GPL-3.0-or-later
// What each mod does and how to use it, for the page you get by holding A and picking a mod.
#pragma once
#include <string>
#include <vector>

#include "math.hpp"

struct Mod;

struct About { std::string what, how; };
About aboutMod(Mod const& mod);
size_t aboutCount();  // how many are written, so a test can find ones left over from removed mods

// Splits text into lines no wider than `width`, measured in letter heights of the game's font.
std::vector<std::string> wrapped(std::string const& text, float width, bool capitals);
// The whole page in the menu in your hand. Lines are split here, so every page has letters of the same size.
std::string aboutPage(Mod const& mod, Color heading, bool capitals, int& lines);
