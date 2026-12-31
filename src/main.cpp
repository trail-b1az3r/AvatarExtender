// Finds the avatar the CustomAvatars mod shows and swings what its maker set up with Dynamic Bone, and what should jiggle.
// In replays it also puts the avatar where the player was rather than where the camera is. When the player wants that, it makes the avatar as large as the player
// and puts its hands on the sabers. Otherwise size, hands and fingers are CustomAvatars' own.
#include <algorithm>
#include <chrono>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>

#include "GlobalNamespace/MainMenuViewController.hpp"
#include "GlobalNamespace/PlayerTransforms.hpp"
#include "GlobalNamespace/Saber.hpp"
#include "GlobalNamespace/SaberType.hpp"
#include "GlobalNamespace/VRController.hpp"
#include "System/Delegate.hpp"
#include "UnityEngine/Application.hpp"
#include "UnityEngine/Camera.hpp"
#include "UnityEngine/Events/UnityAction.hpp"
#include "UnityEngine/Animator.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/HumanBodyBones.hpp"
#include "UnityEngine/MonoBehaviour.hpp"
#include "UnityEngine/Quaternion.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/Vector3.hpp"
#include "UnityEngine/XR/XRNode.hpp"
#include "beatsaber-hook/shared/config/config-utils.hpp"
#include "beatsaber-hook/shared/utils/hooking.hpp"
#include "beatsaber-hook/shared/utils/il2cpp-functions.hpp"
#include "beatsaber-hook/shared/utils/logging.hpp"
#include "custom-types/shared/delegate.hpp"
#include "custom-types/shared/macros.hpp"
#include "custom-types/shared/register.hpp"
#include "hands.hpp"
#include "menu.hpp"
#include "physics.hpp"
#include "puppet.hpp"
#include "remote.hpp"
#include "settings.hpp"
#include "scotland2/shared/modloader.h"

namespace fs = std::filesystem;
static constexpr auto logger = Paper::ConstLoggerContext(MOD_ID);
static modloader::ModInfo modInfo = {MOD_ID, VERSION, 0};

DECLARE_CLASS_CODEGEN(AvatarExtender, Mover, UnityEngine::MonoBehaviour) {
    DECLARE_INSTANCE_METHOD(void, Update);
    DECLARE_INSTANCE_METHOD(void, LateUpdate);
    DECLARE_DEFAULT_CTOR();
};
DEFINE_TYPE(AvatarExtender, Mover);

namespace AvatarExtender {
    using Held = SafePtrUnity<UnityEngine::Transform>;

    /// A human body: its head, which is put where the player's was in replays, and what is moved for its size and its hands
    struct Body {
        struct Side {
            Held shoulder, upper, lower, hand;
            /// What CustomAvatars puts where the hand of the player is
            Held tracked;
            /// Joint numbers with them, as in Figure
            std::vector<std::pair<Held, int>> parts, twists;
            std::vector<std::pair<Held, Quat>> fist;
            Holding holding;
            Held thigh, shin, foot;
            bool ready = false;
        };
        Held head;
        Vec headScale{1, 1, 1};
        std::shared_ptr<Figure const> figure;
        Side sides[2];
        /// The bone that says where the chest looks, and its joint
        Held chest;
        int chestJoint = -1;
        /// For the waist: the hips get wider, and the bones right on what does that belong to other parts of the body stay as they are. between: from the hips to the spine.
        Held hips;
        std::vector<Held> between, kept;
        /// How large the other mod had the avatar, and how large it was made here
        std::optional<std::pair<Vec, Vec>> sized;
    };

    /// The avatar as it is in the game now
    struct Rig {
        struct Part { Swing swing; Held holder; std::vector<Held> bones; };
        Held root;
        std::vector<Part> parts;
        std::vector<Collider> kinds;
        std::vector<Held> colliders;
        std::optional<Body> body;
    };

    /// What was changed for one frame only and is put back before the other mod moves the avatar again
    struct Changed {
        struct State { UnityEngine::Vector3 at; UnityEngine::Quaternion turn; UnityEngine::Vector3 size; };
        Held bone; State was, now;
    };

    /// A file is read beside the game, which waits for nothing
    struct Reading { std::mutex lock; bool done = false; std::shared_ptr<Physics const> physics; };

    static std::unique_ptr<Rig> rig;
    static std::shared_ptr<Reading> reading;
    static Settings settings;
    static std::vector<Changed> changed;
    static SafePtrUnity<GlobalNamespace::PlayerTransforms> player;
    static SafePtrUnity<GlobalNamespace::Saber> sabers[2];
    /// The hands outside of songs, where the menu's pointers stick out of them as sabers do
    static SafePtrUnity<GlobalNamespace::VRController> controllers[2];
    static SafePtrUnity<UnityEngine::GameObject> replayFigure;
    static fs::path worn;
    static fs::file_time_type wornSince;
    static bool failed = false;
    static std::string why;
    static std::optional<Calibration> calibration;
    /// What came of the last one
    static std::string calibrated;
    /// Whether the avatar was read with the human in it
    static bool human = false;
    static float wait = 0;

    static Vec From(UnityEngine::Vector3 v) { return {v.x, v.y, v.z}; }
    static Quat From(UnityEngine::Quaternion q) { return {q.x, q.y, q.z, q.w}; }
    static UnityEngine::Vector3 To(Vec v) { return {v.x, v.y, v.z}; }
    static UnityEngine::Quaternion To(Quat q) { q = Unit(q); return {q.x, q.y, q.z, q.w}; }
    static Pose PoseOf(Held& of) {
        auto const r = of->get_rotation();
        auto const s = of->get_lossyScale();
        return {From(of->get_position()), {r.x, r.y, r.z, r.w}, s.x};
    }

