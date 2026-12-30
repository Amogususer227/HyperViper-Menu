// SPDX-License-Identifier: GPL-3.0-or-later
// Plays the bot's part on this same computer, for the tests.
#pragma once
#include "bot_link.hpp"

class FakeBot {
public:
    FakeBot(char const* code, uint8_t id);
    ~FakeBot();
    void send(botlink::Type type, uint32_t number, botlink::Bytes content = {});
    void sendRaw(botlink::Bytes const& m);
    std::vector<botlink::Message> take();  // what arrived and is really from its headset
    botlink::Key key;
    botlink::Session session{};
private:
    intptr_t socket_;
};
