// SPDX-License-Identifier: GPL-3.0-or-later
// Mods work only while you are alone in a room this menu made for you, with a code nobody else knows.
// They stop as soon as anyone else is there, with or without mods. If anything about the room can't be read,
// they stay off.
#pragma once
#include <cctype>
#include <string>

struct RoomInfo {
    std::string code;   // empty = not in a room, or unknown
    int players = -1;   // you included. -1 = unknown
};
enum class RoomState { None, Joining, NotOurs, NotAlone, Unknown, Ready };

class ModdedRoom {
public:
    static constexpr size_t kLength = 8;
    // `random(n)` returns 0 to n-1. No letters or digits that look alike.
    template <class Random>
    std::string const& scramble(Random&& random, double now) {
        constexpr char kLetters[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
        code_.clear();
        for (size_t i = 0; i < kLength; i++) code_ += kLetters[static_cast<size_t>(random(static_cast<int>(sizeof kLetters - 1)))];
        asked_ = now;
        return code_;
    }
    void forget() { code_.clear(); }
    std::string const& code() const { return code_; }

    RoomState check(RoomInfo const& room, double now) const {
        if (!code_.empty() && same(room.code, code_)) {
            if (room.players < 1) return RoomState::Unknown;
            return room.players == 1 ? RoomState::Ready : RoomState::NotAlone;
        }
        if (!code_.empty() && now - asked_ < 25) return RoomState::Joining;
        return room.code.empty() ? RoomState::None : RoomState::NotOurs;
    }

private:
    static bool same(std::string const& a, std::string const& b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); i++)
            if (std::toupper(static_cast<unsigned char>(a[i])) != std::toupper(static_cast<unsigned char>(b[i]))) return false;
        return true;
    }
    std::string code_;
    double asked_ = 0;
};
inline bool modsAllowed(RoomState s) { return s == RoomState::Ready; }
inline char const* describe(RoomState s) {
    switch (s) {
        case RoomState::None: return "Not in a room";
        case RoomState::Joining: return "Joining your modded server...";
        case RoomState::NotOurs: return "Not a modded server, so mods are off";
        case RoomState::NotAlone: return "Someone joined, so mods are off";
        case RoomState::Unknown: return "Can't tell who is here, so mods are off";
        case RoomState::Ready: return "Modded server, mods are on";
    }
    return "";
}
