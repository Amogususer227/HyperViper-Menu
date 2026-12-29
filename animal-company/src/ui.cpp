// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui.hpp"

#include <algorithm>
#include <cstring>

#include "imgui.h"
#include "imgui_internal.h"
#include "mods.hpp"

namespace {
ImFont *normal = nullptr, *big = nullptr;
int page = 0;
double clock_ = 0;
constexpr int kPages = static_cast<int>(std::size(kCategories));
constexpr int kEnabled = kPages, kSettings = kPages + 1;

ImU32 color(ImVec4 c) { return ImGui::ColorConvertFloat4ToU32(c); }
ImVec4 blend(ImVec4 a, ImVec4 b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t}; }
// The HyperViper theme: purple to black and back
float pulse(float shift = 0) { return 0.5f + 0.5f * std::sin(static_cast<float>(std::fmod(clock_, 100 * 3.14159265)) * 1.2f + shift); }
constexpr ImVec4 kBlack{0.03f, 0.015f, 0.06f, 1}, kPurple{0.36f, 0.08f, 0.72f, 1}, kBright{0.66f, 0.36f, 1, 1};

void gradient(ImDrawList* d, ImVec2 a, ImVec2 b, ImVec4 from, ImVec4 to, float round, bool down = false) {
    int start = d->VtxBuffer.Size;
    d->AddRectFilled(a, b, IM_COL32_WHITE, round);
    for (int i = start; i < d->VtxBuffer.Size; i++) {
        auto& v = d->VtxBuffer[i];
        float t = down ? (v.pos.y - a.y) / (b.y - a.y) : (v.pos.x - a.x) / (b.x - a.x);
        ImVec4 c = blend(from, to, std::clamp(t, 0.0f, 1.0f));
        c.w *= static_cast<float>(v.col >> IM_COL32_A_SHIFT) / 255;  // keeps the soft edge
        v.col = color(c);
    }
}

void style() {
    auto& s = ImGui::GetStyle();
    s.WindowPadding = {0, 0};
    s.FrameRounding = s.GrabRounding = s.ChildRounding = 12;
    s.FramePadding = {14, 9};
    s.ItemSpacing = {10, 10};
    s.ScrollbarSize = 14;
    s.ScrollbarRounding = 7;
    s.GrabMinSize = 26;
    s.WindowBorderSize = s.ChildBorderSize = 0;
    auto set = [&s](ImGuiCol i, ImVec4 c) { s.Colors[i] = c; };
    set(ImGuiCol_WindowBg, {0, 0, 0, 0});
    set(ImGuiCol_ChildBg, {0, 0, 0, 0});
    set(ImGuiCol_Text, {0.96f, 0.93f, 1, 1});
    set(ImGuiCol_TextDisabled, {0.66f, 0.58f, 0.8f, 1});
    set(ImGuiCol_FrameBg, {0.1f, 0.05f, 0.18f, 1});
    set(ImGuiCol_FrameBgHovered, {0.17f, 0.09f, 0.3f, 1});
    set(ImGuiCol_FrameBgActive, {0.2f, 0.1f, 0.36f, 1});
    set(ImGuiCol_SliderGrab, kBright);
    set(ImGuiCol_SliderGrabActive, {0.8f, 0.6f, 1, 1});
    set(ImGuiCol_Button, {0.2f, 0.08f, 0.38f, 1});
    set(ImGuiCol_ButtonHovered, {0.32f, 0.13f, 0.6f, 1});
    set(ImGuiCol_ButtonActive, {0.45f, 0.2f, 0.8f, 1});
    set(ImGuiCol_ScrollbarBg, {0, 0, 0, 0});
    set(ImGuiCol_ScrollbarGrab, {0.35f, 0.16f, 0.6f, 1});
    set(ImGuiCol_ScrollbarGrabHovered, kBright);
    set(ImGuiCol_ScrollbarGrabActive, kBright);
}

