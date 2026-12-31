#pragma once
// As much of Unity and Beat Saber as src/main.cpp touches, so that it runs without them: test/game_test.cpp says what is there.
// Every header of the game that main.cpp wants is this one (test/run.sh). Things stay in memory till the end, like the game's.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "vector.hpp"

#define MOD_ID "avatarextender"
#define VERSION "test"

struct CModInfo {};
namespace modloader { struct ModInfo { char const *id, *version; int code; CModInfo to_c() const { return {}; } }; }
inline std::string dataDir;
inline std::string get_data_dir(modloader::ModInfo const&) { return dataDir; }
namespace Paper {
    struct ConstLoggerContext {
        constexpr ConstLoggerContext(char const*) {}
        template <typename... T> void info(T&&...) const {}
        template <typename... T> void warn(T&&...) const {}
        template <typename... T> void error(char const* text, T&&...) const { std::printf("The mod says: %s\n", text); }
    };
    struct Logger { static void RegisterFileContextId(char const*) {} };
}
namespace i2c::functions { inline void initialize() {} }

/// A name or text of the game's
struct StringW : std::string { using std::string::string; StringW(std::string s) : std::string(std::move(s)) {} };

/// What the game gives and what the mod keeps
template <typename T> struct UnityW {
    T* p = nullptr;
    UnityW(T* p = nullptr) : p(p) {}
    T* ptr() const { return p; }
    T* unsafe_ptr() const { return p; }
    T* operator->() const { return p; }
    operator T*() const { return p; }
};
/// Unlike in the game, copies don't share what they keep: main.cpp only gives them things, never each other
template <typename T> struct safe_ptr;
template <typename T> struct safe_ptr<T*> {
    T* p = nullptr;
    safe_ptr() = default;
    safe_ptr(T* const& p) : p(p) {}
    T* ptr() const { return p; }
    T* operator->() const { return p; }
    operator bool() const { return p; }
};

namespace UnityEngine {
    struct Vector3 { float x, y, z; };
    struct Quaternion { float x, y, z, w; };
    enum struct HumanBodyBones { LastBone = 55 };
    struct Transform;
    struct Object {
        inline static std::vector<Object*> all;
        Object() { all.push_back(this); }
        virtual ~Object() = default;
        int GetInstanceID() { return int(std::find(all.begin(), all.end(), this) - all.begin()); }
        template <typename T> static T Every(std::vector<T>& into) { for (auto* one : all) if (auto* it = dynamic_cast<T>(one)) into.push_back(it); return into.empty() ? nullptr : into[0]; }
        template <typename T> static T FindObjectOfType() { std::vector<T> found; return Every(found); }
        template <typename T> static std::vector<T> FindObjectsOfType() { std::vector<T> found; Every(found); return found; }
        template <typename T> static void DontDestroyOnLoad(T*) {}
    };
    struct GameObject : Object {
        std::string name; Transform* place = nullptr; std::vector<Object*> parts; bool active = true;
        static UnityW<GameObject> Find(std::string const& name) { for (auto* one : all) if (auto* it = dynamic_cast<GameObject*>(one); it && it->active && it->name == name) return it; return nullptr; }
        static GameObject* New_ctor(char const* name) { auto* made = new GameObject; made->name = name; return made; }
        UnityW<Transform> get_transform() { return place; }
        template <typename T> UnityW<std::remove_pointer_t<T>> GetComponentInChildren(bool) { for (auto* part : parts) if (auto* it = dynamic_cast<T>(part)) return it; return nullptr; }
        template <typename T> void AddComponent() {}
        bool get_activeSelf() { return active; }
        void SetActive(bool on) { active = on; }
    };
    struct Transform : Object {
        std::string name; Transform* parent = nullptr; std::vector<Transform*> children;
        AvatarExtender::Vec at, size{1, 1, 1}; AvatarExtender::Quat turn;
        explicit Transform(std::string name, Transform* parent = nullptr) : name(std::move(name)), parent(parent) { if (parent) parent->children.push_back(this); }
        // Every size here is the same along all axes, as the mod's are, so nothing gets skewed
        AvatarExtender::Vec Out(AvatarExtender::Vec v) const { v = at + AvatarExtender::Rotate(turn, {v.x * size.x, v.y * size.y, v.z * size.z}); return parent ? parent->Out(v) : v; }
        AvatarExtender::Vec In(AvatarExtender::Vec v) const { if (parent) v = parent->In(v); v = AvatarExtender::Rotate(AvatarExtender::Back(turn), v - at); return {v.x / size.x, v.y / size.y, v.z / size.z}; }
        AvatarExtender::Quat Turned() const { return parent ? parent->Turned() * turn : turn; }
        float Size() const { return size.x * (parent ? parent->Size() : 1); }

