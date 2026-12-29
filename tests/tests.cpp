// SPDX-License-Identifier: GPL-3.0-or-later
// Runs the real menu and mods against a simulated game, on a PC. See README.md.
#include <cstdio>
#include <fstream>
#include <functional>
#include <set>

#include "game.hpp"
#include "menu_state.hpp"
#include "mod.hpp"
#include "mods.hpp"

static int failures = 0;
#define CHECK(x) ((x) ? void() : (failures++, void(std::printf("FAILED line %d: %s\n", __LINE__, #x))))

// ---- Simulated game ----
struct Il2CppObject { bool alive = true, visible = true, isText = false; Pose pose; Vec3 size; Color color; std::string text; };
static std::set<Il2CppObject*> live;
namespace il2cpp {
Ref::Ref(Il2CppObject* o) : handle_(reinterpret_cast<uintptr_t>(o)) {}
Ref& Ref::operator=(Ref&& o) noexcept { if (this != &o) { handle_ = o.handle_; o.handle_ = 0; } return *this; }
void Ref::reset() { handle_ = 0; }
Il2CppObject* Ref::get() const { return reinterpret_cast<Il2CppObject*>(handle_); }
}  // namespace il2cpp

namespace sim {
LobbyInfo lobby{true, true, "forest;DEFAULT;Infection;;"};
game::Input in{};
Pose head{{0, 2, 0}, {}}, left{{-0.3f, 1.7f, 0.4f}, {}}, right{{5, 5, 5}, {}};
Vec3 vel, pos{0, 1, 0};
float tunes[4]{6.5f, 1.1f, 0.00425f, 0.03f}, arm = 1, timeScale = 1, volume = 1, view = 500, quality[3]{1, 0, 4};
bool touching = false, frozen = false, bright = false, fog = false, weather = false;
Vec3 hands[2]{{0.3f, 1.7f, 0.4f}, {-0.3f, 1.7f, 0.4f}};
float rate = 90;
std::vector<float> rates{72, 80, 90, 120};
int clicks = 0, leaves = 0, changes = 0;
std::set<game::Need> missing;
size_t peak = 0;
}  // namespace sim