bool tab(char const* name, int index, char const* note = nullptr) {
    ImGui::PushID(index);
    auto* d = ImGui::GetWindowDrawList();
    ImVec2 a = ImGui::GetCursorScreenPos(), size{ImGui::GetContentRegionAvail().x, 50};
    bool clicked = ImGui::InvisibleButton("tab", size), over = ImGui::IsItemHovered();
    ImVec2 b{a.x + size.x, a.y + size.y};
    if (page == index) gradient(d, a, b, blend(kPurple, kBright, pulse() * 0.5f), {0.2f, 0.05f, 0.4f, 1}, 14);
    else if (over) d->AddRectFilled(a, b, IM_COL32(120, 70, 200, 60), 14);
    float y = a.y + (size.y - ImGui::GetFontSize()) / 2;
    d->AddText({a.x + 18, y}, page == index || over ? IM_COL32_WHITE : IM_COL32(205, 190, 230, 255), name);
    if (note && *note) d->AddText({b.x - 16 - ImGui::CalcTextSize(note).x, y}, IM_COL32(200, 170, 255, 255), note);
    ImGui::PopID();
    if (clicked) page = index;
    return clicked;
}

// One mod: its name, what it does, and a switch. A slider appears under it while it is on.
bool row(Mod& m, int id) {
    bool usable = game::has(m.need), clicked = false;
    ImGui::PushID(id);
    auto* d = ImGui::GetWindowDrawList();
    float w = ImGui::GetContentRegionAvail().x, h = 72;
    bool slider = m.on && m.slider && usable;
    ImVec2 a = ImGui::GetCursorScreenPos(), b{a.x + w, a.y + h + (slider ? 56 : 0)};
    if (ImGui::InvisibleButton("mod", {w, h}) && usable) clicked = true;
    bool over = ImGui::IsItemHovered();
    ImVec4 base = m.on ? ImVec4{0.2f, 0.07f, 0.38f, 1} : ImVec4{0.09f, 0.045f, 0.16f, 1};
    if (over && usable) base = blend(base, kBright, 0.18f);
    gradient(d, a, b, base, blend(base, kBlack, 0.55f), 14);
    d->AddText({a.x + 20, a.y + 11}, usable ? IM_COL32_WHITE : IM_COL32(130, 120, 145, 255), m.name);
    d->AddText(normal, ImGui::GetFontSize() * 0.78f, {a.x + 20, a.y + 42}, IM_COL32(170, 150, 205, 255),
               usable ? m.hint : "Not in this version of the game");
    float cy = a.y + h / 2;
    if (m.press) {
        ImVec2 p{b.x - 104, cy - 19}, q{b.x - 18, cy + 19};
        gradient(d, p, q, usable ? kPurple : ImVec4{0.15f, 0.13f, 0.18f, 1}, usable ? kBright : ImVec4{0.2f, 0.18f, 0.23f, 1}, 19);
        auto t = ImGui::CalcTextSize("Go");
        d->AddText({(p.x + q.x - t.x) / 2, cy - t.y / 2}, IM_COL32_WHITE, "Go");
    } else {
        ImVec2 p{b.x - 84, cy - 17}, q{b.x - 18, cy + 17};
        // Slides over instead of jumping
        float t = ImGui::GetStateStorage()->GetFloat(ImGui::GetID("slide"), m.on ? 1.0f : 0.0f);
        t += std::clamp((m.on ? 1.0f : 0.0f) - t, -ImGui::GetIO().DeltaTime * 8, ImGui::GetIO().DeltaTime * 8);
        ImGui::GetStateStorage()->SetFloat(ImGui::GetID("slide"), t);
        ImVec4 off{0.2f, 0.16f, 0.27f, 1};
        gradient(d, p, q, blend(off, kPurple, t), blend(off, kBright, t), 17);
        d->AddCircleFilled({p.x + 17 + t * (q.x - p.x - 34), cy}, 13, usable ? IM_COL32_WHITE : IM_COL32(110, 100, 120, 255), 24);
    }
    if (slider) {
        ImGui::SetCursorScreenPos({a.x + 20, a.y + h - 2});
        ImGui::SetNextItemWidth(w - 190);
        ImGui::SliderFloat("##value", &m.value, m.low, m.high, m.format, ImGuiSliderFlags_AlwaysClamp);
        ImGui::SameLine();
        ImGui::TextDisabled("%s", m.slider);
        ImGui::SetCursorScreenPos({a.x, b.y});
        ImGui::Dummy({w, 0});
    }
    ImGui::PopID();
    if (clicked && !m.press) m.on = !m.on;
    return clicked;
}

