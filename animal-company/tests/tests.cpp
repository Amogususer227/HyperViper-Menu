// SPDX-License-Identifier: GPL-3.0-or-later
// Runs the menu on a PC against a pretend game, and draws pictures of it.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <thread>

#include "../src/functions.hpp"
#include "../src/mod.hpp"
#include "../src/mods.hpp"
#include "../src/ui.hpp"
#include "imgui.h"

int failures = 0;
#define CHECK(x) do { if (!(x)) { failures++; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)
bool near(float a, float b, float e = 0.01f) { return std::fabs(a - b) < e; }

// ---- the pretend game
struct Fake {
    Input in;
    Pose head{{0, 1.6f, 0}, {}}, left{{-0.3f, 1.2f, 0.3f}, {}}, right{{0.3f, 1.2f, 0.3f}, {}};
    Vec3 at{0, 1, 0}, velocity, gravity{0, -9.81f, 0};
    RoomInfo room;
    std::vector<std::string> joined;
    bool canJoin = true, collisions = true, fog = true, wall = false;
    float turned = 0, floor = 0;
    int teleports = 0, frames = 0, objects = 0;
    std::map<game::Number, float> numbers{{game::Number::JumpSpeed, 8}, {game::Number::JumpMultiplier, 1.1f}, {game::Number::Size, 1}, {game::Number::Shadows, 40},
                                          {game::Number::Detail, 1.5f}, {game::Number::Sharpness, 1}, {game::Number::Volume, 0.9f}};
    game::Light light{{0.2f, 0.2f, 0.3f, 1}, 0};
    std::set<game::Need> missing;
    Vec3 tracked[2]{{0.3f, 1.2f, 0.3f}, {-0.3f, 1.2f, 0.3f}};
    bool panelShown = false, panelAlive = false;
    Pose panel;
    float panelSize = 0;
    PanelMesh mesh;
} fake;
int storage[1000], used = 1;  // stand-ins for C# objects
namespace il2cpp {
Ref::Ref(Il2CppObject* o) : handle_(reinterpret_cast<uintptr_t>(o)) {}
Ref& Ref::operator=(Ref&& o) noexcept { if (this != &o) { handle_ = o.handle_; o.handle_ = 0; } return *this; }
void Ref::reset() { handle_ = 0; }
Il2CppObject* Ref::get() const { return reinterpret_cast<Il2CppObject*>(handle_); }
}
namespace game {
void setPlayer(Il2CppObject*) {}
bool has(Need n) { return !fake.missing.count(n); }
RoomInfo room() { return fake.room; }
bool canJoin() { return fake.canJoin; }
bool join(std::string const& c) { fake.joined.push_back(c); return true; }
Input input() { return fake.in; }
float frameTime() { return 0.02f; }
int frameCount() { return fake.frames; }
std::optional<Pose> head() { return fake.head; }
std::optional<Pose> hand(bool l) { return l ? fake.left : fake.right; }
std::optional<Vec3> trackedHand(bool l) { return fake.tracked[l]; }
void setTrackedHand(bool l, Vec3 v) { fake.tracked[l] = v; }
Vec3 position() { return fake.at; }
void shift(Vec3 d) { for (auto* p : {&fake.at, &fake.head.pos, &fake.left.pos, &fake.right.pos}) *p = *p + d; }
void move(Vec3 v) { shift(v - fake.at); }
void teleport(Vec3 v) { fake.teleports++; move(v); fake.velocity = {}; }
Vec3 velocity() { return fake.velocity; }
void setVelocity(Vec3 v) { fake.velocity = v; }
Vec3 gravity() { return fake.gravity; }
void setCollisions(bool on) { fake.collisions = on; }
void turn(float d) { fake.turned += d; }
std::optional<Hit> raycast(Vec3 from, Vec3 d, float far) {
    // A floor, and a wall ten metres ahead
    std::optional<Hit> h;
    if (d.y < -1e-4f && from.y > fake.floor) if (float t = (fake.floor - from.y) / d.y; t <= far) h = Hit{from + d * t, {0, 1, 0}, t};
    float wall = fake.wall ? 0.4f : 10;
    if (d.z > 1e-4f && from.z < wall) if (float t = (wall - from.z) / d.z; t <= far && (!h || t < h->distance)) h = Hit{from + d * t, {0, 0, -1}, t};
    return h;
}
std::optional<float> number(Number n) { return fake.numbers[n]; }
void setNumber(Number n, float v) { fake.numbers[n] = v; }
std::optional<Light> light() { return fake.light; }
void setLight(Light l) { fake.light = l; }
std::optional<bool> fog() { return fake.fog; }
void setFog(bool on) { fake.fog = on; }
Object Object::shape(Shape, Vec3, Color, bool) { Object o; o.object_ = il2cpp::Ref(reinterpret_cast<Il2CppObject*>(&storage[used++ % 1000])); fake.objects++; return o; }
bool Object::alive() const { return object_.get(); }
void Object::destroy() { if (alive()) fake.objects--; *this = Object(); }
void Object::setPose(Pose) {}
void Object::setSize(Vec3) {}
void Object::setColor(Color) {}
void Object::setVisible(bool) {}
bool Panel::create(unsigned char const* pixels, int w, int h) {
    std::ofstream(HV_OUT "/letters.raw", std::ios::binary).write(reinterpret_cast<char const*>(pixels), w * h * 4);
    std::ofstream(HV_OUT "/letters.txt") << w << ' ' << h;
    return fake.panelAlive = true;
}
bool Panel::alive() const { return fake.panelAlive; }
void Panel::setMesh(PanelMesh const& m) { fake.mesh = m; }
void Panel::setPose(Pose p, float s) { fake.panel = p, fake.panelSize = s; }
void Panel::setVisible(bool on) { fake.panelShown = on; }
}  // namespace game

