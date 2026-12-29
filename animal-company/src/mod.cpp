// SPDX-License-Identifier: GPL-3.0-or-later
#include "mod.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <random>
#include <sstream>

#include "log.hpp"
#include "mods.hpp"
#include "ui.hpp"

namespace {
ModdedRoom modded;
RoomState state = RoomState::None;
RoomInfo roomNow;
Settings settings;
game::Panel panel;
game::Object beam;
PanelMesh shape;
bool open = false, failed = false, dragging = false;
Pose place;     // of the menu, measured from the player
Pose inHand;    // of the menu while a hand drags it
Input before;
double lastDraw = -1, lastSave = 0;
bool wasReady = false;

double seconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

// ---- saved settings
std::string savePath() {
#ifdef HV_SAVE_PATH
    return HV_SAVE_PATH;
#else
    std::string game;
    std::getline(std::ifstream("/proc/self/cmdline"), game, '\0');
    return "/sdcard/Android/data/" + game + "/files/hyperviper.txt";
#endif
}
std::string saved;
std::string describeAll() {
    std::ostringstream o;
    o << "settings\t" << settings.leftHanded << '\t' << settings.tilt << '\t' << settings.size << '\t' << settings.openWith << '\n';
    for (auto& m : mods()) if (!m.press) o << m.name << '\t' << m.on << '\t' << m.value << '\n';
    return o.str();
}
void load() {
    std::ifstream f(savePath());
    std::string line;
    while (std::getline(f, line)) {
        std::istringstream in(line);
        std::string name;
        std::getline(in, name, '\t');
        if (name == "settings") {
            Settings s;
            if (in >> s.leftHanded >> s.tilt >> s.size >> s.openWith)
                settings = {s.leftHanded, std::clamp(s.tilt, -60.0f, 60.0f), std::clamp(s.size, 0.4f, 1.4f), std::clamp(s.openWith, 0, 2)};
        } else if (auto* m = findMod(name); m && !m->press) {
            bool on;
            float value;
            if (in >> on >> value) m->on = on, m->value = std::clamp(value, m->low, std::max(m->high, m->low));
        }
    }
    saved = describeAll();
}
void save(double now) {
    if (now - lastSave < 2) return;
    lastSave = now;
    auto text = describeAll();
    if (text == saved) return;
    std::ofstream(savePath(), std::ios::trunc) << text;
    saved = text;
}

int framesPerSecond(double now) {
    static double since = now;
    static int at = game::frameCount(), result = 0;
    if (now - since >= 1) {
        int count = game::frameCount();
        result = static_cast<int>(static_cast<double>(count - at) / (now - since) + 0.5);
        since = now, at = count;
    }
    return result;
}

bool wantsToggle(Input const& in) {
    auto b = settings.openWith == 0 ? &Input::y : settings.openWith == 1 ? &Input::b : &Input::leftStickIn;
    return in.*b && !(before.*b);
}

bool makePanel() {
    if (panel.alive()) return true;
    static ui::Picture letters = ui::start();
    if (!panel.create(letters.pixels, letters.width, letters.height)) return false;
    panel.setVisible(false);
    return true;
}

void openMenu(Frame const& f) {
    if (!makePanel()) { failed = true; return; }
    Vec3 ahead = flat(forward(f.head.rot));
    place = {f.head.pos + ahead * 0.85f + Vec3{0, -0.05f, 0} - f.at, lookAlong(ahead)};
    open = true;
    lastDraw = -1;
}

// Where the hand points on the menu, and dragging it around
Pointer point(Frame const& f, Pose const& menu) {
    Pointer p;
    bool l = settings.leftHanded;
    Pose hand = f.hand(l);
    hand.rot = hand.rot * euler(-settings.tilt, 0, 0);
    float grip = l ? f.in.leftGrip : f.in.rightGrip;
    if (dragging) {
        if (grip < 0.5f) dragging = false;
        else {
            Pose to = hand * inHand;
            place = {to.pos - f.at, lookAlong(forward(to.rot))};
        }
    }
    Vec3 from = rotate(inverse(menu.rot), hand.pos - menu.pos), d = rotate(inverse(menu.rot), forward(hand.rot));
    if (std::fabs(d.z) > 0.01f) {
        float t = -from.z / d.z;
        Vec3 at = (from + d * t) * (1 / settings.size);
        p.x = (at.x + 0.5f) * ui::kWidth;
        p.y = ui::kHeight * 0.5f - at.y * ui::kWidth;
        p.on = t > 0 && t < 5 && d.z > 0 && p.x >= 0 && p.x <= ui::kWidth && p.y >= 0 && p.y <= ui::kHeight;
        if (p.on && !beam.alive()) beam = game::Object::shape(game::Shape::Cube, {}, {0.66f, 0.36f, 1, 1}, false);
        beam.setVisible(p.on);
        if (p.on) {
            beam.setSize({0.004f, 0.004f, t});
            beam.setPose({hand.pos + forward(hand.rot) * (t / 2), hand.rot});
        }
    }
    float trigger = l ? f.in.leftTrigger : f.in.rightTrigger;
    p.down = trigger > 0.5f && !dragging;
    p.scroll = (l ? f.in.leftStick : f.in.rightStick).y;
    float was = l ? before.leftGrip : before.rightGrip;
    if (p.on && !dragging && grip > 0.5f && was <= 0.5f) {
        dragging = true;
        Quat back = inverse(hand.rot);
        inHand = {rotate(back, menu.pos - hand.pos), back * menu.rot};
    }
    return p;
}

void joinModded(double now) {
    static std::random_device random;
    auto& code = modded.scramble([](int n) { return std::uniform_int_distribution<int>(0, n - 1)(random); }, now);
    LOGI("joining a modded server");
    if (!game::join(code)) { LOGE("the game didn't let the menu join a room"); modded.forget(); }
}
}  // namespace