namespace game {
bool has(Need n) { return !sim::missing.contains(n); }
LobbyInfo lobbyInfo() { return sim::lobby; }
std::optional<Input> input() { return sim::in; }
std::optional<Pose> hand(bool l) { return l ? sim::left : sim::right; }
std::optional<Pose> head() { return sim::head; }
Vec3 velocity() { return sim::vel; }
void setVelocity(Vec3 v) { sim::vel = v; sim::changes++; }
Vec3 position() { return sim::pos; }
void setPosition(Vec3 p) { sim::pos = p; sim::changes++; }
void turn(float) { sim::changes++; }
bool touching(bool) { return sim::touching; }
float tune(Tune t) { return sim::tunes[int(t)]; }
void setTune(Tune t, float v) { sim::tunes[int(t)] = v; sim::changes++; }
void setFrozen(bool on) { sim::frozen = on; sim::changes++; }
void setArmLength(float m) { sim::arm = m; sim::changes++; }
std::optional<Vec3> raycast(Vec3 from, Vec3 d, float) { return from + d * 10; }
void vibrate(bool, float, float) {}
void leaveLobby() { sim::leaves++; }
void setTimeScale(float s) { sim::timeScale = s; sim::changes++; }
void setTimeOfDay(int) { sim::changes++; }
void stepTimeOfDay(int) { sim::changes++; }
void resetTimeOfDay() { sim::changes++; }
void setRain(bool) { sim::weather = true; sim::changes++; }
void resetWeather() { sim::weather = false; }
void setFog(Color, float, float, float) { sim::fog = true; sim::changes++; }
void resetFog() { sim::fog = false; }
void setFullbright(bool on) { sim::bright = on; sim::changes++; }
float viewDistance() { return sim::view; }
void setViewDistance(float d) { sim::view = d; sim::changes++; }
float quality(Quality q) { return sim::quality[int(q)]; }
void setQuality(Quality q, float v) { sim::quality[int(q)] = v; sim::changes++; }
float displayRate() { return sim::rate; }
std::vector<float> displayRates() { return sim::rates; }
void setDisplayRate(float r) { if (std::find(sim::rates.begin(), sim::rates.end(), r) != sim::rates.end()) sim::rate = r; }
void setVolume(float v) { sim::volume = v; sim::changes++; }
void playClick(int, float) { sim::clicks++; }

std::optional<Vec3> controller(bool l) { return sim::hands[l]; }
void setController(bool l, Vec3 p) { sim::hands[l] = p; sim::changes++; }

static Il2CppObject* make() { auto* o = new Il2CppObject; live.insert(o); sim::peak = std::max(sim::peak, live.size()); return o; }
Object Object::shape(Shape, Vec3 size, Color c, bool) { Object o; auto* p = make(); p->size = size; p->color = c; o.object_ = il2cpp::Ref(p); return o; }
Object Object::text(Vec2 size, Color c, bool) { Object o = shape(Shape::Cube, {size.x, size.y, 0}, c, false); o.object_.get()->isText = true; return o; }
bool Object::alive() const { return object_.get() && object_.get()->alive; }
void Object::destroy() { if (alive()) { object_.get()->alive = false; live.erase(object_.get()); } object_.reset(); }
void Object::setPose(Pose p) { if (alive()) object_.get()->pose = p; }
void Object::setSize(Vec3 s) { if (alive() && !object_.get()->isText) object_.get()->size = s; }
void Object::setColor(Color c) { if (alive()) object_.get()->color = c; }
void Object::setVisible(bool on) { if (alive()) object_.get()->visible = on; }
void Object::setText(std::string const& s) { if (alive()) object_.get()->text = s; }
void Object::addPhysics(Vec3) {}
}  // namespace game

static double now = 1;
static void frames(int n) { for (int i = 0; i < n; i++) { now += 1 / 72.0; beforeMovement(now); modFrame(now); } }

static void touch(int button) {
    float scale = menu::kScales[size_t(menuSettings.size)];
    sim::in.y = true;
    sim::right = {{5, 5, 5}, {}};
    frames(16);
    sim::right.pos = (sim::left * Pose{menu::box(button).pos * scale, {}}).pos - menu::kFingertip;
    frames(2);
    sim::right = {{5, 5, 5}, {}};
    frames(1);
}
static std::string rowText(int button) {
    float scale = menu::kScales[size_t(menuSettings.size)];
    Vec3 at = (sim::left * Pose{menu::label(button).pos * scale, {}}).pos;
    for (auto* o : live) if (o->isText && o->visible && length(o->pose.pos - at) < 1e-4f) return o->text;
    return "";
}
static void dump(char const* file) {  // for tests/render.py
    std::ofstream out(file);
    Quat back = inverse(sim::left.rot);
    for (auto* o : live) {
        if (!o->visible || o->text.find('\n') != o->text.npos) continue;  // skips the enabled mods list
        Vec3 p = rotate(back, o->pose.pos - sim::left.pos);
        out << o->isText << '\t' << p.x << '\t' << p.y << '\t' << p.z << '\t' << o->size.x << '\t' << o->size.y << '\t'
            << o->size.z << '\t' << o->color.r << '\t' << o->color.g << '\t' << o->color.b << '\t' << o->text << '\n';
    }
}
static bool restored() {
    return sim::tunes[0] == 6.5f && sim::tunes[1] == 1.1f && sim::tunes[2] == 0.00425f && sim::tunes[3] == 0.03f &&
           sim::arm == 1 && sim::timeScale == 1 && sim::volume == 1 && sim::view == 500 && sim::quality[0] == 1 &&
           sim::quality[1] == 0 && sim::quality[2] == 4 && !sim::frozen && !sim::fog && !sim::weather && !sim::bright;
}

