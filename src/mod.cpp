// SPDX-License-Identifier: GPL-3.0-or-later
// Draws the menu and runs the mods, only in private and modded lobbies.
#include "mod.hpp"

#include <unistd.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <string>
#include <thread>

#include "game.hpp"
#include "log.hpp"
#include "menu_state.hpp"
#include "mods.hpp"

namespace {

using game::Object, game::Shape;

menu::Navigator nav;
menu::Finger finger;
Lobby lobby = Lobby::Unknown;
float fps = 72;

int itemCount() {
    auto& all = categories();
    return static_cast<int>(nav.category < 0 ? all.size() : all[static_cast<size_t>(nav.category)].mods.size());
}
bool unlocked() {
    return modsAllowed(lobby) || (nav.category >= 0 && categories()[static_cast<size_t>(nav.category)].alwaysAllowed);
}

class MenuView {
public:
    bool open() const { return panel_.alive(); }

    void build() {
        close();
        auto cube = [](Vec3 size) { return Object::shape(Shape::Cube, size, {}, false); };
        panel_ = cube(menu::kPanel.size);
        pointer_ = Object::shape(Shape::Ball, {0.01f, 0.01f, 0.01f}, {}, false);
        title_ = Object::text(menu::kTitle.size, {});
        status_ = Object::text(menu::kStatus.size, {});
        footer_ = Object::text(menu::kFooter.size, {});
        for (int i = 0; i < menu::kButtonCount; i++) {
            rows_[idx(i)].box = cube(menu::box(i).size);
            rows_[idx(i)].text = Object::text(menu::label(i).size, {});
        }
        scale_ = -1;
        dirty = true;
    }

    void close() {
        for (auto* o : {&panel_, &title_, &status_, &footer_, &pointer_}) o->destroy();
        for (auto& r : rows_) { r.box.destroy(); r.text.destroy(); }
    }

    void flash(int button, double now) { flashed_ = button; flashedAt_ = now; }

    void draw(Pose hand, Vec3 fingertip, double now) {
        auto const& theme = menu::kThemes[idx(menuSettings.theme)];
        if (dirty) refresh(theme);
        dirty = false;
        if (now - statusAt_ > 0.5) {
            statusAt_ = now;
            std::string s = lobbyText(lobby);
            if (menuSettings.showFps) s = "FPS: " + std::to_string(static_cast<int>(fps + 0.5f)) + "   " + s;
            status_.setText(s);
        }

        float pulse = 0.5f + 0.5f * static_cast<float>(std::sin(now * 2));  // fades back and forth, about every 3 seconds
        panel_.setColor(menuSettings.rainbow ? rainbow(static_cast<float>(now) * 0.15f)
                                             : lerp(theme.panelA, theme.panelB, pulse));
        if (flashed_ >= 0) {
            float t = std::min(1.0f, static_cast<float>(now - flashedAt_) / 0.2f);
            auto& r = rows_[idx(flashed_)];
            r.box.setColor(lerp(theme.text, r.color, t));
            if (t >= 1) flashed_ = -1;
        }

        float scale = menu::kScales[idx(menuSettings.size)];
        bool resize = scale != scale_;
        scale_ = scale;
        auto place = [&](Object& o, Vec3 at, Vec3 size, Quat rot) {
            if (resize) o.setSize(size * scale);
            o.setPose(hand * Pose{at * scale, rot});
        };
        auto placeText = [&](Object& o, menu::Label const& l) { place(o, l.pos, {1, 1, 1}, menu::kTextRot); };
        place(panel_, menu::kPanel.pos, menu::kPanel.size, {});
        placeText(title_, menu::kTitle);
        placeText(status_, menu::kStatus);
        placeText(footer_, menu::kFooter);
        for (int i = 0; i < menu::kButtonCount; i++) {
            auto& r = rows_[idx(i)];
            if (!r.shown) continue;
            place(r.box, menu::box(i).pos, menu::box(i).size, {});
            placeText(r.text, menu::label(i));
        }
        pointer_.setPose({fingertip, {}});
    }

    bool dirty = true;

private:
    struct Row { Object box, text; Color color; bool shown = true; };

    static size_t idx(int i) { return static_cast<size_t>(i); }

    void refresh(menu::Theme const& theme) {
        for (auto* t : {&title_, &status_, &footer_}) t->setColor(theme.text);
        bool main = nav.category < 0;
        int pages = menu::Navigator::pages(itemCount());
        title_.setText((main ? std::string("HyperViper Menu") : categories()[idx(nav.category)].name) +
                       " <color=white>[" + std::to_string(nav.page + 1) + "]</color>");
        footer_.setText("Page " + std::to_string(nav.page + 1) + " of " + std::to_string(pages));
        for (int i = 0; i < menu::kRows; i++) {
            int item = nav.item(i);
            if (item >= itemCount()) { set(i, false, "", theme.off, theme.text); continue; }
            if (main) { set(i, true, categories()[idx(item)].name, theme.off, theme.text); continue; }
            auto const& mod = categories()[idx(nav.category)].mods[idx(item)];
            Color box = mod.enabled ? theme.on : theme.off;
            Color grey{0.35f, 0.35f, 0.35f};
            bool missing = !game::has(mod.need);
            set(i, true, mod.label() + (missing ? " (not in this version)" : ""),
                missing || !unlocked() ? lerp(box, grey, 0.7f) : box, theme.text);
        }
        set(menu::kPrevious, true, "<", theme.off, theme.text);
        set(menu::kNext, true, ">", theme.off, theme.text);
        set(menu::kLeave, game::has(game::Need::Leave), "Disconnect", theme.off, theme.text);
        set(menu::kBack, !main, "Return", theme.off, theme.text);
        statusAt_ = -1;
    }

