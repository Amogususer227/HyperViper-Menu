// SPDX-License-Identifier: GPL-3.0-or-later
#include "mods.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "log.hpp"
#include "menu_state.hpp"

using game::Need, game::Object, game::Shape, game::Tune, game::Quality;
using In = game::Input;

MenuSettings menuSettings;

std::string Mod::label() const {
    return kind == Choice ? name + ": " + options[static_cast<size_t>(*value)] : name;
}

namespace {

constexpr float kGravity = 9.81f;
constexpr Vec3 kUp{0, 1, 0};
constexpr Quat kNoTurn{};

// ---- Choices ----
int flySpeed = 1, boost = 1, armLength = 1, turnSpeed = 1;
int platSize = 1, platShape = 0, platColor = 0, buildColor = 0, drawSize = 1;
constexpr float kFlySpeeds[]{5, 10, 20, 35};
constexpr float kBoosts[][2]{{7.5f, 1.15f}, {8.5f, 1.3f}, {11, 1.6f}, {16, 2.2f}};
constexpr float kArms[]{1.1f, 1.2f, 1.35f, 1.6f};
bool predictions = false, picoHands = false;
int predictionAmount = 1;
constexpr float kPredictions[]{0.0125f, 0.025f, 0.05f, 0.1f};  // seconds ahead, twice ii's amounts
constexpr float kTurnSpeeds[]{60, 120, 200};
constexpr Vec3 kPlatSizes[]{{0.025f, 0.15f, 0.2f}, {0.025f, 0.3f, 0.4f}, {0.025f, 0.3f, 0.8f}, {0.025f, 1, 1}};
constexpr Color kColors[]{{1, 0.5f, 0}, {0.2f, 0.45f, 0.85f}, {0.9f, 0.15f, 0.15f}, {0.2f, 0.75f, 0.3f},
                          {0.6f, 0.25f, 0.85f}, {1, 0.45f, 0.7f}, {1, 1, 1}, {0.05f, 0.05f, 0.05f}};
std::vector<char const*> colorNames() {
    return {"Orange", "Blue", "Red", "Green", "Purple", "Pink", "White", "Black"};
}
float fly() { return kFlySpeeds[flySpeed]; }

double clock_ = 0;  // time of the current frame

// ---- Objects made by mods ----
// A capped list, optionally with a lifetime, so nothing can pile up and slow the game.
struct Pool {
    size_t cap;
    double life;  // seconds, 0 = until cleared
    std::deque<std::pair<Object, double>> items = {};
    void add(Object o) {
        if (items.size() >= cap) pop();
        items.emplace_back(std::move(o), clock_);
    }
    void pop() { items.front().first.destroy(); items.pop_front(); }
    void expire() { while (life > 0 && !items.empty() && clock_ - items.front().second > life) pop(); }
    void clear() { while (!items.empty()) pop(); }
};
Pool ice{40, 3}, leftovers{12, 5}, builds{150, 0}, drawing{250, 0}, trails{90, 1.5}, crumbs{60, 30},
    sparks{40, 0.4}, floors{36, 1.2};

// A fixed set of objects that follow the player while a mod is on.
template <size_t N>
struct Props {
    std::array<Object, N> items;
    template <class Make>
    void ensure(Make make) {
        for (size_t i = 0; i < N; i++)
            if (!items[i].alive()) { items[i].destroy(); items[i] = make(i); }
    }
    void clear() { for (auto& o : items) o.destroy(); }
};
Object cube(Vec3 size, Color c, bool solid = false) { return Object::shape(Shape::Cube, size, c, solid); }
Object ball(float size, Color c, bool solid = false) { return Object::shape(Shape::Ball, {size, size, size}, c, solid); }

struct Every {  // true at most once per interval
    double last = -1;
    bool operator()(double interval) {
        if (clock_ - last < interval) return false;
        last = clock_;
        return true;
    }
};

// ---- Movement helpers ----
void push(Frame& f, Vec3 accel) { f.vel = f.vel + accel * f.dt; }
void glide(Frame& f, Vec3 direction, float speed) { f.pos = f.pos + direction * (speed * f.dt); f.vel = {}; }
template <int Percent>
void gravity(Frame& f) { push(f, kUp * (kGravity * (1 - Percent / 100.0f))); }

float oldJumpSpeed, oldJumpMultiplier, oldSlideControl, oldSlideFactor, oldView, oldLod, oldTexture, oldSmoothing;
template <float* Old, Tune T> void keepTune() { *Old = game::tune(T); }
template <float* Old, Tune T> void restoreTune() { game::setTune(T, *Old); }
template <float* Old, Quality Q, int Value> void lowerQuality() { *Old = game::quality(Q); game::setQuality(Q, Value); }
template <float* Old, Quality Q> void restoreQuality() { game::setQuality(Q, *Old); }

// ---- Refresh rate ----
int hz = 0;
constexpr float kRates[]{0, 144, 120, 90, 80, 72, 60, 45, 30};  // 0 = the game's own
float oldRate = 0;      // the screen's rate before it was changed
bool holdBack = false;  // the screen runs faster than the chosen rate
double nextFrame = 0, framePeriod = 0;
void applyRate(float want) {
    holdBack = false;
    if (want == 0) {
        if (oldRate > 0) game::setDisplayRate(oldRate);
        oldRate = 0;
        return;
    }
    if (oldRate == 0) oldRate = game::displayRate();
    // Best screen rate: an exact multiple (so frames are evenly spaced), else the next one up,
    // else the highest there is.
    float multiple = 0, above = 0, highest = 0;
    for (float r : game::displayRates()) {
        highest = std::max(highest, r);
        if (r < want - 0.5f) continue;
        if (above == 0 || r < above) above = r;
        float times = r / want;
        if (std::fabs(times - std::round(times)) < 0.02f && (multiple == 0 || r < multiple)) multiple = r;
    }
    float screen = multiple > 0 ? multiple : above > 0 ? above : highest;
    if (screen > 0) game::setDisplayRate(screen);
    else screen = game::displayRate();
    holdBack = screen == 0 || want < screen - 1;
    nextFrame = 0;
    framePeriod = 1 / static_cast<double>(want);
}

// ---- Platforms ----
std::array<Object, 2> platforms;  // right, left
bool platTrigger = false, platStay = false, platRainbow = false;
Shape platformShape() { return std::array{Shape::Cube, Shape::Ball, Shape::Column}[static_cast<size_t>(platShape)]; }
Color platformColor() { return platRainbow ? rainbow(static_cast<float>(clock_) * 0.3f) : kColors[platColor]; }
Vec3 platformSize() {
    if (platShape == 0) return kPlatSizes[platSize];
    float s = std::array{0.2f, 0.333f, 0.5f, 0.9f}[static_cast<size_t>(platSize)];
    return {s, s, s};
}
// Just past the palm, so the hand doesn't start inside it.
Vec3 palm(Pose hand, float thickness, bool left) {
    float d = 0.025f + thickness / 2;
    return hand.pos + rotate(hand.rot, {left ? d : -d, 0, 0});
}
void platform(Frame& f, bool left) {
    auto& p = platforms[left];
    bool wanted = platTrigger ? (left ? f.in.leftTrigger : f.in.rightTrigger) > 0.5f
                              : (left ? f.in.leftGrab : f.in.rightGrab);
    if (!wanted) {
        if (platStay && p.alive()) leftovers.add(std::move(p));
        p.destroy();
        return;
    }
    if (p.alive()) {  // stays where it was placed
        if (platRainbow) p.setColor(platformColor());
        return;
    }
    Pose hand = left ? f.left : f.right;
    p = Object::shape(platformShape(), platformSize(), platformColor(), true);
    p.setPose({palm(hand, platformSize().x, left), hand.rot});
}
Object underfoot, bigFloor;

// ---- Teleporting ----
struct Spot { bool set = false; Vec3 pos; Object marker; };
std::array<Spot, 3> spots;
bool hasLast = false;
Vec3 lastPlace;
void go(Frame& f, Vec3 to) {
    lastPlace = f.pos;
    hasLast = true;
    f.pos = to;
    f.vel = {};
}
template <int I> void saveSpot(Frame& f) { spots[I].set = true; spots[I].pos = f.pos; spots[I].marker.destroy(); }
template <int I> void goSpot(Frame& f) { if (spots[I].set) go(f, spots[I].pos); }
Object pointer;
std::deque<std::pair<Vec3, double>> history;
struct Hook { bool on = false; Vec3 at; std::array<Object, 12> rope; };
std::array<Hook, 2> hooks;  // right, left
template <bool Left> void grapple(Frame& f) {
    auto& h = hooks[Left];
    Pose hand = Left ? f.left : f.right;
    bool held = (Left ? f.in.leftTrigger : f.in.rightTrigger) > 0.5f;
    if (!held) {
        if (h.on) for (auto& r : h.rope) r.destroy();
        h.on = false;
        return;
    }
    if (!h.on) {
        auto hit = game::raycast(hand.pos, forward(hand.rot), 60);
        if (!hit) return;
        h.on = true;
        h.at = *hit;
        for (auto& r : h.rope) r = ball(0.03f, {1, 1, 1});
    }
    Vec3 to = h.at - hand.pos;
    if (length(to) > 1) push(f, normalized(to) * 28);
    for (size_t i = 0; i < h.rope.size(); i++)
        h.rope[i].setPose({hand.pos + to * (static_cast<float>(i + 1) / static_cast<float>(h.rope.size())), kNoTurn});
}
template <bool Left> void dropHook() { for (auto& r : hooks[Left].rope) r.destroy(); hooks[Left].on = false; }

// ---- Building ----
// Pieces go in front of you, facing the way you look, with their base at chest height minus a metre.
struct Site { Pose at; Color color; };
Site site(Frame& f, float ahead) {
    Vec3 d = flat(forward(f.head.rot));
    return {{f.head.pos + d * ahead - kUp, yaw(std::atan2(d.x, d.z))}, kColors[buildColor]};
}
void piece(Site const& s, Shape shape, Vec3 offset, Vec3 size, Quat rot = {}) {
    auto o = Object::shape(shape, size, s.color, true);
    o.setPose(s.at * Pose{offset, rot});
    builds.add(std::move(o));
}
Quat tilt(float radians) { return {std::sin(radians / 2), 0, 0, std::cos(radians / 2)}; }
void draw(Frame& f, Color c) {
    static Every ready;
    if (f.in.rightTrigger < 0.5f || !ready(0.03)) return;
    auto o = ball(std::array{0.015f, 0.03f, 0.06f}[static_cast<size_t>(drawSize)], c);
    o.setPose({f.right.pos, kNoTurn});
    drawing.add(std::move(o));
}

// ---- Effects ----
bool rainbowTrails = false;
float seconds() { return static_cast<float>(clock_); }
Vec3 around(float angle, float radius, float y) { return {std::cos(angle) * radius, y, std::sin(angle) * radius}; }
Vec3 torso(Frame& f) { return f.head.pos - kUp * 0.35f; }
template <bool Left> void trail(Frame& f) {
    static Every ready;
    if (!ready(0.04)) return;
    auto o = ball(0.035f, rainbowTrails ? rainbow(seconds() * 0.4f) : kColors[Left ? 1 : 0]);
    o.setPose({Left ? f.left.pos : f.right.pos, kNoTurn});
    trails.add(std::move(o));
}
Props<12> halo, bodyRing;
Props<4> orbit;
Props<5> crown;
Props<2> handCubes, lasers;
Props<8> wings, fireflies;
Props<6> tail;

// ---- HUD ----
Object hudText;
bool hudSpeed, hudHeight, hudFps, hudClock, hudLobby, hudTravel, hudCompass, hudTimer;
double timerStart = 0;
float travelled = 0, fps = 72;
template <bool* Flag> void setFlag() { *Flag = true; }
template <bool* Flag> void clearFlag() { *Flag = false; }
void hud(Frame& f) {
    static Every ready;
    bool any = hudSpeed || hudHeight || hudFps || hudClock || hudLobby || hudTravel || hudCompass || hudTimer;
    if (!any) { hudText.destroy(); return; }
    if (!hudText.alive()) { hudText.destroy(); hudText = Object::text({0.3f, 0.12f}, {1, 0.75f, 0.49f}); }
    // Floats above the right wrist, facing you
    Vec3 at = f.right.pos + kUp * 0.12f;
    hudText.setPose({at, lookAlong(at - f.head.pos)});
    if (!ready(0.2)) return;
    std::string s;
    auto line = [&s](char const* format, auto... v) {
        char b[64];
        std::snprintf(b, sizeof b, format, v...);
        s += s.empty() ? "" : "\n";
        s += b;
    };
    if (hudSpeed) line("%.1f m/s", length(f.vel));
    if (hudHeight) line("Height %.1f m", f.pos.y);
    if (hudFps) line("%.0f FPS", fps);
    if (hudClock) {
        std::time_t t = std::time(nullptr);
        auto* now = std::localtime(&t);
        line("%02d:%02d", now->tm_hour, now->tm_min);
    }
    if (hudLobby) line("%s", lobbyText(classifyLobby(game::lobbyInfo())));
    if (hudTravel) line("Travelled %.0f m", travelled);
    if (hudCompass) {
        constexpr char const* names[]{"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
        int i = static_cast<int>(std::lround(yawOf(f.head.rot) / (kPi / 4)) + 8) % 8;
        line("Facing %s", names[i]);
    }
    if (hudTimer) { int t = static_cast<int>(clock_ - timerStart); line("%d:%02d", t / 60, t % 60); }
    hudText.setText(s);
}

// ---- Enabled mods on screen ----
// Like ii's list: top left of your view, longest name first.
Object listText;
std::string listShown;
void enabledList(Frame& f) {
    constexpr size_t kMost = 18;
    constexpr float kLine = 0.02f, kWidth = 0.4f;
    std::vector<std::string> names;
    if (menuSettings.showList)
        for (auto& c : categories())
            if (!c.alwaysAllowed)
                for (auto& m : c.mods)
                    if (m.running) names.push_back(m.name);
    std::stable_sort(names.begin(), names.end(), [](auto& a, auto& b) { return a.size() > b.size(); });
    if (names.size() > kMost) {
        std::string more = "+" + std::to_string(names.size() - kMost + 1) + " more";
        names.resize(kMost - 1);
        names.push_back(more);
    }
    float height = kLine * static_cast<float>(names.size());
    std::string text;
    for (auto& n : names) text += (text.empty() ? "" : "\n") + n;
    if (text != listShown || (!text.empty() && !listText.alive())) {
        listText.destroy();
        listShown = text;
        if (text.empty()) return;
        listText = Object::text({kWidth, height}, {1, 1, 1}, true);
        listText.setText(text);
    }
    if (text.empty()) return;
    auto const& theme = menu::kThemes[static_cast<size_t>(menuSettings.theme)];
    listText.setColor(menuSettings.rainbow ? rainbow(seconds() * 0.15f) : theme.panelA);
    listText.setPose(f.head * Pose{{-0.32f + kWidth / 2, 0.24f - height / 2, 0.8f}, kNoTurn});
}

// ---- The list ----
using K = Mod::Kind;
Mod toggle(char const* n, Need need, void (*tick)(Frame&), void (*off)() = nullptr, void (*on)() = nullptr, int group = 0) {
    return {n, K::Toggle, need, tick, on, off, group, nullptr, {}, false};
}
Mod action(char const* n, Need need, void (*run)(Frame&)) { return {n, K::Action, need, run, nullptr, nullptr, 0, nullptr, {}, false}; }
Mod choice(char const* n, int* v, std::vector<char const*> o, Need need = Need::None, void (*run)(Frame&) = nullptr) {
    return {n, K::Choice, need, run, nullptr, nullptr, 0, v, std::move(o), false};
}
template <bool* Flag> Mod flag(char const* n, Need need = Need::None, int group = 0) {
    return toggle(n, need, nullptr, clearFlag<Flag>, setFlag<Flag>, group);
}
enum Group { kNoGroup, kGravityGroup, kTime, kSlide, kRain, kFog, kSound, kTurn, kHands };

std::vector<Category> build() {
    std::vector<Category> all;

    all.push_back({"Fly", {
        toggle("Fly [A]", Need::Move, [](Frame& f) { if (f.in.a) glide(f, forward(f.head.rot), fly()); }),
        toggle("Trigger Fly [RT]", Need::Move, [](Frame& f) { if (f.in.rightTrigger > 0.5f) glide(f, forward(f.head.rot), fly()); }),
        toggle("Joystick Fly [LS]", Need::Move, [](Frame& f) {
            Vec2 s = f.in.leftStick;
            if (std::fabs(s.x) < 0.3f && std::fabs(s.y) < 0.3f) return;
            glide(f, forward(f.head.rot) * s.y + right(f.head.rot) * s.x, fly());
        }),
        toggle("Hand Fly [RG]", Need::Move, [](Frame& f) { if (f.in.rightGrab) glide(f, forward(f.right.rot), fly()); }),
        toggle("Superman [Both Grips]", Need::Move, [](Frame& f) {
            Vec3 d = (f.left.pos + f.right.pos) * 0.5f - f.head.pos;
            if (f.in.leftGrab && f.in.rightGrab) glide(f, normalized(d), fly() * 1.5f);
        }),
        toggle("Slingshot Fly [A]", Need::Move, [](Frame& f) { if (f.in.a) push(f, forward(f.head.rot) * (fly() * 2)); }),
        toggle("Iron Man [X / A]", Need::Move, [](Frame& f) {
            if (f.in.x) push(f, right(f.left.rot) * -fly());
            if (f.in.a) push(f, right(f.right.rot) * fly());
        }),
        toggle("Jetpack [LT]", Need::Move, [](Frame& f) { if (f.in.leftTrigger > 0.1f) push(f, kUp * (22 * f.in.leftTrigger)); }),
        toggle("Bird Fly [Flap]", Need::Move, [](Frame& f) {
            static float last = 0;
            float y = (f.left.pos.y + f.right.pos.y) / 2 - f.head.pos.y;
            float down = (last - y) / f.dt;
            last = y;
            if (down > 1 && down < 15) push(f, kUp * (down * 14) + flat(forward(f.head.rot)) * (down * 5));
        }),
        toggle("Up and Down [LT / RT]", Need::Move, [](Frame& f) {
            float d = f.in.rightTrigger - f.in.leftTrigger;
            if (std::fabs(d) > 0.2f) glide(f, kUp, d * fly());
        }),
        toggle("Hover [Hold B]", Need::Move, [](Frame& f) { if (f.in.b) f.vel = {}; push(f, kUp * (f.in.b ? kGravity : 0)); }),
        choice("Fly Speed", &flySpeed, {"Slow", "Normal", "Fast", "Insane"}),
    }});

    all.push_back({"Speed", {
        toggle("Speed Boost", Need::Jump, [](Frame&) {
            game::setTune(Tune::MaxJumpSpeed, kBoosts[boost][0]);
            game::setTune(Tune::JumpMultiplier, kBoosts[boost][1]);
        }, [] { restoreTune<&oldJumpSpeed, Tune::MaxJumpSpeed>(); restoreTune<&oldJumpMultiplier, Tune::JumpMultiplier>(); },
           [] { keepTune<&oldJumpSpeed, Tune::MaxJumpSpeed>(); keepTune<&oldJumpMultiplier, Tune::JumpMultiplier>(); }),
        choice("Boost Strength", &boost, {"Light", "Normal", "Strong", "Insane"}),
        toggle("Dash [A]", Need::Move, [](Frame& f) { if (f.pressed(&In::a)) f.vel = f.vel + forward(f.head.rot) * fly(); }),
        toggle("Dash Back [X]", Need::Move, [](Frame& f) { if (f.pressed(&In::x)) f.vel = f.vel - forward(f.head.rot) * fly(); }),
        toggle("Dash Up [B]", Need::Move, [](Frame& f) { if (f.pressed(&In::b)) f.vel.y = std::max(f.vel.y, 0.0f) + 8; }),
        action("Super Launch", Need::Move, [](Frame& f) { f.vel = f.vel + kUp * 22; }),
        toggle("Auto Run", Need::Move, [](Frame& f) {
            Vec3 d = flat(forward(f.head.rot));
            if (dot(f.vel, d) < 6) push(f, d * 25);
        }),
        toggle("Drive [LS]", Need::Move, [](Frame& f) {
            Vec3 d = flat(forward(f.head.rot)) * f.in.leftStick.y + flat(right(f.head.rot)) * f.in.leftStick.x;
            if (length(d) > 0.2f) f.vel = {d.x * fly(), f.vel.y, d.z * fly()};
        }),
        toggle("Strafe", Need::Move, [](Frame& f) {
            Vec3 d = flat(forward(f.head.rot)) * length({f.vel.x, 0, f.vel.z});
            f.vel = {d.x, f.vel.y, d.z};
        }),
        toggle("Bunny Hop", Need::Touch, [](Frame& f) {
            static Every ready;
            if ((game::touching(true) || game::touching(false)) && ready(0.35)) f.vel.y = 6;
        }),
        toggle("Bouncy Hands", Need::Touch, [](Frame& f) {
            static bool was = false;
            static Vec3 before;
            bool now = game::touching(true) || game::touching(false);
            if (now && !was && before.y < -1) f.vel.y = -before.y * 0.9f;
            was = now;
            before = f.vel;
        }),
        toggle("Brake [LG]", Need::Move, [](Frame& f) { if (f.in.leftGrab) f.vel = f.vel * std::max(0.0f, 1 - 6 * f.dt); }),
        toggle("Reverse [X]", Need::Move, [](Frame& f) { if (f.pressed(&In::x)) f.vel = f.vel * -1; }),
        toggle("Speed Limit", Need::Move, [](Frame& f) { if (length(f.vel) > 8) f.vel = normalized(f.vel) * 8; }),
        toggle("Slow Motion", Need::TimeScale, [](Frame&) { game::setTimeScale(0.5f); }, [] { game::setTimeScale(1); }, nullptr, kTime),
        toggle("Fast Motion", Need::TimeScale, [](Frame&) { game::setTimeScale(1.5f); }, [] { game::setTimeScale(1); }, nullptr, kTime),
        toggle("Freeze Movement", Need::Freeze, [](Frame&) { game::setFrozen(true); }, [] { game::setFrozen(false); }),
    }});

    auto g = [](char const* n, void (*tick)(Frame&)) { return toggle(n, Need::Move, tick, nullptr, nullptr, kGravityGroup); };
    all.push_back({"Gravity", {
        g("Low Gravity", gravity<40>), g("Moon Gravity", gravity<17>), g("Mars Gravity", gravity<38>),
        g("Zero Gravity", gravity<0>), g("High Gravity", gravity<170>), g("Jupiter Gravity", gravity<250>),
        g("Reverse Gravity", gravity<-60>),
        g("Gravity Where You Look", [](Frame& f) { push(f, kUp * kGravity + forward(f.head.rot) * kGravity); }),
        g("Gravity to Right Hand", [](Frame& f) { push(f, kUp * kGravity + normalized(f.right.pos - f.head.pos) * kGravity); }),
        g("Pulsing Gravity", [](Frame& f) { push(f, kUp * (kGravity * (1 + std::sin(seconds() * 2)))); }),
        toggle("Feather Falling", Need::Move, [](Frame& f) { f.vel.y = std::max(f.vel.y, -2.5f); }),
        toggle("Float [Hold RT]", Need::Move, [](Frame& f) { if (f.in.rightTrigger > 0.5f) push(f, kUp * kGravity); }),
        toggle("Slam Down [LT]", Need::Move, [](Frame& f) { if (f.in.leftTrigger > 0.5f) push(f, kUp * -45); }),
    }});

    all.push_back({"Platforms", {
        toggle("Platforms [Grips]", Need::None, [](Frame& f) { platform(f, true); platform(f, false); },
               [] { for (auto& p : platforms) p.destroy(); leftovers.clear(); }),
        flag<&platTrigger>("Use Triggers Instead"),
        flag<&platStay>("Platforms Stay 5 Seconds"),
        flag<&platRainbow>("Rainbow Platforms"),
        choice("Platform Size", &platSize, {"Small", "Normal", "Long", "Huge"}),
        choice("Platform Shape", &platShape, {"Cube", "Ball", "Column"}),
        choice("Platform Color", &platColor, colorNames()),
        toggle("Air Walk [Hold X]", Need::None, [](Frame& f) {
            if (!f.in.x) { underfoot.destroy(); return; }
            Vec3 at = f.head.pos - kUp * 1.05f;
            static float y = 0;
            if (!underfoot.alive()) { underfoot.destroy(); underfoot = cube({2, 0.05f, 2}, kColors[platColor], true); y = at.y; }
            underfoot.setPose({{at.x, y, at.z}, kNoTurn});
        }, [] { underfoot.destroy(); }),
        toggle("Ice Trail [Grips]", Need::None, [](Frame& f) {
            static Every ready;
            if (!(f.in.leftGrab || f.in.rightGrab) || !ready(0.05)) return;
            for (bool left : {true, false}) {
                if (!(left ? f.in.leftGrab : f.in.rightGrab)) continue;
                Pose hand = left ? f.left : f.right;
                auto o = cube({0.025f, 0.3f, 0.4f}, {0.6f, 0.9f, 1}, true);
                o.setPose({palm(hand, 0.025f, left), hand.rot});
                ice.add(std::move(o));
            }
        }, [] { ice.clear(); }),
        toggle("Big Floor Below You", Need::None, [](Frame& f) {
            if (bigFloor.alive()) return;
            bigFloor.destroy();
            bigFloor = cube({30, 0.1f, 30}, kColors[platColor], true);
            bigFloor.setPose({f.head.pos - kUp * 1.3f, kNoTurn});
        }, [] { bigFloor.destroy(); }),
    }});

    all.push_back({"Teleport", {
        toggle("Teleport Gun [RG + RT]", Need::Raycast, [](Frame& f) {
            static bool was = false;
            bool fire = f.in.rightTrigger > 0.5f;
            auto hit = f.in.rightGrab ? game::raycast(f.right.pos, forward(f.right.rot), 200) : std::nullopt;
            if (!hit) { pointer.destroy(); was = fire; return; }
            if (!pointer.alive()) { pointer.destroy(); pointer = ball(0.2f, kColors[0]); }
            pointer.setPose({*hit, kNoTurn});
            if (fire && !was) go(f, f.pos + (*hit - forward(f.right.rot) * 0.4f + kUp * 0.6f - f.head.pos));
            was = fire;
        }, [] { pointer.destroy(); }),
        toggle("Right Grapple [RT]", Need::Raycast, grapple<false>, dropHook<false>),
        toggle("Left Grapple [LT]", Need::Raycast, grapple<true>, dropHook<true>),
        toggle("Blink Forward [B]", Need::Move, [](Frame& f) { if (f.pressed(&In::b)) go(f, f.pos + forward(f.head.rot) * 5); }),
        toggle("Blink Up [X]", Need::Move, [](Frame& f) { if (f.pressed(&In::x)) go(f, f.pos + kUp * 5); }),
        toggle("Rewind [Hold LG]", Need::Move, [](Frame& f) {
            if (f.in.leftGrab) {
                if (history.empty()) return;
                f.pos = history.back().first;
                f.vel = {};
                history.pop_back();
                return;
            }
            history.emplace_back(f.pos, f.time);
            while (f.time - history.front().second > 15) history.pop_front();
        }, [] { history.clear(); }),
        action("Save Spot 1", Need::Move, saveSpot<0>), action("Go to Spot 1", Need::Move, goSpot<0>),
        action("Save Spot 2", Need::Move, saveSpot<1>), action("Go to Spot 2", Need::Move, goSpot<1>),
        action("Save Spot 3", Need::Move, saveSpot<2>), action("Go to Spot 3", Need::Move, goSpot<2>),
        action("Undo Last Teleport", Need::Move, [](Frame& f) { if (hasLast) go(f, Vec3(lastPlace)); }),
        toggle("Show Saved Spots", Need::None, [](Frame&) {
            for (size_t i = 0; i < spots.size(); i++) {
                if (!spots[i].set || spots[i].marker.alive()) continue;
                spots[i].marker.destroy();
                spots[i].marker = Object::shape(Shape::Column, {0.15f, 1.5f, 0.15f}, kColors[i], false);
                spots[i].marker.setPose({spots[i].pos + kUp, kNoTurn});
            }
        }, [] { for (auto& s : spots) s.marker.destroy(); }),
    }});

    all.push_back({"Build", {
        action("Spawn Cube", Need::None, [](Frame& f) { piece(site(f, 1.5f), Shape::Cube, {0, 0.25f, 0}, {0.5f, 0.5f, 0.5f}); }),
        action("Spawn Ball", Need::None, [](Frame& f) { piece(site(f, 1.5f), Shape::Ball, {0, 0.3f, 0}, {0.6f, 0.6f, 0.6f}); }),
        action("Spawn Column", Need::None, [](Frame& f) { piece(site(f, 1.5f), Shape::Column, {0, 1.5f, 0}, {0.4f, 1.5f, 0.4f}); }),
        action("Spawn Wall", Need::None, [](Frame& f) { piece(site(f, 2), Shape::Cube, {0, 1.25f, 0}, {3, 2.5f, 0.1f}); }),
        action("Spawn Ramp", Need::None, [](Frame& f) { piece(site(f, 2.5f), Shape::Cube, {0, 0.8f, 0}, {1.5f, 0.1f, 4}, tilt(-0.45f)); }),
        action("Spawn Stairs", Need::None, [](Frame& f) {
            auto s = site(f, 1.5f);
            for (int i = 0; i < 8; i++) { float n = static_cast<float>(i); piece(s, Shape::Cube, {0, 0.15f + n * 0.3f, n * 0.4f}, {1.5f, 0.1f, 0.4f}); }
        }),
        action("Spawn Tower", Need::None, [](Frame& f) {
            auto s = site(f, 2.5f);
            for (int i = 0; i < 10; i++) { float n = static_cast<float>(i); piece(s, Shape::Cube, {0, 0.3f + n * 0.6f, 0}, {0.9f, 0.5f, 0.9f}, yaw(n * 0.3f)); }
        }),
        action("Spawn Bridge", Need::None, [](Frame& f) {
            auto s = site(f, 1);
            for (int i = 0; i < 12; i++) piece(s, Shape::Cube, {0, 0, static_cast<float>(i) * 0.7f}, {1.5f, 0.08f, 0.6f});
        }),
        action("Spawn Arch", Need::None, [](Frame& f) {
            auto s = site(f, 2.5f);
            for (int i = 0; i <= 8; i++) { float a = kPi * static_cast<float>(i) / 8; piece(s, Shape::Cube, {std::cos(a) * 1.5f, std::sin(a) * 2, 0}, {0.4f, 0.4f, 0.4f}); }
        }),
        action("Spawn Room", Need::None, [](Frame& f) {
            auto s = site(f, 0);
            piece(s, Shape::Cube, {0, -0.1f, 0}, {5, 0.1f, 5});
            piece(s, Shape::Cube, {0, 3, 0}, {5, 0.1f, 5});
            for (float d : {-2.5f, 2.5f}) { piece(s, Shape::Cube, {d, 1.45f, 0}, {0.1f, 3, 5}); piece(s, Shape::Cube, {0, 1.45f, d}, {5, 3, 0.1f}); }
        }),
        action("Spawn Parkour", Need::None, [](Frame& f) {
            auto s = site(f, 1.5f);
            for (int i = 0; i < 10; i++) { float n = static_cast<float>(i); piece(s, Shape::Cube, {std::sin(n * 1.3f) * 1.2f, n * 0.35f, n * 1.3f}, {0.7f, 0.15f, 0.7f}); }
        }),
        toggle("Throw Balls [A]", Need::Physics, [](Frame& f) {
            if (!f.pressed(&In::a)) return;
            auto o = ball(0.18f, kColors[buildColor], true);
            o.setPose({f.right.pos + forward(f.right.rot) * 0.3f, kNoTurn});
            o.addPhysics(forward(f.right.rot) * 12);
            leftovers.add(std::move(o));
        }),
        toggle("Air Draw [RT]", Need::None, [](Frame& f) { draw(f, kColors[buildColor]); }),
        toggle("Rainbow Draw [RT]", Need::None, [](Frame& f) { draw(f, rainbow(seconds() * 0.4f)); }),
        choice("Build Color", &buildColor, colorNames()),
        choice("Brush Size", &drawSize, {"Thin", "Normal", "Thick"}),
        action("Undo Last Piece", Need::None, [](Frame&) { if (!builds.items.empty()) { builds.items.back().first.destroy(); builds.items.pop_back(); } }),
        action("Clear Builds", Need::None, [](Frame&) { builds.clear(); }),
        action("Clear Drawing", Need::None, [](Frame&) { drawing.clear(); }),
    }});

    all.push_back({"Effects", {
        toggle("Left Hand Trail", Need::None, trail<true>), toggle("Right Hand Trail", Need::None, trail<false>),
        flag<&rainbowTrails>("Rainbow Trails"),
        toggle("Breadcrumbs", Need::None, [](Frame& f) {
            static Every ready;
            if (!ready(0.5)) return;
            auto o = ball(0.08f, rainbow(seconds() * 0.1f));
            o.setPose({f.head.pos - kUp * 0.8f, kNoTurn});
            crumbs.add(std::move(o));
        }, [] { crumbs.clear(); }),
        toggle("Halo", Need::None, [](Frame& f) {
            halo.ensure([](size_t) { return ball(0.04f, {1, 0.85f, 0.3f}); });
            for (size_t i = 0; i < 12; i++) halo.items[i].setPose({f.head.pos + around(seconds() + static_cast<float>(i) * kPi / 6, 0.18f, 0.28f), kNoTurn});
        }, [] { halo.clear(); }),
        toggle("Crown", Need::None, [](Frame& f) {
            crown.ensure([](size_t) { return cube({0.03f, 0.1f, 0.03f}, {1, 0.8f, 0.1f}); });
            for (size_t i = 0; i < 5; i++) crown.items[i].setPose(f.head * Pose{around(static_cast<float>(i) * 2 * kPi / 5, 0.11f, 0.2f), kNoTurn});
        }, [] { crown.clear(); }),
        toggle("Orbiting Balls", Need::None, [](Frame& f) {
            orbit.ensure([](size_t i) { return ball(0.1f, kColors[i]); });
            for (size_t i = 0; i < 4; i++) orbit.items[i].setPose({torso(f) + around(seconds() * 2 + static_cast<float>(i) * kPi / 2, 0.7f, std::sin(seconds() * 3 + static_cast<float>(i)) * 0.2f), kNoTurn});
        }, [] { orbit.clear(); }),
        toggle("Body Ring", Need::None, [](Frame& f) {
            bodyRing.ensure([](size_t) { return cube({0.05f, 0.05f, 0.05f}, {1, 1, 1}); });
            for (size_t i = 0; i < 12; i++) {
                float n = static_cast<float>(i);
                bodyRing.items[i].setPose({torso(f) + around(n * kPi / 6 - seconds(), 0.5f, std::sin(seconds() * 1.5f) * 0.4f), yaw(seconds() * 3)});
                bodyRing.items[i].setColor(rainbow(n / 12 + seconds() * 0.3f));
            }
        }, [] { bodyRing.clear(); }),
        toggle("Hand Cubes", Need::None, [](Frame& f) {
            handCubes.ensure([](size_t i) { return cube({0.07f, 0.07f, 0.07f}, kColors[i]); });
            for (size_t i = 0; i < 2; i++) handCubes.items[i].setPose({(i ? f.left : f.right).pos + kUp * 0.15f, yaw(seconds() * 3)});
        }, [] { handCubes.clear(); }),
        toggle("Wings", Need::None, [](Frame& f) {
            wings.ensure([](size_t) { return cube({0.28f, 0.03f, 0.1f}, {1, 1, 1}); });
            Pose back{torso(f), yaw(yawOf(f.head.rot))};
            for (size_t i = 0; i < 8; i++) {
                float side = i < 4 ? 1.0f : -1.0f, n = static_cast<float>(i % 4), a = side * (0.5f + 0.35f * std::sin(seconds() * 4));
                Quat r{0, 0, std::sin(a / 2), std::cos(a / 2)};
                wings.items[i].setPose(back * Pose{Vec3{0, 0, -0.18f - n * 0.05f} + rotate(r, {side * (0.2f + n * 0.17f), 0, 0}), r});
            }
        }, [] { wings.clear(); }),
        toggle("Tail", Need::None, [](Frame& f) {
            tail.ensure([](size_t i) { return ball(0.09f - static_cast<float>(i) * 0.01f, {0.45f, 0.3f, 0.2f}); });
            Pose back{f.head.pos - kUp * 0.6f, yaw(yawOf(f.head.rot))};
            for (size_t i = 0; i < 6; i++) { float n = static_cast<float>(i); tail.items[i].setPose(back * Pose{{std::sin(seconds() * 3 - n * 0.5f) * 0.03f * n, n * n * 0.01f, -0.2f - n * 0.08f}, kNoTurn}); }
        }, [] { tail.clear(); }),
        toggle("Fireflies", Need::None, [](Frame& f) {
            fireflies.ensure([](size_t) { return ball(0.025f, {1, 1, 0.4f}); });
            for (size_t i = 0; i < 8; i++) {
                float n = static_cast<float>(i) * 1.7f, t = seconds();
                fireflies.items[i].setPose({f.head.pos + Vec3{std::sin(t * 0.7f + n) * 1.3f, std::sin(t * 1.1f + n * 2) * 0.6f, std::cos(t * 0.9f + n * 3) * 1.3f}, kNoTurn});
            }
        }, [] { fireflies.clear(); }),
        toggle("Sparkle Hands", Need::None, [](Frame& f) {
            static Every ready;
            static int n = 0;
            if (!ready(0.03)) return;
            float a = static_cast<float>(n++) * 2.4f;
            auto o = ball(0.015f, rainbow(a));
            o.setPose({(n & 1 ? f.left : f.right).pos + around(a, 0.09f, std::sin(a * 1.7f) * 0.09f), kNoTurn});
            sparks.add(std::move(o));
        }, [] { sparks.clear(); }),
        toggle("Laser Pointers", Need::None, [](Frame& f) {
            lasers.ensure([](size_t) { return cube({0.006f, 0.006f, 20}, {1, 0.1f, 0.1f}); });
            for (size_t i = 0; i < 2; i++) lasers.items[i].setPose((i ? f.left : f.right) * Pose{{0, 0, 10}, kNoTurn});
        }, [] { lasers.clear(); }),
        toggle("Disco Floor", Need::None, [](Frame& f) {
            static Every ready;
            if (!ready(0.15)) return;
            Vec3 at = f.head.pos - kUp * 1.05f;
            auto o = cube({0.45f, 0.02f, 0.45f}, rainbow(seconds()));
            o.setPose({{std::round(at.x * 2) / 2, at.y, std::round(at.z * 2) / 2}, kNoTurn});
            floors.add(std::move(o));
        }, [] { floors.clear(); }),
    }});

    auto fog = [](char const* n, void (*tick)(Frame&)) { return toggle(n, Need::Fog, tick, game::resetFog, nullptr, kFog); };
    all.push_back({"World", {
        action("Morning", Need::Sky, [](Frame&) { game::setTimeOfDay(1); }),
        action("Day", Need::Sky, [](Frame&) { game::setTimeOfDay(3); }),
        action("Evening", Need::Sky, [](Frame&) { game::setTimeOfDay(7); }),
        action("Night", Need::Sky, [](Frame&) { game::setTimeOfDay(0); }),
        action("Next Time of Day", Need::Sky, [](Frame&) { game::stepTimeOfDay(1); }),
        action("Previous Time of Day", Need::Sky, [](Frame&) { game::stepTimeOfDay(-1); }),
        toggle("Fast Day Cycle", Need::Sky, [](Frame&) { static Every ready; if (ready(4)) game::stepTimeOfDay(1); }, game::resetTimeOfDay),
        action("Reset Time", Need::Sky, [](Frame&) { game::resetTimeOfDay(); }),
        toggle("Rain", Need::Weather, nullptr, game::resetWeather, [] { game::setRain(true); }, kRain),
        toggle("Clear Skies", Need::Weather, nullptr, game::resetWeather, [] { game::setRain(false); }, kRain),
        fog("No Fog", [](Frame&) { game::setFog({0, 0, 0, 0}, 0, 0, 0); }),
        fog("White Fog", [](Frame&) { game::setFog({0.9f, 0.9f, 0.95f, 0.6f}, 25, 10, 40); }),
        fog("Pink Fog", [](Frame&) { game::setFog({1, 0.4f, 0.75f, 0.5f}, 30, 10, 40); }),
        fog("Blue Fog", [](Frame&) { game::setFog({0.2f, 0.4f, 1, 0.5f}, 30, 10, 40); }),
        fog("Toxic Fog", [](Frame&) { game::setFog({0.3f, 0.9f, 0.2f, 0.5f}, 30, 10, 40); }),
        fog("Rainbow Fog", [](Frame&) { Color c = rainbow(seconds() * 0.1f); c.a = 0.5f; game::setFog(c, 30, 10, 40); }),
        toggle("Fullbright", Need::Light, nullptr, [] { game::setFullbright(false); }, [] { game::setFullbright(true); }),
    }});

    all.push_back({"Movement", {
        flag<&picoHands>("Pico 4 Physics", Need::Hands, kHands),
        flag<&predictions>("Predictions", Need::Hands, kHands),
        choice("Prediction Amount", &predictionAmount, {"Low", "Normal", "High", "Extreme"}, Need::Hands),
        toggle("Smooth Turn [RS]", Need::Turn, [](Frame& f) { float x = f.in.rightStick.x; if (std::fabs(x) > 0.3f) game::turn(x * kTurnSpeeds[turnSpeed] * f.dt); }, nullptr, nullptr, kTurn),
        choice("Turn Speed", &turnSpeed, {"Slow", "Normal", "Fast"}),
        toggle("Quick 180 [RS Down]", Need::Turn, [](Frame& f) { if (f.in.rightStick.y < -0.8f && f.was.rightStick.y >= -0.8f) game::turn(180); }),
        toggle("Spin", Need::Turn, [](Frame& f) { game::turn(180 * f.dt); }, nullptr, nullptr, kTurn),
        toggle("Long Arms", Need::Arms, [](Frame&) { game::setArmLength(kArms[armLength]); }, [] { game::setArmLength(1); }),
        choice("Arm Length", &armLength, {"Slightly Long", "Long", "Very Long", "Huge"}),
        toggle("Slide Control", Need::Slide, [](Frame&) { game::setTune(Tune::SlideControl, 1); },
               restoreTune<&oldSlideControl, Tune::SlideControl>, keepTune<&oldSlideControl, Tune::SlideControl>),
        toggle("Slippery Hands", Need::Slide, [](Frame&) { game::setTune(Tune::SlideFactor, 1); },
               restoreTune<&oldSlideFactor, Tune::SlideFactor>, keepTune<&oldSlideFactor, Tune::SlideFactor>, kSlide),
        toggle("Grippy Hands", Need::Slide, [](Frame&) { game::setTune(Tune::SlideFactor, 0); },
               restoreTune<&oldSlideFactor, Tune::SlideFactor>, keepTune<&oldSlideFactor, Tune::SlideFactor>, kSlide),
    }});

    all.push_back({"Info Display", {
        flag<&hudSpeed>("Speed"), flag<&hudHeight>("Height"), flag<&hudFps>("FPS"), flag<&hudClock>("Clock"),
        flag<&hudLobby>("Lobby Type"), flag<&hudTravel>("Distance Travelled"), flag<&hudCompass>("Compass"),
        toggle("Stopwatch", Need::None, nullptr, clearFlag<&hudTimer>, [] { hudTimer = true; timerStart = clock_; }),
        action("Reset Distance", Need::None, [](Frame&) { travelled = 0; }),
    }});

    all.push_back({"Performance", {
        choice("Hz", &hz, {"Default", "144", "120", "90", "80", "72", "60", "45", "30"}, Need::None, [](Frame&) { applyRate(kRates[hz]); }),
        toggle("Low Detail Models", Need::Lod, nullptr, restoreQuality<&oldLod, Quality::Lod>, [] { oldLod = game::quality(Quality::Lod); game::setQuality(Quality::Lod, 0.4f); }),
        toggle("Potato Textures", Need::Textures, nullptr, restoreQuality<&oldTexture, Quality::TextureLimit>, lowerQuality<&oldTexture, Quality::TextureLimit, 3>),
        toggle("No Edge Smoothing", Need::Smoothing, nullptr, restoreQuality<&oldSmoothing, Quality::AntiAliasing>, lowerQuality<&oldSmoothing, Quality::AntiAliasing, 0>),
        toggle("Short View Distance", Need::View, nullptr, [] { game::setViewDistance(oldView); }, [] { oldView = game::viewDistance(); game::setViewDistance(60); }),
        toggle("Mute Game", Need::Volume, nullptr, [] { game::setVolume(1); }, [] { game::setVolume(0); }, kSound),
        toggle("Half Volume", Need::Volume, nullptr, [] { game::setVolume(1); }, [] { game::setVolume(0.5f); }, kSound),
    }});

    all.push_back({"Menu Settings", {
        action("Turn Everything Off", Need::None, [](Frame&) { turnAllOff(); }),
        choice("Theme", &menuSettings.theme, {"HyperViper", "ii Orange", "Midnight", "Ocean", "Forest", "Bubblegum", "Blood", "Grape", "Hacker"}),
        flag<&menuSettings.rainbow>("Rainbow Menu"),
        choice("Menu Size", &menuSettings.size, {"Small", "Normal", "Big"}),
        choice("Click Sound", &menuSettings.sound, {"Creamy", "Click", "Can"}),
        choice("Click Volume", &menuSettings.volume, {"Off", "Quiet", "Normal", "Loud"}),
        choice("Vibration", &menuSettings.haptics, {"Off", "Normal", "Strong"}),
        toggle("Hide Enabled Mods List", Need::None, nullptr, [] { menuSettings.showList = true; }, [] { menuSettings.showList = false; }),
        toggle("Hide FPS", Need::None, nullptr, [] { menuSettings.showFps = true; }, [] { menuSettings.showFps = false; }),
    }, true});
    return all;
}

void setRunning(Mod& m, bool on) {
    if (m.running == on) return;
    m.running = on;
    if (on ? m.on : m.off) (on ? m.on : m.off)();
}

// ---- Saving ----
// One line per item, by name, so the file still works after mods are added or moved.
std::string savePath, guardPath;
bool guardWanted = false;
double guardUntil = 0;
void endGuard() {
    if (guardUntil != 0) std::remove(guardPath.c_str());
    guardUntil = 0;
}

void save() {
    if (savePath.empty()) return;
    std::string temp = savePath + ".new";
    {
        std::ofstream out(temp, std::ios::binary);
        for (auto& c : categories())
            for (auto& m : c.mods) {
                if (m.kind == Mod::Choice) out << m.name << '\t' << m.options[static_cast<size_t>(*m.value)] << '\n';
                if (m.kind == Mod::Toggle && m.enabled) out << m.name << "\ton\n";
            }
        if (!out.flush()) { LOGE("couldn't save settings"); return; }
    }
    // Replaced in one step, so closing the game midway can't leave half a file.
    std::error_code error;
    std::filesystem::rename(temp, savePath, error);
    if (error) LOGE("couldn't save settings");
}

}  // namespace

double frameWait(double now) {
    if (!holdBack) return 0;
    double period = framePeriod;
    nextFrame += period;
    if (nextFrame < now - period || nextFrame > now + period) nextFrame = now;  // just started, or fell behind
    return std::max(0.0, nextFrame - now);
}

bool predictionsOn() { return predictions || picoHands; }

namespace {
struct TrackedHand { Vec3 last, velocity, offset; };
TrackedHand trackedHands[2];
}

void predictHands(double now) {
    static double before = -1;
    float dt = static_cast<float>(now - before);
    bool fresh = before < 0 || dt > 0.2f;  // just switched on, or the game paused
    before = now;
    auto head = game::head();
    if (!head || dt <= 0) return;
    for (bool left : {false, true}) {
        auto at = game::controller(left);
        if (!at) continue;
        auto& h = trackedHands[left];
        Vec3 reach = *at - head->pos;  // from the head, so flying or falling doesn't count
        if (fresh) h.velocity = {};
        else h.velocity = h.velocity + ((reach - h.last) * (1 / dt) - h.velocity) * std::min(1.0f, dt / (picoHands ? 0.07f : 0.04f));
        h.last = reach;
        // Pico 4 Physics is an imitation: Pico's tracking is known for hands that lead a swing and
        // glide past the point where you stop. The slower average above gives that glide.
        Vec3 ahead = h.velocity * (picoHands ? 0.035f : kPredictions[predictionAmount]);
        if (float n = length(ahead); n > 1) ahead = ahead * (1 / n);
        h.offset = ahead;
        game::setController(left, *at + ahead);
    }
}

void restoreHands() {
    for (bool left : {false, true}) {
        auto& h = trackedHands[left];
        if (length(h.offset) > 0)
            if (auto at = game::controller(left)) game::setController(left, *at - h.offset);
        h.offset = {};
    }
}

std::vector<Category>& categories() {
    static std::vector<Category> all = build();
    return all;
}

void press(Mod& m, Frame& f) {
    if (!game::has(m.need)) return;
    clock_ = f.time;
    if (m.kind == Mod::Choice) *m.value = (*m.value + 1) % static_cast<int>(m.options.size());
    if (m.kind == Mod::Toggle) {
        // Switch off the rest of the group first, so what they changed is restored before
        // this one records the original values.
        if (!m.enabled && m.group)
            for (auto& c : categories())
                for (auto& other : c.mods)
                    if (&other != &m && other.group == m.group) { other.enabled = false; setRunning(other, false); }
        m.enabled = !m.enabled;
        setRunning(m, m.enabled);
    } else if (m.tick) {
        m.tick(f);
    }
    if (m.kind != Mod::Action) save();
}

void pauseMods() {
    endGuard();
    for (auto& c : categories())
        if (!c.alwaysAllowed)
            for (auto& m : c.mods) setRunning(m, false);
    for (auto* p : {&ice, &leftovers, &builds, &drawing, &trails, &crumbs, &sparks, &floors}) p->clear();
    hudText.destroy();
    listText.destroy();
    applyRate(0);
}

void resumeMods() {
    if (guardWanted) {
        std::ofstream guard(guardPath);
        guardUntil = -1;  // the time is set on the first frame
        guardWanted = false;
    }
    for (auto& c : categories())
        for (auto& m : c.mods)
            if (m.enabled) setRunning(m, true);
    if (hz) applyRate(kRates[hz]);
}

void turnAllOff() {
    pauseMods();
    for (auto& c : categories())
        if (!c.alwaysAllowed)
            for (auto& m : c.mods) m.enabled = false;
    hz = 0;
    save();
}

void loadMods(std::string const& path, std::string const& oldPath) {
    savePath = path;
    guardPath = path + ".starting";
    // Still there from last time means the game closed within seconds of switching mods on.
    // One of them may be crashing it, so keep the settings but leave the mods off.
    bool crashed = std::ifstream(guardPath).good();
    bool renamed = !std::ifstream(path).good();
    std::ifstream in(renamed ? oldPath : path, std::ios::binary);
    int count = 0;
    for (std::string line; std::getline(in, line);) {
        size_t tab = line.find('\t');
        if (tab == line.npos) continue;
        std::string name = line.substr(0, tab), value = line.substr(tab + 1);
        if (renamed && name == "Theme") continue;  // start on the new main theme
        for (auto& c : categories())
            for (auto& m : c.mods) {
                if (m.name != name) continue;
                if (m.kind == Mod::Choice)
                    for (size_t i = 0; i < m.options.size(); i++)
                        if (value == m.options[i]) *m.value = static_cast<int>(i);
                if (m.kind != Mod::Toggle || !game::has(m.need) || (crashed && !c.alwaysAllowed)) continue;
                m.enabled = true;
                count++;
                if (c.alwaysAllowed) setRunning(m, true);
            }
    }
    if (crashed) hz = 0;
    if (crashed) LOGI("the game closed right after mods came on last time, so they stay off");
    else LOGI("restored %d saved mods", count);
    std::remove(guardPath.c_str());
    guardWanted = count > 0 && !crashed;
}

void tickMods(Frame& f) {
    clock_ = f.time;
    static Vec3 before = f.pos;
    float step = length(f.pos - before);
    if (step < 5) travelled += step;  // ignore teleports
    before = f.pos;
    fps += (1 / f.dt - fps) * 0.05f;
    for (auto& c : categories())
        for (auto& m : c.mods)
            if (m.running && m.tick) m.tick(f);
    for (auto* p : {&ice, &leftovers, &trails, &crumbs, &sparks, &floors}) p->expire();
    hud(f);
    enabledList(f);
    if (guardUntil < 0) guardUntil = f.time + 10;
    if (guardUntil > 0 && f.time > guardUntil) endGuard();
}