static void testLobby() {
    auto lobby = [](LobbyInfo i) { return classifyLobby(i); };
    std::string normal = "forest;DEFAULT;Infection;;";
    CHECK(lobby({}) == Lobby::Unknown);
    CHECK(lobby({false, {}, {}}) == Lobby::NotInRoom);
    CHECK(lobby({true, false, normal}) == Lobby::Public);
    CHECK(lobby({true, true, normal}) == Lobby::Private);
    CHECK(lobby({true, true, {}}) == Lobby::Private);
    CHECK(lobby({true, false, "forest;MODDED_DEFAULT;Infection;;"}) == Lobby::Modded);
    CHECK(lobby({true, false, "forest;DEFAULT;MODDED_Infection;;"}) == Lobby::Modded);
    // Marker in the wrong field, or an unexpected format, must not unlock anything
    CHECK(lobby({true, false, "forest;DEFAULT;Infection;MODDED_;"}) == Lobby::Public);
    CHECK(lobby({true, false, "MODDED_;DEFAULT;Infection;;"}) == Lobby::Public);
    CHECK(lobby({true, false, "MODDED_"}) == Lobby::Public);
    // Failed lookups stay locked
    CHECK(lobby({true, {}, normal}) == Lobby::Unknown);
    CHECK(lobby({true, false, {}}) == Lobby::Unknown);
    CHECK(!modsAllowed(Lobby::Unknown) && !modsAllowed(Lobby::Public) && modsAllowed(Lobby::NotInRoom));
    CHECK(lobby({true, true, "forest;DEFAULT;Casual;;"}) == Lobby::Private);
    CHECK(lobby({true, false, "forest;DEFAULT;Casual;;"}) == Lobby::Public);
}

static void testLayout() {
    CHECK(length(rotate(menu::kTextRot, {0, 0, -1}) - Vec3{1, 0, 0}) < 1e-5f);  // text faces out
    CHECK(length(rotate(menu::kTextRot, {0, 1, 0}) - Vec3{0, 0, 1}) < 1e-5f);   // and is upright
    CHECK(length(rotate(menu::kTextRot, {1, 0, 0}) - Vec3{0, -1, 0}) < 1e-5f);  // reading towards "next"
    for (int a = 0; a < menu::kButtonCount; a++)
        for (int b = 0; b < a; b++) {  // no two buttons overlap
            auto p = menu::box(a), q = menu::box(b);
            CHECK(std::fabs(p.pos.y - q.pos.y) >= (p.size.y + q.size.y) / 2 - 1e-5f ||
                  std::fabs(p.pos.z - q.pos.z) >= (p.size.z + q.size.z) / 2 - 1e-5f);
        }
    CHECK(length(forward(lookAlong({1, 2, 3})) - normalized({1, 2, 3})) < 1e-5f);
    CHECK(length(forward(lookAlong({-1, -0.5f, -3})) - normalized({-1, -0.5f, -3})) < 1e-5f);
}