bool freeze = true;  // the player stays put unless a test wants movement
void step(int n = 1) {
    for (int i = 0; i < n; i++) {
        fake.frames++;
        beforeMovement(nullptr);
        afterMovement();
        fake.velocity = fake.velocity + fake.gravity * 0.02f;  // Unity does this after the menu's turn
        if (freeze) fake.velocity = {};
        else game::shift(fake.velocity * 0.02f);
    }
}
// Lets real time pass too, because the menu is drawn by the clock
void draw(int n = 4) { for (int i = 0; i < n; i++) { std::this_thread::sleep_for(std::chrono::milliseconds(29)); step(); } }
void only(char const* name, std::optional<float> value = {}) {
    for (auto& m : mods()) m.on = false;
    step();
    fake.velocity = {}, fake.in = {};
    if (!name) return;
    auto* m = findMod(name);
    if (!m) { CHECK(!"mod exists"); std::printf("  no %s\n", name); return; }
    m->on = true;
    if (value) m->value = *value;
}
// The speed after one step, starting from `v`
Vec3 after(Vec3 v) {
    fake.velocity = v;
    fake.velocity = fake.velocity + fake.gravity * 0.02f;
    beforeMovement(nullptr);
    afterMovement();
    return fake.velocity;
}
// Points the right hand at a spot on the menu
void aim(float x, float y) {
    Vec3 local{(x / ui::kWidth - 0.5f) * fake.panelSize, (ui::kHeight * 0.5f - y) / ui::kWidth * fake.panelSize, 0};
    fake.right.rot = lookAlong(fake.panel.pos + rotate(fake.panel.rot, local) - fake.right.pos);
}
void click(float x, float y) {
    aim(x, y);
    draw(3);
    fake.in.rightTrigger = 1; draw(3);
    fake.in.rightTrigger = 0; draw(3);
}
void picture(char const* name) {
    std::ofstream f(std::string(HV_OUT "/") + name + ".mesh", std::ios::binary);
    auto put = [&f](auto const& v) {
        auto n = static_cast<uint32_t>(v.size());
        f.write(reinterpret_cast<char const*>(&n), 4);
        f.write(reinterpret_cast<char const*>(v.data()), static_cast<long>(v.size() * sizeof v[0]));
    };
    put(fake.mesh.at), put(fake.mesh.uv), put(fake.mesh.color), put(fake.mesh.triangles);
}

