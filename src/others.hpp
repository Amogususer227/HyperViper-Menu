// SPDX-License-Identifier: GPL-3.0-or-later
// Lets the people who use this menu in the same private or modded lobby see each other's visual mods and menu.
// Everyone shares a short note about their own: what is on, which page is open and what they press. The game already
// shows how they move, so the rest is worked out from that. A note only has numbers: names are looked up in this
// menu's own list, so nobody can make other words appear.
#pragma once
#include <array>
#include <string>
#include <string_view>

#include "menu_state.hpp"
#include "mods.hpp"
#include "visual.hpp"

struct MenuNote {
    enum Where { Closed, Hand, Floating, Window } where = Closed;
    int size = 1;
    bool rightHand = false, flip = false, rainbow = false, outline = false, reading = false, searching = false;
    Vec3 at;                  // for Floating and Window
    float yaw = 0, pitch = 0;
    int page = 0, pages = 1;
    // What it says. `value` is 1 for a mod that's on, the option of a choice or a number of mods.
    struct Item { unsigned code = 0; int value = 0; };
    Item title, did;          // `did` is the mod they switched last
    std::array<Item, menu::kRows> rows;
    int pressed = -1, presses = 0;  // the last button, and a count so that the same one twice is noticed
};
unsigned codeOf(std::string_view name);  // never 0
MenuNote::Item itemOf(Mod const& m);
// The other things a menu can say
inline constexpr char const *kMainMenu = "@Main", *kEnabledList = "@Enabled", *kSearchPage = "@Search", *kCodePage = "@Code";
std::string tabName(std::string const& category);  // for codeOf

std::string writeNote(Visuals const& v, MenuNote const& m);
bool readNote(std::string_view text, Visuals& v, MenuNote& m);  // false if it isn't right in every detail

extern bool hideFromOthers;
std::string othersStatus();  // how many others here have the menu, or why that isn't known. Empty outside a lobby.
// Every frame in a lobby where mods are allowed. `yours` is only asked for when it's time to share.
void othersFrame(Frame const& f, MenuNote (*yours)(Frame const&));
// Every other frame. Takes your note away and everything of theirs.
void leaveOthers(double now, bool inRoom);
