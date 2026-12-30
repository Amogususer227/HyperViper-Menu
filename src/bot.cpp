// SPDX-License-Identifier: GPL-3.0-or-later
#include "bot.hpp"

#include <chrono>
#include <memory>
#include <utility>

#include "bot_link.hpp"

namespace bot {
namespace {
using botlink::Mode;
using In = game::Input;
using game::Need;

std::string pairing;
std::unique_ptr<botlink::Link> link;
Mode mode = Mode::Stop;
bool asked = false, inRoom = false;
double time_ = 0, comeUntil = -1;

// It is there, and in the same kind of place as you
bool ready() {
    auto s = link ? link->state(time_) : botlink::kNone;
    return s == botlink::kReady || (s == botlink::kNoRoom && !inRoom);
}
template <Mode M> void begin() { mode = M; }
template <Mode M> void end() { if (mode == M) mode = Mode::Stop; }

// You sit on the bot, this high above the ground. The stick walks and A jumps, for both of you.
template <int Centimetres> void carried(Frame& f) {
    static bool jumping = false;
    if (!ready()) { jumping = false; return; }
    auto floor = game::raycast(f.head.pos, {0, -1, 0}, 60);
    float above = floor ? f.head.pos.y - floor->y - Centimetres / 100.0f : 1e9f;
    if (f.pressed(&In::a) && std::fabs(above) < 0.25f) { jumping = true; f.vel.y = 5.5f; }
    else if (jumping && (f.vel.y > 0 || above > 0.05f)) {}  // in the air, so gravity does the rest
    else if (above < 1.5f) { jumping = false; f.vel.y = std::fmin(6.0f, std::fmax(-8.0f, -above * 10)); }
    Vec2 s = f.in.leftStick;
    Vec3 way = flat(forward(f.head.rot)) * s.y + flat(right(f.head.rot)) * s.x;
    if (float n = length(way); n > 1) way = way * (1 / n);
    else if (n < 0.15f) way = {};
    float t = std::fmin(1.0f, 10 * f.dt);
    f.vel.x += (way.x * 4 - f.vel.x) * t, f.vel.z += (way.z * 4 - f.vel.z) * t;
}

constexpr int kModes = 1000;  // its own group, so one move at a time
template <Mode M> Mod move(char const* name, Need need = Need::None, void (*tick)(Frame&) = nullptr) {
    return {name, Mod::Toggle, need, tick, begin<M>, end<M>, kModes, nullptr, {}, false};
}
Mod action(char const* name, void (*run)(Frame&)) { return {name, Mod::Action, Need::None, run, nullptr, nullptr, 0, nullptr, {}, false}; }
}  // namespace

std::string const& code() { return pairing; }
bool wantsCode() { return std::exchange(asked, false); }

bool setCode(std::string const& c) {
    if (!c.empty() && !botlink::isCode(c)) return false;
    link.reset();
    pairing = c;
    if (!c.empty()) link = std::make_unique<botlink::Link>(c);
    return true;
}

char const* status() {
    if (!link) return "Type the code first";
    if (link->failed()) return "No network";
    switch (link->state(time_)) {
        case botlink::kReady: return "Connected";
        case botlink::kNoRoom: return inRoom ? "Not in a lobby" : "Connected";
        case botlink::kLocked: return "In a locked lobby";
        default: return "Looking for it";
    }
}

void pause() { if (link) link->close(); }

void tick(Frame& f) {
    time_ = f.time;
    if (!link) return;
    auto lobby = game::lobbyInfo();
    inRoom = lobby.inRoom.value_or(false);
    botlink::Control c;
    c.mode = mode;
    c.stick = f.in.leftStick;
    if (f.in.a && !menuOpen) c.buttons |= botlink::kJump;
    if (f.time < comeUntil && inRoom) c.buttons |= botlink::kCome, c.room = game::roomName();
    c.body = {f.head.pos, yaw(yawOf(f.head.rot))}, c.left = f.left, c.right = f.right;
    if (auto rig = game::has(Need::Rig) ? game::rig() : std::nullopt) c.body = rig->body, c.left = rig->left, c.right = rig->right;
    c.head = {f.head.pos, f.head.rot};
    double clock = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
    link->update(f.time, clock, c);
}

Category category() {
    Mod state = action("Bot Status", [](Frame&) { if (!pairing.empty()) setCode(std::string(pairing)); else asked = true; });
    state.note = status;
    return {"Bot", {
        state,
        action("Type Bot Code", [](Frame&) { asked = true; }),
        action("Stop Bot", [](Frame& f) {
            for (auto& c : categories())
                for (auto& m : c.mods)
                    if (m.group == kModes && m.enabled) return press(m, f);
        }),
        action("Call Bot", [](Frame& f) { comeUntil = f.time + 1; }),
        move<Mode::Human>("Gorilla Human [LS + A]", Need::Raycast, carried<125>),
        move<Mode::Ride>("Ride Bot [LS + A]", Need::Raycast, carried<104>),
        move<Mode::Drive>("Drive Bot [LS + A]"),
        move<Mode::Follow>("Follow Me"),
        move<Mode::Copy>("Copy Me"),
        move<Mode::Mirror>("Mirror Me"),
        move<Mode::Dance>("Bot Dance"),
        move<Mode::Record>("Record Bot Race"),
        move<Mode::Race>("Bot Race"),
        action("Forget Bot Code", [](Frame&) { setCode(""); }),
    }};
}
}  // namespace bot
