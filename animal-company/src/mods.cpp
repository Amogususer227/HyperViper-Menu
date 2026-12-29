// SPDX-License-Identifier: GPL-3.0-or-later
#include "mods.hpp"

#include <algorithm>
#include <array>
#include <deque>

#include "log.hpp"

using game::Need, game::Number, game::Object, game::Shape;

namespace {
constexpr Color kPurple{0.55f, 0.2f, 1, 1}, kDark{0.12f, 0.03f, 0.25f, 1};
constexpr float kPressed = 0.5f;

Vec3 pointing(Pose const& hand) { return forward(hand.rot); }
// Steers towards `want` without a sudden jerk.
void steer(Frame& f, Vec3 want, float speed = 10) { f.velocity = f.velocity + (want - f.velocity) * std::min(1.0f, f.dt * speed); }
void cancelGravity(Frame& f, float part = 1) { f.velocity = f.velocity - game::gravity() * (part * f.dt); }
bool nearGround(Frame const& f, float distance = 1.6f) { return game::raycast(f.head.pos, {0, -1, 0}, distance).has_value(); }
// Something solid within reach of a hand
std::optional<Hit> touching(Pose const& hand, float reach = 0.22f) {
    std::optional<Hit> best;
    for (Vec3 d : {Vec3{0, -1, 0}, Vec3{0, 1, 0}, Vec3{1, 0, 0}, Vec3{-1, 0, 0}, Vec3{0, 0, 1}, Vec3{0, 0, -1}, pointing(hand)})
        if (auto h = game::raycast(hand.pos, d, best ? best->distance : reach)) best = h;
    return best;
}

// ---- things only you see
struct Thing { Object object; Vec3 at, speed; double until; };
std::deque<Thing> things;
void addThing(Object o, Vec3 at, Vec3 speed, double until) {
    if (things.size() >= 250) { things.front().object.destroy(); things.pop_front(); }
    things.push_back({std::move(o), at, speed, until});
}
void moveThings(Frame const& f) {
    for (auto& t : things)
        if (dot(t.speed, t.speed) > 0) {
            t.speed = t.speed + Vec3{0, -9.81f, 0} * f.dt;
            if (auto h = game::raycast(t.at, normalized(t.speed), length(t.speed) * f.dt + 0.05f))
                t.speed = (t.speed - h->normal * (2 * dot(t.speed, h->normal))) * 0.7f;
            t.at = t.at + t.speed * f.dt;
            t.object.setPose({t.at, {}});
        }
    for (size_t i = 0; i < things.size();)
        if (f.now > things[i].until) { things[i].object.destroy(); things.erase(things.begin() + static_cast<long>(i)); } else i++;
}
void clearThings() {
    for (auto& t : things) t.object.destroy();
    things.clear();
}

// A line from a hand to a point
struct Line {
    Object o;
    void show(Vec3 a, Vec3 b, Color c, float thick = 0.008f) {
        if (!o.alive()) o = Object::shape(Shape::Cube, {}, c, false);
        o.setVisible(true);
        o.setColor(c);
        o.setSize({thick, thick, length(b - a)});
        o.setPose({(a + b) * 0.5f, lookAlong(b - a)});
    }
    void hide() { if (o.alive()) o.setVisible(false); }
    void clear() { o.destroy(); }
};

// ---- movement
void fly(Frame& f, float v) {
    if (f.held(&Input::a)) f.velocity = forward(f.head.rot) * v;
}
void handFly(Frame& f, float v) {
    if (f.held(&Input::b)) f.velocity = pointing(f.right) * v;
}
void stickFly(Frame& f, float v) {
    if (f.busy) { cancelGravity(f); return; }
    Vec3 ahead = flat(forward(f.head.rot)), side = flat(right(f.head.rot));
    Vec2 s = f.in.leftStick;
    steer(f, (ahead * s.y + side * s.x) * v + Vec3{0, f.in.rightStick.y * v, 0}, 12);
    cancelGravity(f);
}
void stickWalk(Frame& f, float v) {
    Vec2 s = f.in.leftStick;
    if (f.busy || s.x * s.x + s.y * s.y < 0.03f) return;
    Vec3 want = (flat(forward(f.head.rot)) * s.y + flat(right(f.head.rot)) * s.x) * v;
    float y = f.velocity.y;
    steer(f, want);
    f.velocity.y = y;
}
void jumpButton(Frame& f, float v) {
    if (f.pressed(&Input::a) && nearGround(f)) f.velocity.y = v;
}
std::array<std::optional<float>, 2> normalSpeed;
void speedBoost(Frame&, float v) {
    std::array numbers{Number::JumpSpeed, Number::JumpMultiplier};
    for (size_t i = 0; i < 2; i++) {
        if (!normalSpeed[i]) normalSpeed[i] = game::number(numbers[i]);
        // The multiplier changes how hard a push feels, so it goes up more gently than the top speed
        if (normalSpeed[i]) game::setNumber(numbers[i], *normalSpeed[i] * (i ? 1 + (v - 1) * 0.25f : v));
    }
}
void speedBoostOff() {
    if (normalSpeed[0]) game::setNumber(Number::JumpSpeed, *normalSpeed[0]);
    if (normalSpeed[1]) game::setNumber(Number::JumpMultiplier, *normalSpeed[1]);
    normalSpeed = {};
}
void dash(Frame& f, float v) {
    if (f.pressed(&Input::x)) f.velocity = forward(f.head.rot) * v;
}
void brakes(Frame& f, float) {
    if (f.held(&Input::leftStickIn)) f.velocity = {};
}
struct Grab { bool on = false; Vec3 hand; };
std::array<Grab, 2> climbing, pulling;
// While gripping, your body moves opposite to your hand, as if the hand was holding on.
void hold(Frame& f, std::array<Grab, 2>& grabs, bool needsWall, float strength) {
    Vec3 total;
    int count = 0;
    for (bool l : {true, false}) {
        auto& g = grabs[l];
        Vec3 now = f.hand(l).pos;
        if (f.grip(l) < kPressed) { g.on = false; continue; }
        if (!g.on) {
            if (needsWall && !touching(f.hand(l))) continue;
            g = {true, now - f.at};
        }
        // Measured from the body, so moving the body doesn't count as moving the hand
        Vec3 local = now - f.at;
        total = total + (g.hand - local) * (strength / f.dt);
        g.hand = local;
        count++;
    }
    if (!count) return;
    Vec3 v = total * (1.0f / static_cast<float>(count));
    if (float n = length(v); n > 25) v = v * (25 / n);
    f.velocity = v;
    cancelGravity(f);
}
void climb(Frame& f, float) { hold(f, climbing, true, 1); }
void pullAir(Frame& f, float v) { hold(f, pulling, false, v); }

Vec3 hook;
bool hooked = false;
Line rope;
void grapple(Frame& f, float v) {
    if (f.trigger(false) < kPressed) { hooked = false; rope.hide(); return; }
    if (!hooked) {
        auto h = game::raycast(f.right.pos, pointing(f.right), 80);
        if (!h) { rope.show(f.right.pos, f.right.pos + pointing(f.right) * 20, kDark, 0.004f); return; }
        hook = h->point;
        hooked = true;
    }
    Vec3 to = hook - f.at;
    steer(f, length(to) > 1 ? normalized(to) * v : Vec3{}, 4);
    rope.show(f.right.pos, hook, kPurple);
}
void grappleOff() { hooked = false; rope.clear(); }

struct Web { bool on = false; Vec3 at; float reach = 0; Line line; };
std::array<Web, 2> webs;
void swing(Frame& f, float v) {
    for (bool l : {true, false}) {
        auto& w = webs[l];
        if (f.trigger(l) < kPressed) { w.on = false; w.line.hide(); continue; }
        if (!w.on) {
            auto h = game::raycast(f.hand(l).pos, pointing(f.hand(l)), 60);
            if (!h) continue;
            w.on = true, w.at = h->point, w.reach = length(h->point - f.at) * 0.9f;
        }
        Vec3 to = w.at - f.at, d = normalized(to);
        // A rope only pulls: it stops you moving further away, and never pushes
        if (length(to) > w.reach) {
            float away = -dot(f.velocity, d);
            if (away > 0) f.velocity = f.velocity + d * away;
            f.velocity = f.velocity + d * (std::min(length(to) - w.reach, 3.0f) * v * f.dt);
        }
        w.line.show(f.hand(l).pos, w.at, kPurple, 0.006f);
    }
}
void swingOff() { for (auto& w : webs) { w.on = false; w.line.clear(); } }

struct Step { Object o; bool on = false; };
std::array<Step, 2> steps;
void platforms(Frame& f, float) {
    for (bool l : {true, false}) {
        auto& s = steps[l];
        bool want = f.grip(l) > kPressed;
        if (want && !s.on) {
            s.o = Object::shape(Shape::Cube, {0.35f, 0.04f, 0.35f}, kPurple, true);
            s.o.setPose({f.hand(l).pos + Vec3{0, -0.1f, 0}, {}});
        } else if (!want && s.on) s.o.destroy();
        s.on = want;
    }
}
void platformsOff() { for (auto& s : steps) { s.o.destroy(); s.on = false; } }
double nextIce = 0;
void icePath(Frame& f, float) {
    if (f.now < nextIce) return;
    nextIce = f.now + 0.07;
    for (bool l : {true, false}) {
        if (f.grip(l) < kPressed) continue;
        Vec3 at = f.hand(l).pos + Vec3{0, -0.12f, 0};
        auto o = Object::shape(Shape::Cube, {0.3f, 0.03f, 0.3f}, {0.6f, 0.85f, 1, 1}, true);
        o.setPose({at, {}});
        addThing(std::move(o), at, {}, f.now + 1.5);
    }
}
bool ghost = false;
void setGhost(bool on) {
    if (ghost != on) game::setCollisions(!on);
    ghost = on;
}
void noclip(Frame& f, float) {
    bool on = f.trigger(true) > kPressed;
    setGhost(on);
    if (on) cancelGravity(f);
}
void noclipOff() { setGhost(false); }

// ---- air
void airJump(Frame& f, float v) {
    if (f.pressed(&Input::a)) f.velocity.y = v;
}
void jetpack(Frame& f, float v) {
    for (bool l : {true, false}) f.velocity = f.velocity + Vec3{0, 1, 0} * (f.trigger(l) * v * f.dt);
}
void ironHands(Frame& f, float v) {
    for (bool l : {true, false}) f.velocity = f.velocity + pointing(f.hand(l)) * (f.grip(l) * v * f.dt);
}
void hover(Frame& f, float) {
    cancelGravity(f);
    if (!f.held(&Input::a) && !f.held(&Input::b)) steer(f, {}, 2);
}
void glider(Frame& f, float v) {
    // Arms spread out like wings
    if (length(f.left.pos - f.right.pos) < 1.0f || f.velocity.y > -0.5f) return;
    f.velocity.y = std::max(f.velocity.y, -1.5f);
    float y = f.velocity.y;
    steer(f, flat(forward(f.head.rot)) * v, 2);
    f.velocity.y = y;
}
void softLanding(Frame& f, float) {
    if (f.velocity.y < -4 && nearGround(f, 1.6f - f.velocity.y * 0.25f)) f.velocity.y = -4;
}
void slowFall(Frame& f, float v) { f.velocity.y = std::max(f.velocity.y, -v); }
float falling = 0;
void bouncy(Frame& f, float v) {
    if (falling < -3 && f.velocity.y > falling * 0.3f && nearGround(f)) f.velocity.y = -falling * v;
    falling = f.velocity.y;
}
void updown(Frame& f, float v) {
    float d = f.trigger(false) - f.trigger(true);
    if (std::fabs(d) > 0.1f) f.velocity.y = d * v;
}
void slingshot(Frame& f, float v) {
    static bool ready = false;
    static Line line;
    bool both = f.grip(true) > kPressed && f.grip(false) > kPressed;
    Vec3 pull = (f.left.pos + f.right.pos) * 0.5f - f.head.pos;
    if (both) { ready = true; line.show(f.left.pos, f.right.pos, kPurple); }
    else {
        line.hide();
        // Let go and fly the opposite way of where you pulled
        if (ready && length(pull) > 0.15f) f.velocity = normalized(pull) * (-v * std::min(1.0f, length(pull) / 0.6f));
        ready = false;
    }
}

// ---- gravity
template <int kPercent>
void gravityMod(Frame& f, float) { cancelGravity(f, 1 - kPercent / 100.0f); }
void customGravity(Frame& f, float v) { cancelGravity(f, 1 - v); }
void wallWalk(Frame& f, float v) {
    for (bool l : {true, false}) {
        if (f.grip(l) < kPressed) continue;
        if (auto h = touching(f.hand(l), 0.6f)) {
            cancelGravity(f, 0.5f);
            f.velocity = f.velocity - h->normal * (v * f.dt * 0.5f);
        }
    }
}
void headGravity(Frame& f, float v) {
    cancelGravity(f);
    f.velocity = f.velocity + forward(f.head.rot) * (v * f.dt);
}

// ---- travel
Line laser;
Object spot;
void teleportGun(Frame& f, float) {
    if (f.grip(false) < kPressed) { laser.hide(); if (spot.alive()) spot.setVisible(false); return; }
    auto h = game::raycast(f.right.pos, pointing(f.right), 200);
    Vec3 to = h ? h->point : f.right.pos + pointing(f.right) * 30;
    laser.show(f.right.pos, to, h ? kPurple : kDark);
    if (!spot.alive()) spot = Object::shape(Shape::Sphere, {0.2f, 0.2f, 0.2f}, kPurple, false);
    spot.setVisible(h.has_value());
    spot.setPose({to, {}});
    static bool was = false;
    bool pull = f.trigger(false) > kPressed;
    if (h && pull && !was) {
        game::teleport(h->point + h->normal * 0.4f + Vec3{0, 0.8f, 0});
        f.velocity = {};
    }
    was = pull;
}
void teleportOff() { laser.clear(); spot.destroy(); }
void blink(Frame& f, float v) {
    if (!f.pressed(&Input::b)) return;
    Vec3 d = forward(f.head.rot);
    auto h = game::raycast(f.head.pos, d, v + 0.5f);
    game::teleport(f.at + d * std::max(0.0f, h ? h->distance - 0.6f : v));
}
std::array<std::optional<Vec3>, 3> saved;
template <int I> void savePlace(Frame& f) { saved[I] = f.at; }
template <int I> void goPlace(Frame& f) {
    if (saved[I]) { game::teleport(*saved[I]); f.velocity = {}; }
}
std::deque<Vec3> trail;
double nextTrail = 0;
void rewind(Frame& f, float) {
    if (f.held(&Input::rightStickIn)) {
        if (trail.empty()) { f.velocity = {}; return; }
        // Backwards along your own path, about three times as fast as you came
        f.velocity = {};
        game::move(trail.back());
        trail.pop_back();
        return;
    }
    if (f.now < nextTrail) return;
    nextTrail = f.now + 0.05;
    trail.push_back(f.at);
    if (trail.size() > 1200) trail.pop_front();  // a minute
}
void rewindOff() { trail.clear(); }

// ---- player
std::optional<float> normalSize;
void size(Frame&, float v) {
    if (!normalSize) normalSize = game::number(Number::Size);
    if (auto now = game::number(Number::Size); now && std::fabs(*now - v) > 0.005f) game::setNumber(Number::Size, v);
}
void sizeOff() {
    if (normalSize) game::setNumber(Number::Size, *normalSize);
    normalSize.reset();
}
void nothing(Frame&, float) {}
void spin(Frame& f, float v) { game::turn(v * f.dt); }
void quickTurn(Frame& f, float v) {
    if (f.pressed(&Input::leftStickIn)) game::turn(v);
}

// ---- view
struct Kept {
    Number number;
    std::optional<float> normal;
    void set(float v) {
        if (!normal) normal = game::number(number);
        if (normal) game::setNumber(number, v);
    }
    void back() {
        if (normal) game::setNumber(number, *normal);
        normal.reset();
    }
};
Kept shadows{Number::Shadows, {}}, detail{Number::Detail, {}}, sharp{Number::Sharpness, {}}, volume{Number::Volume, {}};
std::optional<game::Light> normalLight;
// Setting it every step would be wasted work, but the game changes it when you enter other areas
void useLight(Color c) {
    if (!normalLight) normalLight = game::light();
    if (normalLight) game::setLight({c, 3});  // AmbientMode.Flat
}
void lightOff() {
    if (normalLight) game::setLight(*normalLight);
    normalLight.reset();
}
void fullbright(Frame&, float v) { useLight({v, v, v, 1}); }
void nightVision(Frame&, float) { useLight({0.25f, 1.3f, 0.35f, 1}); }
void rainbowLight(Frame& f, float v) { useLight(rainbow(static_cast<float>(std::fmod(f.now * v, 1.0)))); }
std::optional<bool> normalFog;
void noFog(Frame&, float) {
    if (!normalFog) normalFog = game::fog();
    if (normalFog) game::setFog(false);
}
void noFogOff() {
    if (normalFog) game::setFog(*normalFog);
    normalFog.reset();
}
// Changing the picture's sharpness remakes it, so only when the number really changes
float usedSharpness = 0;
void sharpness(Frame&, float v) {
    if (std::fabs(v - usedSharpness) > 0.01f) sharp.set(usedSharpness = v);
}
void sharpnessOff() { sharp.back(); usedSharpness = 0; }

// ---- fun
double nextDrop = 0;
Color party(double now, float shift = 0) { return rainbow(static_cast<float>(std::fmod(now * 0.3 + shift, 1.0))); }
void draw(Frame& f, float v) {
    if (f.now < nextDrop) return;
    nextDrop = f.now + 0.03;
    for (bool l : {true, false}) {
        if (f.trigger(l) < kPressed) continue;
        auto o = Object::shape(Shape::Sphere, {v, v, v}, party(f.now), false);
        Vec3 at = f.hand(l).pos + pointing(f.hand(l)) * 0.15f;
        o.setPose({at, {}});
        addThing(std::move(o), at, {}, f.now + 30);
    }
}
double nextTrailDot = 0;
void handTrails(Frame& f, float) {
    if (f.now < nextTrailDot) return;
    nextTrailDot = f.now + 0.05;
    for (bool l : {true, false}) {
        auto o = Object::shape(Shape::Sphere, {0.04f, 0.04f, 0.04f}, lerp(kPurple, kDark, 0.5f + 0.5f * std::sin(static_cast<float>(std::fmod(f.now, 6.2831)) * 3)), false);
        o.setPose({f.hand(l).pos, {}});
        addThing(std::move(o), f.hand(l).pos, {}, f.now + 0.8);
    }
}
void ballGun(Frame& f, float v) {
    static double next = 0;
    if (f.trigger(false) < kPressed || f.now < next) return;
    next = f.now + 0.15;
    Vec3 at = f.right.pos + pointing(f.right) * 0.2f;
    addThing(Object::shape(Shape::Sphere, {0.12f, 0.12f, 0.12f}, party(f.now), false), at, pointing(f.right) * v, f.now + 5);
}
std::vector<Object> ring;
void orbit(Frame& f, float v) {
    auto count = static_cast<size_t>(v);
    if (ring.size() != count) {
        for (auto& o : ring) o.destroy();
        ring.clear();
    }
    for (size_t i = 0; i < count; i++) {
        if (ring.size() <= i) ring.push_back(Object::shape(Shape::Sphere, {0.08f, 0.08f, 0.08f}, kPurple, false));
        float part = static_cast<float>(i) / v, angle = static_cast<float>(std::fmod(f.now * 0.25, 1.0) + part) * 2 * kPi;
        ring[i].setPose({f.head.pos + Vec3{std::cos(angle) * 0.7f, -0.25f + 0.1f * std::sin(angle * 2), std::sin(angle) * 0.7f}, {}});
        ring[i].setColor(party(f.now, part));
    }
}
void orbitOff() {
    for (auto& o : ring) o.destroy();
    ring.clear();
}
std::array<Object, 12> haloParts;
void halo(Frame& f, float) {
    for (size_t i = 0; i < haloParts.size(); i++) {
        if (!haloParts[i].alive()) haloParts[i] = Object::shape(Shape::Sphere, {0.035f, 0.035f, 0.035f}, {1, 0.85f, 0.3f, 1}, false);
        float a = static_cast<float>(i) / 12 * 2 * kPi;
        haloParts[i].setPose({f.head.pos + Vec3{std::cos(a) * 0.17f, 0.3f, std::sin(a) * 0.17f}, {}});
    }
}
void haloOff() { for (auto& o : haloParts) o.destroy(); }
void clearButton(Frame&) { clearThings(); }

std::vector<Mod> build() {
    using enum Need;
    constexpr auto MO = "Movement", AI = "Air", GR = "Gravity", TR = "Travel", PL = "Player", VI = "View", FU = "Fun";
    std::vector<Mod> m{
        {MO, "Fly", "Hold A to fly where you look", Move, fly, nullptr, "Speed", 10, 2, 40, "%.0f"},
        {MO, "Hand Fly", "Hold B to fly where your right hand points", Move, handFly, nullptr, "Speed", 10, 2, 40, "%.0f"},
        {MO, "Stick Fly", "Left stick to move, right stick for up and down", Move, stickFly, nullptr, "Speed", 8, 2, 40, "%.0f"},
        {MO, "Stick Walk", "Walk with the left stick", Move, stickWalk, nullptr, "Speed", 5, 1, 20, "%.0f"},
        {MO, "Speed Boost", "Your pushes throw you faster", Speed, speedBoost, speedBoostOff, "Times", 1.5f, 1, 4},
        {MO, "Jump Button", "A jumps while you are on the ground", Ray, jumpButton, nullptr, "Power", 6, 2, 20, "%.0f"},
        {MO, "Dash", "X dashes where you look", Move, dash, nullptr, "Speed", 15, 5, 40, "%.0f"},
        {MO, "Brakes", "Press the left stick in to stop", Move, brakes},
        {MO, "Climb Anywhere", "Grip next to anything to hold on to it", Ray, climb, [] { climbing = {}; }},
        {MO, "Pull The Air", "Grip and pull yourself through the air", Move, pullAir, [] { pulling = {}; }, "Strength", 1.5f, 0.5f, 5},
        {MO, "Grapple Hook", "Right trigger pulls you where you point", Touch, grapple, grappleOff, "Speed", 15, 5, 40, "%.0f"},
        {MO, "Web Swing", "Triggers shoot a web to swing on", Touch, swing, swingOff, "Pull", 15, 0, 40, "%.0f"},
        {MO, "Platforms", "Grip to make a step under your hand", Touch, platforms, platformsOff},
        {MO, "Ice Path", "Hold grip to leave a path under your hand", Touch, icePath, clearThings},
        {MO, "Noclip", "Hold the left trigger to go through walls", Body, noclip, noclipOff},

        {AI, "Air Jump", "A jumps, even in the air", Move, airJump, nullptr, "Power", 6, 2, 20, "%.0f"},
        {AI, "Jetpack", "Triggers push you up", Move, jetpack, nullptr, "Power", 15, 6, 40, "%.0f"},
        {AI, "Iron Hands", "Grips push you where each hand points", Move, ironHands, nullptr, "Power", 15, 5, 40, "%.0f"},
        {AI, "Up And Down", "Right trigger goes up, left goes down", Move, updown, nullptr, "Speed", 8, 2, 30, "%.0f"},
        {AI, "Hover", "Float where you are", Move, hover},
        {AI, "Glider", "Spread your arms while falling to glide", Move, glider, nullptr, "Speed", 8, 2, 25, "%.0f"},
        {AI, "Slingshot", "Grip both, pull back, let go", Touch, slingshot, nullptr, "Power", 20, 5, 50, "%.0f"},
        {AI, "Slow Fall", "Never fall faster than this", Move, slowFall, nullptr, "Speed", 3, 1, 15, "%.0f"},
        {AI, "Soft Landing", "Slows you down just before you land", Ray, softLanding},
        {AI, "Bouncy", "Bounce when you land", Ray, bouncy, [] { falling = 0; }, "Bounce", 0.8f, 0.3f, 1.2f},

        {GR, "Low Gravity", "Like on the moon", Move, gravityMod<30>},
        {GR, "Zero Gravity", "Nothing pulls you down", Move, gravityMod<0>},
        {GR, "High Gravity", "Twice as heavy", Move, gravityMod<200>},
        {GR, "Upside Down Gravity", "Fall up", Move, gravityMod<-100>},
        {GR, "Custom Gravity", "Choose how much", Move, customGravity, nullptr, "Times", 0.5f, -2, 3},
        {GR, "Wall Walk", "Grip near a wall to stick to it", Ray, wallWalk, nullptr, "Pull", 15, 5, 40, "%.0f"},
        {GR, "Look Gravity", "Fall towards where you look", Move, headGravity, nullptr, "Pull", 9.8f, 2, 25},

        {TR, "Teleport Gun", "Grip right to aim, trigger to go", Teleport, teleportGun, teleportOff},
        {TR, "Blink", "B jumps forward through the air", Teleport, blink, nullptr, "Distance", 5, 1, 20, "%.0f m"},
        {TR, "Rewind", "Hold the right stick in to go back the way you came", Move, rewind, rewindOff},

        {PL, "Size", "Be bigger or smaller", Need::Size, size, sizeOff, "Size", 1, 0.3f, 3, "%.2f"},
        {PL, "Long Arms", "Your hands reach further", Arms, nothing, nullptr, "Times", 1.3f, 1, 3},
        {PL, "Quick Turn", "Press the left stick in to turn", Turn, quickTurn, nullptr, "Degrees", 180, 30, 180, "%.0f"},
        {PL, "Spin", "Round and round", Turn, spin, nullptr, "Speed", 180, -720, 720, "%.0f"},

        {VI, "Fullbright", "Lights up dark places", Need::Light, fullbright, lightOff, "Brightness", 1, 0.3f, 2},
        {VI, "Night Vision", "Green light everywhere", Need::Light, nightVision, lightOff},
        {VI, "Rainbow Light", "The light changes colour", Need::Light, rainbowLight, lightOff, "Speed", 0.2f, 0.05f, 1, "%.2f"},
        {VI, "No Fog", "See further", Fog, noFog, noFogOff},
        {VI, "No Shadows", "Helps your frame rate", Shadows, [](Frame&, float) { shadows.set(0); }, [] { shadows.back(); }},
        {VI, "Low Detail", "Simpler objects, better frame rate", Detail, [](Frame&, float) { detail.set(0.3f); }, [] { detail.back(); }},
        {VI, "Picture Sharpness", "Lower is faster, higher is sharper", Sharpness, sharpness, sharpnessOff, "Sharpness", 1, 0.5f, 1.6f, "%.2f"},
        {VI, "Game Volume", "How loud the game is for you", Volume, [](Frame&, float v) { volume.set(v); }, [] { volume.back(); }, "Volume", 0.5f, 0, 1, "%.2f"},

        {FU, "Draw", "Triggers draw in the air", Touch, draw, clearThings, "Size", 0.04f, 0.02f, 0.2f, "%.2f"},
        {FU, "Ball Gun", "Right trigger shoots bouncy balls", Touch, ballGun, clearThings, "Speed", 12, 3, 40, "%.0f"},
        {FU, "Hand Trails", "Purple dots follow your hands", Touch, handTrails, clearThings},
        {FU, "Orbit", "Balls circle around you", Touch, orbit, orbitOff, "Balls", 6, 1, 16, "%.0f"},
        {FU, "Halo", "A golden ring over your head", Touch, halo, haloOff},
    };
    auto button = [&m](char const* c, char const* name, char const* hint, Need n, void (*press)(Frame&)) {
        Mod b{c, name, hint, n};
        b.press = press;
        m.push_back(b);
    };
    button(TR, "Save Place 1", "Remembers where you are", None, savePlace<0>);
    button(TR, "Go To Place 1", "Back to where you saved", Teleport, goPlace<0>);
    button(TR, "Save Place 2", "Remembers where you are", None, savePlace<1>);
    button(TR, "Go To Place 2", "Back to where you saved", Teleport, goPlace<1>);
    button(TR, "Save Place 3", "Remembers where you are", None, savePlace<2>);
    button(TR, "Go To Place 3", "Back to where you saved", Teleport, goPlace<2>);
    button(FU, "Clear Everything", "Removes what you drew or shot", None, clearButton);
    for (auto& x : m) x.standard = x.value;
    return m;
}

std::array<std::optional<Vec3>, 2> realHands;
}  // namespace