void beforeMovement(Il2CppObject* player) {
    game::setPlayer(player);
    if (auto h = game::head()) reachOut(h->pos);
}

void afterMovement() {
    reachBack();
    static bool loaded = (load(), true);
    (void)loaded;
    double now = seconds();

    // Checked before anything else, every step. Mods run only if this says so.
    roomNow = game::room();
    state = modded.check(roomNow, now);
    bool ready = modsAllowed(state);
    if (wasReady && !ready) stopMods();
    if (ready != wasReady) LOGI("%s", describe(state));
    wasReady = ready;

    Frame f;
    auto head = game::head(), left = game::hand(true), right = game::hand(false);
    if (!head || !left || !right) return;
    f.now = now, f.dt = game::frameTime();
    f.in = game::input(), f.was = before;
    f.head = *head, f.left = *left, f.right = *right;
    f.at = game::position(), f.velocity = game::velocity();

    static bool early = (makePanel(), true);  // made before it's needed, so it opens the moment you press the button
    (void)early;
    if (wantsToggle(f.in) && !failed) {
        if (open) {
            open = false, dragging = false;
            panel.setVisible(false);
            beam.setVisible(false);
        } else openMenu(f);
        panel.setVisible(open);
    }
    if (open && !panel.alive()) open = false;  // the game threw it away
    if (open) {
        Pose menu{f.at + place.pos, place.rot};
        Pointer p = point(f, menu);
        f.busy = p.on || dragging;
        menu = {f.at + place.pos, place.rot};
        panel.setPose(menu, settings.size);
        int fps = framesPerSecond(now);
        if (lastDraw < 0 || now - lastDraw >= 1.0 / 36) {
            UiInfo info{state, roomNow, modded.code(), game::canJoin(), fps, length(f.velocity)};
            auto did = ui::draw(p, info, settings, lastDraw < 0 ? 0.016f : static_cast<float>(std::min(now - lastDraw, 0.1)));
            lastDraw = now;
            ui::mesh(shape);
            panel.setMesh(shape);
            if (did.join) joinModded(now);
            if (did.pressed >= 0 && ready) mods()[static_cast<size_t>(did.pressed)].press(f);
        }
    }
    if (ready) runMods(f);
    save(now);
    before = f.in;
}
