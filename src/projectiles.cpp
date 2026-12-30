// SPDX-License-Identifier: GPL-3.0-or-later
#include "projectiles.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <map>
#include <vector>

#include "others.hpp"
#include "props.hpp"

using game::Need, game::Object;

std::string projectileName(std::string name) {
    for (std::string_view extra : {"(Clone)", "Projectile", "projectile", "Prefab", "Variant"})
        for (size_t at; (at = name.find(extra)) != name.npos;) name.replace(at, extra.size(), " ");
    std::string out;
    for (size_t i = 0; i < name.size(); i++) {
        auto is = [&name](size_t at, auto test) { return at < name.size() && test(static_cast<unsigned char>(name[at])); };
        auto upper = [](unsigned char c) { return std::isupper(c) != 0; };
        auto lower = [](unsigned char c) { return std::islower(c) != 0 || std::isdigit(c) != 0; };
        // Words that are written together: "WaterBalloon", "LMSnowball"
        bool starts = i && is(i, upper) && (is(i - 1, lower) || (is(i - 1, upper) && is(i + 1, [](unsigned char c) { return std::islower(c) != 0; })));
        char c = name[i] == '_' || name[i] == '-' ? ' ' : name[i];
        if ((starts || c == ' ') && !out.empty() && out.back() != ' ') out += ' ';
        if (c != ' ') out += c;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (!out.empty()) out[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[0])));
    return out.empty() ? "Projectile" : out;
}

namespace {

constexpr double kPause = 1 / 15.0;  // fifteen a second
constexpr float kSpeed = 60, kDrop = 6;
constexpr size_t kMostThrowers = 3;
// What everyone in the lobby sees. Each is a message to all of them, so there are only as many as by hand.
constexpr double kLobbyPause = 1 / 3.0;
constexpr float kLobbySpeed = 50;    // the game shows no more
constexpr float kOut = 0.25f;       // so it doesn't start inside your hand or a wall

std::vector<game::Projectile> all;
double lookedAt = -100;
std::string picked;  // its id. It stays picked while the game hasn't loaded it yet.
bool anyone = false;

void look(double now, bool again) {
    if (now >= lookedAt && now - lookedAt < (again ? 5 : 30) && !all.empty()) return;
    if (now >= lookedAt && now - lookedAt < 1) return;
    lookedAt = now;
    all = game::projectiles();
    for (auto& p : all) p.name = projectileName(p.name);
    std::sort(all.begin(), all.end(), [](auto& a, auto& b) { return a.name != b.name ? a.name < b.name : a.id < b.id; });
    // Two with the same name get a number
    for (size_t i = 0, same = 1; i + 1 < all.size(); i++) {
        auto first = all[i + 1 - same].name;
        if (all[i + 1].name == first) all[i + 1].name += " " + std::to_string(++same);
        else same = 1;
    }
}
int place() {
    for (size_t i = 0; i < all.size(); i++) if (all[i].id == picked) return static_cast<int>(i);
    return -1;
}
char const* seenByOthers() {
    static std::string words;
    words = game::lobbySees();
    return words.c_str();
}
char const* pickedName() {
    static std::string words;
    int at = place();
    if (anyone) words = "Random";
    else if (at < 0) words = all.empty() ? "None loaded yet" : all[0].name;
    else words = all[static_cast<size_t>(at)].name + " (" + std::to_string(at + 1) + "/" + std::to_string(all.size()) + ")";
    return words.c_str();
}
template <int By> void step(Frame& f) {
    look(f.time, true);
    if (all.empty()) return;
    int n = static_cast<int>(all.size()), at = place();
    picked = all[static_cast<size_t>(at < 0 ? 0 : ((at + By) % n + n) % n)].id;
}

game::Projectile const* choose(unsigned what) {
    if (all.empty()) return nullptr;
    if (!what) return &all[static_cast<size_t>(std::rand()) % all.size()];
    auto at = std::find_if(all.begin(), all.end(), [what](auto& p) { return codeOf(p.id) == what; });
    return at == all.end() ? &all[0] : &*at;  // that one isn't loaded for you
}
void fire(int kind, Pose const& hand, Vec3 vel, unsigned what, double now) {
    look(now, false);
    auto* p = choose(what);
    if (!p) return;
    Vec3 way = pointing(hand);
    if (kind == Firing::Drop) return game::launchProjectile(p->id, hand.pos - Vec3{0, kOut, 0}, vel - Vec3{0, kDrop, 0});
    if (kind == Firing::Launch) return game::launchProjectile(p->id, hand.pos + way * kOut, vel + way * kSpeed);
    // Shot at the place from close by, so they don't pile up in the air
    Vec3 normal{0, 1, 0};
    if (auto hit = game::raycast(hand.pos, way, 200, &normal)) game::launchProjectile(p->id, *hit + normal * kOut, normal * -kDrop);
}

Firing yours;
double yoursAt = -100;
void yourFire(Frame& f, int kind, props::Every& ready, Pose const& hand, Vec3 vel) {
    if (f.time != yoursAt) yours = {};
    yoursAt = f.time;
    yours.kinds |= kind;
    int at = std::max(0, place());
    yours.what = anyone || all.empty() ? 0 : codeOf(all[static_cast<size_t>(at)].id);
    if (kind == Firing::Gun) yours.left = menuSettings.gunLeft;
    props::clock_ = f.time;
    if (ready(kPause)) fire(kind, hand, vel, yours.what, f.time);

    static std::string held;
    static double thrownAt = -100;
    if (all.empty()) return;
    auto any = [] { return all[static_cast<size_t>(std::rand()) % all.size()].id; };
    if (!anyone) held = all[static_cast<size_t>(at)].id;
    else if (held.empty()) held = any();
    game::holdProjectile(held);
    if (f.time >= thrownAt && f.time - thrownAt < kLobbyPause) return;
    Vec3 way = pointing(hand);
    bool thrown = kind == Firing::Drop ? game::throwForEveryone(hand.pos - Vec3{0, kOut, 0}, vel - Vec3{0, kDrop, 0})
                                       : game::throwForEveryone(hand.pos + way * kOut, vel + way * kLobbySpeed);
    if (!thrown) return;
    thrownAt = f.time;
    if (anyone) held = any();
}

struct Thrower { std::array<props::Every, 3> ready; double seen = 0; };
std::map<int, Thrower> throwers;

Object aimDot;
Mod mod(char const* name, void (*tick)(Frame&), void (*off)() = nullptr) { return {name, Mod::Toggle, Need::Projectiles, tick, nullptr, off, 0, nullptr, {}, false}; }
Mod button(char const* name, void (*run)(Frame&)) { return {name, Mod::Action, Need::Projectiles, run, nullptr, nullptr, 0, nullptr, {}, false}; }

}  // namespace