        StringW get_name() { return name; }
        UnityW<Transform> get_parent() { return parent; }
        UnityW<Transform> GetChild(int i) { return children[size_t(i)]; }
        int get_childCount() { return int(children.size()); }
        Vector3 get_position() { auto const v = Out({}); return {v.x - 0, v.y, v.z}; }
        Quaternion get_rotation() { auto const q = Turned(); return {q.x, q.y, q.z, q.w}; }
        Vector3 get_lossyScale() { float const s = Size(); return {s, s, s}; }
        Vector3 get_localPosition() { return {at.x, at.y, at.z}; }
        Quaternion get_localRotation() { return {turn.x, turn.y, turn.z, turn.w}; }
        Vector3 get_localScale() { return {size.x, size.y, size.z}; }
        void set_position(Vector3 v) { at = parent ? parent->In({v.x, v.y, v.z}) : AvatarExtender::Vec{v.x, v.y, v.z}; }
        void set_rotation(Quaternion q) { turn = AvatarExtender::Unit((parent ? AvatarExtender::Back(parent->Turned()) : AvatarExtender::Quat{}) * AvatarExtender::Quat{q.x, q.y, q.z, q.w}); }
        void set_localPosition(Vector3 v) { at = {v.x, v.y, v.z}; }
        void set_localRotation(Quaternion q) { turn = {q.x, q.y, q.z, q.w}; }
        void set_localScale(Vector3 v) { size = {v.x, v.y, v.z}; }
        void SetPositionAndRotation(Vector3 v, Quaternion q) { set_position(v); set_rotation(q); }
    };
    struct Component : Object { Transform* place = nullptr; bool on = true; UnityW<Transform> get_transform() { return place; } bool get_isActiveAndEnabled() { return on; } };
    struct Animator : Component { std::map<int, Transform*> bones; bool get_isHuman() { return !bones.empty(); } UnityW<Transform> GetBoneTransform(HumanBodyBones which) { auto const found = bones.find(int(which)); return found == bones.end() ? nullptr : found->second; } };
    struct MonoBehaviour : Component { void set_enabled(bool) {} };
    struct Camera : Component {
        struct CameraCallback {};
        inline static Camera* main = nullptr;
        static UnityW<Camera> get_main() { return main; }
        static CameraCallback* getStaticF_onPreCull() { return nullptr; }
        static void setStaticF_onPreCull(CameraCallback*) {}
    };
    struct Time { inline static int frame = 0; static int get_frameCount() { return frame; } static float get_unscaledDeltaTime() { return 1 / 72.f; } };
    namespace Events { struct UnityAction {}; }
    struct Application { static void add_onBeforeRender(Events::UnityAction*) {} };
    namespace XR { enum struct XRNode { Head = 3, LeftHand = 4, RightHand = 5 }; }
}
namespace System { struct Delegate { template <typename A, typename B> static void* Combine(A, B) { return nullptr; } }; }
namespace custom_types { template <typename T, typename F> T MakeDelegate(F&&) { return nullptr; } namespace Register { inline void AutoRegister() {} } }
namespace GlobalNamespace {
    enum struct SaberType { SaberA, SaberB };
    struct Saber : UnityEngine::Component { SaberType type; SaberType get_saberType() { return type; } };
    struct VRController : UnityEngine::Component { UnityEngine::XR::XRNode node; UnityEngine::XR::XRNode get_node() { return node; } };
    struct PlayerTransforms : UnityEngine::Component { UnityW<UnityEngine::Transform> _headTransform, _originParentTransform; };
    struct MainMenuViewController { void DidActivate(bool, bool, bool) {} };
}
#define DECLARE_CLASS_CODEGEN(space, name, base) namespace space { struct name; } struct space::name : base
#define DECLARE_INSTANCE_METHOD(back, name, ...) back name(__VA_ARGS__)
#define DECLARE_DEFAULT_CTOR() int unused_ = 0
#define DEFINE_TYPE(...)
#define MAKE_HOOK_MATCH(name, method, back, ...) static back name(__VA_ARGS__); static void name##_(auto...) {} [[maybe_unused]] static back name(__VA_ARGS__)
#define INSTALL_HOOK(...)
