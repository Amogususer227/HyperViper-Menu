// SPDX-License-Identifier: GPL-3.0-or-later
#include "game.hpp"

#include <array>

#include "log.hpp"
#include "sounds.hpp"

using il2cpp::invoke;

namespace game {
namespace {

constexpr auto kCore = "UnityEngine.CoreModule";
constexpr auto kGame = "Assembly-CSharp";
constexpr int kAlignCenter = 514, kAlignTopLeft = 257;  // TextAlignmentOptions

using M = MethodInfo const*;
using F = FieldInfo*;
using C = Il2CppClass*;

// Required: the mod won't start without these.
M goCreatePrimitive, goGetTransform, goGetComponent, goSetLayer, objDestroy, trGetPos, trGetRot,
    trSetPos, trSetRot, trSetScale, rendererGetMaterial, materialSetColor, netInRoom, netIsPrivate,
    netGameMode, playerUpdate, componentGetTransform;
F cachedPtr, netInstance, taggerInstance, leftHandField, rightHandField, pollerInstance, leftGrabField,
    rightGrabField, xField, yField, aField, bField, headField;
C goClass, rendererClass, colliderClass;

// Optional: only the mods that use them are lost.
M shaderFind, materialSetShader, goCtor, goAddComponent, goSetActive, layerFromName, dontDestroy;
M tmpSetText, tmpSetAlignment, tmpSetColor, tmpSetAutoSize, tmpSetMinSize, tmpSetFontSize, rectSetSize;
M playerInstance, playerController, playerTeleport, playerBody, bodyGetVel, bodySetVel, playerTurn, playerTouching, playerScale,
    physicsRaycast, tagVibrate, netLeave, timeSetScale, skySet, skyStep, skyClear, skyWeather,
    skyClearWeather, fogActive, fogDefaults, fogSet, fogCopy, lightSet, cameraMain, cameraGetFar,
    cameraSetFar, listenerVolume, rateGet, rateSet, rateList, clipCreate, clipSetData, sourcePlay;
std::array<M, 3> qualityGet, qualitySet;
std::array<F, 5> tuneField;
M playerSlip, bodySetCollisions;
F realTimeField, frozenField, layersField, leftTriggerField, rightTriggerField, leftStickField, rightStickField,
    skyInstance, lightInstance, lightField;
M rigPost;
F localRig, rigTeleportField, mapTarget, mapTwist;
std::array<F, 3> rigParts;  // head, left, right
C rigClass;
M handSound, netRecorder, micGetOn, micSetOn, micRestart, micSetEcho, micGetRate, micSetRate, micGetBits, micSetBits;
M bendUpdate, bendTrack, trSetLocalRot;
F bendPlayer, bendCan, bendUsing, bendBody, bendLeft, bendRight, bendShoulders;
enum { kNotYet, kHooked, kFailed } rigHook = kNotYet;
C tmpClass, rigidbodyClass, audioSourceClass;

// Unity objects can be destroyed while their C# half still exists.
bool isAlive(Il2CppObject* o) {
    if (!o) return false;
    void* native = nullptr;
    il2cpp::readField(o, cachedPtr, &native);
    return native != nullptr;
}

// Value types are passed by address, and objects directly.
template <class T>
void* arg(T& v) { return &v; }
inline void* arg(Il2CppObject*& v) { return v; }

template <class... T>
Il2CppObject* call(M m, Il2CppObject* self, T... values) {
    void* args[sizeof...(T) + 1]{arg(values)...};
    return m ? invoke(m, self, args).value : nullptr;
}
template <class R, class... T>
std::optional<R> get(M m, Il2CppObject* self, T... values) {
    auto* boxed = call(m, self, values...);
    if (!boxed) return std::nullopt;
    return *static_cast<R*>(il2cpp::unboxRaw(boxed));
}
template <class T>
T field(Il2CppObject* o, F f, T fallback = {}) {
    if (o && f) il2cpp::readField(o, f, &fallback);
    return fallback;
}

Il2CppObject* singleton(F f) {
    auto* o = il2cpp::readStaticObject(f);
    return isAlive(o) ? o : nullptr;
}
Il2CppObject* player() {
    auto* p = call(playerInstance, nullptr);
    return isAlive(p) ? p : nullptr;
}
Il2CppObject* body() {
    auto* p = player();
    auto* b = p ? call(playerBody, p) : nullptr;
    return isAlive(b) ? b : nullptr;
}
Il2CppObject* camera() {
    auto* c = call(cameraMain, nullptr);
    return isAlive(c) ? c : nullptr;
}

std::optional<Pose> poseOf(Il2CppObject* transform) {
    if (!isAlive(transform)) return std::nullopt;
    auto pos = get<Vec3>(trGetPos, transform);
    auto rot = get<Quat>(trGetRot, transform);
    if (!pos || !rot) return std::nullopt;
    return Pose{*pos, *rot};
}

void destroyObject(Il2CppObject* o) {
    if (isAlive(o)) call(objDestroy, nullptr, o);
}

int platformLayer() {
    // The layer the PC menu uses. The player collides with it.
    int layer = get<int>(layerFromName, nullptr, il2cpp::newString("BuilderProp")).value_or(0);
    return layer < 0 ? 0 : layer;
}

}  // namespace

bool init() {
    using il2cpp::findClass, il2cpp::findField, il2cpp::findMethod;
    constexpr auto V3 = "UnityEngine.Vector3", Q = "UnityEngine.Quaternion", COL = "UnityEngine.Color",
                   OBJ = "UnityEngine.Object", STR = "System.String", TYPE = "System.Type",
                   INT = "System.Int32", FLT = "System.Single", BOOL = "System.Boolean";

    goClass = findClass(kCore, "UnityEngine", "GameObject");
    auto* object = findClass(kCore, "UnityEngine", "Object");
    auto* component = findClass(kCore, "UnityEngine", "Component");
    auto* transform = findClass(kCore, "UnityEngine", "Transform");
    auto* rect = findClass(kCore, "UnityEngine", "RectTransform");
    auto* material = findClass(kCore, "UnityEngine", "Material");
    auto* shader = findClass(kCore, "UnityEngine", "Shader");
    auto* layerMask = findClass(kCore, "UnityEngine", "LayerMask");
    auto* cam = findClass(kCore, "UnityEngine", "Camera");
    auto* time = findClass(kCore, "UnityEngine", "Time");
    auto* quality = findClass(kCore, "UnityEngine", "QualitySettings");
    auto* physics = findClass("UnityEngine.PhysicsModule", "UnityEngine", "Physics");
    auto* clip = findClass("UnityEngine.AudioModule", "UnityEngine", "AudioClip");
    auto* listener = findClass("UnityEngine.AudioModule", "UnityEngine", "AudioListener");
    audioSourceClass = findClass("UnityEngine.AudioModule", "UnityEngine", "AudioSource");
    rigidbodyClass = findClass("UnityEngine.PhysicsModule", "UnityEngine", "Rigidbody");
    rendererClass = findClass(kCore, "UnityEngine", "Renderer");
    colliderClass = findClass("UnityEngine.PhysicsModule", "UnityEngine", "Collider");
    tmpClass = findClass("Unity.TextMeshPro", "TMPro", "TextMeshPro");
    auto* net = findClass(kGame, "", "NetworkSystem");
    auto* tagger = findClass(kGame, "", "GorillaTagger");
    auto* poller = findClass(kGame, "", "ControllerInputPoller");
    auto* playerClass = findClass(kGame, "GorillaLocomotion", "GTPlayer");
    auto* sky = findClass(kGame, "", "BetterDayNightManager");
    auto* light = findClass(kGame, "", "GameLightingManager");
    auto* fog = findClass(kGame, "GorillaTag.Rendering", "ZoneShaderSettings");

    bool ok = rendererClass && colliderClass;
    auto need = [&ok](auto& slot, auto* found) { slot = found; ok = ok && found; };

    need(goCreatePrimitive, findMethod(goClass, "CreatePrimitive", {"UnityEngine.PrimitiveType"}));
    need(goGetTransform, findMethod(goClass, "get_transform"));
    need(goGetComponent, findMethod(goClass, "GetComponent", {TYPE}));
    need(goSetLayer, findMethod(goClass, "set_layer", {INT}));
    need(objDestroy, findMethod(object, "Destroy", {OBJ}));
    need(componentGetTransform, findMethod(component, "get_transform"));
    need(trGetPos, findMethod(transform, "get_position"));
    need(trGetRot, findMethod(transform, "get_rotation"));
    need(trSetPos, findMethod(transform, "set_position", {V3}));
    need(trSetRot, findMethod(transform, "set_rotation", {Q}));
    need(trSetScale, findMethod(transform, "set_localScale", {V3}));
    need(rendererGetMaterial, findMethod(rendererClass, "get_material"));
    need(materialSetColor, findMethod(material, "set_color", {COL}));
    need(cachedPtr, findField(object, "m_CachedPtr"));

    need(netInstance, findField(net, "Instance"));
    need(netInRoom, findMethod(net, "get_InRoom"));
    need(netIsPrivate, findMethod(net, "get_SessionIsPrivate"));
    need(netGameMode, findMethod(net, "get_GameModeString"));
    need(taggerInstance, findField(tagger, "_instance"));
    need(leftHandField, findField(tagger, "leftHandTransform"));
    need(rightHandField, findField(tagger, "rightHandTransform"));
    need(headField, findField(tagger, "headCollider"));
    need(pollerInstance, findField(poller, "instance"));
    need(leftGrabField, findField(poller, "leftGrab"));
    need(rightGrabField, findField(poller, "rightGrab"));
    need(xField, findField(poller, "leftControllerPrimaryButton"));
    need(yField, findField(poller, "leftControllerSecondaryButton"));
    need(aField, findField(poller, "rightControllerPrimaryButton"));
    need(bField, findField(poller, "rightControllerSecondaryButton"));
    need(playerUpdate, findMethod(playerClass, "LateUpdate"));

    leftTriggerField = findField(poller, "leftControllerIndexFloat");
    rightTriggerField = findField(poller, "rightControllerIndexFloat");
    leftStickField = findField(poller, "leftControllerPrimary2DAxis");
    rightStickField = findField(poller, "rightControllerPrimary2DAxis");

    shaderFind = findMethod(shader, "Find", {STR});
    materialSetShader = findMethod(material, "set_shader", {"UnityEngine.Shader"});
    goCtor = findMethod(goClass, ".ctor");
    goAddComponent = findMethod(goClass, "AddComponent", {TYPE});
    goSetActive = findMethod(goClass, "SetActive", {BOOL});
    dontDestroy = findMethod(object, "DontDestroyOnLoad", {OBJ});
    layerFromName = findMethod(layerMask, "NameToLayer", {STR});

    tmpSetText = findMethod(tmpClass, "set_text", {STR});
    tmpSetAlignment = findMethod(tmpClass, "set_alignment", {"TMPro.TextAlignmentOptions"});
    tmpSetColor = findMethod(tmpClass, "set_color", {COL});
    tmpSetAutoSize = findMethod(tmpClass, "set_enableAutoSizing", {BOOL});
    tmpSetMinSize = findMethod(tmpClass, "set_fontSizeMin", {FLT});
    tmpSetFontSize = findMethod(tmpClass, "set_fontSize", {FLT});
    rectSetSize = findMethod(rect, "set_sizeDelta", {"UnityEngine.Vector2"});

    playerInstance = findMethod(playerClass, "get_Instance");
    playerTeleport = findMethod(playerClass, "TeleportTo", {V3, Q, BOOL, BOOL});
    playerBody = findMethod(playerClass, "get_playerRigidBody");
    playerTurn = findMethod(playerClass, "Turn", {FLT});
    playerTouching = findMethod(playerClass, "IsHandTouching", {BOOL});
    playerController = findMethod(playerClass, "GetControllerTransform", {BOOL});
    playerScale = findMethod(playerClass, "get_NativeScale");
    tuneField = {findField(playerClass, "maxJumpSpeed"), findField(playerClass, "_jumpMultiplier"),
                 findField(playerClass, "slideControl"), findField(playerClass, "defaultSlideFactor"),
                 findField(playerClass, "iceThreshold")};
    playerSlip = findMethod(playerClass, "SetMaximumSlipThisFrame");
    realTimeField = findField(playerClass, "debugMovement");
    bodySetCollisions = findMethod(rigidbodyClass, "set_detectCollisions", {BOOL});
    frozenField = findField(playerClass, "disableMovement");
    layersField = findField(playerClass, "locomotionEnabledLayers");
    bodyGetVel = findMethod(rigidbodyClass, "get_linearVelocity");
    bodySetVel = findMethod(rigidbodyClass, "set_linearVelocity", {V3});
    physicsRaycast = findMethod(physics, "Raycast", {V3, V3, "UnityEngine.RaycastHit&", FLT, INT});
    tagVibrate = findMethod(tagger, "StartVibration", {BOOL, FLT, FLT});
    netLeave = findMethod(net, "ReturnToSinglePlayer");

    rigClass = findClass(kGame, "", "VRRig");
    auto* map = findClass(kGame, "", "VRMap");
    rigPost = findMethod(rigClass, "PostTick");
    localRig = findField(rigClass, "gLocalRig");
    rigTeleportField = findField(rigClass, "justTeleportedSendsRemaining");
    handSound = findMethod(rigClass, "PlayHandTapLocal", {INT, BOOL, FLT});
    auto* mic = findClass("PhotonVoice", "Photon.Voice.Unity", "Recorder");
    netRecorder = findMethod(net, "get_LocalRecorder");
    micGetOn = findMethod(mic, "get_IsRecording");
    micSetOn = findMethod(mic, "set_IsRecording", {BOOL});
    micRestart = findMethod(mic, "RestartRecording", {BOOL});
    micSetEcho = findMethod(mic, "set_DebugEchoMode", {BOOL});
    micGetRate = findMethod(mic, "get_SamplingRate");
    micSetRate = findMethod(mic, "set_SamplingRate", {"POpusCodec.Enums.SamplingRate"});
    micGetBits = findMethod(mic, "get_Bitrate");
    micSetBits = findMethod(mic, "set_Bitrate", {INT});
    rigParts = {findField(rigClass, "head"), findField(rigClass, "leftHand"), findField(rigClass, "rightHand")};
    mapTarget = findField(map, "rigTarget");
    mapTwist = findField(map, "trackingRotationOffset");
    auto* bender = findClass(kGame, "", "GorillaIK");
    auto* benders = findClass(kGame, "", "GorillaIKMgr");
    bendUpdate = findMethod(benders, "LateUpdate");
    bendPlayer = findField(benders, "playerIK");
    bendTrack = findMethod(bender, "SkeletonUpdate");
    bendCan = findField(bender, "canUseUpdatedIK");
    bendUsing = findField(bender, "usingUpdatedIK");
    bendBody = findField(bender, "targetBodyRot");
    bendLeft = findField(bender, "leftElbowDirection");
    bendRight = findField(bender, "rightElbowDirection");
    bendShoulders = findField(bender, "projectedBodyRotation");
    trSetLocalRot = findMethod(transform, "set_localRotation", {Q});

    timeSetScale = findMethod(time, "set_timeScale", {FLT});
    skyInstance = findField(sky, "instance");
    skySet = findMethod(sky, "SetTimeOfDay", {INT, BOOL});
    skyStep = findMethod(sky, "IncrementTimeOfDay", {INT});
    skyClear = findMethod(sky, "ClearTimeOfDay", {BOOL});
    skyWeather = findMethod(sky, "SetFixedWeather", {"BetterDayNightManager.WeatherType", BOOL});
    skyClearWeather = findMethod(sky, "ClearFixedWeather", {BOOL});
    fogActive = findMethod(fog, "get_activeInstance");
    fogDefaults = findMethod(fog, "get_defaultsInstance");
    fogSet = findMethod(fog, "SetGroundFogValue", {COL, FLT, FLT, FLT});
    fogCopy = findMethod(fog, "CopySettings", {"GorillaTag.Rendering.ZoneShaderSettings", BOOL});
    lightInstance = findField(light, "instance");
    lightField = findField(light, "customVertexLightingEnabled");
    lightSet = findMethod(light, "SetCustomDynamicLightingEnabled", {BOOL});
    cameraMain = findMethod(cam, "get_main");
    cameraGetFar = findMethod(cam, "get_farClipPlane");
    cameraSetFar = findMethod(cam, "set_farClipPlane", {FLT});
    qualityGet = {findMethod(quality, "get_lodBias"), findMethod(quality, "get_globalTextureMipmapLimit"),
                  findMethod(quality, "get_antiAliasing")};
    qualitySet = {findMethod(quality, "set_lodBias", {FLT}),
                  findMethod(quality, "set_globalTextureMipmapLimit", {INT}),
                  findMethod(quality, "set_antiAliasing", {INT})};
    auto* ovr = findClass("Oculus.VR", "", "OVRPlugin");
    rateGet = findMethod(ovr, "get_systemDisplayFrequency");
    rateSet = findMethod(ovr, "set_systemDisplayFrequency", {FLT});
    rateList = findMethod(ovr, "get_systemDisplayFrequenciesAvailable");
    listenerVolume = findMethod(listener, "set_volume", {FLT});
    clipCreate = findMethod(clip, "Create", {STR, INT, INT, INT, BOOL});
    clipSetData = findMethod(clip, "SetData", {"System.Single[]", INT});
    sourcePlay = findMethod(audioSourceClass, "PlayOneShot", {"UnityEngine.AudioClip", FLT});
    return ok;
}

MethodInfo const* updateMethod() { return playerUpdate; }

bool has(Need n) {
    auto quality = [](Quality q) { auto i = static_cast<size_t>(q); return qualityGet[i] && qualitySet[i]; };
    switch (n) {
        case Need::None: return true;
        case Need::Move: return playerInstance && playerBody && bodyGetVel && bodySetVel;
        case Need::Noclip: return has(Need::Move) && bodySetCollisions && layersField;
        case Need::Turn: return playerInstance && playerTurn;
        case Need::Raycast: return has(Need::Move) && physicsRaycast && layersField;
        case Need::Touch: return has(Need::Move) && playerTouching;
        case Need::Jump: return playerInstance && tuneField[0] && tuneField[1];
        case Need::Slide: return playerInstance && tuneField[2] && tuneField[3] && tuneField[4] && playerSlip;
        case Need::Freeze: return playerInstance && frozenField;
        case Need::Arms: return playerInstance;
        case Need::Hands: return playerInstance && playerController;
        case Need::TimeScale: return timeSetScale;
        case Need::Sky: return skyInstance && skySet && skyStep && skyClear;
        case Need::Weather: return skyInstance && skyWeather && skyClearWeather;
        case Need::Fog: return fogActive && fogSet && fogDefaults && fogCopy;
        case Need::Light: return lightInstance && lightField && lightSet;
        case Need::View: return cameraMain && cameraGetFar && cameraSetFar;
        case Need::Lod: return quality(Quality::Lod);
        case Need::Textures: return quality(Quality::TextureLimit);
        case Need::Smoothing: return quality(Quality::AntiAliasing);
        case Need::Volume: return listenerVolume;
        case Need::Physics: return goAddComponent && rigidbodyClass && bodySetVel;
        case Need::Leave: return netLeave;
        case Need::Sounds: return localRig && handSound;
        case Need::Mic: return netRecorder && micGetOn && micSetOn && micRestart && micSetEcho && micGetRate && micSetRate && micGetBits && micSetBits;
        case Need::Rig: return rigHook != kFailed && rigPost && localRig && rigParts[0] && rigParts[1] && rigParts[2] && mapTarget && mapTwist;
    }
    return false;
}

LobbyInfo lobbyInfo() {
    LobbyInfo info;
    auto* net = singleton(netInstance);
    if (!net) return info;
    info.inRoom = il2cpp::unbox<bool>(invoke(netInRoom, net, nullptr, true));
    // The other two fail when there is no room, so only ask when in one.
    if (!info.inRoom.value_or(false)) return info;
    info.isPrivate = il2cpp::unbox<bool>(invoke(netIsPrivate, net, nullptr, true));
    auto mode = invoke(netGameMode, net, nullptr, true);
    if (mode.ok && mode.value) info.gameMode = il2cpp::toString(mode.value);
    return info;
}

void leaveLobby() {
    if (auto* net = singleton(netInstance)) invoke(netLeave, net, nullptr, true);
}

std::optional<Input> input() {
    auto* p = singleton(pollerInstance);
    if (!p) return std::nullopt;
    return Input{field<bool>(p, leftGrabField), field<bool>(p, rightGrabField),
                 field<bool>(p, xField), field<bool>(p, yField),
                 field<bool>(p, aField), field<bool>(p, bField),
                 field<float>(p, leftTriggerField), field<float>(p, rightTriggerField),
                 field<Vec2>(p, leftStickField), field<Vec2>(p, rightStickField)};
}

std::optional<Pose> hand(bool left) {
    return poseOf(field<Il2CppObject*>(singleton(taggerInstance), left ? leftHandField : rightHandField));
}

std::optional<Pose> head() {
    auto* collider = field<Il2CppObject*>(singleton(taggerInstance), headField);
    return isAlive(collider) ? poseOf(call(componentGetTransform, collider)) : std::nullopt;
}

Vec3 velocity() {
    auto* b = body();
    return b ? get<Vec3>(bodyGetVel, b).value_or(Vec3{}) : Vec3{};
}
void setVelocity(Vec3 v) {
    if (auto* b = body()) call(bodySetVel, b, v);
}
Vec3 position() {
    auto* p = player();
    auto pose = p ? poseOf(call(componentGetTransform, p)) : std::nullopt;
    return pose ? pose->pos : Vec3{};
}
void setPosition(Vec3 v) {
    auto* p = player();
    if (!p) return;
    auto* transform = call(componentGetTransform, p);
    auto now = poseOf(transform);
    // The game's own teleport also resets where it thinks the hands were. Without that, a long
    // jump would drag them through every wall on the way.
    if (now && playerTeleport && length(v - now->pos) > 2) call(playerTeleport, p, v, now->rot, false, false);
    else call(trSetPos, transform, v);
}
void turn(float degrees) {
    if (auto* p = player()) call(playerTurn, p, degrees);
}
bool touching(bool leftHand) {
    auto* p = player();
    return p && get<bool>(playerTouching, p, leftHand).value_or(false);
}
float tune(Tune t) { return field<float>(player(), tuneField[static_cast<size_t>(t)]); }
void setTune(Tune t, float value) {
    if (auto* p = player()) il2cpp::writeField(p, tuneField[static_cast<size_t>(t)], &value);
}
void slipThisFrame() {
    if (auto* p = player()) call(playerSlip, p);
}
void setCollisions(bool on) {
    // Two halves: the body is moved by Unity's physics, and the hands and head by the game's own checks
    static bool changed = false;
    static int layers = 0;
    auto* p = player();
    auto* b = body();
    if (!p || !b || on != changed) return;
    changed = !on;
    if (!on) layers = field<int>(p, layersField);
    int use = on ? layers : 0;
    il2cpp::writeField(p, layersField, &use);
    call(bodySetCollisions, b, on);
}
void setFrozen(bool on) {
    if (auto* p = player()) il2cpp::writeField(p, frozenField, &on);
}
void setArmLength(float multiplier) {
    auto* p = player();
    if (!p) return;
    float s = get<float>(playerScale, p).value_or(1) * multiplier;
    call(trSetScale, call(componentGetTransform, p), Vec3{s, s, s});
}

std::optional<Vec3> controller(bool left) {
    auto* p = player();
    auto pose = p ? poseOf(call(playerController, p, left)) : std::nullopt;
    return pose ? std::optional(pose->pos) : std::nullopt;
}
void setController(bool left, Vec3 v) {
    auto* p = player();
    auto* transform = p ? call(playerController, p, left) : nullptr;
    if (isAlive(transform)) call(trSetPos, transform, v);
}

std::optional<Vec3> raycast(Vec3 from, Vec3 direction, float distance, Vec3* normal) {
    int layers = field<int>(player(), layersField, -1);
    if (layers == 0) return std::nullopt;  // Noclip is on
    alignas(8) float hit[64]{};  // RaycastHit is smaller than this and starts with the point, then the normal
    void* args[]{&from, &direction, hit, &distance, &layers};
    if (!il2cpp::unbox<bool>(invoke(physicsRaycast, nullptr, args)).value_or(false)) return std::nullopt;
    if (normal) *normal = {hit[3], hit[4], hit[5]};
    return Vec3{hit[0], hit[1], hit[2]};
}

void vibrate(bool leftHand, float strength, float seconds) {
    if (auto* t = singleton(taggerInstance)) call(tagVibrate, t, leftHand, strength, seconds);
}

// ---- Your monkey ----
namespace {
struct RigParts { Il2CppObject *body, *head, *left, *right; };
std::optional<RigParts> rigTransforms() {
    auto* r = singleton(localRig);
    if (!r || !has(Need::Rig)) return std::nullopt;
    auto target = [r](size_t i) { return field<Il2CppObject*>(field<Il2CppObject*>(r, rigParts[i]), mapTarget); };
    RigParts p{call(componentGetTransform, r), target(0), target(1), target(2)};
    if (!isAlive(p.body) || !isAlive(p.head) || !isAlive(p.left) || !isAlive(p.right)) return std::nullopt;
    return p;
}
using PostTick = void (*)(Il2CppObject*, MethodInfo const*);
PostTick originalPostTick;
void (*beforeRig)();
void (*afterRig)();
bool (*bendRig)();
void postTickHook(Il2CppObject* self, MethodInfo const* m) {  // runs for everyone's monkey
    bool mine = self && self == il2cpp::readStaticObject(localRig);
    if (mine) beforeRig();
    originalPostTick(self, m);
    if (mine) afterRig();
}

bool canBend() {
    return bendUpdate && bendPlayer && bendTrack && bendCan && bendUsing && bendBody && bendLeft && bendRight && bendShoulders && trSetLocalRot;
}
using LateUpdate = void (*)(Il2CppObject*, MethodInfo const*);
LateUpdate originalBend;
// The game reads body tracking and bends everyone's torso and arms in one go. To get in between, it is told
// that body tracking can't be used, after it has been read here.
void bendHook(Il2CppObject* self, MethodInfo const* m) {
    auto* p = singleton(bendPlayer);
    bool ready = p && field<bool>(p, bendCan) && bendRig(), no = false, yes = true;
    if (ready) il2cpp::writeField(p, bendCan, &no);
    originalBend(self, m);
    if (ready) il2cpp::writeField(p, bendCan, &yes);
}
}  // namespace

std::optional<RigPose> rig() {
    auto p = rigTransforms();
    if (!p) return std::nullopt;
    auto body = poseOf(p->body), head = poseOf(p->head), left = poseOf(p->left), right = poseOf(p->right);
    if (!body || !head || !left || !right) return std::nullopt;
    auto twist = [](size_t i) {
        auto d = field<Vec3>(field<Il2CppObject*>(singleton(localRig), rigParts[i]), mapTwist);
        return euler(d.x, d.y, d.z);
    };
    return RigPose{*body, *head, *left, *right, twist(1), twist(2), {}};
}
void setRig(RigPose const& r) {
    auto p = rigTransforms();
    if (!p) return;
    // The body first, because the others are attached to it
    for (auto [t, pose] : {std::pair{p->body, r.body}, {p->head, r.head}, {p->left, r.left}, {p->right, r.right}}) {
        call(trSetPos, t, pose.pos);
        call(trSetRot, t, pose.rot);
    }
}
Torso torso() {
    auto* p = canBend() ? singleton(bendPlayer) : nullptr;
    if (!p || !field<bool>(p, bendUsing)) return {Torso::Straight, {}, {}, {}};
    return {Torso::Held, field<Quat>(p, bendBody), field<Vec3>(p, bendLeft), field<Vec3>(p, bendRight)};
}
void trackTorso() {
    if (auto* p = singleton(bendPlayer)) call(bendTrack, p);
}
void setTorso(Torso const& t) {
    auto* p = singleton(bendPlayer);
    if (!p || t.kind == Torso::Live) return;
    bool use = t.kind == Torso::Held && field<bool>(p, bendUsing);  // never on when the game has it off
    il2cpp::writeField(p, bendUsing, &use);
    if (!use) return;
    Torso copy = t;
    il2cpp::writeField(p, bendBody, &copy.body);
    il2cpp::writeField(p, bendLeft, &copy.leftElbow);
    il2cpp::writeField(p, bendRight, &copy.rightElbow);
    if (auto* s = field<Il2CppObject*>(p, bendShoulders); isAlive(s)) call(trSetLocalRot, s, t.body);
}
void rigTeleported() {
    int sends = 3;
    if (auto* r = singleton(localRig); r && rigTeleportField) il2cpp::writeField(r, rigTeleportField, &sends);
}
void watchRig(void (*before)(), void (*after)(), bool (*bend)()) {
    if (rigHook != kNotYet || !has(Need::Rig) || !singleton(localRig)) return;
    beforeRig = before;
    afterRig = after;
    bendRig = bend;
    originalPostTick = reinterpret_cast<PostTick>(rigPost->methodPointer);
    rigHook = il2cpp::replaceVirtual(rigClass, rigPost, reinterpret_cast<void*>(postTickHook)) ? kHooked : kFailed;
    if (rigHook == kFailed) LOGE("couldn't follow your monkey's pose, so the Rig tab stays off");
    else LOGI("rig ready");
    if (rigHook != kHooked) return;
    if (canBend()) il2cpp::replaceMessage(bendUpdate, reinterpret_cast<void*>(bendHook), reinterpret_cast<void**>(&originalBend));
    else LOGE("couldn't follow body tracking, so some rig mods look wrong while it's on");
}

void setTimeScale(float s) {
    call(timeSetScale, nullptr, s);
    // Otherwise your hands keep moving you in real time while everything else speeds up or slows down
    bool scaled = s != 1;
    if (auto* p = player(); p && realTimeField) il2cpp::writeField(p, realTimeField, &scaled);
}
void setTimeOfDay(int index) {
    if (auto* s = singleton(skyInstance)) call(skySet, s, index, true);
}
void stepTimeOfDay(int change) {
    if (auto* s = singleton(skyInstance)) call(skyStep, s, change);
}
void resetTimeOfDay() {
    if (auto* s = singleton(skyInstance)) call(skyClear, s, true);
}
void setRain(bool on) {
    int weather = on;  // WeatherType: None, Raining
    if (auto* s = singleton(skyInstance)) call(skyWeather, s, weather, true);
}
void resetWeather() {
    if (auto* s = singleton(skyInstance)) call(skyClearWeather, s, true);
}
void setFog(Color c, float fade, float height, float heightFade) {
    auto* f = call(fogActive, nullptr);
    if (isAlive(f)) call(fogSet, f, c, fade, height, heightFade);
}
void resetFog() {
    auto *f = call(fogActive, nullptr), *defaults = call(fogDefaults, nullptr);
    if (isAlive(f) && isAlive(defaults)) call(fogCopy, f, defaults, false);
}
void setFullbright(bool on) {
    static bool wasLit = false;
    auto* l = singleton(lightInstance);
    if (!l) return;
    bool lit = field<bool>(l, lightField);
    if (on ? lit : wasLit) call(lightSet, l, !on);
    wasLit = on && (wasLit || lit);
}
float viewDistance() {
    auto* c = camera();
    return c ? get<float>(cameraGetFar, c).value_or(500) : 500;
}
void setViewDistance(float d) {
    if (auto* c = camera()) call(cameraSetFar, c, d);
}
float quality(Quality q) {
    auto* m = qualityGet[static_cast<size_t>(q)];
    if (q == Quality::Lod) return get<float>(m, nullptr).value_or(1);
    return static_cast<float>(get<int>(m, nullptr).value_or(0));
}
void setQuality(Quality q, float value) {
    auto* m = qualitySet[static_cast<size_t>(q)];
    if (q == Quality::Lod) call(m, nullptr, value);
    else call(m, nullptr, static_cast<int>(value));
}
float displayRate() { return get<float>(rateGet, nullptr).value_or(0); }
std::vector<float> displayRates() { return il2cpp::readFloatArray(call(rateList, nullptr)); }
void setDisplayRate(float hz) { call(rateSet, nullptr, hz); }
void setVolume(float v) { call(listenerVolume, nullptr, v); }

void playClick(int sound, float volume) {
    if (!goCtor || !goAddComponent || !clipCreate || !clipSetData || !sourcePlay) return;
    static il2cpp::Ref source;
    static std::array<il2cpp::Ref, std::size(kSounds)> clips;
    if (!isAlive(source.get())) {
        auto* go = il2cpp::newObject(goClass);
        if (!invoke(goCtor, go).ok) return;
        call(dontDestroy, nullptr, go);
        source = il2cpp::Ref(call(goAddComponent, go, il2cpp::typeObject(audioSourceClass)));
    }
    auto& clip = clips[static_cast<size_t>(sound)];
    if (!isAlive(clip.get())) {
        auto const& s = kSounds[sound];
        int count = static_cast<int>(s.samples.size());
        auto* made = call(clipCreate, nullptr, il2cpp::newString(s.name), count, 1, s.rate, false);
        auto* data = il2cpp::newFloatArray(s.samples.data(), s.samples.size());
        if (!isAlive(made) || !data) return;
        clip = il2cpp::Ref(made);
        call(clipSetData, made, data, 0);
    }
    if (auto* s = source.get(); isAlive(s)) call(sourcePlay, s, clip.get(), volume);
}

void playGameSound(int id, bool left, float volume) {
    if (auto* r = singleton(localRig)) call(handSound, r, id, left, volume);
}

namespace {
Il2CppObject* recorder() {
    auto* net = has(Need::Mic) ? singleton(netInstance) : nullptr;
    auto* r = net ? call(netRecorder, net) : nullptr;
    return isAlive(r) ? r : nullptr;
}
}  // namespace
std::optional<bool> micRecording() {
    auto* r = recorder();
    return r ? get<bool>(micGetOn, r) : std::nullopt;
}
void setMicRecording(bool on) { if (auto* r = recorder()) call(micSetOn, r, on); }
void restartMic() { if (auto* r = recorder()) call(micRestart, r, true); }
void setMicEcho(bool on) { if (auto* r = recorder()) call(micSetEcho, r, on); }
std::optional<MicQuality> micQuality() {
    auto* r = recorder();
    auto rate = r ? get<int>(micGetRate, r) : std::nullopt, bits = r ? get<int>(micGetBits, r) : std::nullopt;
    if (!rate || !bits) return std::nullopt;
    return MicQuality{*rate, *bits};
}
void setMicQuality(MicQuality q) {
    auto* r = recorder();
    if (!r) return;
    call(micSetRate, r, q.rate);
    call(micSetBits, r, q.bits);
}

Object Object::shape(Shape s, Vec3 size, Color color, bool solid) {
    Object o;
    auto* go = call(goCreatePrimitive, nullptr, static_cast<int>(s));
    if (!go) return o;
    o.object_ = il2cpp::Ref(go);
    o.transform_ = il2cpp::Ref(call(goGetTransform, go));
    o.setSize(size);
    if (solid) call(goSetLayer, go, platformLayer());
    else destroyObject(call(goGetComponent, go, il2cpp::typeObject(colliderClass)));

    if (auto* renderer = call(goGetComponent, go, il2cpp::typeObject(rendererClass))) {
        auto* mat = call(rendererGetMaterial, renderer);
        o.material_ = il2cpp::Ref(mat);
        auto* shader = call(shaderFind, nullptr, il2cpp::newString("Universal Render Pipeline/Unlit"));
        if (mat && isAlive(shader)) call(materialSetShader, mat, shader);
        o.setColor(color);
    }
    return o;
}

Object Object::text(Vec2 size, Color color, bool topLeft) {
    Object o;
    if (!goCtor || !goAddComponent || !tmpClass || !tmpSetText) return o;
    auto* go = il2cpp::newObject(goClass);
    if (!invoke(goCtor, go).ok) return o;
    o.object_ = il2cpp::Ref(go);
    auto* label = call(goAddComponent, go, il2cpp::typeObject(tmpClass));
    if (!label) return o;
    o.label_ = il2cpp::Ref(label);
    // Read after AddComponent: TextMeshPro swaps the Transform for a RectTransform.
    auto* rect = call(goGetTransform, go);
    o.transform_ = il2cpp::Ref(rect);
    call(rectSetSize, rect, size);
    call(tmpSetAlignment, label, topLeft ? kAlignTopLeft : kAlignCenter);
    call(tmpSetColor, label, color);
    if (tmpSetAutoSize && tmpSetMinSize && rectSetSize) {
        call(tmpSetFontSize, label, 1.0f);
        call(tmpSetMinSize, label, 0.0f);
        call(tmpSetAutoSize, label, true);
    } else {
        call(tmpSetFontSize, label, size.y * 6);
    }
    return o;
}

bool Object::alive() const { return isAlive(object_.get()); }

void Object::destroy() {
    destroyObject(material_.get());  // Renderer.material makes a copy that we own
    destroyObject(object_.get());
    *this = Object();
}

void Object::setPose(Pose p) {
    auto* t = transform_.get();
    if (!isAlive(t)) return;
    call(trSetPos, t, p.pos);
    call(trSetRot, t, p.rot);
}

void Object::setSize(Vec3 size) {
    if (auto* t = transform_.get(); isAlive(t)) call(trSetScale, t, size);
}

void Object::setColor(Color c) {
    if (auto* m = material_.get(); isAlive(m)) call(materialSetColor, m, c);
    if (auto* l = label_.get(); isAlive(l)) call(tmpSetColor, l, c);
}

void Object::setVisible(bool on) {
    if (auto* o = object_.get(); isAlive(o)) call(goSetActive, o, on);
}

void Object::setText(std::string const& s) {
    if (auto* l = label_.get(); isAlive(l)) call(tmpSetText, l, il2cpp::newString(s));
}

void Object::addPhysics(Vec3 velocity) {
    auto* o = object_.get();
    if (!isAlive(o)) return;
    auto* rb = call(goAddComponent, o, il2cpp::typeObject(rigidbodyClass));
    if (isAlive(rb)) call(bodySetVel, rb, velocity);
}

}  // namespace game