std::string const& pickedProjectile() { return picked; }
void pickProjectile(std::string const& id) { picked = id; }

Firing yourFiring(double now) { return now >= yoursAt && now - yoursAt < 0.05 ? yours : Firing{}; }
void showFiring(int who, Firing const& how, game::Body const& body, double now) {
    if (!how.kinds || !game::has(Need::Projectiles)) return;
    std::erase_if(throwers, [now](auto& t) { return now < t.second.seen || now - t.second.seen > 0.5; });
    if (!throwers.contains(who) && throwers.size() >= kMostThrowers) return;
    auto& t = throwers[who];
    t.seen = props::clock_ = now;
    for (size_t i = 0; i < t.ready.size(); i++) {
        int kind = 1 << i;
        if (how.kinds & kind && t.ready[i](kPause)) fire(kind, kind == Firing::Gun && how.left ? body.left : body.right, {}, how.what, now);
    }
}

Category projectileCategory() {
    Mod current = button("Projectile", step<1>);
    current.note = pickedName;
    Mod seen = button("Others See", [](Frame& f) { lookedAt = -100, look(f.time, true); });
    seen.note = seenByOthers;
    return {"Projectiles", {
        current,
        seen,
        button("Previous Projectile", step<-1>),
        button("Skip 10 Projectiles", step<10>),
        {"Random Projectile", Mod::Toggle, Need::Projectiles, nullptr, [] { anyone = true; }, [] { anyone = false; }, 0, nullptr, {}, false},
        mod("Spam Projectile [A]", [](Frame& f) {
            static props::Every ready;
            if (f.in.a) yourFire(f, Firing::Drop, ready, f.right, f.vel);
        }),
        mod("Projectile Launcher [RG]", [](Frame& f) {
            static props::Every ready;
            if (f.in.rightGrab) yourFire(f, Firing::Launch, ready, f.right, f.vel);
        }),
        mod("Projectile Gun [RG + RT]", [](Frame& f) {
            static props::Every ready;
            auto hand = gunHand(f);
            auto hit = hand.grip ? game::raycast(hand.hand.pos, pointing(hand.hand), 200) : std::nullopt;
            if (!hit) return aimDot.destroy();
            if (!aimDot.alive()) { aimDot.destroy(); aimDot = props::ball(0.12f, props::kColors[4]); }
            aimDot.setPose({*hit, props::kNoTurn});
            if (hand.trigger) yourFire(f, Firing::Gun, ready, hand.hand, {});
        }, [] { aimDot.destroy(); }),
    }};
}
