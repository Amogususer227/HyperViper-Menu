// SPDX-License-Identifier: GPL-3.0-or-later
// Draws the menu and runs the mods.
#include "mod.hpp"

#include <unistd.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "game.hpp"
#include "log.hpp"
#include "menu_state.hpp"
#include "mods.hpp"
#include "rig.hpp"
#include "sound.hpp"

namespace {

using game::Object, game::Shape;

menu::Navigator nav;
menu::Finger finger;
Lobby lobby = Lobby::Unknown;
float fps = 72;

bool active = false;

// The main list is the Enabled tab, then the categories.
constexpr int kEnabledTab = 0;
Category& openCategory() { return categories()[static_cast<size_t>(nav.category - 1)]; }
std::vector<Mod*> enabledMods() {
    std::vector<Mod*> list;
    for (auto& c : categories())
        if (!c.alwaysAllowed)
            for (auto& m : c.mods)
                if (m.enabled) list.push_back(&m);
    return list;
}
std::vector<Mod*> openMods() {
    if (nav.category == kEnabledTab) return enabledMods();
    std::vector<Mod*> list;
    for (auto& m : openCategory().mods) list.push_back(&m);
    return list;
}
std::string mainRow(int item) {
    if (item == kEnabledTab) return "Enabled (" + std::to_string(enabledMods().size()) + ")";
    return categories()[static_cast<size_t>(item - 1)].name;
}
int itemCount() {
    return static_cast<int>(nav.category < 0 ? categories().size() + 1 : openMods().size());
}
bool unlocked() {
    return modsAllowed(lobby) || (nav.category > kEnabledTab && openCategory().alwaysAllowed);
}

// Applies the text settings. Anything in <angle brackets> is formatting and stays as it is.
std::string styled(std::string text) {
    auto const& s = menuSettings;
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] == '<')
            if (size_t end = text.find('>', i); end != text.npos) { i = end; continue; }
        auto c = static_cast<unsigned char>(text[i]);
        if (s.lower) text[i] = static_cast<char>(std::tolower(c));
        if (s.upper) text[i] = static_cast<char>(std::toupper(c));
    }
    if (text.empty()) return text;
    if (s.smallCaps) text = "<smallcaps>" + text + "</smallcaps>";
    if (s.underline) text = "<u>" + text + "</u>";
    if (s.strike) text = "<s>" + text + "</s>";
    return text;
}

// A box with rounded corners, made of cubes and flat columns. With slices, its color can change from top to bottom.
class Rounded {
public:
    bool alive() const { return !parts_.empty() && parts_[0].object.alive(); }

    void build(menu::Box const& box, float radius, int slices = 0) {
        destroy();
        at_ = box.pos;
        Vec3 s = box.size;
        float r = std::min({radius, s.y / 2, s.z / 2}), y = s.y - 2 * r, z = s.z - 2 * r;
        auto cube = [this](Vec3 offset, Vec3 size, float level) {
            if (size.y > 1e-5f && size.z > 1e-5f)
                parts_.push_back({Object::shape(Shape::Cube, size, {}, false), offset, size, {}, level});
        };
        if (slices) {
            cube({0, 0, (z + r) / 2}, {s.x, y, r}, 0);
            cube({0, 0, -(z + r) / 2}, {s.x, y, r}, 1);
            float h = z / static_cast<float>(slices);
            for (int i = 0; i < slices; i++) {
                float n = static_cast<float>(i) + 0.5f;
                cube({0, 0, z / 2 - h * n}, {s.x, s.y, h}, n / static_cast<float>(slices));
            }
        } else {
            cube({}, {s.x, y, s.z}, 0);
            cube({}, {s.x, s.y, z}, 0);
        }
        // Slightly thinner, so they don't flicker where they overlap a slice of another color
        Vec3 corner{2 * r, s.x / 2 - 0.0002f, 2 * r};
        constexpr Quat kFlat{0, 0, -menu::kHalf, menu::kHalf};  // a column stands along y, and these face out along x
        for (float side : {-1.0f, 1.0f})
            for (float end : {-1.0f, 1.0f}) {
                if ((side > 0 && y < 1e-5f) || (end > 0 && z < 1e-5f)) continue;  // already there
                parts_.push_back({Object::shape(Shape::Column, corner, {}, false), {0, side * y / 2, end * z / 2}, corner, kFlat,
                                  end > 0 ? 0.0f : 1.0f});
            }
    }
    void destroy() { for (auto& p : parts_) p.object.destroy(); parts_.clear(); }
    void setVisible(bool on) { for (auto& p : parts_) p.object.setVisible(on); }
    void setColor(Color c) { for (auto& p : parts_) p.object.setColor(c); }
    template <class F> void setColors(F colorAt) { for (auto& p : parts_) p.object.setColor(colorAt(p.level)); }  // 0 = top, 1 = bottom
    void place(Pose hand, float scale, bool resize, float sink = 0) {
        for (auto& p : parts_) {
            if (resize) p.object.setSize(p.size * scale);
            p.object.setPose(hand * Pose{(at_ + p.offset - Vec3{sink, 0, 0}) * scale, p.rot});
        }
    }

private:
    struct Part { Object object; Vec3 offset, size; Quat rot; float level; };
    std::vector<Part> parts_;
    Vec3 at_;
};