// Opens every page of every category and presses every button.
static void testEveryMod() {
    auto& all = categories();
    size_t total = 0, dead = 0;
    sim::in.y = true;
    frames(2);
    std::set<std::string> names;
    for (size_t c = 0; c < all.size(); c++) {
        for (int p = 0; p < int(c) / menu::kRows; p++) touch(menu::kNext);
        CHECK(rowText(int(c) % menu::kRows) == all[c].name);
        touch(int(c) % menu::kRows);
        for (size_t m = 0; m < all[c].mods.size(); m++) {
            auto& mod = all[c].mods[m];
            total++;
            CHECK(names.insert(mod.name).second);
            if (m && m % menu::kRows == 0) touch(menu::kNext);
            int row = int(m) % menu::kRows;
            CHECK(rowText(row) == mod.label());
            if (all[c].alwaysAllowed) continue;
            std::string before = mod.label();
            sim::in = {};
            frames(2);  // menu closed, so only things made by mods are counted
            size_t objects = live.size();
            touch(row);
            if (mod.kind == Mod::Choice) { CHECK(mod.label() != before); continue; }
            if (mod.kind == Mod::Action) continue;
            CHECK(mod.enabled);
            // Use each control on its own, then all together, while moving, falling and landing
            game::Input const uses[]{
                {.leftGrab = true}, {.rightGrab = true}, {.leftGrab = true, .rightGrab = true}, {.x = true}, {.a = true}, {.b = true},
                {.leftTrigger = 1}, {.rightTrigger = 1}, {.rightGrab = true, .rightTrigger = 1},
                {.leftStick = {0.9f, 0.9f}}, {.rightStick = {0.9f, -0.9f}}};
            int changes = sim::changes;
            bool made = false;
            for (auto const& use : uses) {
                sim::vel = {6, -9, 4};
                sim::touching = false;
                sim::left.pos.y += 0.2f;
                sim::in = {};
                frames(6);
                sim::left.pos.y -= 0.2f;
                sim::touching = true;
                sim::in = use;
                frames(30);
                made = made || live.size() > objects;
            }
            // Helpers only change how another mod works, so they have no effect alone
            std::set<std::string> const helpers{"Use Triggers Instead", "Platforms Stay 5 Seconds", "Rainbow Platforms", "Rainbow Trails"};
            if (sim::changes == changes && !made && !mod.on) { dead++; std::printf("no effect: %s\n", mod.name.c_str()); }
            if (sim::changes == changes && !made && mod.on && restored() && !helpers.contains(mod.name)) { dead++; std::printf("no effect: %s\n", mod.name.c_str()); }
            sim::in = {};
            touch(row);
            CHECK(!mod.enabled && !mod.running);
        }
        for (int p = 0; p < menu::Navigator::pages(int(all[c].mods.size())); p++) if (rowText(menu::kBack) == "Return") break;
        touch(menu::kBack);
        // Going back returns to the page we came from; wrap round to the first
        while (rowText(0) != all[0].name) touch(menu::kNext);
    }
    CHECK(dead == 0);
    CHECK(restored());
    std::printf("%zu categories, %zu mods and settings\n", all.size(), total);
    CHECK(total >= 100);
}

static void enableAll() {
    for (auto& c : categories())
        for (auto& m : c.mods)
            if (!c.alwaysAllowed && m.kind == Mod::Toggle && !m.enabled) {
                Frame f{sim::in, sim::in, sim::head, sim::left, sim::right, sim::vel, sim::pos, 0.014f, now};
                press(m, f);
            }
}
static bool anyOn() {
    for (auto& c : categories()) for (auto& m : c.mods) if (!c.alwaysAllowed && m.running) return true;
    return false;
}

static void testLock() {
    sim::in = {true, true, true, false, true, true, 1, 1, {1, 1}, {1, 1}};
    enableAll();
    frames(72 * 20);  // 20 seconds of everything at once
    std::printf("most objects at once: %zu\n", sim::peak);
    CHECK(sim::peak < 900);
    // Every way of losing permission must switch everything off and undo it at once
    LobbyInfo const denied[]{{true, false, "forest;DEFAULT;Infection;;"}, {true, false, "forest;DEFAULT;Casual;;"}, {}, {true, {}, {}}, {true, false, {}}};
    for (auto const& lobby : denied) {
        sim::lobby = {true, true, "x"};
        frames(1);
        enableAll();
        frames(5);
        CHECK(anyOn());
        sim::lobby = lobby;
        frames(1);
        CHECK(!anyOn() && restored() && live.empty());
        int changes = sim::changes;
        frames(72);
        CHECK(sim::changes == changes && live.empty());
    }
    // In a public lobby the buttons do nothing, except menu settings
    sim::lobby = denied[0];
    sim::in = {};
    touch(0);
    int changes = sim::changes;
    for (int row = 0; row < menu::kRows; row++) touch(row);
    CHECK(!anyOn() && sim::changes == changes);
    dump("menu-locked.tsv");
    touch(menu::kBack);
    sim::lobby = {true, true, "x"};
    frames(2);
    CHECK(anyOn());  // leaving the public lobby brings them back
    sim::lobby = {false, {}, {}};
    frames(2);
    CHECK(anyOn());  // and they work outside a lobby
    turnAllOff();
    CHECK(!anyOn() && restored());
    sim::lobby = {true, true, "x"};
    frames(2);
    CHECK(!anyOn());
}