    void set(int i, bool shown, std::string const& text, Color box, Color ink) {
        auto& r = rows_[idx(i)];
        r.color = box;
        r.shown = shown;
        r.box.setVisible(shown);
        r.text.setVisible(shown);
        if (!shown) return;
        r.box.setColor(box);
        r.text.setColor(ink);
        r.text.setText(text);
    }

    Object panel_, title_, status_, footer_, pointer_;
    std::array<Row, menu::kButtonCount> rows_;
    int flashed_ = -1;
    double flashedAt_ = 0, statusAt_ = -1;
    float scale_ = -1;
} view;

void onButton(int button, Frame& f) {
    if (button == menu::kPrevious) nav.turn(-1, itemCount());
    else if (button == menu::kNext) nav.turn(1, itemCount());
    else if (button == menu::kLeave) { if (!game::has(game::Need::Leave)) return; game::leaveLobby(); }
    else if (button == menu::kBack) { if (nav.category < 0) return; nav.back(); }
    else {
        int item = nav.item(button);
        if (item >= itemCount()) return;
        if (nav.category < 0) {
            nav.open(item);
        } else {
            if (!unlocked()) return;
            press(categories()[static_cast<size_t>(nav.category)].mods[static_cast<size_t>(item)], f);
        }
    }
    constexpr float kVolumes[]{0, 0.25f, 0.6f, 1};
    if (menuSettings.volume) game::playClick(menuSettings.sound, kVolumes[menuSettings.volume]);
    if (menuSettings.haptics) game::vibrate(false, menuSettings.haptics == 2 ? 0.8f : 0.35f, 0.04f);
    view.flash(button, f.time);
    view.dirty = true;
}

void updateMenu(Frame& f) {
    if (!f.in.y) {
        finger.press(-1, f.time);
        if (view.open()) view.close();
        return;
    }
    if (!view.open()) view.build();
    Vec3 fingertip = f.right.pos + rotate(f.right.rot, menu::kFingertip);
    int button = menu::touchedButton(f.left, menu::kScales[static_cast<size_t>(menuSettings.size)], fingertip);
    if (finger.press(button, f.time)) onButton(button, f);
    view.draw(f.left, fingertip, f.time);
}

}  // namespace

static double seconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

void beforeMovement() { beforeMovement(seconds()); }
// The game's own folders, which stay when the game closes or the mod is updated.
static std::string saveFile() {
    for (std::string dir : {"/sdcard/Android/data/com.AnotherAxiom.GorillaTag/files",
                            "/data/data/com.AnotherAxiom.GorillaTag/files"})
        if (access(dir.c_str(), W_OK) == 0) return dir + "/hyperviper-menu.txt";
    LOGE("nowhere to save settings");
    return "";
}

void modFrame() {
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        if (auto path = saveFile(); !path.empty()) loadMods(path, std::filesystem::path(path).replace_filename("private-platforms.txt").string());
    }
    modFrame(seconds());
    if (double wait = frameWait(seconds()); wait > 0) std::this_thread::sleep_for(std::chrono::duration<double>(wait));
}

void beforeMovement(double now) {
    if (predictionsOn() && modsAllowed(classifyLobby(game::lobbyInfo()))) predictHands(now);
}

void modFrame(double now) {
    restoreHands();
    static double last = -1;
    static game::Input was{};
    float dt = last < 0 ? 0.014f : std::clamp(static_cast<float>(now - last), 0.001f, 0.05f);
    last = now;
    fps += (1 / dt - fps) * 0.05f;

    // Checked every frame, so mods stop as soon as the lobby isn't allowed.
    Lobby current = classifyLobby(game::lobbyInfo());
    if (current != lobby) {
        LOGI("lobby: %s", lobbyText(current));
        bool allowed = modsAllowed(current);
        if (modsAllowed(lobby) != allowed) allowed ? resumeMods() : pauseMods();
        lobby = current;
        view.dirty = true;
    }

    auto in = game::input();
    auto left = game::hand(true), right = game::hand(false), head = game::head();
    if (!in || !left || !right || !head) return;
    Frame f{*in, was, *head, *left, *right, game::velocity(), game::position(), dt, now};
    was = *in;
    Vec3 vel = f.vel, pos = f.pos;

    updateMenu(f);
    if (!modsAllowed(lobby)) return;
    tickMods(f);
    if (game::has(game::Need::Move)) {
        if (length(f.pos - pos) > 0) game::setPosition(f.pos);
        if (length(f.vel - vel) > 0) game::setVelocity(f.vel);
    }
}
