// SPDX-License-Identifier: GPL-3.0-or-later
// Everything the mod asks of Unity and Gorilla Tag.
#pragma once
#include <optional>
#include <string>
#include <vector>

#include "il2cpp.hpp"
#include "lobby_gate.hpp"
#include "math.hpp"

namespace game {

struct Input {
    bool leftGrab, rightGrab, x, y, a, b;
    float leftTrigger, rightTrigger;
    Vec2 leftStick, rightStick;
};

// Finds every class and method up front. False means this game version doesn't match,
// and the mod must not install its hook.
bool init();
MethodInfo const* updateMethod();  // GTPlayer.LateUpdate, called once per frame

// Parts of the game that individual mods rely on. If one is missing in this game version,
// only the mods that need it are unavailable.
enum class Need {
    None, Move, Noclip, Turn, Raycast, Touch, Jump, Slide, Freeze, Arms, Hands, TimeScale, Sky, Weather, Fog,
    Light, View, Lod, Textures, Smoothing, Volume, Physics, Leave, Rig, Sounds, Mic, Panel,
    Models, Body, Voice, Hide, Snow, Leaves, SkyColor, Ambience, Cosmetics,
    MapZones, Wind, Nickname, Gravity, Clock, Ping, Others, Projectiles, Tagging
};
bool has(Need n);

LobbyInfo lobbyInfo();
std::string roomName();  // the code of the lobby you're in
std::optional<Input> input();
std::optional<Pose> hand(bool left);
std::optional<Pose> head();

// Your own player
Vec3 velocity();
void setVelocity(Vec3 v);
Vec3 position();
void setPosition(Vec3 p);
void turn(float degrees);
bool touching(bool leftHand);
// The game sets some of these again every frame, so they have to be changed just before it moves you.
enum class Tune { MaxJumpSpeed, JumpMultiplier, SlideControl, SlideFactor, IceThreshold };
float tune(Tune t);
void setTune(Tune t, float value);
void slipThisFrame();       // both hands slide on everything until the next frame
void setCollisions(bool on);  // false = you pass through everything
void setFrozen(bool on);

// Tag and infection. Only the lobby's host decides who is tagged, so these do nothing for anyone else.
enum class TagState { NotHost, NoTagGame, Tagged, Free };
TagState tagState();
bool tagMe(bool on);
std::optional<bool> amTagged();  // also when someone else is the host. Nothing if this is no tag game
// How many players it takes for infection instead of tag. Nothing puts the game's own number back.
void setInfectionFrom(std::optional<int> players);
struct TagPlayer { int who; Vec3 at; bool tagged; Vec3 hand, left; };
std::vector<TagPlayer> tagPlayers();   // the others, only in a private or modded lobby. Ask agreedPlayers() who may be tagged
std::vector<TagPlayer> taggedAround(); // everyone who can tag you, in any lobby
bool tagOther(int who, bool on);       // as the host of a private or modded lobby
// Tells the host that you tagged someone, as the game does when you touch them. Only in a private or modded lobby,
// while you are tagged and really next to them.
bool touchTag(int who);
bool onlyOneIt();             // tag instead of infection
void stopTagging(bool on);    // nobody can tag anybody
void setArmLength(float multiplier);
// The tracked hand that the game's movement reads. The headset sets it again every frame.
std::optional<Vec3> controller(bool left);
void setController(bool left, Vec3 p);
std::optional<Vec3> raycast(Vec3 from, Vec3 direction, float distance, Vec3* normal = nullptr);
void vibrate(bool leftHand, float strength, float seconds);
void leaveLobby();

// Whose monkey: your own, or another player's number in the lobby
inline constexpr int kMe = 0;

// How your torso and elbows bend with the game's body tracking, compared to the rest of your monkey
struct Torso {
    // Live: as tracked right now. Held: as below. Straight: as if body tracking was off.
    enum Kind { Live, Held, Straight } kind = Live;
    Quat body;
    Vec3 leftElbow, rightElbow;
};
// Your monkey, as you and others see it. The game sets this from your headset every frame.
// Only the head's turn matters: the game always puts it on top of the body.
struct RigPose {
    Pose body, head, left, right;
    Quat leftTwist, rightTwist;  // how the hands are turned compared to your real ones
    Torso torso = {};
};
std::optional<RigPose> rig();
void setRig(RigPose const& r);
// Shows one other player's monkey in this pose, on your screen only. It is used for your own bot, so it doesn't lag
// behind you. Empty lets go of it.
void showPlayer(int actor, std::optional<RigPose> pose);
void rigTeleported();  // the next few updates are shown as a jump
Torso torso();         // Held with the current values, or Straight without body tracking
Quat torsoTurn();      // how your tracked torso is turned compared to your monkey, or not at all
void trackTorso();     // reads body tracking again
void setTorso(Torso const& t);
// Calls the first two around the game's own posing of your monkey, every frame. `bend` runs before the game
// bends its torso and arms, and returns true if it has already read body tracking.
void watchRig(void (*before)(), void (*after)(), bool (*bend)());
// The game's own code runs between these: VRRig.PostTick, for everyone's monkey, and GorillaIKMgr.LateUpdate.
// On the headset watchRig arranges that, and in the Steam version steam/menu/Plugin.cs does.
void beforePostTick(Il2CppObject* rig);
void afterPostTick(Il2CppObject* rig);
void beforeBending();
void afterBending();

// How the world looks and sounds to you
void setTimeScale(float s);
void setTimeOfDay(int index);
void stepTimeOfDay(int change);
void resetTimeOfDay();
void setRain(bool on);
void resetWeather();
void setFog(Color c, float fade, float height, float heightFade);
void resetFog();
void setFullbright(bool on);
float viewDistance();
void setViewDistance(float d);
enum class Quality { Lod, TextureLimit, AntiAliasing };
float quality(Quality q);
void setQuality(Quality q, float value);
// The headset screen's refresh rate. It ignores rates that aren't in displayRates().
float displayRate();
std::vector<float> displayRates();
void setDisplayRate(float hz);
void setVolume(float v);
// These look for parts of the map you're in, so call them again now and then while they're on.
void setSnow(bool on);
void hideLeaves(bool on);
void setAmbience(bool on);
void hideCosmetics(bool on);  // the ones on your own head
void setSkyColor(std::optional<Color> c);  // empty = the game's own sky
void hideMonkey(bool on, int who = kMe);  // only the body, and only for you
float voice(int who = kMe);               // how loud they're talking
Color monkeyColor(int who = kMe);
// Your own name, how hard you fall, how fast time goes and how long a message to the server takes
std::string nickname();
float worldGravity();
float timeScale();
int ping();
// Boxes in the map that do something when you go into them
struct Zone { Pose pose; Vec3 size; };
enum class ZoneKind { Map, Network, Wind };
std::vector<Zone> zones(ZoneKind kind);
void playClick(int sound, float volume);
// One of the game's own sounds, from your hand. Only you hear it.
void playGameSound(int id, bool left, float volume);

// Your microphone. Empty when the game isn't using it.
std::optional<bool> micRecording();
void setMicRecording(bool on);
void restartMic();
void setMicEcho(bool on);  // you hear yourself
struct MicQuality { int rate, bits; };
std::optional<MicQuality> micQuality();
void setMicQuality(MicQuality q);

enum class Shape { Ball = 0, Column = 2, Cube = 3 };  // UnityEngine.PrimitiveType

// A GameObject made by this mod. It exists only on this headset; nothing is networked.
class Object {
public:
    Object() = default;
    static Object shape(Shape s, Vec3 size, Color color, bool solid);
    static Object text(Vec2 size, Color color, bool topLeft = false);