static void testPredictions() {
    Mod* mod = nullptr;
    for (auto& c : categories()) for (auto& m : c.mods) if (m.name == "Predictions") mod = &m;
    auto toggle = [&] { Frame f{sim::in, sim::in, sim::head, sim::left, sim::right, sim::vel, sim::pos, 0.014f, now}; press(*mod, f); };
    Vec3 start = sim::hands[1];
    // Moves the hand at 4 m/s, with the player also falling, and returns how far ahead it was put
    auto swing = [&] {
        Vec3 ahead;
        for (int i = 0; i < 40; i++) {
            now += 1 / 72.0;
            sim::hands[1].z += 4 / 72.0f;
            for (auto* p : {&sim::hands[0], &sim::hands[1], &sim::head.pos}) p->y -= 0.1f;
            Vec3 real = sim::hands[1];
            beforeMovement(now);
            ahead = sim::hands[1] - real;
            CHECK(length(sim::hands[0] - Vec3{0.3f, real.y, 0.4f}) < 1e-3f);  // the still hand stays put
            modFrame(now);
            CHECK(length(sim::hands[1] - real) < 1e-4f);  // put back afterwards
        }
        return ahead;
    };
    sim::in = {};
    sim::lobby = {true, true, "x"};
    frames(2);
    CHECK(length(swing()) == 0);  // off
    toggle();
    Vec3 ahead = swing();
    std::printf("4 m/s hand, High (2x): %.3f m ahead\n", double(ahead.z));
    CHECK(std::fabs(ahead.z - 4 * 0.05f) < 0.01f && std::fabs(ahead.y) < 0.01f);
    sim::lobby = {true, false, "forest;DEFAULT;Casual;;"};
    CHECK(length(swing()) == 0);  // public: off from the very first frame
    CHECK(!mod->running && mod->enabled);
    toggle();
    sim::lobby = {true, true, "x"};
    frames(2);
    sim::hands[1] = start;
    sim::hands[0] = {0.3f, 1.7f, 0.4f};
    sim::head.pos = {0, 2, 0};
}

static void testRate() {
    Mod* mod = nullptr;
    for (auto& c : categories()) for (auto& m : c.mods) if (m.name == "Hz") mod = &m;
    auto next = [&] { Frame f{sim::in, sim::in, sim::head, sim::left, sim::right, sim::vel, sim::pos, 0.014f, now}; press(*mod, f); };
    auto measure = [&] {  // frames per second on a screen that shows frames only at its own rate
        double tick = 1 / double(sim::rate);
        long shown = 0;
        int n = 0;
        while (double(shown) * tick < 10) {
            double ready = 100 + double(shown) * tick + 0.004;
            ready += frameWait(ready);
            shown = std::max(shown + 1, long(std::ceil((ready - 100) / tick - 1e-6)));
            n++;
        }
        return n / 10.0;
    };
    while (*mod->value) next();
    CHECK(sim::rate == 90 && frameWait(1) == 0);
    struct { float screen, fps; } const cases[]{{120, 120}, {120, 120}, {90, 90}, {80, 80}, {72, 72}, {120, 60}, {90, 45}, {90, 30}};
    for (auto c : cases) {
        next();
        double got = measure();
        std::printf("%s: screen %g, %.1f fps\n", mod->label().c_str(), double(sim::rate), got);
        CHECK(sim::rate == c.screen && std::fabs(got - double(c.fps)) < 1.5);
    }
    sim::lobby = {true, false, "forest;DEFAULT;Casual;;"};
    frames(1);
    CHECK(sim::rate == 90 && frameWait(1) == 0);  // public: back to normal
    sim::lobby = {true, true, "x"};
    frames(2);
    CHECK(mod->label() == "Hz: 30" && frameWait(1e6) >= 0 && frameWait(1e6) > 0.03);  // and 30 again after
    turnAllOff();
    CHECK(*mod->value == 0 && sim::rate == 90);
}

