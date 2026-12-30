// SPDX-License-Identifier: GPL-3.0-or-later
// Gorilla Human: poses the bot so that its arms are your legs. Its body is upside down inside yours, which puts its
// shoulders at your hips, and its head is turned up into its own body. No game calls, so tests can run it.
#pragma once
#include <algorithm>
#include <array>
#include <optional>

#include "math.hpp"

struct BotPose { Pose body, head, left, right; };  // hands are turned the way the game's own hand bones are

class Legs {
public:
    static constexpr float kHeight = 1.36f;  // your neck above the ground, with straight legs
    static constexpr float kHip = 0.425f;    // from your neck down to its neck
    static constexpr float kReach = 0.787f;  // its arms from shoulder to wrist
    static constexpr float kWrist = 0.185f;  // above the ground, on its fingers
    static constexpr float kApart = 0.15f, kShoulder = 0.026f;

    void reset() { started_ = false; }
    Vec3 speed() const { return speed_; }
    // Longer steps need bent knees, so you are carried a little lower the faster you walk.
    static float height(float speed) { return kHeight - std::min(0.08f, speed * 0.03f); }

    // `floor(from, deepest)` gives the height of the ground below a point.
    template <class Floor> BotPose update(Pose const& neck, float dt, Floor&& floor) {
        float turn = yawOf(neck.rot);
        Quat face = yaw(turn);
        Vec3 moved = neck.pos - before_;
        if (!started_ || length(moved) > 1.5f) {
            speed_ = {};
            for (int i : {0, 1}) feet_[idx(i)] = {place(neck.pos, face, i, floor), face, {}, face, -1};
            started_ = true, next_ = 0;
        } else if (dt > 0) speed_ = speed_ + (moved * (1 / dt) - speed_) * std::min(1.0f, 12 * dt);
        before_ = neck.pos;

        Vec3 along{speed_.x, 0, speed_.z};
        // A step is as long as the legs reach at this height
        float down = kReach;
        for (int i : {0, 1}) {
            float d = neck.pos.y - kHip + kShoulder - place(neck.pos, face, i, floor).y;
            if (d > 0) down = std::min(down, d);
        }
        float room = std::max(0.08f, std::sqrt(kReach * kReach - down * down) - 0.05f);
        float fast = length(along), beat = std::clamp(2 * room / std::max(fast, 0.01f) - dt, 0.12f, 0.36f);
        bool swinging = feet_[0].swing >= 0 || feet_[1].swing >= 0;
        for (int i : {0, 1}) {
            auto& f = feet_[idx(i)];
            Vec3 rest = place(neck.pos, face, i, floor);
            bool air = rest.y < neck.pos.y - kHeight - 0.25f;
            if (air) {  // jumping or falling: the legs hang down
                Vec3 hang = rest;
                hang.y = neck.pos.y - kHip + kShoulder - kReach + 0.03f;
                float t = std::min(1.0f, 14 * dt);
                f.at = f.at + moved + (hang - f.at - moved) * t, f.turn = mix(f.turn, face, t), f.swing = -1, f.hanging = true;
                continue;
            }
            if (f.hanging) f.hanging = false, f.at = rest, f.turn = face;  // landed
            if (f.swing < 0) {
                Vec3 off = rest - f.at;
                off.y = 0;
                bool step = fast > 0.2f || length(off) > 0.08f || angleBetween(f.turn, face) > 25;
                if (step && !swinging && (i == next_ || (fast <= 0.2f && length(off) > 0.08f))) f.from = f.at, f.fromTurn = f.turn, f.swing = 0, swinging = true, next_ = 1 - i;
                else if (std::fabs(rest.y - f.at.y) < 0.3f && length(off) < 0.05f) f.at.y = rest.y;
            }
            if (f.swing < 0) continue;
            float part = dt / beat;
            if (auto const& other = feet_[idx(1 - i)]; other.swing < 0 && !other.hanging && fast > 0.2f) {
                // It hurries when the leg you stand on is almost stretched, such as in your first step
                float behind = dot(place(neck.pos, face, 1 - i, floor) - other.at, along) / fast;
                part = std::max(part, (1 - f.swing) * dt / std::max(dt, (room - behind) / fast));
            }
            f.swing = std::min(1.0f, f.swing + part);
            // Where your hip will be halfway through the time this foot is on the ground
            Vec3 to = place(neck.pos + along * (beat * (1 - f.swing) + beat / 2), face, i, floor);
            if (to.y < rest.y - 0.4f || to.y > rest.y + 0.5f) to.y = rest.y;
            float s = f.swing * f.swing * (3 - 2 * f.swing);
            f.at = f.from + (to - f.from) * s, f.turn = mix(f.fromTurn, face, s);
            if (f.swing >= 1) f.swing = -1, f.at = to;
        }

        BotPose out;
        out.body = {neck.pos + rotate(face, {0, -kHip, 0.01f}), face * euler(-6, 0, 0) * Quat{0, 0, 1, 0}};
        out.head = {out.body.pos, face * Quat{0, 1, 0, 0}};
        for (int i : {0, 1}) {
            auto const& f = feet_[idx(i)];
            float up = f.swing >= 0 ? std::sin(f.swing * kPi) : 0;
            Pose foot{f.at + Vec3{0, up * std::min(0.13f, 0.05f + fast * 0.04f), 0}, f.turn * euler(45 + up * 20 + (f.hanging ? 20 : 0), 0, 0) * (i ? kRightFoot : kLeftFoot)};
            // Never further than it can reach, so the foot lifts off instead of the leg coming loose
            Vec3 hip = neck.pos + rotate(face, {side(i) * 0.13f, kShoulder - kHip, 0}), leg = foot.pos - hip;
            if (float n = length(leg); n > kReach) foot.pos = hip + leg * (kReach / n);
            (i ? out.right : out.left) = foot;
        }
        return out;
    }
    // What the bot should show a moment later: feet on the ground stay, the rest moves on
    BotPose ahead(BotPose p, float seconds) const {
        Vec3 by = speed_ * seconds;
        if (length(by) > 0.6f) by = by * (0.6f / length(by));
        p.body.pos = p.body.pos + by, p.head.pos = p.head.pos + by;
        if (feet_[0].swing >= 0 || feet_[0].hanging) p.left.pos = p.left.pos + by;
        if (feet_[1].swing >= 0 || feet_[1].hanging) p.right.pos = p.right.pos + by;
        return p;
    }

    static constexpr Quat kLeftFoot{0.5f, 0.5f, 0.5f, 0.5f}, kRightFoot{0.5f, -0.5f, -0.5f, 0.5f};

private:
    struct Foot { Vec3 at; Quat turn; Vec3 from; Quat fromTurn; float swing = -1; bool hanging = false; };
    static size_t idx(int i) { return static_cast<size_t>(i); }
    static float side(int i) { return i ? -1.0f : 1.0f; }  // upside down, so its left hand is on your right
    template <class Floor> static Vec3 place(Vec3 neck, Quat face, int i, Floor&& floor) {
        Vec3 p = neck + rotate(face, {side(i) * kApart, -kHip, 0});
        std::optional<float> ground = floor(p, 1.8f);
        p.y = ground ? *ground + kWrist : neck.y - 100;
        return p;
    }
    std::array<Foot, 2> feet_;
    Vec3 before_, speed_;
    bool started_ = false;
    int next_ = 0;
};