class MenuView {
public:
    bool open() const { return panel_.alive(); }

    void build() {
        close();
        panel_.build(menu::kPanel, menu::kPanelRadius, 18);
        outline_.build(menu::kOutline, menu::kPanelRadius + 0.006f);
        line_.build(menu::kLine, 1);
        pointer_ = Object::shape(Shape::Ball, {0.01f, 0.01f, 0.01f}, {}, false);
        title_ = Object::text(menu::kTitle.size, {});
        status_ = Object::text(menu::kStatus.size, {});
        footer_ = Object::text(menu::kFooter.size, {});
        for (int i = 0; i < menu::kButtonCount; i++) {
            rows_[idx(i)].box.build(menu::box(i), 1);  // fully round ends
            rows_[idx(i)].text = Object::text(menu::label(i).size, {});
        }
        for (int i = 0; i < menu::kRows; i++)
            dots_[idx(i)].build({menu::lamp(i), {0.003f, menu::kDotSize, menu::kDotSize}}, 1);
        scale_ = opened_ = -1;
        dirty = true;
    }

    void close() {
        for (auto* o : {&title_, &status_, &footer_, &pointer_}) o->destroy();
        for (auto* o : {&panel_, &outline_, &line_}) o->destroy();
        for (auto& d : dots_) d.destroy();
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
            status_.setText(styled(s));
        }

        // Fades back and forth, about every 3 seconds, and flows down the panel
        panel_.setColors([&](float level) {
            if (menuSettings.rainbow) return rainbow(static_cast<float>(now) * 0.15f - level * 0.3f);
            return lerp(theme.panelA, theme.panelB, 0.5f + 0.5f * static_cast<float>(std::sin(now * 2 - level * 1.6)));
        });
        if (menuSettings.rainbowText) {
            Color ink = rainbow(static_cast<float>(now) * 0.25f);
            for (auto* t : {&title_, &status_, &footer_}) t->setColor(ink);
            for (auto& row : rows_) if (row.shown) row.text.setColor(ink);
        }
        int pressed = flashed_;
        float sink = 0;
        if (flashed_ >= 0) {
            float t = std::min(1.0f, static_cast<float>(now - flashedAt_) / 0.2f);
            auto& r = rows_[idx(flashed_)];
            r.box.setColor(lerp(theme.text, r.color, t));
            sink = 0.003f * (1 - t);  // pushed in, then slides back out
            if (t >= 1) flashed_ = -1;
        }

