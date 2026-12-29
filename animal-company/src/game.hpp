// SPDX-License-Identifier: GPL-3.0-or-later
// Everything the menu asks Animal Company for. The tests replace this file's functions with a pretend game.
#pragma once
#include <optional>
#include <string>
#include <vector>

#include "il2cpp.hpp"
#include "math.hpp"
#include "room.hpp"

struct Input {
    bool x = false, y = false, a = false, b = false, leftStickIn = false, rightStickIn = false;
    float leftGrip = 0, rightGrip = 0, leftTrigger = 0, rightTrigger = 0;
    Vec2 leftStick, rightStick;
};
struct Hit { Vec3 point, normal; float distance = 0; };
// The menu as triangles. All four lists are sized to be handed to Unity as they are.
struct PanelMesh {
    std::vector<Vec3> at;
    std::vector<Vec2> uv;
    std::vector<Color> color;
    std::vector<int> triangles;
};

namespace game {

enum class Need { None, Move, Body, Ray, Touch, Turn, Speed, Teleport, Size, Arms, Light, Fog, Shadows, Detail, Sharpness, Volume };

MethodInfo const* updateMethod();  // only looks, so it's safe on any thread
bool init();  // false if this version of the game doesn't match. Only on the game's own thread
void setPlayer(Il2CppObject* self);  // before anything below
bool has(Need n);

RoomInfo room();
bool canJoin();
bool join(std::string const& code);

Input input();
float frameTime();
int frameCount();

// Hands: where they are in the game, turned the way the real controllers point.
std::optional<Pose> head();
std::optional<Pose> hand(bool left);
std::optional<Vec3> trackedHand(bool left);
void setTrackedHand(bool left, Vec3 at);
Vec3 position();
void move(Vec3 to);      // small steps
void teleport(Vec3 to);  // tells the game too
Vec3 velocity();
void setVelocity(Vec3 v);
Vec3 gravity();
void setCollisions(bool on);
void turn(float degrees);
std::optional<Hit> raycast(Vec3 from, Vec3 direction, float distance);

enum class Number { JumpSpeed, JumpMultiplier, Size, Shadows, Detail, Sharpness, Volume };
std::optional<float> number(Number n);
void setNumber(Number n, float value);
struct Light { Color color; int mode = 0; };
std::optional<Light> light();
void setLight(Light l);
std::optional<bool> fog();
void setFog(bool on);

enum class Shape { Sphere = 0, Cube = 3 };
// Something only you see.
class Object {
public:
    static Object shape(Shape s, Vec3 size, Color color, bool solid);
    bool alive() const;
    void destroy();
    void setPose(Pose p);
    void setSize(Vec3 size);
    void setColor(Color c);
    void setVisible(bool on);

private:
    il2cpp::Ref object_, transform_, material_;
};

// The menu's own surface.
class Panel {
public:
    // `pixels` is width*height*4 bytes. False if this version of the game can't show it.
    bool create(unsigned char const* pixels, int width, int height);
    bool alive() const;
    void setMesh(PanelMesh const& mesh);
    void setPose(Pose p, float scale);
    void setVisible(bool on);

private:
    il2cpp::Ref object_, transform_, mesh_, at_, uv_, color_, triangles_;
};
}  // namespace game