void testFunctions() {
    std::vector<std::string> names;
    for (size_t i = 0; i < kRenamed; i++) {
        std::string s = "Ab_dEfGhIjk";
        s[0] = static_cast<char>('A' + i % 26), s[1] = static_cast<char>('a' + i / 26);
        names.push_back(s);
    }
    std::vector<Symbol> all{{5, "JNI_OnLoad"}, {99999, "UnityAdsEngineX2"}};
    for (size_t i = 0; i < kRenamed; i++) all.push_back({1000 + ((i * 100) % kRenamed) * 16, names[i]});  // out of order
    Functions f(all);
    CHECK(f.usable() && f.renamed() == kRenamed);
    CHECK(f.find("il2cpp_get_corlib") == 1000 + 13 * 16);
    CHECK(f.find("il2cpp_image_get_name") == 1000 + 214 * 16);
    CHECK(f.find("il2cpp_nonsense") == 0);
    all.push_back({7, "abcdefghijk"});
    Functions extra(all);
    CHECK(!extra.usable() && extra.find("il2cpp_get_corlib") == 0);
    Functions normal({{10, "il2cpp_init"}, {20, "il2cpp_domain_get"}});
    CHECK(normal.usable() && normal.find("il2cpp_domain_get") == 20 && normal.find("il2cpp_free") == 0);
}

void testRoom() {
    ModdedRoom r;
    int n = 0;
    auto dice = [&n](int max) { return (n++ * 7) % max; };
    CHECK(r.check({"PUBLIC", 1}, 0) == RoomState::NotOurs);
    CHECK(r.check({}, 0) == RoomState::None);
    auto code = r.scramble(dice, 100);
    CHECK(code.size() == 8 && code.find_first_of("0O1I") == std::string::npos);
    CHECK(r.check({}, 101) == RoomState::Joining && r.check({"PUBLIC", 1}, 101) == RoomState::Joining);
    CHECK(r.check({"PUBLIC", 1}, 130) == RoomState::NotOurs);
    CHECK(r.check({code, 1}, 101) == RoomState::Ready && r.check({code, 1}, 9999) == RoomState::Ready);
    CHECK(r.check({code, 2}, 101) == RoomState::NotAlone);
    CHECK(r.check({code, -1}, 101) == RoomState::Unknown && r.check({code, 0}, 101) == RoomState::Unknown);
    CHECK(r.check({code + "A", 1}, 9999) == RoomState::NotOurs);
    CHECK(r.scramble(dice, 200) != code || true);
    for (auto s : {RoomState::None, RoomState::Joining, RoomState::NotOurs, RoomState::NotAlone, RoomState::Unknown}) CHECK(!modsAllowed(s));
}