        // Grows quickly into place when it opens
        if (opened_ < 0) opened_ = now;
        float left = 1 - std::min(1.0f, static_cast<float>(now - opened_) / 0.15f);
        float scale = menu::kScales[idx(menuSettings.size)] * (1 - 0.3f * left * left * left);
        bool resize = scale != scale_;
        scale_ = scale;
        auto place = [&](Object& o, Vec3 at, Vec3 size, Quat rot) {
            if (resize) o.setSize(size * scale);
            o.setPose(hand * Pose{at * scale, rot});
        };
        auto placeText = [&](Object& o, menu::Label const& l, float in = 0) {
            place(o, l.pos - Vec3{in, 0, 0}, {1, 1, 1}, menu::kTextRot);
        };
        for (auto* o : {&panel_, &outline_, &line_}) o->place(hand, scale, resize);
        placeText(title_, menu::kTitle);
        placeText(status_, menu::kStatus);
        placeText(footer_, menu::kFooter);
        for (int i = 0; i < menu::kButtonCount; i++) {
            auto& r = rows_[idx(i)];
            if (!r.shown) continue;
            float in = i == pressed ? sink : 0;
            r.box.place(hand, scale, resize, in);
            placeText(r.text, menu::label(i), in);
            if (i < menu::kRows) dots_[idx(i)].place(hand, scale, resize, in);
        }
        pointer_.setPose({fingertip, {}});
    }

    bool dirty = true;

private:
    struct Row { Rounded box; Object text; Color color; bool shown = true; };
    static size_t idx(int i) { return static_cast<size_t>(i); }

    void refresh(menu::Theme const& theme) {
        for (auto* t : {&title_, &status_, &footer_}) t->setColor(theme.text);
        bool main = nav.category < 0;
        auto mods = main ? std::vector<Mod*>{} : openMods();
        int count = itemCount(), pages = menu::Navigator::pages(count);
        std::string page = std::to_string(nav.page + 1), title;
        if (!menuSettings.hideTitle)
            title = main ? "HyperViper Menu" : nav.category == kEnabledTab ? "Enabled" : openCategory().name;
        if (!menuSettings.hidePages) title += (title.empty() ? "" : " ") + ("<color=white>[" + page + "]</color>");
        title_.setText(styled(title));
        footer_.setText(menuSettings.hidePages ? "" : styled("Page " + page + " of " + std::to_string(pages)));
        // Always a soft edge; the Outline setting makes it bright
        outline_.setColor(menuSettings.outline ? theme.on : lerp(theme.on, {0, 0, 0, 1}, 0.6f));
        line_.setColor(lerp(theme.on, theme.text, 0.6f));
        for (auto& d : dots_) d.setVisible(false);
        pointer_.setVisible(!menuSettings.hidePointer);
        for (int i = 0; i < menu::kRows; i++) {
            int item = nav.item(i);
            if (item >= count) {
                bool empty = nav.category == kEnabledTab && count == 0 && i == 0;
                set(i, empty, "Nothing is on yet", theme.off, theme.text);
                continue;
            }
            if (main) { set(i, true, mainRow(item), theme.off, theme.text); continue; }
            auto const& mod = *mods[idx(item)];
            Color box = mod.enabled ? theme.on : theme.off;
            Color grey{0.35f, 0.35f, 0.35f};
            bool missing = !game::has(mod.need);
            std::string check = menuSettings.checkboxes && mod.kind == Mod::Toggle ? (mod.enabled ? "[x] " : "[  ] ") : "";
            set(i, true, check + mod.label() + (missing ? " (not in this version)" : ""),
                missing || !unlocked() ? lerp(box, grey, 0.7f) : box, theme.text);
            dots_[idx(i)].setVisible(mod.kind == Mod::Toggle);
            dots_[idx(i)].setColor(mod.enabled ? theme.text : lerp(theme.off, {0, 0, 0, 1}, 0.55f));
        }
        set(menu::kPrevious, true, "<", theme.off, theme.text);
        set(menu::kNext, true, ">", theme.off, theme.text);
        set(menu::kLeave, game::has(game::Need::Leave) && !menuSettings.hideLeave, "Disconnect", theme.off, theme.text);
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
        bool arrow = i == menu::kPrevious || i == menu::kNext;
        r.text.setText(arrow ? text : styled(text));
    }

    Rounded panel_, outline_, line_;
    std::array<Rounded, menu::kRows> dots_;
    Object title_, status_, footer_, pointer_;
    std::array<Row, menu::kButtonCount> rows_;
    int flashed_ = -1;
    double flashedAt_ = 0, statusAt_ = -1, opened_ = -1;
    float scale_ = -1;
} view;

