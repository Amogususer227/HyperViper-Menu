// SPDX-License-Identifier: GPL-3.0-or-later
#include "game.hpp"

#include <algorithm>
#include <array>
#include <cstring>

#include "log.hpp"

using il2cpp::invoke;

namespace game {
namespace {

using M = MethodInfo const*;
using F = FieldInfo*;
using C = Il2CppClass*;
using O = Il2CppObject*;

constexpr auto kCore = "UnityEngine.CoreModule", kPhysics = "UnityEngine.PhysicsModule", kUnity = "UnityEngine", kGame = "AnimalCompany";
constexpr int kMap = ~(1 << 15);  // everything but the player's own body

M playerBody, playerGravity, playerTurn, playerGetSize, playerSetSize;
M netLocal, netTeleport, netGetSize, netSetSize, netSpawned, netRunner, runnerSession, sessionCount, sessionName;
M appState, stateSession, sessionCode, programCtor, programSubmit;
M goCtor, goPrimitive, goTransform, goGet, goAdd, goActive, goLayer, objDestroy, objKeep, componentTransform, getPos, getRot, setPos, setRot, setScale;
M bodyGetVel, bodySetVel, bodyCollide, ray6, ray5, timeDelta, timeFrame, deviceAt, readBool, readFloat, readStick;
M shaderFind, materialCtor, materialShader, materialColor, materialTexture, rendererMaterial, rendererSetMaterial, rendererOrder, materialQueue;
M meshCtor, meshAt, meshUv, meshColor, meshColor32, meshTriangles, meshSetTriangles, meshDynamic, filterMesh;
M textureCtor, texturePixels, texturePixelsLevel, textureColors, textureRaw, textureApply, textureApply2;
M lightGet, lightSet, modeGet, modeSet, fogGet, fogSet, colorSpace;
F cachedPtr, headField, leftField, rightField, leftTracked, rightTracked, layersField;
C goClass, programClass, rendererClass, meshRendererClass, filterClass, colliderClass, meshClass, textureClass, materialClass, vec3Class, vec2Class, colorClass,
    color32Class, intClass, byteClass;
std::array<M, 7> numberGet{}, numberSet{};
F jumpSpeed, jumpMultiplier;
O self;
int savedLayers = 0;
bool layersSaved = false;

// Unity objects can be destroyed while their C# half still exists.
bool isAlive(O o) {
    if (!o) return false;
    void* native = nullptr;
    il2cpp::readField(o, cachedPtr, &native);
    return native != nullptr;
}
template <class T>
void* arg(T& v) { return &v; }
inline void* arg(O& v) { return v; }
template <class... T>
O call(M m, O on, T... values) {
    void* args[sizeof...(T) + 1]{arg(values)...};
    return m ? invoke(m, on, args).value : nullptr;
}
template <class R, class... T>
std::optional<R> get(M m, O on, T... values) {
    auto* boxed = call(m, on, values...);
    if (!boxed) return std::nullopt;
    return *static_cast<R*>(il2cpp::unboxRaw(boxed));
}
O objectField(F f) {
    O o = nullptr;
    if (self && f) il2cpp::readField(self, f, &o);
    return isAlive(o) ? o : nullptr;
}
O body() {
    auto* b = self ? call(playerBody, self) : nullptr;
    return isAlive(b) ? b : nullptr;
}
O localNet() {
    auto* n = call(netLocal, nullptr);
    return isAlive(n) ? n : nullptr;
}
std::optional<Pose> poseOf(O transform) {
    if (!transform) return std::nullopt;
    auto pos = get<Vec3>(getPos, transform);
    auto rot = get<Quat>(getRot, transform);
    if (!pos || !rot) return std::nullopt;
    return Pose{*pos, *rot};
}
O findShader(std::initializer_list<char const*> names) {
    for (auto* n : names)
        if (auto* s = call(shaderFind, nullptr, il2cpp::newString(n)); isAlive(s)) return s;
    return nullptr;
}
template <class T>
void fill(O array, std::vector<T> const& from) { std::memcpy(il2cpp::arrayData(array), from.data(), from.size() * sizeof(T)); }

}  // namespace

bool init() {
    using il2cpp::findClass, il2cpp::findField, il2cpp::findMethod;
    constexpr auto V3 = "UnityEngine.Vector3", Q = "UnityEngine.Quaternion", COL = "UnityEngine.Color", OBJ = "UnityEngine.Object",
                   STR = "System.String", TYPE = "System.Type", INT = "System.Int32", FLT = "System.Single", BOOL = "System.Boolean";
    auto unity = [](char const* name) { return findClass(kCore, kUnity, name); };
    auto ac = [](char const* name) { return findClass(kGame, kGame, name); };
    bool ok = true;
    auto need = [&ok](auto& slot, auto* found) { slot = found; ok = ok && found; };

    // Unity
    auto *object = unity("Object"), *component = unity("Component"), *transform = unity("Transform"), *shader = unity("Shader"),
         *time = unity("Time"), *render = unity("RenderSettings"), *quality = unity("QualitySettings");
    auto *physics = findClass(kPhysics, kUnity, "Physics"), *rigid = findClass(kPhysics, kUnity, "Rigidbody");
    need(goClass, unity("GameObject"));
    need(rendererClass, unity("Renderer"));
    need(meshRendererClass, unity("MeshRenderer"));
    need(filterClass, unity("MeshFilter"));
    need(meshClass, unity("Mesh"));
    need(textureClass, unity("Texture2D"));
    need(materialClass, unity("Material"));
    need(vec3Class, unity("Vector3"));
    need(vec2Class, unity("Vector2"));
    need(colorClass, unity("Color"));
    need(color32Class, unity("Color32"));
    need(colliderClass, findClass(kPhysics, kUnity, "Collider"));
    need(intClass, findClass("mscorlib", "System", "Int32"));
    byteClass = findClass("mscorlib", "System", "Byte");

    need(cachedPtr, findField(object, "m_CachedPtr"));
    need(goCtor, findMethod(goClass, ".ctor"));
    need(goTransform, findMethod(goClass, "get_transform"));
    need(goGet, findMethod(goClass, "GetComponent", {TYPE}));
    need(goAdd, findMethod(goClass, "AddComponent", {TYPE}));
    need(goActive, findMethod(goClass, "SetActive", {BOOL}));
    need(objDestroy, findMethod(object, "Destroy", {OBJ}));
    need(objKeep, findMethod(object, "DontDestroyOnLoad", {OBJ}));
    need(componentTransform, findMethod(component, "get_transform"));
    need(getPos, findMethod(transform, "get_position"));
    need(getRot, findMethod(transform, "get_rotation"));
    need(setPos, findMethod(transform, "set_position", {V3}));
    need(setRot, findMethod(transform, "set_rotation", {Q}));
    need(setScale, findMethod(transform, "set_localScale", {V3}));
    goPrimitive = findMethod(goClass, "CreatePrimitive", {"UnityEngine.PrimitiveType"});
    goLayer = findMethod(goClass, "set_layer", {INT});

    need(shaderFind, findMethod(shader, "Find", {STR}));
    need(materialCtor, findMethod(materialClass, ".ctor", {"UnityEngine.Shader"}));
    materialShader = findMethod(materialClass, "set_shader", {"UnityEngine.Shader"});
    materialColor = findMethod(materialClass, "set_color", {COL});
    materialQueue = findMethod(materialClass, "set_renderQueue", {INT});
    need(materialTexture, findMethod(materialClass, "set_mainTexture", {"UnityEngine.Texture"}));
    rendererMaterial = findMethod(rendererClass, "get_material");
    rendererSetMaterial = findMethod(rendererClass, "set_sharedMaterial", {"UnityEngine.Material"});
    if (!rendererSetMaterial) need(rendererSetMaterial, findMethod(rendererClass, "set_material", {"UnityEngine.Material"}));
    rendererOrder = findMethod(rendererClass, "set_sortingOrder", {INT});

    need(meshCtor, findMethod(meshClass, ".ctor"));
    need(meshAt, findMethod(meshClass, "set_vertices", {"UnityEngine.Vector3[]"}));
    need(meshUv, findMethod(meshClass, "set_uv", {"UnityEngine.Vector2[]"}));
    meshColor = findMethod(meshClass, "set_colors", {"UnityEngine.Color[]"});
    meshColor32 = findMethod(meshClass, "set_colors32", {"UnityEngine.Color32[]"});
    meshTriangles = findMethod(meshClass, "set_triangles", {"System.Int32[]"});
    if (!meshTriangles) meshSetTriangles = findMethod(meshClass, "SetTriangles", {"System.Int32[]", INT});
    ok = ok && (meshColor || meshColor32) && (meshTriangles || meshSetTriangles);
    meshDynamic = findMethod(meshClass, "MarkDynamic");
    need(filterMesh, findMethod(filterClass, "set_sharedMesh", {"UnityEngine.Mesh"}));

    need(textureCtor, findMethod(textureClass, ".ctor", {INT, INT, "UnityEngine.TextureFormat", BOOL}));
    texturePixels = findMethod(textureClass, "SetPixels32", {"UnityEngine.Color32[]"});
    if (!texturePixels) texturePixelsLevel = findMethod(textureClass, "SetPixels32", {"UnityEngine.Color32[]", INT});
    if (!texturePixels && !texturePixelsLevel) textureRaw = byteClass ? findMethod(textureClass, "LoadRawTextureData", {"System.Byte[]"}) : nullptr;
    if (!texturePixels && !texturePixelsLevel && !textureRaw) textureColors = findMethod(textureClass, "SetPixels", {"UnityEngine.Color[]"});
    ok = ok && (texturePixels || texturePixelsLevel || textureRaw || textureColors);
    textureApply = findMethod(textureClass, "Apply");
    if (!textureApply) need(textureApply2, findMethod(textureClass, "Apply", {BOOL, BOOL}));

    need(timeDelta, findMethod(time, "get_deltaTime"));
    timeFrame = findMethod(time, "get_frameCount");
    auto* devices = findClass("UnityEngine.XRModule", "UnityEngine.XR", "InputDevices");
    need(deviceAt, findMethod(devices, "GetDeviceAtXRNode", {"UnityEngine.XR.XRNode"}));
    need(readBool, findMethod(devices, "TryGetFeatureValue_bool", {"System.UInt64", STR, "System.Boolean&"}));
    need(readFloat, findMethod(devices, "TryGetFeatureValue_float", {"System.UInt64", STR, "System.Single&"}));
    need(readStick, findMethod(devices, "TryGetFeatureValue_Vector2f", {"System.UInt64", STR, "UnityEngine.Vector2&"}));

    // The player
    auto* player = ac("GorillaLocomotion");
    need(playerBody, findMethod(player, "get_playerRigidbody"));
    need(headField, findField(player, "headFollower"));
    need(leftField, findField(player, "leftHandFollower"));
    need(rightField, findField(player, "rightHandFollower"));
    leftTracked = findField(player, "leftHandTransform");
    rightTracked = findField(player, "rightHandTransform");
    layersField = findField(player, "locomotionEnabledLayers");
    jumpSpeed = findField(player, "maxJumpSpeed");
    jumpMultiplier = findField(player, "jumpMultiplier");
    playerGravity = findMethod(player, "get_currentGravity");
    playerTurn = findMethod(player, "Turn", {FLT, FLT, FLT, BOOL});
    playerGetSize = findMethod(player, "get_playerScale");
    playerSetSize = findMethod(player, "set_playerScale", {FLT});
    bodyGetVel = findMethod(rigid, "get_linearVelocity");
    bodySetVel = findMethod(rigid, "set_linearVelocity", {V3});
    if (!bodyGetVel) bodyGetVel = findMethod(rigid, "get_velocity");
    if (!bodySetVel) bodySetVel = findMethod(rigid, "set_velocity", {V3});
    bodyCollide = findMethod(rigid, "set_detectCollisions", {BOOL});
    ray6 = findMethod(physics, "Raycast", {V3, V3, "UnityEngine.RaycastHit&", FLT, INT, "UnityEngine.QueryTriggerInteraction"});
    if (!ray6) ray5 = findMethod(physics, "Raycast", {V3, V3, "UnityEngine.RaycastHit&", FLT, INT});

    // The room. Without these the menu can't know it is alone, so mods would never turn on.
    auto* net = ac("NetPlayer");
    need(netLocal, findMethod(net, "get_localPlayer"));
    netTeleport = findMethod(net, "RPC_Teleport", {V3});
    netGetSize = findMethod(net, "get_playerScale");
    netSetSize = findMethod(net, "set_playerScale", {FLT});
    netSpawned = findMethod(net, "get_spawnedPlayers");
    need(netRunner, findMethod(net, "get_Runner"));
    need(runnerSession, findMethod(findClass("Fusion.Runtime", "Fusion", "NetworkRunner"), "get_SessionInfo"));
    auto* session = findClass("Fusion.Runtime", "Fusion", "SessionInfo");
    need(sessionCount, findMethod(session, "get_PlayerCount"));
    sessionName = findMethod(session, "get_Name");
    need(appState, findMethod(ac("App"), "get_state"));
    need(stateSession, findMethod(ac("AppState"), "get_netSession"));
    need(sessionCode, findMethod(ac("NetSessionState"), "get_roomCode"));
    programClass = ac("RoomJoinComputerProgram");
    programCtor = findMethod(programClass, ".ctor");
    programSubmit = findMethod(programClass, "OnSubmitCommand", {STR});

    // The view
    lightGet = findMethod(render, "get_ambientLight");
    lightSet = findMethod(render, "set_ambientLight", {COL});
    modeGet = findMethod(render, "get_ambientMode");
    modeSet = findMethod(render, "set_ambientMode", {"UnityEngine.Rendering.AmbientMode"});
    fogGet = findMethod(render, "get_fog");
    fogSet = findMethod(render, "set_fog", {BOOL});
    colorSpace = findMethod(quality, "get_activeColorSpace");
    auto* xr = findClass("UnityEngine.VRModule", "UnityEngine.XR", "XRSettings");
    auto* ears = findClass("UnityEngine.AudioModule", kUnity, "AudioListener");
    auto pair = [&](Number n, C c, char const* name) {
        auto i = static_cast<size_t>(n);
        numberGet[i] = findMethod(c, (std::string("get_") + name).c_str());
        numberSet[i] = findMethod(c, (std::string("set_") + name).c_str(), {FLT});
    };
    pair(Number::Shadows, quality, "shadowDistance");
    pair(Number::Detail, quality, "lodBias");
    pair(Number::Sharpness, xr, "eyeTextureResolutionScale");
    pair(Number::Volume, ears, "volume");
    return ok;
}

MethodInfo const* updateMethod() {
    auto* player = il2cpp::findClass(kGame, kGame, "GorillaLocomotion");
    auto* m = il2cpp::findMethod(player, "FixedUpdate");
    return m ? m : il2cpp::findMethod(player, "Update");
}
void setPlayer(O p) { self = isAlive(p) ? p : nullptr; }

bool has(Need n) {
    auto both = [](Number v) { auto i = static_cast<size_t>(v); return numberGet[i] && numberSet[i]; };
    switch (n) {
        case Need::None: return true;
        case Need::Move: return bodyGetVel && bodySetVel;
        case Need::Body: return has(Need::Move) && bodyCollide;
        case Need::Ray: return has(Need::Move) && (ray6 || ray5);
        case Need::Touch: return has(Need::Ray) && goPrimitive;
        case Need::Turn: return playerTurn;
        case Need::Speed: return jumpSpeed && jumpMultiplier;
        case Need::Teleport: return has(Need::Ray) && netTeleport;
        case Need::Size: return playerGetSize && playerSetSize;
        case Need::Arms: return leftTracked && rightTracked;
        case Need::Light: return lightGet && lightSet && modeGet && modeSet;
        case Need::Fog: return fogGet && fogSet;
        case Need::Shadows: return both(Number::Shadows);
        case Need::Detail: return both(Number::Detail);
        case Need::Sharpness: return both(Number::Sharpness);
        case Need::Volume: return both(Number::Volume);
    }
    return false;
}

RoomInfo room() {
    RoomInfo info;
    auto* net = localNet();
    auto* runner = net ? call(netRunner, net) : nullptr;
    auto* session = isAlive(runner) ? call(runnerSession, runner) : nullptr;
    if (!session) return info;
    auto* state = call(appState, nullptr);
    auto* joined = state ? call(stateSession, state) : nullptr;
    auto* code = joined ? call(sessionCode, joined) : nullptr;
    if (code) {  // a box around the text, whose exact type depends on the game version
        static C known = nullptr;
        static M value = nullptr;
        if (auto* c = il2cpp::classOf(code); c != known) {
            known = c;
            value = il2cpp::findMethod(c, "get_value");
        }
        info.code = il2cpp::toString(call(value, code));
    }
    info.players = get<int>(sessionCount, session).value_or(-1);
    // Also count the bodies in the room, and believe whichever is higher.
    if (auto* bodies = info.players > 0 ? call(netSpawned, nullptr) : nullptr) {
        static M count = il2cpp::findMethod(il2cpp::classOf(bodies), "get_Count");
        info.players = std::max(info.players, get<int>(count, bodies).value_or(0));
    }
    return info;
}

bool canJoin() { return programClass && programCtor && programSubmit; }
bool join(std::string const& code) {
    if (!canJoin()) return false;
    // The same thing the room computer in the game does when you type a code
    static il2cpp::Ref program;
    if (!program.get()) {
        auto* made = il2cpp::newObject(programClass);
        if (!made || !invoke(programCtor, made).ok) return false;
        program = il2cpp::Ref(made);
    }
    void* args[]{il2cpp::newString(code)};
    return invoke(programSubmit, program.get(), args).ok;
}

Input input() {
    struct Device { uint64_t id = 0; bool known = false; };
    Input in;
    for (bool left : {true, false}) {
        auto d = get<Device>(deviceAt, nullptr, left ? 4 : 5);  // XRNode
        if (!d || !d->known) continue;
        auto read = [&](M m, char const* name, auto& out) {
            uint64_t id = d->id;
            void* args[]{&id, il2cpp::newString(name), &out};
            invoke(m, nullptr, args);
        };
        read(readBool, "PrimaryButton", left ? in.x : in.a);
        read(readBool, "SecondaryButton", left ? in.y : in.b);
        read(readBool, "Primary2DAxisClick", left ? in.leftStickIn : in.rightStickIn);
        read(readFloat, "Grip", left ? in.leftGrip : in.rightGrip);
        read(readFloat, "Trigger", left ? in.leftTrigger : in.rightTrigger);
        read(readStick, "Primary2DAxis", left ? in.leftStick : in.rightStick);
    }
    return in;
}
float frameTime() { return std::clamp(get<float>(timeDelta, nullptr).value_or(0.014f), 0.001f, 0.1f); }
int frameCount() { return get<int>(timeFrame, nullptr).value_or(0); }

std::optional<Pose> head() { return poseOf(objectField(headField)); }
std::optional<Pose> hand(bool left) {
    auto at = poseOf(objectField(left ? leftField : rightField));
    if (at)
        if (auto t = poseOf(objectField(left ? leftTracked : rightTracked))) at->rot = t->rot;
    return at;
}
std::optional<Vec3> trackedHand(bool left) {
    auto* t = objectField(left ? leftTracked : rightTracked);
    return t ? get<Vec3>(getPos, t) : std::nullopt;
}
void setTrackedHand(bool left, Vec3 at) {
    if (auto* t = objectField(left ? leftTracked : rightTracked)) call(setPos, t, at);
}
Vec3 position() {
    auto* b = body();
    return b ? get<Vec3>(getPos, call(componentTransform, b)).value_or(Vec3{}) : Vec3{};
}
void move(Vec3 to) {
    if (auto* b = body()) call(setPos, call(componentTransform, b), to);
}
void teleport(Vec3 to) {
    if (auto* n = localNet()) call(netTeleport, n, to);
    setVelocity({});
}
Vec3 velocity() {
    auto* b = body();
    return b ? get<Vec3>(bodyGetVel, b).value_or(Vec3{}) : Vec3{};
}
void setVelocity(Vec3 v) {
    if (auto* b = body()) call(bodySetVel, b, v);
}
Vec3 gravity() { return (self ? get<Vec3>(playerGravity, self) : std::nullopt).value_or(Vec3{0, -9.81f, 0}); }
void setCollisions(bool on) {
    if (auto* b = body()) call(bodyCollide, b, on);
    if (!self || !layersField) return;
    // What the hands can push against
    if (!on && !layersSaved) il2cpp::readField(self, layersField, &savedLayers);
    int layers = on ? savedLayers : 0;
    if (!on || layersSaved) il2cpp::writeField(self, layersField, &layers);
    layersSaved = !on;
}
void turn(float degrees) {
    if (self) call(playerTurn, self, 0.0f, degrees, 0.0f, true);
}
std::optional<Hit> raycast(Vec3 from, Vec3 direction, float distance) {
    struct { Vec3 point, normal; uint32_t face; float distance; char rest[64]; } hit{};  // starts like UnityEngine.RaycastHit
    int layers = kMap, ignoreTriggers = 1;
    void* args[]{&from, &direction, &hit, &distance, &layers, &ignoreTriggers};
    auto* m = ray6 ? ray6 : ray5;
    if (!m || !il2cpp::unbox<bool>(invoke(m, nullptr, args)).value_or(false)) return std::nullopt;
    return Hit{hit.point, hit.normal, hit.distance};
}

std::optional<float> number(Number n) {
    if (n == Number::JumpSpeed || n == Number::JumpMultiplier) {
        auto* f = n == Number::JumpSpeed ? jumpSpeed : jumpMultiplier;
        float v = 0;
        if (!self || !f) return std::nullopt;
        il2cpp::readField(self, f, &v);
        return v;
    }
    if (n == Number::Size) return self ? get<float>(playerGetSize, self) : std::nullopt;
    return get<float>(numberGet[static_cast<size_t>(n)], nullptr);
}
void setNumber(Number n, float value) {
    if (n == Number::JumpSpeed || n == Number::JumpMultiplier) {
        if (auto* f = n == Number::JumpSpeed ? jumpSpeed : jumpMultiplier; self && f) il2cpp::writeField(self, f, &value);
    } else if (n == Number::Size) {
        if (self) call(playerSetSize, self, value);
        if (auto* net = localNet()) call(netSetSize, net, value);
    } else {
        call(numberSet[static_cast<size_t>(n)], nullptr, value);
    }
}
std::optional<Light> light() {
    auto color = get<Color>(lightGet, nullptr);
    auto mode = get<int>(modeGet, nullptr);
    if (!color || !mode) return std::nullopt;
    return Light{*color, *mode};
}
void setLight(Light l) {
    call(modeSet, nullptr, l.mode);
    call(lightSet, nullptr, l.color);
}
std::optional<bool> fog() { return get<bool>(fogGet, nullptr); }
void setFog(bool on) { call(fogSet, nullptr, on); }

Object Object::shape(Shape s, Vec3 size, Color color, bool solid) {
    Object o;
    auto* go = call(goPrimitive, nullptr, static_cast<int>(s));
    if (!go) return o;
    o.object_ = il2cpp::Ref(go);
    o.transform_ = il2cpp::Ref(call(goTransform, go));
    o.setSize(size);
    if (!solid)
        if (auto* c = call(goGet, go, il2cpp::typeObject(colliderClass)); isAlive(c)) call(objDestroy, nullptr, c);
    if (auto* r = call(goGet, go, il2cpp::typeObject(rendererClass)); isAlive(r)) {
        auto* m = call(rendererMaterial, r);
        o.material_ = il2cpp::Ref(m);
        auto* shader = findShader({"Universal Render Pipeline/Unlit", "Universal Render Pipeline/Lit", "Sprites/Default"});
        if (m && shader) call(materialShader, m, shader);
        o.setColor(color);
    }
    return o;
}
bool Object::alive() const { return isAlive(object_.get()); }
void Object::destroy() {
    for (auto* r : {&material_, &object_})
        if (auto* o = r->get(); isAlive(o)) call(objDestroy, nullptr, o);
    *this = Object();
}
void Object::setPose(Pose p) {
    auto* t = transform_.get();
    if (!isAlive(t)) return;
    call(setPos, t, p.pos);
    call(setRot, t, p.rot);
}
void Object::setSize(Vec3 size) {
    if (auto* t = transform_.get(); isAlive(t)) call(setScale, t, size);
}
void Object::setColor(Color c) {
    if (auto* m = material_.get(); isAlive(m)) call(materialColor, m, c);
}
void Object::setVisible(bool on) {
    if (auto* o = object_.get(); isAlive(o)) call(goActive, o, on);
}

bool Panel::create(unsigned char const* pixels, int width, int height) {
    auto* shader = findShader({"Sprites/Default", "UI/Default"});
    if (!shader) { LOGE("no shader to draw the menu with"); return false; }
    auto count = static_cast<size_t>(width) * static_cast<size_t>(height);
    il2cpp::Ref texture(il2cpp::newObject(textureClass));
    if (constexpr int kRgba32 = 4; true) call(textureCtor, texture.get(), width, height, kRgba32, false);
    if (!isAlive(texture.get())) { LOGE("couldn't make the menu's picture"); return false; }
    if (textureColors) {
        il2cpp::Ref colors(il2cpp::newArray(colorClass, count));
        auto* to = static_cast<Color*>(il2cpp::arrayData(colors.get()));
        for (size_t i = 0; i < count; i++) to[i] = {pixels[i * 4] / 255.0f, pixels[i * 4 + 1] / 255.0f, pixels[i * 4 + 2] / 255.0f, pixels[i * 4 + 3] / 255.0f};
        call(textureColors, texture.get(), colors.get());
    } else {
        il2cpp::Ref data(textureRaw ? il2cpp::newArray(byteClass, count * 4) : il2cpp::newArray(color32Class, count));
        std::memcpy(il2cpp::arrayData(data.get()), pixels, count * 4);
        if (texturePixels) call(texturePixels, texture.get(), data.get());
        else if (texturePixelsLevel) call(texturePixelsLevel, texture.get(), data.get(), 0);
        else call(textureRaw, texture.get(), data.get());
    }
    if (textureApply) call(textureApply, texture.get());
    else call(textureApply2, texture.get(), false, false);

    il2cpp::Ref material(il2cpp::newObject(materialClass));
    call(materialCtor, material.get(), shader);
    call(materialTexture, material.get(), texture.get());
    call(materialQueue, material.get(), 4000);  // after everything else
    mesh_ = il2cpp::Ref(il2cpp::newObject(meshClass));
    call(meshCtor, mesh_.get());
    call(meshDynamic, mesh_.get());

    object_ = il2cpp::Ref(il2cpp::newObject(goClass));
    call(goCtor, object_.get());
    if (!isAlive(object_.get()) || !isAlive(mesh_.get()) || !isAlive(material.get())) { LOGE("couldn't make the menu"); return false; }
    call(objKeep, nullptr, object_.get());
    auto* filter = call(goAdd, object_.get(), il2cpp::typeObject(filterClass));
    auto* renderer = call(goAdd, object_.get(), il2cpp::typeObject(meshRendererClass));
    if (!isAlive(filter) || !isAlive(renderer)) { LOGE("couldn't show the menu"); return false; }
    call(filterMesh, filter, mesh_.get());
    call(rendererSetMaterial, renderer, material.get());
    call(rendererOrder, renderer, 32000);
    transform_ = il2cpp::Ref(call(goTransform, object_.get()));
    return true;
}
bool Panel::alive() const { return isAlive(object_.get()) && isAlive(mesh_.get()); }

void Panel::setMesh(PanelMesh const& m) {
    auto* mesh = mesh_.get();
    if (!isAlive(mesh)) return;
    // Vertex colours are used as they are, so a game that lights in linear colour needs them converted.
    static bool const linear = get<int>(colorSpace, nullptr).value_or(1) == 1;
    static std::array<float, 256> const curve = [] {
        std::array<float, 256> t{};
        for (size_t i = 0; i < 256; i++) {
            float v = static_cast<float>(i) / 255;
            t[i] = !linear ? v : v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
        }
        return t;
    }();
    auto fix = [](float v) { return curve[static_cast<size_t>(std::clamp(v, 0.0f, 1.0f) * 255 + 0.5f)]; };
    // The lists only change size when the menu grows, so nothing new is made for the garbage collector.
    auto ensure = [](il2cpp::Ref& r, C c, size_t n) {
        if (il2cpp::arrayLength(r.get()) != n) r = il2cpp::Ref(il2cpp::newArray(c, n));
        return r.get();
    };
    ensure(at_, vec3Class, m.at.size());
    ensure(uv_, vec2Class, m.uv.size());
    ensure(color_, meshColor ? colorClass : color32Class, m.color.size());
    ensure(triangles_, intClass, m.triangles.size());
    if (!at_.get() || !uv_.get() || !color_.get() || !triangles_.get()) return;
    fill(at_.get(), m.at);
    fill(uv_.get(), m.uv);
    fill(triangles_.get(), m.triangles);
    void* colors = il2cpp::arrayData(color_.get());
    for (size_t i = 0; i < m.color.size(); i++) {
        Color c{fix(m.color[i].r), fix(m.color[i].g), fix(m.color[i].b), m.color[i].a};
        if (meshColor) static_cast<Color*>(colors)[i] = c;
        else {
            auto* to = static_cast<unsigned char*>(colors) + i * 4;
            to[0] = static_cast<unsigned char>(c.r * 255 + 0.5f), to[1] = static_cast<unsigned char>(c.g * 255 + 0.5f);
            to[2] = static_cast<unsigned char>(c.b * 255 + 0.5f), to[3] = static_cast<unsigned char>(c.a * 255 + 0.5f);
        }
    }
    call(meshAt, mesh, at_.get());
    call(meshUv, mesh, uv_.get());
    call(meshColor ? meshColor : meshColor32, mesh, color_.get());
    if (meshTriangles) call(meshTriangles, mesh, triangles_.get());
    else call(meshSetTriangles, mesh, triangles_.get(), 0);
}
void Panel::setPose(Pose p, float scale) {
    auto* t = transform_.get();
    if (!isAlive(t)) return;
    call(setPos, t, p.pos);
    call(setRot, t, p.rot);
    call(setScale, t, Vec3{scale, scale, scale});
}
void Panel::setVisible(bool on) {
    if (auto* o = object_.get(); isAlive(o)) call(goActive, o, on);
}
}  // namespace game