    bool alive() const;
    void destroy();
    void setPose(Pose p);
    void setSize(Vec3 size);
    void setColor(Color c);
    void setVisible(bool on);
    void setText(std::string const& s);
    void addPhysics(Vec3 velocity);

private:
    il2cpp::Ref object_, transform_, material_, label_;
};

// A flat window as triangles. All four lists are sized to be handed to Unity as they are.
struct PanelMesh {
    std::vector<Vec3> at;
    std::vector<Vec2> uv;
    std::vector<Color> color;
    std::vector<int> triangles;
};
// What the ImGui Menu is drawn on.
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

// ---- Smooth shapes ----
struct Picture { int width, height; std::vector<unsigned char> pixels; };  // 4 bytes each, first row at the bottom
// Parts of your monkey. World means it isn't attached to anything.
enum class Bone { World, Torso, LeftUpperArm, LeftForearm, LeftHand, RightUpperArm, RightForearm, RightHand };
std::optional<Pose> bone(Bone b, int who = kMe);
float monkeySize(int who = kMe);  // 1 unless the game made you bigger or smaller

// A shape made of triangles that only you see. Solid ones hide what's behind them, and glowing ones are see-through.
class Model {
public:
    enum Look { Solid, Glow };
    // The picture must stay where it is, because it's shared by every model that uses it.
    bool create(Look look, Picture const& picture, PanelMesh const& mesh);
    bool alive() const;
    void destroy();
    void setMesh(PanelMesh const& mesh);
    void setPoints(std::vector<Vec3> const& at);  // as many as before
    void setUv(std::vector<Vec2> const& uv);
    bool attach(Bone b, int who = kMe);  // it then moves with that part of the monkey
    void setPose(Pose p, Vec3 size);    // compared to what it is attached to
    void setColor(Color c);

private:
    il2cpp::Ref object_, transform_, material_, mesh_, at_, uv_, color_, triangles_;
};


// Runs `posed` every frame just after everyone's arms and body are bent. False if that isn't possible.
bool whenPosed(void (*posed)());

// ---- Projectiles ----
// What the lobby can be shown and the game has loaded, each once. It starts to load the rest.
struct Projectile { std::string id, name; };
std::vector<Projectile> projectiles();
// Nobody is its owner. So it isn't sent to the lobby, and it can't count as a hit on anyone.
void launchProjectile(std::string const& id, Vec3 at, Vec3 vel);
// The same throw as the game's own snowballs, which the game shows to everyone in the lobby, with the menu or without.
// They see what your right hand holds, so say what that is every frame first. If the lobby can't be shown that
// one, because it is a cosmetic that isn't yours or can't be thrown by hand, it is another one.
void holdProjectile(std::string const& id);
std::string lobbySees();  // what the others are shown, or why it is nothing
bool throwForEveryone(Vec3 at, Vec3 vel);  // false while the lobby hasn't heard what you hold. Goes with the last launchProjectile.
void tidyProjectiles();  // every frame, in any lobby

// ---- Other menu users ----
// A short note that everyone in your lobby can read, stored with your player by the game's own network system.
// Empty takes it away. Outside a lobby that happens on your side only, so it can't come along to the next one.
void shareNote(std::string const& note);
std::string sharedNote();  // the note as it is now
struct Body { Pose head, left, right; };  // someone's head and controllers
std::optional<Body> body(int who);
struct Note { int who; std::string text; };
std::vector<Note> notes();  // from the other players whose monkeys are around
char const* othersMissing();  // what Need::Others can't find, or nullptr
std::string othersDetails();  // and what is there instead
int othersAround();         // how many of those there are, as of the last notes()

}  // namespace game