void onButton(int button, Frame& f) {
    if (button == menu::kPrevious) nav.turn(-1, itemCount());
    else if (button == menu::kNext) nav.turn(1, itemCount());
    else if (button == menu::kLeave) { if (!game::has(game::Need::Leave) || menuSettings.hideLeave) return; game::leaveLobby(); }
    else if (button == menu::kBack) { if (nav.category < 0) return; nav.back(); }
    else {
        int item = nav.item(button);
        if (item >= itemCount()) return;
        if (nav.category < 0) {
            nav.open(item);
        } else {
            if (!unlocked()) return;
            press(*openMods()[static_cast<size_t>(item)], f);
            // Switching one off in the Enabled tab takes it out of the list, which can empty the last page
            nav.page = std::min(nav.page, menu::Navigator::pages(itemCount()) - 1);
        }
    }
    constexpr float kVolumes[]{0, 0.25f, 0.6f, 1};
    if (menuSettings.volume) game::playClick(menuSettings.sound, kVolumes[menuSettings.volume]);
    if (menuSettings.haptics) game::vibrate(menuSettings.rightHand, menuSettings.haptics == 2 ? 0.8f : 0.35f, 0.04f);
    view.flash(button, f.time);
    view.dirty = true;
}

void updateMenu(Frame& f) {
    bool onRight = menuSettings.rightHand;
    menuOpen = onRight ? f.in.b : f.in.y;
    if (!menuOpen) {
        finger.press(-1, f.time);
        if (view.open()) view.close();
        return;
    }
    if (!view.open()) view.build();
    Pose hand = onRight ? f.right : f.left, other = onRight ? f.left : f.right;
    // The palms face opposite ways, so the right hand's menu is turned round
    if (onRight != menuSettings.flip) hand.rot = hand.rot * Quat{0, 0, 1, 0};
    Vec3 fingertip = other.pos + rotate(other.rot, menu::kFingertip);
    int button = menu::touchedButton(hand, menu::kScales[static_cast<size_t>(menuSettings.size)], fingertip);
    if (finger.press(button, f.time)) onButton(button, f);
    view.draw(hand, fingertip, f.time);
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
    if (!active || !modsAllowed(classifyLobby(game::lobbyInfo()))) return;
    auto in = game::input();
    changeMovement(in && in->rightGrab);
    if (predictionsOn()) predictHands(now);
}

void beforeRig() { restoreRig(); }
static bool allowedNow() { return active && modsAllowed(classifyLobby(game::lobbyInfo())); }
void afterRig() {
    if (allowedNow()) poseRig();
}
bool beforeBend() {
    if (allowedNow()) return bendRig();
    restoreRig();
    return false;
}

void modFrame(double now) {
    restoreMovement();
    restoreHands();
    static double last = -1;
    static game::Input was{};
    float dt = last < 0 ? 0.014f : std::clamp(static_cast<float>(now - last), 0.001f, 0.05f);
    last = now;
    fps += (1 / dt - fps) * 0.05f;
    Lobby current = classifyLobby(game::lobbyInfo());
    if (current != lobby) {
        lobby = current;
        view.dirty = true;
    }
    if (active && !modsAllowed(lobby)) {
        active = false;
        pauseMods();
    }
    auto in = game::input();
    auto left = game::hand(true), right = game::hand(false), head = game::head();
    if (!in || !left || !right || !head) return;
    if (!active && modsAllowed(lobby)) {
        active = true;
        resumeMods();
    }
    game::watchRig(beforeRig, afterRig, beforeBend);
    Frame f{*in, was, *head, *left, *right, game::velocity(), game::position(), dt, now};
    was = *in;
    Vec3 vel = f.vel, pos = f.pos;

    updateMenu(f);
    micFrame(f);
    if (!active) return;
    tickMods(f);
    if (game::has(game::Need::Move)) {
        bool moved = length(f.pos - pos) > 0;
        if (moved) game::setPosition(f.pos);
        if (moved || length(f.vel - vel) > 0) game::setVelocity(f.vel);  // a long teleport stops you, so set it again
    }
}