std::vector<Mod>& mods() {
    static std::vector<Mod> all = build();
    return all;
}
Mod* findMod(std::string const& name) {
    for (auto& m : mods()) if (name == m.name) return &m;
    return nullptr;
}
int enabledMods() {
    return static_cast<int>(std::count_if(mods().begin(), mods().end(), [](Mod const& m) { return m.on; }));
}

void reachOut(Vec3 head) {
    static Mod* arms = findMod("Long Arms");
    if (!arms->running) return;
    for (bool l : {true, false}) {
        realHands[l] = game::trackedHand(l);
        if (realHands[l]) game::setTrackedHand(l, head + (*realHands[l] - head) * arms->value);
    }
}
void reachBack() {
    for (bool l : {true, false}) {
        if (realHands[l]) game::setTrackedHand(l, *realHands[l]);
        realHands[l].reset();
    }
}

void runMods(Frame& f) {
    // First put things back, so that switching from one light to another doesn't undo the new one
    for (auto& m : mods()) {
        if (!m.running || (m.on && game::has(m.need))) continue;
        if (m.off) m.off();
        m.running = false;
    }
    Vec3 before = f.velocity;
    for (auto& m : mods()) {
        if (!m.on || !m.tick || !game::has(m.need)) continue;
        m.running = true;
        m.tick(f, m.value);
    }
    moveThings(f);
    Vec3 change = f.velocity - before;
    if (dot(change, change) > 0) game::setVelocity(f.velocity);
}

void stopMods() {
    for (auto& m : mods()) {
        if (m.running && m.off) m.off();
        m.running = false;
    }
    clearThings();
}