    /// The file of the avatar that is worn: the mod notes its name in settings.txt. Nothing when none is.
    fs::path AvatarsFolder() {
        static fs::path const folder = [] {
            fs::path own = fs::path(getDataDir(modInfo)).lexically_normal();
            if (!own.has_filename()) own = own.parent_path();
            return own.parent_path() / "CustomAvatars";
        }();
        return folder / "Avatars";
    }

    static fs::path Worn() {
        fs::path const folder = AvatarsFolder().parent_path();
        std::ifstream settings(folder / "settings.txt");
        std::string line, name;
        while (std::getline(settings, line)) if (line.starts_with("avatar=")) name = line.substr(7);
        while (!name.empty() && (name.back() == '\r' || name.back() == ' ')) name.pop_back();
        if (name.empty() || name.find_first_of("/\\") != std::string::npos) return {};
        return folder / "Avatars" / name;
    }

    static fs::path SettingsFile() { return fs::path(getDataDir(modInfo)) / "settings.txt"; }
    static void SaveSettings() {
        fs::path const file = SettingsFile();
        std::error_code error;
        fs::create_directories(file.parent_path(), error);
        std::ofstream out(file);
        out << WriteSettings(settings);
        if (!out.flush()) logger.warn("The settings can't be saved");
    }
    static void ReadSettings() {
        std::ifstream in(SettingsFile());
        settings = in ? ParseSettings(in) : Settings{};
        if (!in.is_open()) SaveSettings();
    }

    static void Read(fs::path const& file) {
        reading = std::make_shared<Reading>();
        ReadSettings();
        human = settings.Human();
        std::thread([file, into = reading, jiggle = settings.jiggle, human = human] {
            std::shared_ptr<Physics const> physics;
            try {
                auto read = ReadPhysics(file, human);
                AddJiggle(read, jiggle);
                physics = std::make_shared<Physics const>(std::move(read));
                logger.info("{} has {} rows of bones, {} of them added to jiggle, and {} colliders", file.filename().string(), physics->rows.size(), physics->rows.size() - physics->made, physics->colliders.size());
                if (auto const* figure = physics->figure.get()) logger.info("The eyes are {:.3f} up, the waist is {:.3f} wide, arms are {:.3f} long, and the hollow of the fist was {}", figure->eyes, figure->waist, figure->arms[1].lengths[0] + figure->arms[1].lengths[1], figure->arms[1].measured ? "measured" : "not found");
                else if (human) logger.warn("There is no whole human in it, so its hands and size are left alone");
            } catch (std::exception const& error) { logger.warn("{} can't be read: {}", file.filename().string(), error.what()); }
            std::scoped_lock hold(into->lock);
            into->physics = std::move(physics); into->done = true;
        }).detach();
    }

    /// Down from the topmost object. Each has to have the name it has in the file.
    static UnityEngine::Transform* Down(UnityEngine::Transform* from, Path const& path) {
        for (auto const& [index, name] : path) {
            UnityEngine::Transform* next = nullptr;
            int const count = from->get_childCount();
            if (index >= 0 && index < count) if (auto child = from->GetChild(index); child && child->get_name() == name) next = child.ptr();
            // Another mod may have put something in between
            for (int i = 0; !next && i < count; i++) if (auto child = from->GetChild(i); child && child->get_name() == name) next = child.ptr();
            if (!next) return nullptr;
            from = next;
        }
        return from;
    }

    /// The way from the topmost object to one, by names, as Joint paths have it
    static std::string KeyOf(Path const& path) { std::string key; for (auto const& step : path) { key += step.name; key += '/'; } return key; }
    static std::optional<std::string> KeyOf(UnityEngine::Transform* bone, UnityEngine::Transform* root) {
        std::vector<std::string> names;
        for (int deep = 0; bone && bone != root; deep++) { if (deep > 200) return std::nullopt; names.push_back(bone->get_name()); bone = bone->get_parent().unsafePtr(); }
        if (!bone) return std::nullopt;
        std::string key;
        for (auto at = names.rbegin(); at != names.rend(); at++) { key += *at; key += '/'; }
        return key;
    }

    /// The bones that are moved for the size and the hands
    static void MakeHuman(Body& body, std::shared_ptr<Figure const> const& figure, UnityEngine::Transform* root) {
        auto there = [&](int joint) { return joint >= 0 ? Down(root, figure->joints[joint].path) : nullptr; };
        auto const& bones = figure->bones;
        for (int k = 0; k < 2; k++) {
            auto const& arm = figure->arms[k];
            auto& side = body.sides[k];
            side.shoulder = there(arm.shoulder); side.upper = there(arm.upper); side.lower = there(arm.lower); side.hand = there(arm.hand);
            side.tracked = there(figure->trackedHand[k]);
            side.thigh = there(bones[LeftUpperLeg + k]); side.shin = there(bones[LeftLowerLeg + k]); side.foot = there(bones[LeftFoot + k]);
            for (int const joint : arm.parts) if (auto* bone = there(joint)) side.parts.emplace_back(bone, joint);
            for (int const joint : arm.twists) if (auto* bone = there(joint)) side.twists.emplace_back(bone, joint);
            for (auto const& [joint, turn] : arm.fist) if (auto* bone = there(joint)) side.fist.emplace_back(bone, turn);
            side.ready = arm.ready && side.upper && side.lower && side.hand;
            if (!side.ready) logger.warn("The avatar's {} arm can't be moved", k ? "right" : "left");
        }
        for (int const bone : {int(UpperChest), int(Chest), int(Spine)}) if (body.chestJoint < 0) if (auto* found = there(bones[bone])) { body.chest = found; body.chestJoint = bones[bone]; }

        // The hips and the spine make the waist. From the spine up to the hips everything is in between
        auto const& joints = figure->joints;
        std::set<int> wide{bones[Hips]}, kept;
        std::vector<int> between;
        for (int i = bones[Spine]; i >= 0 && i != bones[Hips]; i = joints[i].parent) { between.push_back(i); if (joints[i].parent < 0) return; }
        wide.insert(between.begin(), between.end());
        // What belongs to another part of the body stays: the first bone on the way there
        for (int const bone : {int(LeftUpperLeg), int(RightUpperLeg), int(Chest), int(UpperChest), int(Neck), int(Head), int(LeftShoulder), int(RightShoulder), int(LeftUpperArm), int(RightUpperArm)})
            for (int i = bones[bone]; i >= 0; i = joints[i].parent) if (joints[i].parent >= 0 && wide.contains(joints[i].parent) && !wide.contains(i)) { kept.insert(i); break; }
        for (int const joint : between) { auto* bone = there(joint); if (!bone) return; body.between.emplace_back(bone); }
        for (int const joint : kept) { auto* bone = there(joint); if (!bone) return; body.kept.emplace_back(bone); }
        body.hips = there(bones[Hips]);
    }

