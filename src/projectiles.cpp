// SPDX-License-Identifier: GPL-3.0-or-later
#include "projectiles.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>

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

constexpr double kPause = 1 / 3.0;  // three a second
constexpr float kSpeed = 20;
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

void fire(Frame& f, Vec3 at, Vec3 vel) {
    look(f.time, false);
    if (all.empty()) return;
    int i = anyone ? std::rand() % static_cast<int>(all.size()) : std::max(0, place());
    game::launchProjectile(all[static_cast<size_t>(i)].id, at, vel);
}

Object aimDot;
Mod mod(char const* name, void (*tick)(Frame&), void (*off)() = nullptr) { return {name, Mod::Toggle, Need::Projectiles, tick, nullptr, off, 0, nullptr, {}, false}; }
Mod button(char const* name, void (*run)(Frame&)) { return {name, Mod::Action, Need::Projectiles, run, nullptr, nullptr, 0, nullptr, {}, false}; }

}  // namespace

std::string const& pickedProjectile() { return picked; }
void pickProjectile(std::string const& id) { picked = id; }

Category projectileCategory() {
    Mod current = button("Projectile", step<1>);
    current.note = pickedName;
    return {"Projectiles", {
        current,
        button("Previous Projectile", step<-1>),
        button("Skip 10 Projectiles", step<10>),
        {"Random Projectile", Mod::Toggle, Need::Projectiles, nullptr, [] { anyone = true; }, [] { anyone = false; }, 0, nullptr, {}, false},
        mod("Spam Projectile [A]", [](Frame& f) {
            static props::Every ready;
            props::clock_ = f.time;
            if (f.in.a && ready(kPause)) fire(f, f.right.pos - Vec3{0, kOut, 0}, f.vel);
        }),
        mod("Projectile Launcher [RG]", [](Frame& f) {
            static props::Every ready;
            props::clock_ = f.time;
            Vec3 way = pointing(f.right);
            if (f.in.rightGrab && ready(kPause)) fire(f, f.right.pos + way * kOut, f.vel + way * kSpeed);
        }),
        mod("Projectile Gun [RG + RT]", [](Frame& f) {
            static props::Every ready;
            props::clock_ = f.time;
            auto hand = gunHand(f);
            Vec3 normal{0, 1, 0}, way = pointing(hand.hand);
            auto hit = hand.grip ? game::raycast(hand.hand.pos, way, 200, &normal) : std::nullopt;
            if (!hit) return aimDot.destroy();
            if (!aimDot.alive()) { aimDot.destroy(); aimDot = props::ball(0.12f, props::kColors[4]); }
            aimDot.setPose({*hit, props::kNoTurn});
            if (hand.trigger && ready(kPause)) fire(f, *hit + normal * kOut, {});
        }, [] { aimDot.destroy(); }),
    }};
}