static Mod& named(char const* n) {
    for (auto& c : categories()) for (auto& m : c.mods) if (m.name == n) return m;
    std::abort();
}
static void pressMod(char const* n) {
    Frame f{sim::in, sim::in, sim::head, sim::left, sim::right, sim::vel, sim::pos, 0.014f, now};
    press(named(n), f);
}
static std::string onScreen() {  // the enabled mods list: the text ahead of your view
    for (auto* o : live) if (o->isText && std::fabs((o->pose.pos - sim::head.pos).z - 0.8f) < 1e-4f) return o->text;
    return "";
}
// As if the game closed and the mod was loaded again
static void restart() {
    sim::lobby = {};
    frames(1);
    for (auto& c : categories()) for (auto& m : c.mods) {
        if (m.running) { if (m.off) m.off(); m.running = false; }
        m.enabled = false;
        if (m.value) *m.value = 0;
    }
}
static bool exists(char const* f) { return std::ifstream(f).good(); }

static void testSaving() {
    std::remove("save.txt"); std::remove("save.txt.starting");
    sim::in = {};
    loadMods("save.txt");
    sim::lobby = {false, {}, {}};
    frames(2);
    CHECK(onScreen().empty());
    pressMod("Halo"); pressMod("Low Gravity"); pressMod("Pico 4 Physics"); pressMod("Theme"); pressMod("Hz"); pressMod("Rainbow Menu");
    frames(2);
    CHECK(onScreen() == "Pico 4 Physics\nLow Gravity\nHalo");
    pressMod("Predictions");  // replaces Pico hands
    CHECK(!named("Pico 4 Physics").enabled && named("Predictions").running);
    pressMod("Pico 4 Physics");
    sim::lobby = {true, false, "forest;DEFAULT;Casual;;"};
    frames(1);
    CHECK(!anyOn() && onScreen().empty() && live.empty());

    auto theme = named("Theme").label();
    restart();
    CHECK(!named("Halo").enabled && named("Theme").label() != theme);
    std::ofstream("save.txt", std::ios::app) << "Some Removed Mod\ton\nTheme\tNo Such Theme\ngarbage\n";
    loadMods("save.txt");
    CHECK(named("Halo").enabled && named("Low Gravity").enabled && named("Pico 4 Physics").enabled);
    CHECK(named("Theme").label() == theme && named("Hz").label() == "Hz: 144" && menuSettings.rainbow);
    CHECK(!named("Predictions").enabled);
    CHECK(!anyOn());
    sim::lobby = {true, false, "forest;DEFAULT;Casual;;"};
    frames(5);
    CHECK(!anyOn() && !exists("save.txt.starting"));  // saved mods stay off in a public lobby
    sim::lobby = {false, {}, {}};
    frames(2);
    CHECK(onScreen() == "Pico 4 Physics\nLow Gravity\nHalo" && exists("save.txt.starting"));
    frames(72 * 11);
    CHECK(!exists("save.txt.starting"));

    // Closed within 10 seconds of the mods coming on: they stay off once, settings stay
    restart(); loadMods("save.txt"); sim::lobby = {false, {}, {}}; frames(5);
    std::ofstream("save.txt.starting").put('x');
    for (auto& c : categories()) for (auto& m : c.mods) { if (m.running && m.off) m.off(); m.running = m.enabled = false; }
    sim::lobby = {}; 
    loadMods("save.txt");
    sim::lobby = {true, true, "x"}; frames(5);
    CHECK(!anyOn() && named("Theme").label() == theme);
    pressMod("Hide Enabled Mods List"); pressMod("Halo"); frames(2);
    CHECK(onScreen().empty() && named("Halo").running);
    pressMod("Hide Enabled Mods List");
    enableAll(); frames(2);
    auto full = onScreen();
    CHECK(std::count(full.begin(), full.end(), '\n') == 17 && full.find(" more") != full.npos);
    turnAllOff();
    if (menuSettings.rainbow) pressMod("Rainbow Menu");
    while (menuSettings.theme) pressMod("Theme");
    // Settings saved under the old name are used once, except the theme
    loadMods("");
    { std::ofstream f("old.txt", std::ios::binary); f << "Theme\tii Orange\nHalo\ton\nMenu Size\tBig\n"; }
    std::remove("save.txt");
    loadMods("save.txt", "old.txt");
    CHECK(named("Halo").enabled && menuSettings.size == 2 && menuSettings.theme == 0 && named("Theme").label() == "Theme: HyperViper");
    pressMod("Menu Size");
    CHECK(exists("save.txt") && menuSettings.size == 0);
    loadMods("save.txt", "old.txt");
    CHECK(menuSettings.size == 0);  // the new file wins from now on
    pressMod("Menu Size");
    turnAllOff();
    loadMods("");
    std::remove("save.txt"); std::remove("old.txt");
}