void settingsPage(Settings& s) {
    auto label = [](char const* t) { ImGui::Spacing(); ImGui::TextUnformatted(t); };
    auto choice = [](char const* name, bool on) {
        if (on) ImGui::PushStyleColor(ImGuiCol_Button, kPurple);
        bool c = ImGui::Button(name, {230, 48});
        if (on) ImGui::PopStyleColor();
        ImGui::SameLine();
        return c;
    };
    label("Point with");
    if (choice("Right hand", !s.leftHanded)) s.leftHanded = false;
    if (choice("Left hand", s.leftHanded)) s.leftHanded = true;
    ImGui::NewLine();
    label("Open the menu with");
    char const* names[]{"Y", "B", "Left stick in"};
    for (int i = 0; i < 3; i++) if (choice(names[i], s.openWith == i)) s.openWith = i;
    ImGui::NewLine();
    ImGui::PushItemWidth(560);
    label("Laser angle");
    ImGui::SliderFloat("##tilt", &s.tilt, -60, 60, "%.0f degrees", ImGuiSliderFlags_AlwaysClamp);
    label("Menu size");
    ImGui::SliderFloat("##size", &s.size, 0.4f, 1.4f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
    ImGui::PopItemWidth();
    ImGui::Dummy({0, 6});
    if (ImGui::Button("Turn every mod off", {330, 50})) for (auto& m : mods()) m.on = false;
    ImGui::SameLine();
    if (ImGui::Button("Reset every slider", {330, 50})) for (auto& m : mods()) m.value = m.standard;
    ImGui::Dummy({0, 6});
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("Grip while pointing at the menu to move it. Mods work only while you are alone in a modded server, and pause when anyone joins.");
    ImGui::PopTextWrapPos();
}

struct Corner { ImVec2 p, uv; ImVec4 c; };
Corner between(Corner const& a, Corner const& b, float t) {
    return {{a.p.x + (b.p.x - a.p.x) * t, a.p.y + (b.p.y - a.p.y) * t}, {a.uv.x + (b.uv.x - a.uv.x) * t, a.uv.y + (b.uv.y - a.uv.y) * t}, blend(a.c, b.c, t)};
}
// Cuts off the part of a shape past one edge. `side` of a point is how far inside it is.
template <class Side>
int cut(Corner const* in, int n, Corner* out, Side side) {
    int count = 0;
    for (int i = 0; i < n; i++) {
        auto &a = in[i], &b = in[(i + 1) % n];
        float x = side(a.p), y = side(b.p);
        if (x >= 0) out[count++] = a;
        if ((x >= 0) != (y >= 0)) out[count++] = between(a, b, x / (x - y));
    }
    return count;
}
}  // namespace