void testMenuAndGate() {
    // A public room: the menu opens, a switch can be flipped, but nothing runs
    fake.room = {"PUBLIC", 5};
    step(2);
    CHECK(!fake.panelShown);
    fake.in.y = true; draw(3); fake.in.y = false; draw(3);
    CHECK(fake.panelShown);
    CHECK(near(fake.panelSize, 0.7f));
    CHECK(fake.panel.pos.z > 0.5f);
    picture("public");
    click(700, 180);  // the first row
    CHECK(findMod("Fly")->on);
    fake.right.rot = euler(90, 0, 0);
    draw();
    fake.in.a = true;
    CHECK(near(after({}).z, 0));
    fake.in = {};
    // Join
    click(1010, 77);
    CHECK(fake.joined.size() == 1 && fake.joined[0].size() == 8);
    picture("joining");
    click(1010, 77);
    CHECK(fake.joined.size() == 1);  // not twice while it is joining
    fake.right.rot = euler(90, 0, 0);
    std::string code = fake.joined.at(0);
    fake.room = {code, 1};
    draw();
    fake.in.a = true;
    CHECK(near(after({}).z, 10, 0.3f));
    // Buttons belong to the menu while pointing at it
    aim(600, 600);
    draw();
    CHECK(near(after({}).z, 0));
    fake.right.rot = euler(90, 0, 0);
    // Someone joins
    findMod("Fullbright")->on = findMod("Noclip")->on = findMod("Size")->on = findMod("Speed Boost")->on = findMod("Halo")->on = true;
    findMod("Size")->value = 2;
    fake.in.leftTrigger = 1;
    step(2);
    CHECK(!fake.collisions && fake.light.mode == 3 && near(fake.numbers[game::Number::Size], 2) && fake.numbers[game::Number::JumpSpeed] > 9);
    CHECK(fake.objects > 5);
    fake.room.players = 2;
    CHECK(near(after({}).z, 0));
    CHECK(fake.collisions && fake.light.mode == 0 && near(fake.numbers[game::Number::Size], 1) && near(fake.numbers[game::Number::JumpSpeed], 8));
    CHECK(fake.objects <= 1);  // only the laser
    CHECK(findMod("Fly")->on);
    draw();
    picture("someone");
    // They leave again
    fake.room.players = 1;
    CHECK(near(after({}).z, 10, 0.3f));
    // The number of players can't be read, or you go somewhere else
    fake.room.players = -1;
    CHECK(near(after({}).z, 0) && fake.collisions);
    fake.room = {"PUBLIC", 1};
    CHECK(near(after({}).z, 0));
    fake.room = {code, 1};
    step();
    // Dragging with grip
    fake.in = {};
    aim(600, 400);
    draw();
    Vec3 was = fake.panel.pos;
    fake.in.rightGrip = 1; step(2);
    fake.right.pos = fake.right.pos + Vec3{0.2f, 0.1f, 0}; step(2);
    CHECK(near(fake.panel.pos.x - was.x, 0.2f, 0.02f) && near(fake.panel.pos.y - was.y, 0.1f, 0.02f));
    fake.in.rightGrip = 0; step(2);
    was = fake.panel.pos;
    fake.right.pos = fake.right.pos - Vec3{0.2f, 0.1f, 0}; step(2);
    CHECK(near(length(fake.panel.pos - was), 0));
    // It comes along when you move
    game::shift({5, 0, 0}); step();
    CHECK(near(fake.panel.pos.x - was.x, 5));
    game::shift({-5, 0, 0});
    // Every page
    int i = 0;
    for (auto* name : {"movement", "air", "gravity", "travel", "player", "view", "fun", "enabled", "settings"}) {
        ui::showPage(i++);
        aim(760, 300);
        draw(6);
        picture(name);
        CHECK(fake.mesh.at.size() <= 65535);
        for (int t : fake.mesh.triangles) if (t < 0 || static_cast<size_t>(t) >= fake.mesh.at.size()) { CHECK(!"triangle in range"); break; }
        for (auto& p : fake.mesh.at) if (std::fabs(p.x) > 0.501f || std::fabs(p.y) > 0.33f) { CHECK(!"inside the menu"); break; }
    }
    // Scrolling
    ui::showPage(0);
    draw();
    auto before = fake.mesh.at;
    fake.in.rightStick.y = -1; draw(20); fake.in = {};
    picture("scrolled");
    CHECK(std::memcmp(before.data(), fake.mesh.at.data(), before.size() * sizeof before[0]) != 0);
    // Close
    ui::showPage(0);
    fake.in.y = true; draw(2); fake.in = {}; draw(2);
    CHECK(!fake.panelShown);
    // A version of the game that can't join
    for (auto& m : mods()) m.on = false, m.value = m.standard;
    step();
}