// Pico hands: ahead of a swing, and gliding past the stop
static void testPico() {
    sim::lobby = {true, true, "x"};
    frames(2);
    pressMod("Pico 4 Physics");
    float lead = 0, glide = 0;
    for (int i = 0; i < 60; i++) {
        now += 1 / 72.0;
        if (i < 40) sim::hands[1].z += 4 / 72.0f;
        float real = sim::hands[1].z;
        beforeMovement(now);
        if (i == 39) lead = sim::hands[1].z - real;
        if (i == 41) glide = sim::hands[1].z - real;
        if (i == 59) CHECK(sim::hands[1].z - real < 0.01f);
        modFrame(now);
    }
    std::printf("Pico hands: %.3f m ahead, %.3f m past the stop\n", double(lead), double(glide));
    CHECK(lead > 0.12f && lead < 0.16f && glide > 0.07f);
    pressMod("Pico 4 Physics");
}

static void testMissing() {
    sim::missing = {game::Need::Move};
    touch(0);
    touch(0);
    CHECK(!anyOn());
    CHECK(rowText(0).find("not in this version") != std::string::npos);
    touch(menu::kBack);
    sim::missing.clear();
    int leaves = sim::leaves;
    touch(menu::kLeave);
    CHECK(sim::leaves == leaves + 1);
}

int main() {
    testLobby();
    testLayout();
    frames(3);
    testEveryMod();
    testLock();
    testPredictions();
    testRate();
    testSaving();
    testPico();
    testMissing();
    CHECK(sim::clicks > 100);
    touch(0);  // open Fly for the pictures
    touch(0);
    touch(3);
    CHECK(rowText(0) == "Fly [A]");
    for (int i = 0; i < 4; i++) { frames(56); dump(("fade-" + std::to_string(i) + ".tsv").c_str()); }
    dump("menu-mods.tsv");
    touch(0);
    touch(3);
    touch(menu::kBack);
    frames(30);
    dump("menu-main.tsv");
    sim::in = {};
    frames(1);
    CHECK(live.empty());  // closing the menu leaves nothing behind
    std::printf(failures ? "%d failed\n" : "all passed\n", failures);
    return failures != 0;
}
