// SPDX-License-Identifier: GPL-3.0-or-later
// The Bot tab: moves your own second account, which plays the Steam version with HyperViper's DLL.
#pragma once
#include <string>

#include "mods.hpp"

namespace bot {
Category category();
void tick(Frame& f);          // after the mods, while they are allowed
void posed(float dt);         // straight after the game placed your monkey
void pause();                 // stops talking to it, so it stops too
bool setCode(std::string const& code);  // false if it can't be a pairing code; empty forgets it
std::string const& code();
char const* status();
bool wantsCode();             // true once after "Type Bot Code"
}  // namespace bot