    static std::optional<Body> MakeBody(Physics const& physics, UnityEngine::Transform* root, UnityEngine::Animator* animator) {
        if (!animator || !animator->get_isHuman()) {
            // Once an avatar is loaded, nothing in the game may say any more that it is a human. Its file still does
            if (auto const* figure = physics.figure.get()) if (auto* head = Down(root, figure->joints[figure->bones[Head]].path)) {
                Body body;
                body.head = head;
                float const own = figure->joints[figure->bones[Head]].scale;
                body.headScale = {own, own, own};
                MakeHuman(body, physics.figure, root);
                return body;
            }
            // Without a humanoid skeleton: the Head object that CustomAvatars puts at the player's head, so replays still move the avatar
            int const count = root->get_childCount();
            for (int i = 0; i < count; i++) {
                auto child = root->GetChild(i);
                if (!child) continue;
                std::string name = child->get_name();
                std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return std::tolower(c); });
                if (name == "head") { Body body; body.head = child.ptr(); return body; }
            }
            return std::nullopt;
        }
        std::unordered_map<std::string, int> joints;
        for (size_t i = 0; i < physics.joints.size(); i++) joints.emplace(KeyOf(physics.joints[i].path), int(i));
        auto bone = [&](int which) -> std::pair<UnityEngine::Transform*, int> {
            auto found = animator->GetBoneTransform(UnityEngine::HumanBodyBones(which));
            if (!found) return {nullptr, -1};
            auto const key = KeyOf(found.ptr(), root);
            auto const joint = key ? joints.find(*key) : joints.end();
            return {found.ptr(), joint == joints.end() ? -1 : joint->second};
        };
        Body body;
        if (auto [head, joint] = bone(10); head) { body.head = head; float const own = joint >= 0 ? physics.joints[joint].scale : 1; body.headScale = {own, own, own}; }
        if (!body.head) return std::nullopt;
        if (physics.figure) MakeHuman(body, physics.figure, root);
        return body;
    }

    /// The avatar's bones in the game, for an avatar that has been read
    static std::unique_ptr<Rig> MakeRig(Physics const& physics, UnityEngine::GameObject* found) {
        auto* root = found->get_transform().ptr();
        // The body's own bones are moved by the other mod: hands and fingers too
        std::set<int> body;
        auto animator = found->GetComponentInChildren<UnityEngine::Animator*>(true);
        if (animator && animator->get_isHuman())
            for (int i = 0; i < int(UnityEngine::HumanBodyBones::LastBone); i++) if (auto bone = animator->GetBoneTransform(UnityEngine::HumanBodyBones(i)); bone) body.insert(bone->GetInstanceID());
        if (physics.figure) for (int const joint : physics.figure->bones) if (joint >= 0) if (auto* bone = Down(root, physics.figure->joints[joint].path)) body.insert(bone->GetInstanceID());
        auto made = std::make_unique<Rig>();
        made->root = root;
        if (auto made_ = MakeBody(physics, root, animator)) { made->body.emplace(std::move(*made_)); made->body->figure = physics.figure; }
        made->kinds = physics.colliders;
        for (auto const& collider : physics.colliders) { auto* place = Down(root, collider.path); made->colliders.emplace_back(place ? place : root); }
        size_t bones = 0;
        for (auto const& row : physics.rows) {
            std::set<int> held;
            for (size_t i = 0; i < row.bones.size(); i++) if (auto* bone = Down(root, row.bones[i].path); bone && body.contains(bone->GetInstanceID())) held.insert(int(i));
            for (auto& part : Apart(row, held)) {
                // Without the place it is at, a collider would push at the wrong one
                std::erase_if(part.colliders, [&](int one) { return !Down(root, physics.colliders[one].path); });
                auto* holder = Down(root, part.holder);
                std::vector<Held> all;
                for (auto const& bone : part.bones) if (auto* there = holder ? Down(root, bone.path) : nullptr) all.emplace_back(there);
                if (all.size() != part.bones.size()) { logger.warn("Not on this avatar: {}", part.bones[0].path.empty() ? "?" : part.bones[0].path.back().name); continue; }
                bones += all.size();
                made->parts.push_back({Swing(std::move(part)), Held(holder), std::move(all)});
            }
        }
        logger.info("Avatar found: {} rows and {} bones swing, {} bones belong to the body", made->parts.size(), bones, body.size());
        return made;
    }

    /// The avatar that CustomAvatars shows for the player
    static std::unique_ptr<Rig> Find(Physics const& physics) {
        auto found = UnityEngine::GameObject::Find(physics.root + "(Clone)");
        if (!found) found = UnityEngine::GameObject::Find(physics.root);
        if (!found) return nullptr;
        return MakeRig(physics, found.ptr());
    }

    static void PutBack();
    static void OwnSize();
    static void Forget() { PutBack(); OwnSize(); rig.reset(); }

    /// Once or twice a second: which avatar is worn, and is it there?
    static bool Look() {
        auto const file = Worn();
        std::error_code error;
        auto const since = file.empty() ? fs::file_time_type{} : fs::last_write_time(file, error);
        if (file != worn || since != wornSince) {
            worn = file; wornSince = since;
            Forget();
            reading.reset();
            if (!file.empty() && !error) Read(file);
        }
        if (rig && !rig->root) Forget();
        if (rig || !reading) return false;
        std::shared_ptr<Physics const> physics;
        { std::scoped_lock hold(reading->lock); if (!reading->done) return false; physics = reading->physics; }
        if (!physics) return false;
        rig = Find(*physics);
        return rig != nullptr;
    }

    static bool Same(UnityEngine::Vector3 a, UnityEngine::Vector3 b) { return Length(From(a) - From(b)) <= 1e-5f * (1 + Length(From(b))); }
    static bool Same(UnityEngine::Quaternion a, UnityEngine::Quaternion b) { return std::abs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w) > 1 - 1e-6f; }
    static Changed::State StateOf(Held& bone) { return {bone->get_localPosition(), bone->get_localRotation(), bone->get_localScale()}; }

    /// Before a bone is changed for this frame
    static void Change(Held& bone) {
        for (auto const& one : changed) if (one.bone.ptr() == bone.ptr()) return;
        auto const now = StateOf(bone);
        changed.push_back({Held(bone.ptr()), now, now});
    }
    /// When all is changed. What isn't like this any more by the next frame was moved by another mod since, and is left to it.
    static void Settled() { for (auto& one : changed) one.now = StateOf(one.bone); }

    /// Puts back what was changed for one frame, before the other mod moves the avatar again
    static void PutBack() {
        for (auto& one : changed) {
            if (!one.bone) continue;
            auto const now = StateOf(one.bone);
            if (Same(now.at, one.now.at)) one.bone->set_localPosition(one.was.at);
            if (Same(now.turn, one.now.turn)) one.bone->set_localRotation(one.was.turn);
            if (Same(now.size, one.now.size)) one.bone->set_localScale(one.was.size);
        }
        changed.clear();
    }

    /// The avatar as large as the other mod had it. Its size stays from frame to frame, so that the other mod poses it with that when it can.
    static void OwnSize() {
        if (!rig || !rig->body || !rig->body->sized) return;
        auto const [own, made] = *rig->body->sized;
        rig->body->sized.reset();
        if (rig->root && Same(rig->root->get_localScale(), To(made))) rig->root->set_localScale(To(own));
    }

    static Pose PoseOf(UnityEngine::Transform* of) {
        auto const s = of->get_lossyScale();
        return {From(of->get_position()), From(of->get_rotation()), s.x};
    }

    /// Where the camera is, or nothing
    static std::optional<Vec> Seen() {
        auto camera = UnityEngine::Camera::get_main();
        if (!camera) return std::nullopt;
        return From(camera->get_transform()->get_position());
    }

    /// In multiplayer every player has PlayerTransforms, sabers and hands of their own. The player's own are the ones whose head the camera is,
    /// or else the nearest to it. A replay has one player only, whose head isn't at the camera.
    static void FindPlayer() {
        auto camera = UnityEngine::Camera::get_main();
        UnityEngine::Transform* seen = camera ? camera->get_transform().ptr() : nullptr;
        GlobalNamespace::PlayerTransforms* best = nullptr;
        float nearest = std::numeric_limits<float>::infinity();
        for (auto one : UnityEngine::Object::FindObjectsOfType<GlobalNamespace::PlayerTransforms*>()) {
            if (!one || !one->get_isActiveAndEnabled()) continue;
            auto head = one->_headTransform;
            if (head && seen && head.ptr() == seen) { best = one; break; }
            float const far = head && seen ? Length(From(head->get_position()) - From(seen->get_position())) : std::numeric_limits<float>::max();
            if (!best || far < nearest) { best = one; nearest = far; }
        }
        if (best && (!player || best != player.ptr())) player = best;
    }

    /// Where the player's own hands should be near: their head, or the camera
    static std::optional<Vec> Near() {
        if (player && player->_headTransform) return From(player->_headTransform->get_position());
        return Seen();
    }

    /// Of each kind, the one nearest to where the player is
    template <typename T, typename Side> static void Nearest(SafePtrUnity<T> (&into)[2], Side side) {
        auto const near = Near();
        T* best[2]{};
        float nearest[2]{};
        for (auto one : UnityEngine::Object::FindObjectsOfType<T*>()) {
            if (!one || !one->get_isActiveAndEnabled()) continue;
            int const k = side(one);
            if (k < 0) continue;
            float const far = near ? Length(From(one->get_transform()->get_position()) - *near) : 0;
            if (!best[k] || far < nearest[k]) { best[k] = one; nearest[k] = far; }
        }
        for (int k = 0; k < 2; k++) if (best[k] && (!into[k] || best[k] != into[k].ptr())) into[k] = best[k];
    }

    static void FindHands() {
        Nearest(controllers, [](GlobalNamespace::VRController* one) {
            auto const node = one->get_node();
            return node == UnityEngine::XR::XRNode::LeftHand ? 0 : node == UnityEngine::XR::XRNode::RightHand ? 1 : -1;
        });
    }

    /// The things of the game that say where the player is, found again twice a second, since in multiplayer other players have them too
    static void LookAround() {
        FindPlayer();
        if (settings.replays && !replayFigure) replayFigure = UnityEngine::GameObject::Find("ReplayCustomAvatar").unsafePtr();
        if (!settings.Human() || !rig->body->figure) return;
        Nearest(sabers, [](GlobalNamespace::Saber* one) { return one->get_saberType() == GlobalNamespace::SaberType::SaberA ? 0 : 1; });
        FindHands();
    }

    /// In replays the camera isn't where the player's head was: the replay mod keeps that head in PlayerTransforms.
    /// The other mod puts the avatar at the camera, so it is moved to where the head was, and its head turned as that one was.
    static void Replayed(Body& body) {
        if (!settings.replays || !player) return;
        auto head = player->_headTransform;
        auto camera = UnityEngine::Camera::get_main();
        if (!head || !camera) return;
        auto* seen = camera->get_transform().ptr();
        if (head.ptr() == seen) return;
        Pose const from = PoseOf(seen), to = PoseOf(head.ptr());
        if (Length(from.position - to.position) < .01f && std::abs(Dot({from.rotation.x, from.rotation.y, from.rotation.z}, {to.rotation.x, to.rotation.y, to.rotation.z}) + from.rotation.w * to.rotation.w) > .9999f) return;
        // Only when the avatar's head is at the camera: if the other mod already follows the player's head, it is left alone
        if (body.head) {
            Vec const at = From(body.head->get_position());
            if (Length(at - from.position) > Length(at - to.position)) return;
        }
        auto* root = rig->root.ptr();
        Change(rig->root);
        Quat const headWas = body.head ? From(body.head->get_rotation()) : Quat{};
        Pose const moved = Moved(PoseOf(root), from, to);
        root->SetPositionAndRotation(To(moved.position), To(moved.rotation));
        if (body.head) {
            Change(body.head);
            body.head->set_rotation(To(to.rotation * Back(from.rotation) * headWas));
            // A head hidden for the view from the eyes is shown again when the camera is somewhere else
            auto const scale = body.head->get_localScale();
            if (Length(PoseOf(seen).position - to.position) > .35f && std::abs(scale.x) < 1e-3f * std::max(1e-6f, std::abs(body.headScale.x))) {
                body.head->set_localScale(To(Vec{body.headScale.x, body.headScale.y, body.headScale.z}));
            }
        }
    }

    /// The avatar as tall as the player, around the player's head. Returns whether it had another size.
    static bool Sizing(Body& body, float wanted) {
        auto* root = rig->root.ptr();
        float const now = root->get_lossyScale().x;
        if (!(wanted > 1e-4f) || !(now > 1e-6f)) return false;
        float const by = wanted / now;
        if (std::abs(by - 1) < .001f) return false;
        Vec around;
        if (player && player->_headTransform) around = From(player->_headTransform->get_position());
        else if (auto camera = UnityEngine::Camera::get_main()) around = From(camera->get_transform()->get_position());
        else if (body.head) around = From(body.head->get_position());
        else return false;
        // Its place is put back for the next frame, and its size stays
        Change(rig->root);
        Vec const own = From(root->get_localScale()), place = From(root->get_position());
        if (!body.sized || !Same(To(own), To(body.sized->second))) body.sized = {own, own * by};
        else body.sized->second = own * by;
        root->set_localScale(To(body.sized->second));
        root->set_position(To(around + (place - around) * by));
        for (auto& one : changed) if (one.bone.ptr() == root) one.was.size = To(body.sized->second);
        return true;
    }

    /// Feet that went through the floor with the new size stand on it, with bent knees
    static void Standing(Body& body, float scale, float floor) {
        auto const& figure = *body.figure;
        for (int k = 0; k < 2; k++) {
            auto& side = body.sides[k];
            if (!side.thigh || !side.shin || !side.foot) continue;
            Vec const hip = From(side.thigh->get_position()), knee = From(side.shin->get_position()), ankle = From(side.foot->get_position());
            float const lowest = floor + figure.rest[figure.bones[LeftFoot + k]].position.y * scale;
            if (ankle.y > lowest - .005f || hip.y < lowest) continue;
            auto const foot = side.foot->get_rotation();
            // A straight leg bends to the front
            Vec const ahead = body.chest ? Rotate(Upright(From(body.chest->get_rotation()) * Back(figure.rest[body.chestJoint].rotation)), {0, 0, .02f}) : Vec{};
            auto const bent = Bend(From(side.thigh->get_rotation()), From(side.shin->get_rotation()), hip, knee, ankle, Length(knee - hip), Length(ankle - knee), {ankle.x, lowest, ankle.z}, ahead);
            Change(side.thigh); Change(side.shin); Change(side.foot);
            side.thigh->set_rotation(To(bent.upper)); side.shin->set_rotation(To(bent.lower)); side.foot->set_rotation(foot);
        }
    }

    /// The hips and the waist larger all around, and everything that only hangs on them, such as skirts. Legs, chest and all above stay as they are.
    static void Widening(Body& body, float by) {
        if (!body.hips || std::abs(by - 1) < .005f) return;
        Change(body.hips);
        body.hips->set_localScale(To(From(body.hips->get_localScale()) * by));
        for (auto& bone : body.between) if (bone) { Change(bone); bone->set_localPosition(To(From(bone->get_localPosition()) * (1 / by))); }
        for (auto& bone : body.kept) if (bone) { Change(bone); bone->set_localPosition(To(From(bone->get_localPosition()) * (1 / by))); bone->set_localScale(To(From(bone->get_localScale()) * (1 / by))); }
    }

    /// How long an arm is: everything on it as far out as it has to be
    static void Lengthen(Body::Side& side, Figure const& figure, float longer) { for (auto& [bone, joint] : side.parts) if (bone) { Change(bone); bone->set_localPosition(To(figure.joints[joint].position * longer)); } }

    /// A hand on its saber's handle, the arm that reaches for it, and the fingers around it, as HighSaber's replay viewer does it
    static void OnSaber(Body& body, int k, Pose const& saber, float scale, float longer, float seconds) {
        auto const& figure = *body.figure;
        auto& side = body.sides[k];
        ArmAt at{saber, {}, {}, {}, scale, longer};
        if (side.shoulder) {
            Change(side.shoulder);
            side.shoulder->set_localRotation(To(figure.joints[figure.arms[k].shoulder].rotation));
            at.shoulder = PoseOf(side.shoulder);
        }
        at.joint = From(side.upper->get_position());
        if (body.chest) at.chest = Upright(From(body.chest->get_rotation()) * Back(figure.rest[body.chestJoint].rotation));
        else if (body.head) at.chest = Upright(From(body.head->get_rotation()));
        auto const made = side.holding.Move(figure, k, at, seconds);
        if (made.shoulder) side.shoulder->set_rotation(To(*made.shoulder));
        Change(side.upper); Change(side.lower); Change(side.hand);
        Lengthen(side, figure, made.longer);
        side.upper->set_rotation(To(made.upper));
        side.lower->set_rotation(To(made.lower));
        for (auto& [bone, joint] : side.twists) if (bone) bone->set_rotation(To(made.twist * figure.rest[joint].rotation));
        side.hand->set_rotation(To(made.hand));
        side.hand->set_position(To(made.wrist));
        for (auto& [finger, turn] : side.fist) if (finger) { Change(finger); finger->set_localRotation(To(turn)); }
    }

    /// A hand where the other mod wants it, on an arm of another length
    static void InReach(Body& body, int k, Vec to, float scale, float longer) {
        auto const& figure = *body.figure;
        auto const& arm = figure.arms[k];
        auto& side = body.sides[k];
        auto const hand = side.hand->get_rotation();
        auto const bent = Bend(From(side.upper->get_rotation()), From(side.lower->get_rotation()), From(side.upper->get_position()), From(side.lower->get_position()), From(side.hand->get_position()), arm.lengths[0] * scale * longer, arm.lengths[1] * scale * longer, to);
        Change(side.upper); Change(side.lower); Change(side.hand);
        Lengthen(side, figure, longer * bent.longer);
        side.upper->set_rotation(To(bent.upper));
        side.lower->set_rotation(To(bent.lower));
        side.hand->set_rotation(hand);
        side.hand->set_position(To(bent.wrist));
    }

    /// The avatar's size and its hands, as the player wants them
    static void Shaping(Body& body, float seconds) {
        if (!settings.fit) OwnSize();
        if (!body.figure || !settings.Human()) return;
        auto const& figure = *body.figure;
        // Where the player's hands are, before a new size moves what stands for them on the avatar
        std::optional<Pose> tracked[2], held[2];
        for (int k = 0; k < 2; k++) {
            if (body.sides[k].tracked) tracked[k] = PoseOf(body.sides[k].tracked);
            // In a song or a replay the saber, which the replay moves; in the menus the controller with its pointer
            if (sabers[k] && sabers[k]->get_isActiveAndEnabled()) held[k] = PoseOf(sabers[k]->get_transform().ptr());
            else if (controllers[k] && controllers[k]->get_isActiveAndEnabled()) held[k] = PoseOf(controllers[k]->get_transform().ptr());
        }
        if (settings.fit) {
            Sizing(body, FitScale(figure, settings));
            float floor = 0;
            if (player && player->_originParentTransform) floor = player->_originParentTransform->get_position().y;
            Standing(body, rig->root->get_lossyScale().x, floor);
            Widening(body, FitWaist(figure, settings, rig->root->get_lossyScale().x));
        }
        float const scale = rig->root->get_lossyScale().x;
        if (!(scale > 1e-6f)) return;
        for (int k = 0; k < 2; k++) {
            auto& side = body.sides[k];
            if (!side.ready || !side.upper || !side.lower || !side.hand) continue;
            float const longer = settings.fit ? FitArm(figure, k, settings, scale) : figure.arms[k].longer;
            if (settings.hands && held[k]) OnSaber(body, k, *held[k], scale, longer, seconds);
            else {
                side.holding.Reset();
                if (!settings.fit) continue;
                // As the avatar's maker held the hand, or on the saber when that isn't said, or isn't where the saber is
                int const target = figure.target[k], device = figure.trackedHand[k];
                if (tracked[k] && target >= 0 && device >= 0 && (!held[k] || Length(tracked[k]->position - held[k]->position) < .3f))
                    InReach(body, k, tracked[k]->position + Rotate(tracked[k]->rotation, Rotate(Back(figure.rest[device].rotation), figure.rest[target].position - figure.rest[device].position) * scale), scale, longer);
                else if (held[k]) InReach(body, k, OnHandle(figure.arms[k], *held[k], scale).position, scale, longer);
            }
        }
    }

    static void Posing(float seconds) {
        if (!rig || !rig->body || !rig->root) return;
        auto& body = *rig->body;
        Replayed(body);
        if (settings.replays && replayFigure && replayFigure->get_activeSelf()) replayFigure->SetActive(false);
        Shaping(body, seconds);
        Settled();
    }

    /// What hangs on the body, swung on by some seconds. False when the avatar isn't all there any more.
    static bool Swinging(Rig& rig, float seconds) {
        if (rig.parts.empty()) return true;
        if (!rig.root) return false;
        std::vector<Pose> colliders;
        for (auto& one : rig.colliders) { if (!one) return false; colliders.push_back(PoseOf(one)); }
        for (auto& [swing, holder, bones] : rig.parts) {
            if (!holder) return false;
            swing.Move(PoseOf(holder), rig.kinds, colliders, seconds);
            auto const& turns = swing.Turns();
            for (size_t i = 0; i < bones.size(); i++) {
                if (!bones[i]) return false;
                bones[i]->set_localRotation({turns[i].x, turns[i].y, turns[i].z, turns[i].w});
            }
            for (auto const& [bone, at] : swing.Places()) bones[bone]->set_localPosition({at.x, at.y, at.z});
        }
        return true;
    }
    static void Swinging(float seconds) { if (rig && !Swinging(*rig, seconds)) Forget(); }

    fs::path WornFile() { return worn; }
    UnityEngine::GameObject* WornObject() { return rig && rig->root ? rig->root->get_gameObject().ptr() : nullptr; }

    struct Puppet {
        std::unique_ptr<Rig> rig;
        std::shared_ptr<Physics const> physics;
        /// Every joint of the avatar that is there, with its number, put back as made before each pose
        std::vector<std::pair<Held, int>> joints;
    };

    std::shared_ptr<Puppet> MakePuppet(std::shared_ptr<Physics const> physics, UnityEngine::GameObject* object) {
        if (!physics || !object) return nullptr;
        auto made = std::make_shared<Puppet>();
        made->physics = physics;
        made->rig = MakeRig(*physics, object);
        auto& body = made->rig->body;
        if (!body || !body->figure || !body->head) return nullptr;
        auto* root = made->rig->root.ptr();
        for (size_t i = 1; i < physics->joints.size(); i++) if (auto* bone = Down(root, physics->joints[i].path)) made->joints.emplace_back(bone, int(i));
        return made;
    }

    bool MovePuppet(Puppet& puppet, Pose const& head, std::optional<Pose> const (&held)[2], float floor, float height, float seconds) {
        auto& rig = *puppet.rig;
        if (!rig.root || !rig.body) return false;
        auto& body = *rig.body;
        auto const& figure = *body.figure;
        auto const& joints = puppet.physics->joints;
        for (auto& [bone, joint] : puppet.joints) {
            if (!bone) return false;
            auto const& made = joints[size_t(joint)];
            bone->set_localPosition(To(made.position));
            bone->set_localRotation(To(made.rotation));
            bone->set_localScale(To(Vec{made.scale, made.scale, made.scale}));
        }
        // As large as its player made it, or as its maker did, and turned where the player looks, with its eyes at theirs
        Settings tall;
        tall.height = height;
        float const scale = height > 0 ? FitScale(figure, tall) : figure.size;
        if (!(scale > 1e-6f)) return false;
        Quat const turn = Upright(head.rotation);
        Vec const eyes = figure.trackedHead >= 0 ? figure.rest[figure.trackedHead].position : Vec{0, figure.eyes, 0};
        auto* root = rig.root.ptr();
        root->set_localScale(To(Vec{scale, scale, scale}));
        root->SetPositionAndRotation(To(head.position - Rotate(turn, eyes * scale)), To(turn));
        body.head->set_rotation(To(head.rotation * figure.rest[figure.bones[Head]].rotation));
        Standing(body, scale, floor);
        for (int k = 0; k < 2; k++) {
            auto& side = body.sides[k];
            if (!side.ready || !held[k]) { side.holding.Reset(); continue; }
            OnSaber(body, k, *held[k], scale, figure.arms[k].longer, seconds);
        }
        return Swinging(rig, seconds);
    }

    /// Whatever goes wrong here, the game goes on without swinging hair
    template <typename F> static void Safely(F&& run) {
        if (failed) return;
        try { run(); }
        catch (std::exception const& error) { failed = true; why = error.what(); Forget(); logger.error("Stopped: {}", error.what()); }
        catch (...) { failed = true; why = "unknown"; Forget(); logger.error("Stopped"); }
    }

    /// The player's arms, measured with the controllers. Nothing but the settings changes by it.
    static void Calibrating(float seconds) {
        if (!calibration) return;
        // Every frame while it measures, so only when a hand is missing
        if (!controllers[0] || !controllers[1] || !controllers[0]->get_isActiveAndEnabled() || !controllers[1]->get_isActiveAndEnabled()) FindHands();
        auto camera = UnityEngine::Camera::get_main();
        std::optional<Vec> hands[2];
        for (int k = 0; k < 2; k++) if (camera && controllers[k] && controllers[k]->get_isActiveAndEnabled()) hands[k] = From(controllers[k]->get_transform()->get_position());
        auto const now = calibration->Move(camera ? From(camera->get_transform()->get_position()) : Vec{}, hands[0], hands[1], seconds);
        std::string const before = calibrated;
        if (now == Calibration::Waiting) calibrated = "Stretch both arms straight out to the sides: " + std::to_string(int(std::ceil(calibration->Left())));
        else if (now == Calibration::Measuring) calibrated = "Hold still: " + std::to_string(int(std::ceil(calibration->Left())));
        else {
            if (now == Calibration::Done) {
                Settings chosen = settings;
                calibration->Into(chosen);
                Choose(chosen);
                calibrated = "Your arms are " + std::to_string(int(chosen.arm)) + " cm long";
            } else calibrated = "That didn't work. Keep both arms straight out to the sides, as high as your shoulders, until it's done";
            calibration.reset();
        }
        if (calibrated != before) ShowState();
    }
    void Calibrate() { calibration.emplace(); calibrated.clear(); }
    std::string const& Calibrated() { return calibrated; }

    std::string Status() {
        if (failed) return "Stopped after an error: " + why;
        if (!settings.Human()) return "";
        if (worn.empty()) return "No custom avatar is worn";
        if (!reading) return "Looking for the avatar";
        std::shared_ptr<Physics const> physics;
        { std::scoped_lock hold(reading->lock); if (!reading->done) return "Reading the avatar"; physics = reading->physics; }
        if (!physics) return "The avatar's file can't be read";
        if (!human) return "Reading the avatar";
        if (!physics->figure) return "This avatar has no humanoid skeleton, so its size and hands can't be changed";
        if (!rig || !rig->root) return "The avatar isn't shown right now";
        if (!rig->body || !rig->body->figure || !rig->body->sides[0].ready || !rig->body->sides[1].ready) return "Not all of the avatar's bones are where its file says";
        if (!settings.fit) return "The avatar's hands follow your sabers";
        // As it is in the game, not as it should be
        auto tall = [&](float size) { return std::to_string(int(std::lround(settings.height * size / std::max(1e-6f, FitScale(*physics->figure, settings))))); };
        return "The avatar was made " + tall(physics->figure->size) + " cm tall and is now " + tall(rig->root->get_lossyScale().x) + " cm";
    }

    void Mover::Update() {
        Safely([this] {
            PutBack();
            float const seconds = UnityEngine::Time::get_unscaledDeltaTime();
            Calibrating(seconds);
            SharingUpdate(seconds);
            wait -= seconds;
            if (wait > 0) return;
            wait = .5f;
            ShowState();
            if (rig && rig->body) LookAround();
            // Unity runs what was switched on last at the end: after the mod that moves the body
            if (Look()) { set_enabled(false); set_enabled(true); }
        });
    }
    /// Once a frame, after everything else has moved: the body first, and then what hangs on it
    static int lastFrame = -1, culled = -100;
    static bool beforeRender = false;
    static void Frame() {
        int const frame = UnityEngine::Time::get_frameCount();
        if (frame == lastFrame) return;
        lastFrame = frame;
        float const seconds = UnityEngine::Time::get_unscaledDeltaTime();
        Posing(seconds);
        Swinging(seconds);
        SharingFrame(seconds);
    }

    // Just before the picture is made comes after every LateUpdate, the other mod's too, and after the headset has said where the controllers are at last.
    // If that can't be had, LateUpdate does it, after the other mod's as long as this one was switched on after it.
    void Mover::LateUpdate() { if (!beforeRender) Safely(Frame); }

    Settings const& Chosen() { return settings; }
    void Choose(Settings const& chosen) {
        settings = chosen;
        SaveSettings();
        // The human in the avatar is only read once it's needed
        if (settings.Human() && !human) wornSince = {};
    }

    static void Hook() {
        // The last moment of all: when the first camera of a frame is about to see what is there. Other mods that pose the avatar just before the picture
        // too (onBeforeRender) can't come after this one then
        try {
            auto ours = custom_types::MakeDelegate<UnityEngine::Camera::CameraCallback*>(std::function<void(UnityEngine::Camera*)>([](UnityEngine::Camera*) {
                culled = UnityEngine::Time::get_frameCount();
                Safely(Frame);
            }));
            UnityEngine::Camera::setStaticF_onPreCull(reinterpret_cast<UnityEngine::Camera::CameraCallback*>(System::Delegate::Combine(UnityEngine::Camera::getStaticF_onPreCull(), ours)));
            logger.info("The avatar is posed when the camera is about to look");
        } catch (std::exception const& error) { logger.warn("No call before the camera looks: {}", error.what()); }
        try {
            // Where the camera doesn't call, just before the picture is made
            UnityEngine::Application::add_onBeforeRender(custom_types::MakeDelegate<UnityEngine::Events::UnityAction*>(std::function<void()>([] {
                if (UnityEngine::Time::get_frameCount() - culled > 2) Safely(Frame);
            })));
            beforeRender = true;
        } catch (std::exception const& error) { logger.warn("No call before each picture, so LateUpdate moves the avatar: {}", error.what()); }
    }
}