namespace ui {
Picture start() {
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = io.LogFilename = nullptr;
    io.DisplaySize = {kWidth, kHeight};
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    io.MouseDragThreshold = 12;  // hands shake
    io.Fonts->Flags |= ImFontAtlasFlags_NoMouseCursors;
    ImFontConfig c;
    c.SizePixels = 27;
    normal = io.Fonts->AddFontDefaultVector(&c);
    c.SizePixels = 40;
    big = io.Fonts->AddFontDefaultVector(&c);
    Picture p{};
    io.Fonts->GetTexDataAsRGBA32(&p.pixels, &p.width, &p.height);
    io.Fonts->SetTexID(static_cast<ImTextureID>(1));
    style();
    return p;
}

void showPage(int p) { page = p; }

UiResult draw(Pointer const& p, UiInfo const& info, Settings& settings, float dt) {
    UiResult result;
    clock_ += dt;
    auto& io = ImGui::GetIO();
    io.DeltaTime = std::max(dt, 0.001f);
    if (p.on) io.AddMousePosEvent(p.x, p.y);
    else io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    io.AddMouseButtonEvent(0, p.on && p.down);
    if (p.on && std::fabs(p.scroll) > 0.2f) io.AddMouseWheelEvent(0, p.scroll * dt * 14);
    ImGui::NewFrame();
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize({kWidth, kHeight});
    ImGui::Begin("HyperViper", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse);
    auto* d = ImGui::GetWindowDrawList();
    float beat = pulse();
    ImVec2 all{kWidth, kHeight};
    gradient(d, {0, 0}, all, blend(kBlack, kPurple, 0.12f + 0.28f * beat), kBlack, 34, true);
    d->AddRect({1.5f, 1.5f}, {all.x - 1.5f, all.y - 1.5f}, color(blend(kPurple, kBright, beat)), 33, 3);

    // Left: the pages
    ImGui::SetCursorPos({22, 20});
    ImGui::BeginChild("pages", {252, kHeight - 40.0f}, 0, ImGuiWindowFlags_NoScrollbar);
    ImGui::PushFont(big);
    d = ImGui::GetWindowDrawList();
    ImVec2 at = ImGui::GetCursorScreenPos();
    int first = d->VtxBuffer.Size;
    d->AddText({at.x + 10, at.y + 2}, IM_COL32_WHITE, "HyperViper");
    for (int i = first; i < d->VtxBuffer.Size; i++) {
        float t = (d->VtxBuffer[i].pos.x - at.x) / 230;
        d->VtxBuffer[i].col = color(blend({1, 1, 1, 1}, kBright, std::clamp(t * (0.6f + 0.4f * beat), 0.0f, 1.0f)));
    }
    ImGui::PopFont();
    ImGui::Dummy({0, 44});
    ImGui::TextDisabled(" Animal Company");
    ImGui::Dummy({0, 6});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{10, 5});
    for (int i = 0; i < kPages; i++) tab(kCategories[i], i);
    int on = enabledMods();
    tab("Enabled", kEnabled, on ? std::to_string(on).c_str() : "");
    tab("Settings", kSettings);
    ImGui::PopStyleVar();
    ImGui::EndChild();

    // Top right: the room
    d = ImGui::GetWindowDrawList();
    ImVec2 a{292, 22}, b{kWidth - 22.0f, 132};
    bool ready = info.state == RoomState::Ready, joining = info.state == RoomState::Joining;
    gradient(d, a, b, {0.1f, 0.05f, 0.18f, 0.95f}, {0.17f, 0.06f, 0.32f, 0.95f}, 20);
    ImU32 light = ready ? IM_COL32(70, 230, 120, 255) : joining ? IM_COL32(255, 200, 70, 255) : IM_COL32(255, 80, 90, 255);
    d->AddCircleFilled({a.x + 32, a.y + 36}, 9, light, 20);
    d->AddText({a.x + 54, a.y + 22}, IM_COL32_WHITE, describe(info.state));
    char line[128];
    if (!info.code.empty() && (ready || joining || info.state == RoomState::NotAlone || info.state == RoomState::Unknown))
        snprintf(line, sizeof line, "Code %s   Players %d   %d fps", info.code.c_str(), std::max(info.room.players, 0), info.fps);
    else snprintf(line, sizeof line, "%d fps   %.1f m/s", info.fps, info.speed);
    d->AddText({a.x + 22, a.y + 66}, IM_COL32(180, 160, 215, 255), line);
    ImGui::SetCursorPos({b.x - 318, a.y + 22});
    ImVec2 p0 = ImGui::GetCursorScreenPos(), p1{p0.x + 296, p0.y + 66};
    ImGui::BeginDisabled(!info.canJoin || joining);
    if (ImGui::InvisibleButton("join", {296, 66})) result.join = true;
    bool over = ImGui::IsItemHovered() && info.canJoin && !joining;
    ImGui::EndDisabled();
    ImVec4 edge = blend(kPurple, kBright, over ? 0.9f : 0.25f + 0.35f * beat);
    if (!info.canJoin || joining) edge = {0.22f, 0.17f, 0.3f, 1};
    gradient(d, p0, p1, edge, blend(edge, kBlack, 0.35f), 20);
    char const* text = joining ? "Joining..." : ready || info.state == RoomState::NotAlone ? "New Modded Server" : "Join Modded Server";
    auto size = ImGui::CalcTextSize(text);
    d->AddText({(p0.x + p1.x - size.x) / 2, (p0.y + p1.y - size.y) / 2}, IM_COL32_WHITE, text);

