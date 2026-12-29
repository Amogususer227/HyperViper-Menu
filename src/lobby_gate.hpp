// SPDX-License-Identifier: GPL-3.0-or-later
// Decides whether mods may run. Anything unknown counts as "not allowed".
#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

enum class Lobby { Unknown, NotInRoom, Public, Private, Modded };

struct LobbyInfo {
    std::optional<bool> inRoom;
    std::optional<bool> isPrivate;
    std::optional<std::string> gameMode;  // "zone;queue;gameType;modId;modFileId"
};

// Only the queue and gameType fields count. The others can hold unrelated text
// (such as a custom map id), so they must not be able to unlock a public lobby.
inline bool isModdedGameMode(std::string_view s) {
    std::vector<std::string_view> fields;
    for (size_t start = 0;;) {
        size_t end = s.find(';', start);
        fields.push_back(s.substr(start, end == s.npos ? s.npos : end - start));
        if (end == s.npos) break;
        start = end + 1;
    }
    if (fields.size() != 5) return false;
    auto modded = [](std::string_view f) { return f.find("MODDED_") != f.npos; };
    return modded(fields[1]) || modded(fields[2]);
}

inline Lobby classifyLobby(LobbyInfo const& i) {
    if (!i.inRoom) return Lobby::Unknown;
    if (!*i.inRoom) return Lobby::NotInRoom;
    if (i.isPrivate && *i.isPrivate) return Lobby::Private;
    if (i.gameMode && isModdedGameMode(*i.gameMode)) return Lobby::Modded;
    return i.isPrivate && i.gameMode ? Lobby::Public : Lobby::Unknown;
}

// Outside a room nobody else is there, so mods are fine.
inline bool modsAllowed(Lobby l) { return l == Lobby::NotInRoom || l == Lobby::Private || l == Lobby::Modded; }

inline char const* lobbyText(Lobby l) {
    switch (l) {
        case Lobby::NotInRoom: return "Not in a lobby";
        case Lobby::Public:    return "LOCKED: public lobby";
        case Lobby::Private:   return "Private lobby";
        case Lobby::Modded:    return "Modded lobby";
        case Lobby::Unknown:   break;
    }
    return "LOCKED: can't check lobby";
}