MAKE_HOOK_MATCH(MenuShown, &GlobalNamespace::MainMenuViewController::DidActivate, void, GlobalNamespace::MainMenuViewController* self, bool first, bool added, bool screens) {
    MenuShown(self, first, added, screens);
    static SafePtrUnity<UnityEngine::GameObject> own;
    if (own) return;
    // AvatarExtender was called DynamicBones before. Both at once would swing the same hair twice
    if (auto old = UnityEngine::GameObject::Find("DynamicBones")) { old->SetActive(false); logger.warn("DynamicBones is installed too: it is switched off. AvatarExtender does what it did."); }
    own = UnityEngine::GameObject::New_ctor("AvatarExtender");
    UnityEngine::Object::DontDestroyOnLoad(own.ptr());
    own->AddComponent<AvatarExtender::Mover*>();
    AvatarExtender::Hook();
}

extern "C" __attribute__((visibility("default"))) void setup(CModInfo* info) noexcept {
    *info = modInfo.to_c();
    Paper::Logger::RegisterFileContextId(MOD_ID);
}

extern "C" __attribute__((visibility("default"))) void late_load() noexcept {
    il2cpp_functions::Init();
    custom_types::Register::AutoRegister();
    AvatarExtender::ReadSettings();
    AvatarExtender::AddMenu();
    AvatarExtender::StartSharing();
    INSTALL_HOOK(logger, MenuShown);
}