    // Right: the page
    ImGui::SetCursorPos({292, 148});
    ImGui::BeginChild("page", {kWidth - 292 - 16.0f, kHeight - 148 - 24.0f});
    // Each page keeps its own place, so a new one starts at the top
    static int shown = -1;
    if (shown != page) ImGui::SetScrollY(0);
    shown = page;
    if (page == kSettings) settingsPage(settings);
    else {
        int shownRows = 0;
        for (size_t i = 0; i < mods().size(); i++) {
            auto& m = mods()[i];
            if (page == kEnabled ? !m.on : std::strcmp(m.category, kCategories[page]) != 0) continue;
            shownRows++;
            if (row(m, static_cast<int>(i)) && m.press) result.pressed = static_cast<int>(i);
        }
        if (!shownRows) ImGui::TextDisabled("Mods you turn on show up here.");
    }
    ImGui::EndChild();
    if (p.on) {
        auto* top = ImGui::GetForegroundDrawList();
        top->AddCircleFilled({p.x, p.y}, p.down ? 7.0f : 9.0f, IM_COL32_WHITE, 20);
        top->AddCircle({p.x, p.y}, p.down ? 10.0f : 13.0f, color(kBright), 24, 3);
    }
    ImGui::End();
    ImGui::Render();
    return result;
}

void mesh(PanelMesh& out) {
    size_t corners = 0, points = 0;
    auto* data = ImGui::GetDrawData();
    // Unity can't cut triangles off at the edge of a scrolling page, so it's done here.
    auto put = [&](Corner const& c) {
        if (corners >= out.at.size()) {
            size_t n = std::max<size_t>(8192, out.at.size() * 2);
            out.at.resize(n), out.uv.resize(n), out.color.resize(n, Color{0, 0, 0, 0});
        }
        out.at[corners] = {c.p.x / kWidth - 0.5f, (kHeight * 0.5f - c.p.y) / kWidth, 0};
        out.uv[corners] = {c.uv.x, c.uv.y};
        out.color[corners] = {c.c.x, c.c.y, c.c.z, c.c.w};
        return static_cast<int>(corners++);
    };
    auto index = [&](int i) {
        if (points >= out.triangles.size()) out.triangles.resize(std::max<size_t>(12288, out.triangles.size() * 2));
        out.triangles[points++] = i;
    };
    std::vector<int> moved;
    for (auto* list : data->CmdLists)
        for (auto& cmd : list->CmdBuffer) {
            if (cmd.UserCallback) continue;
            ImVec4 r = cmd.ClipRect;
            moved.assign(static_cast<size_t>(list->VtxBuffer.Size), -1);
            for (unsigned i = 0; i + 2 < cmd.ElemCount; i += 3) {
                Corner c[3];
                int id[3];
                bool inside = true;
                for (unsigned k = 0; k < 3; k++) {
                    id[k] = static_cast<int>(cmd.VtxOffset + list->IdxBuffer[static_cast<int>(cmd.IdxOffset + i + k)]);
                    auto& v = list->VtxBuffer[id[k]];
                    c[k] = {v.pos, v.uv, ImGui::ColorConvertU32ToFloat4(v.col)};
                    inside = inside && v.pos.x >= r.x && v.pos.x <= r.z && v.pos.y >= r.y && v.pos.y <= r.w;
                }
                if (corners > 64000) return;  // Unity's limit for one shape is 65535
                if (inside) {
                    for (unsigned k = 0; k < 3; k++) {
                        int& m = moved[static_cast<size_t>(id[k])];
                        if (m < 0) m = put(c[k]);
                        index(m);
                    }
                    continue;
                }
                Corner one[8], two[8];
                int n = cut(c, 3, one, [&](ImVec2 p) { return p.x - r.x; });
                n = cut(one, n, two, [&](ImVec2 p) { return r.z - p.x; });
                n = cut(two, n, one, [&](ImVec2 p) { return p.y - r.y; });
                n = cut(one, n, two, [&](ImVec2 p) { return r.w - p.y; });
                if (n < 3) continue;
                int start = put(two[0]);
                for (int k = 1; k < n; k++) put(two[k]);
                for (int k = 1; k + 1 < n; k++) { index(start); index(start + k); index(start + k + 1); }
            }
        }
    // What is left over from a fuller page
    std::fill(out.triangles.begin() + static_cast<long>(points), out.triangles.end(), 0);
}
}  // namespace ui