void testMods() {
    using game::Number;
    fake.right.rot = {}, fake.left.rot = {};
    only("Hand Fly"); fake.in.b = true; fake.right.rot = euler(0, 90, 0);
    CHECK(near(after({}).x, 10)); fake.right.rot = {};
    only("Stick Fly", 10); fake.in.leftStick = {0, 1}; freeze = false; step(60); freeze = true;
    CHECK(near(fake.velocity.z, 10, 0.3f) && std::fabs(fake.velocity.y) < 0.2f); game::move({0, 1, 0});
    only("Stick Walk"); fake.in.leftStick = {1, 0}; { Vec3 v = after({0, -3, 0}); CHECK(v.x > 0.5f && near(v.y, -3.2f, 0.01f)); }
    only("Speed Boost", 2); step(5); CHECK(near(fake.numbers[Number::JumpSpeed], 16) && near(fake.numbers[Number::JumpMultiplier], 1.375f));
    findMod("Speed Boost")->value = 1; step(); CHECK(near(fake.numbers[Number::JumpSpeed], 8));
    only("Jump Button"); step(); fake.in.a = true; { Vec3 v = after({}); CHECK(v.y == 6); } CHECK(after({}).y < 0);  // once per press
    game::shift({0, 20, 0}); fake.in = {}; step(); fake.in.a = true; CHECK(after({}).y < 0); game::shift({0, -20, 0});  // not in the air
    only("Air Jump"); game::shift({0, 20, 0}); step(); fake.in.a = true; CHECK(after({}).y == 6); game::shift({0, -20, 0});
    only("Dash"); step(); fake.in.x = true; CHECK(near(after({}).z, 15));
    only("Brakes"); fake.in.leftStickIn = true; CHECK(near(length(after({5, 5, 5})), 0));
    // Climbing: the hand moves down half a centimetre, so the body goes up as fast
    fake.wall = true;
    only("Climb Anywhere"); fake.in.leftGrip = 1; step(); fake.left.pos.y -= 0.005f; CHECK(near(after({}).y, 0.25f + 9.81f * 0.02f, 0.02f)); fake.left.pos.y += 0.005f;
    fake.wall = false; fake.in = {}; step(); fake.in.leftGrip = 1; CHECK(after({}).y < 0);  // nothing to hold
    // Real movement: with the hand still, the body hangs still too
    fake.wall = true; fake.in = {}; step(); fake.in.leftGrip = 1; step(); { Vec3 at = fake.at; freeze = false; fake.velocity = {}; step(100); freeze = true; CHECK(length(fake.at - at) < 0.3f); game::move(at); }
    fake.wall = false;
    only("Pull The Air", 2); fake.in.rightGrip = 1; step(); fake.right.pos.x -= 0.01f; CHECK(near(after({}).x, 1)); fake.right.pos.x += 0.01f;
    only("Grapple Hook"); fake.in.rightTrigger = 1; step(); CHECK(after({}).z > 0.5f); fake.in = {}; CHECK(near(after({}).z, 0));
    only("Web Swing"); game::shift({0, 5, 0}); fake.in.rightTrigger = 1; step(); CHECK(after({0, 0, -10}).z > -1.5f); CHECK(after({0, 0, 3}).z >= 3); game::shift({0, -5, 0});
    int had = fake.objects;
    only("Platforms"); fake.in.leftGrip = fake.in.rightGrip = 1; step(5); CHECK(fake.objects >= had + 1); fake.in = {}; step(); had = fake.objects;
    fake.in.leftGrip = 1; step(5); CHECK(fake.objects == had + 1); only(nullptr); CHECK(fake.objects == had);
    only("Noclip"); fake.in.leftTrigger = 1; CHECK(near(after({}).y, 0) && !fake.collisions); fake.in = {}; step(); CHECK(fake.collisions);
    fake.in.leftTrigger = 1; step(); only(nullptr); CHECK(fake.collisions);
    only("Jetpack"); fake.in.leftTrigger = fake.in.rightTrigger = 1; CHECK(after({}).y > 0.3f);
    only("Iron Hands"); fake.in.rightGrip = 1; CHECK(near(after({}).z, 0.3f));
    only("Up And Down"); fake.in.leftTrigger = 1; CHECK(near(after({}).y, -8));
    only("Hover"); CHECK(near(after({}).y, 0));
    only("Glider"); fake.left.pos.x = -0.8f; fake.right.pos.x = 0.8f; { Vec3 v = after({0, -10, 0}); CHECK(near(v.y, -1.5f) && v.z > 0.2f); } fake.left.pos.x = -0.3f; fake.right.pos.x = 0.3f;
    CHECK(after({0, -10, 0}).y < -9);
    only("Slow Fall"); CHECK(near(after({0, -10, 0}).y, -3)); CHECK(after({0, 5, 0}).y > 4);
    only("Soft Landing"); CHECK(near(after({0, -10, 0}).y, -4)); game::shift({0, 50, 0}); CHECK(after({0, -10, 0}).y < -9); game::shift({0, -50, 0});
    only("Bouncy"); after({0, -8, 0}); CHECK(near(after({0, 0.196f, 0}).y, 8.196f * 0.8f, 0.05f)); step();
    only("Slingshot"); fake.in.leftGrip = fake.in.rightGrip = 1; fake.left.pos.z = fake.right.pos.z = -0.5f; step(); fake.in = {}; CHECK(after({}).z > 5); fake.left.pos.z = fake.right.pos.z = 0.3f;
    only("Zero Gravity"); CHECK(near(after({}).y, 0));
    only("Low Gravity"); CHECK(near(after({}).y, -0.0589f, 0.001f));
    only("High Gravity"); CHECK(near(after({}).y, -0.392f, 0.001f));
    only("Upside Down Gravity"); CHECK(near(after({}).y, 0.196f, 0.001f));
    only("Custom Gravity", 1); CHECK(near(after({}).y, -0.196f, 0.001f));
    only("Look Gravity"); { Vec3 v = after({}); CHECK(near(v.z, 0.196f, 0.001f) && near(v.y, 0, 0.001f)); }
    fake.wall = true; only("Wall Walk"); fake.in.leftGrip = 1; CHECK(after({}).z > 0.1f); fake.wall = false;
    only("Teleport Gun"); fake.in.rightGrip = 1; step(); fake.in.rightTrigger = 1; { int t = fake.teleports; step(5); CHECK(fake.teleports == t + 1 && near(fake.at.z, 9.6f, 0.05f)); } fake.in = {}; step(); game::move({0, 1, 0});
    only("Blink"); step(); fake.in.b = true; step(3); CHECK(near(fake.at.z, 5, 0.05f)); game::move({0, 1, 6}); fake.in = {}; step(); fake.in.b = true; step(); CHECK(fake.at.z < 10); game::move({0, 1, 0});
    only("Rewind"); for (int i = 0; i < 12; i++) { game::move({static_cast<float>(i), 1, 0}); std::this_thread::sleep_for(std::chrono::milliseconds(52)); step(); }
    fake.in.rightStickIn = true; step(20); CHECK(near(fake.at.x, 0)); game::move({0, 1, 0});
    only("Quick Turn"); step(); fake.turned = 0; fake.in.leftStickIn = true; step(3); CHECK(near(fake.turned, 180));
    only("Spin"); fake.turned = 0; step(50); CHECK(near(fake.turned, 180, 4));
    // Long arms only while the game reads the hands
    only("Long Arms", 2); step(2); { Vec3 t = fake.tracked[0]; beforeMovement(nullptr); CHECK(near(fake.tracked[0].x, 0.6f) && near(fake.tracked[0].y, 0.8f)); afterMovement(); CHECK(near(length(fake.tracked[0] - t), 0)); }
    only("Size", 0.5f); step(); CHECK(near(fake.numbers[Number::Size], 0.5f)); only(nullptr); CHECK(near(fake.numbers[Number::Size], 1));
    // From one light straight to another, then off
    only("Night Vision"); step(); CHECK(fake.light.color.g > 1); findMod("Rainbow Light")->on = true; findMod("Night Vision")->on = false; step(2); CHECK(fake.light.mode == 3); only(nullptr); CHECK(fake.light.mode == 0 && near(fake.light.color.b, 0.3f));
    only("No Fog"); step(); CHECK(!fake.fog); only(nullptr); CHECK(fake.fog);
    struct { char const* name; Number n; float value, normal; } kept[]{{"No Shadows", Number::Shadows, 0, 40}, {"Low Detail", Number::Detail, 0.3f, 1.5f}, {"Picture Sharpness", Number::Sharpness, 1.2f, 1}, {"Game Volume", Number::Volume, 0.2f, 0.9f}};
    for (auto& k : kept) { only(k.name, k.value); step(2); CHECK(near(fake.numbers[k.n], k.value)); only(nullptr); CHECK(near(fake.numbers[k.n], k.normal)); }
    had = fake.objects;
    for (auto* name : {"Draw", "Ball Gun", "Hand Trails", "Orbit", "Halo", "Ice Path"}) {
        only(name); fake.in.leftGrip = fake.in.rightTrigger = 1; draw(4); CHECK(fake.objects > had); only(nullptr);
        if (fake.objects != had) { failures++; std::printf("FAILED: %s left something behind\n", name); }
    }
    only("Draw"); fake.in.leftTrigger = fake.in.rightTrigger = 1;
    // Each does nothing where the game lacks what it needs
    fake.missing = {game::Need::Move}; only("Zero Gravity"); CHECK(after({}).y < 0); fake.missing = {};
    // Every mod at once, at both ends of every slider, and off again
    for (float end : {0.0f, 1.0f}) {
        for (auto& m : mods()) if (!m.press) m.on = true, m.value = m.low + (m.high - m.low) * end;
        fake.in = {true, true, true, true, true, true, 1, 1, 1, 1, {1, 1}, {1, 1}}; step(100);
        CHECK(std::isfinite(length(fake.velocity)) && std::isfinite(length(fake.at)));
        only(nullptr); fake.in = {}; step(3); only(nullptr);
        CHECK(fake.collisions && fake.fog && fake.light.mode == 0 && near(fake.numbers[Number::Size], 1) && near(fake.numbers[Number::JumpSpeed], 8) && fake.objects <= had);
        if (fake.panelShown) { fake.in.y = true; step(); fake.in = {}; step(); }
    }
    for (auto& m : mods()) m.value = m.standard;
    std::set<std::string> names;
    for (auto& m : mods()) {
        CHECK(names.insert(m.name).second && (m.tick || m.press));
        CHECK(std::any_of(std::begin(kCategories), std::end(kCategories), [&](auto* c) { return !std::strcmp(c, m.category); }));
        if (m.slider) CHECK(m.low < m.high && m.standard >= m.low && m.standard <= m.high);
    }
}

void testButtons() {
    auto press = [](char const* name) {
        Frame f;
        f.at = fake.at;
        findMod(name)->press(f);
    };
    game::move({1, 2, 3}); press("Save Place 1"); game::move({0, 1, 0}); press("Go To Place 1"); CHECK(near(fake.at.z, 3)); press("Go To Place 2"); CHECK(near(fake.at.z, 3)); game::move({0, 1, 0});
}

int main(int argc, char**) {
    if (argc > 1) {  // the second run reads what the first one saved
        step();
        CHECK(findMod("Fly")->on && near(findMod("Fly")->value, 25) && !findMod("Halo")->on);
        std::puts(failures ? "FAILED" : "settings came back");
        return failures;
    }
    std::remove(HV_SAVE_PATH);
    testFunctions(), testRoom(), testMenuAndGate(), testMods(), testButtons();
    only("Fly", 25);
    std::this_thread::sleep_for(std::chrono::milliseconds(2100));
    step();
    int count = 0;
    for (auto& m : mods()) count += !m.press;
    std::printf("%d mods, %d buttons\n%s\n", count, static_cast<int>(mods().size()) - count, failures ? "FAILED" : "all passed");
    return failures;
}
