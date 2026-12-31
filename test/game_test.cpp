// Runs src/main.cpp in a game that isn't there (game/game.hpp): an avatar, a player with two sabers, and a mod that poses the avatar before this one does.
// Give it avatars to do the same with them.
#include "../src/main.cpp"

#include "human.hpp"

using namespace AvatarExtender;
static int failed_ = 0;
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::printf("FAILED line %d (%s): %s\n", __LINE__, what.c_str(), #__VA_ARGS__); failed_++; } } while (0)

namespace AvatarExtender { void AddMenu() {} void ShowState() {} void StartSharing() {} void SharingUpdate(float) {} void SharingFrame(float) {} }

/// One more bone halfway to each elbow, as some models have
static void Split(Figure& figure) {
    for (int k = 0; k < 2; k++) {
        int const at = figure.bones[LeftLowerArm + k];
        auto on = [&](int& joint) { if (joint >= at) joint++; };
        for (auto& joint : figure.joints) on(joint.parent);
        for (auto& bone : figure.bones) on(bone);
        for (auto& hand : figure.fingers) for (auto& bone : hand) on(bone);
        for (auto& skin : figure.skins) for (auto& bone : skin.bones) on(bone);
        auto half = figure.joints[at];
        half.name = "half"; half.position = half.position * .5f; half.rotation = {};
        figure.joints[at].position = half.position; figure.joints[at].parent = at;
        figure.joints.insert(figure.joints.begin() + at, half);
    }
}

/// What the other mod does, and whether other players are there, as in multiplayer
struct Other { bool animator = true, resets = false, others = false; };

static void Try(std::string const& what, std::shared_ptr<Physics const> physics, Other other) {
    using namespace UnityEngine;
    UnityEngine::Object::all.clear();
    failed = false; changed.clear(); rig.reset(); player = nullptr; settings = {};
    for (int k = 0; k < 2; k++) { sabers[k] = nullptr; controllers[k] = nullptr; }
    auto const& figure = *physics->figure;
    std::vector<Transform*> bones;
    for (auto const& joint : physics->joints) {
        auto* made = new Transform(joint.name, joint.parent >= 0 ? bones[joint.parent] : nullptr);
        made->at = joint.position; made->turn = joint.rotation; made->size = {joint.scale, joint.scale, joint.scale};
        bones.push_back(made);
    }
    auto* root = bones[0];
    float const own = root->size.x;
    auto* object = GameObject::New_ctor((physics->root + "(Clone)").c_str());
    object->place = root;
    static constexpr int unity[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 54, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20};
    if (other.animator) { auto* animator = new Animator; for (int i = 0; i < HumanCount; i++) if (figure.bones[i] >= 0) animator->bones[unity[i]] = bones[figure.bones[i]]; object->parts.push_back(animator); }
    // In multiplayer every player has transforms and sabers of their own. Another player's are found first here, and their sabers last
    Transform* far = nullptr;
    if (other.others) {
        far = new Transform("Other player"); far->at = {3, 1.7f, 2};
        auto* theirs = new GlobalNamespace::PlayerTransforms; theirs->_headTransform = far; theirs->_originParentTransform = new Transform("Their origin");
    }
    auto* head = new Transform("Camera"); head->at = {0, 1.6f, 0};
    auto* camera = new Camera; camera->place = head; Camera::main = camera;
    auto* transforms = new GlobalNamespace::PlayerTransforms; transforms->_headTransform = head; transforms->_originParentTransform = new Transform("Origin");
    Transform* hands[2];
    for (int k = 0; k < 2; k++) { auto* saber = new GlobalNamespace::Saber; saber->type = GlobalNamespace::SaberType(k); saber->place = hands[k] = new Transform("Saber"); hands[k]->at = {k ? .2f : -.2f, 1.25f, .15f}; }
    if (far) for (int k = 0; k < 2; k++) { auto* saber = new GlobalNamespace::Saber; saber->type = GlobalNamespace::SaberType(k); saber->place = new Transform("Their saber"); saber->place->at = far->at + Vec{k ? .2f : -.2f, -.35f, .15f}; }
    // The avatar's eyes stay at the player's own
    auto atEyes = [&] { return Length(root->Out({0, figure.eyes, 0}) - head->at) < .01f; };

    std::vector<Transform> start;
    for (auto* bone : bones) start.push_back(*bone);
    auto put = [&](int i) { bones[i]->at = start[i].at; bones[i]->turn = start[i].turn; };
    auto bone = [&](int which) { return bones[figure.bones[which]]; };
    auto apart = [](Transform* a, Transform* b) { return Length(a->Out({}) - b->Out({})); };
    auto arm = [&](int k) { return apart(bone(LeftUpperArm + k), bone(LeftLowerArm + k)) + apart(bone(LeftLowerArm + k), bone(LeftHand + k)); };
    auto frames = [&](int many) {
        for (int n = 0; n < many; n++) {
            Time::frame++;
            Safely([] { PutBack(); if (!rig) return; LookAround(); });
            // The other mod: everything as made, with the eyes at the player's
            for (size_t i = 1; i < bones.size(); i++) put(int(i));
            if (other.resets) root->size = start[0].size;
            root->turn = start[0].turn;
            root->at = {0, 0, 0};
            root->at = head->at - root->Out({0, figure.eyes, 0});
            for (int k = 0; k < 2; k++) if (int const i = figure.trackedHand[k]; i >= 0) { bones[i]->set_position({hands[k]->at.x, hands[k]->at.y, hands[k]->at.z}); bones[i]->set_rotation({0, 0, 0, 1}); }
            Safely(Frame);
        }
    };

    rig = Find(*physics);
    CHECK(rig && rig->body);
    if (!rig || !rig->body) return;
    frames(5);
    CHECK(atEyes());
    for (int const i : figure.bones) if (i >= 0) if (Length(bones[i]->at - start[i].at) > 1e-5f || std::abs(bones[i]->size.x - start[i].size.x) > 1e-5f) { CHECK(!"left alone while both are off"); break; }
    float const hips = bone(Hips)->Size() / root->Size(), headOwn = bone(Head)->Size() / root->Size();

    for (float const height : {140.f, 190.f}) {
        settings.fit = true; settings.height = height; settings.arms = ArmsBy::Length; settings.arm = height * .3f;
        frames(30);
        CHECK(!failed && std::abs(figure.eyes * root->Size() - height / 100 * .936f) < .003f);
        for (int k = 0; k < 2; k++) CHECK(std::abs(arm(k) - height * .003f) < .004f);
        float const longer = arm(0);
        settings.arm = height * .36f;
        frames(30);
        CHECK(arm(0) > longer * 1.15f);
    }
    float const before = bone(Hips)->Size() / root->Size();
    settings.waist = settings.waist * 1.2f; frames(5);
    CHECK(bone(Hips)->Size() / root->Size() > before * 1.01f || before / hips > 1.59f || before / hips < .61f);
    CHECK(std::abs(bone(Head)->Size() / root->Size() - headOwn) < .01f);

    // Arms are measured with the controllers, and only the settings change by it
    for (int k = 0; k < 2; k++) { auto* held = new GlobalNamespace::VRController; held->node = XR::XRNode(4 + k); held->place = new Transform("Controller"); held->place->at = {k ? .74f : -.74f, 1.4f, 0}; }
    float const was = settings.arm;
    settings.arms = ArmsBy::Height;
    Calibrate();
    for (int i = 0; i < 72 * 5; i++) Calibrating(1 / 72.f);
    CHECK(calibration && settings.arm == was && settings.arms == ArmsBy::Height);
    for (int i = 0; i < 72 * 2; i++) Calibrating(1 / 72.f);
    CHECK(!calibration && settings.arms == ArmsBy::Length && settings.arm == 55 && settings.span == 170 && Calibrated().ends_with("55 cm long"));
    worn = "worn.avatar"; human = true; reading = std::make_shared<Reading>(); reading->done = true; reading->physics = physics;
    CHECK(Status().ends_with("is now 190 cm"));

    settings.hands = true;
    for (int k = 0; k < 2; k++) hands[k]->at = {k ? .3f : -.3f, 1.3f, .6f};
    frames(60);
    CHECK(atEyes());
    // Around the middle of the handle, as far from it as the wrist is from the hollow of the fist
    for (int k = 0; k < 2; k++) { auto const& held = figure.arms[k]; CHECK(std::abs(Length(bone(LeftHand + k)->Out({}) - hands[k]->Out(held.middle * root->Size())) - Length(held.grip - held.middle) * root->Size()) < .003f); }

    settings.fit = settings.hands = false;
    frames(5);
    CHECK(!failed && std::abs(root->size.x - own) < 1e-4f * own && std::abs(bone(Hips)->Size() / root->Size() - hips) < 1e-3f);
}

/// Another player's avatar, which only this mod moves
static void Puppeteer(std::string const& what, std::shared_ptr<Physics const> physics) {
    using namespace UnityEngine;
    UnityEngine::Object::all.clear();
    failed = false; changed.clear(); rig.reset(); player = nullptr; settings = {};
    auto const& figure = *physics->figure;
    std::vector<Transform*> bones;
    for (auto const& joint : physics->joints) {
        auto* made = new Transform(joint.name, joint.parent >= 0 ? bones[joint.parent] : nullptr);
        made->at = joint.position; made->turn = joint.rotation; made->size = {joint.scale, joint.scale, joint.scale};
        bones.push_back(made);
    }
    auto* root = bones[0];
    auto* object = GameObject::New_ctor("Their avatar");
    object->place = root;
    auto puppet = MakePuppet(physics, object);
    CHECK(puppet != nullptr);
    if (!puppet) return;
    auto bone = [&](int which) { return bones[figure.bones[which]]; };
    // Looking to the right and a little down, at the other end of the room
    Quat const looking = Around({0, 1, 0}, 1.5708f) * Around({1, 0, 0}, .3f);
    Pose const head{{2, 1.65f, 3}, looking};
    std::optional<Pose> held[2];
    for (int k = 0; k < 2; k++) held[k] = Pose{head.position + Rotate(Upright(looking), {k ? .25f : -.25f, -.4f, .35f}), Upright(looking)};
    for (float const height : {0.f, 185.f}) {
        for (int n = 0; n < 60; n++) CHECK(MovePuppet(*puppet, head, held, 0, height, 1 / 72.f));
        Vec const eyes = figure.trackedHead >= 0 ? figure.rest[figure.trackedHead].position : Vec{0, figure.eyes, 0};
        CHECK(Length(root->Out(eyes) - head.position) < .01f);
        // Facing where they look, with the head turned as theirs
        Vec const ahead = Rotate(root->Turned(), {0, 0, 1});
        CHECK(Dot(ahead, Rotate(looking, {0, 0, 1})) > .9f && std::abs(ahead.y) < 1e-3f);
        CHECK(Dot(Rotate(bone(Head)->Turned() * Back(figure.rest[figure.bones[Head]].rotation), {0, 0, 1}), Rotate(looking, {0, 0, 1})) > .999f);
        if (height > 0) CHECK(std::abs(figure.eyes * root->Size() - height / 100 * .936f) < .003f);
        else CHECK(std::abs(root->Size() - figure.size) < 1e-4f);
        for (int k = 0; k < 2; k++) {
            auto const& arm = figure.arms[k];
            Transform at("Held"); at.at = held[k]->position; at.turn = held[k]->rotation;
            CHECK(std::abs(Length(bone(LeftHand + k)->Out({}) - at.Out(arm.middle * root->Size())) - Length(arm.grip - arm.middle) * root->Size()) < .003f);
        }
    }
}

int main(int count, char** given) {
    dataDir = std::filesystem::temp_directory_path() / "avatarextender-test/";
    for (Other const other : {Other{true, false}, Other{true, true}, Other{false, false}, Other{false, true}, Other{true, false, true}, Other{false, true, true}}) {
        std::string const kind = std::string(other.animator ? ", with" : ", without") + " an animator" + (other.resets ? ", its size set again each frame" : "") + (other.others ? ", in multiplayer" : "");
        for (bool const split : {false, true}) {
            std::string const what = (split ? "drawn with more bones" : "drawn") + kind;
            auto physics = std::make_shared<Physics>();
            auto figure = std::make_shared<Figure>(ReadHuman(HUMAN).first);
            if (split) Split(*figure);
            for (size_t i = 0; i < figure->joints.size(); i++) {
                auto& joint = figure->joints[i];
                if (joint.parent < 0) continue;
                int index = 0;
                for (size_t n = 0; n < i; n++) index += figure->joints[n].parent == joint.parent;
                joint.path = figure->joints[joint.parent].path; joint.path.push_back({index, joint.name});
            }
            CHECK(figure->Measure());
            CHECK(figure->arms[0].parts.size() == (split ? 3 : 2));
            physics->root = "_CustomAvatar"; physics->joints = figure->joints; physics->figure = figure;
            Try(what, physics, other);
            if (!other.others && !other.resets && other.animator) Puppeteer(what + ", another player's", physics);
        }
        for (int i = 1; i < count; i++) try {
            auto physics = std::make_shared<Physics>(ReadPhysics(given[i], true));
            if (!physics->figure) { std::printf("%s: no whole human in it\n", given[i]); continue; }
            Try(given[i] + kind, physics, other);
        } catch (std::exception const& error) { std::printf("FAILED %s: %s\n", given[i], error.what()); failed_++; }
    }
    std::puts(failed_ ? "Some checks failed in the game" : "All checks passed in the game");
    return failed_ != 0;
}
