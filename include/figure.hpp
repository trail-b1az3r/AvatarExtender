#pragma once
// The human in an avatar, as HighSaber's replay viewer sees one (body.js and avatar.js there): its bones, its arms, how its hands hold a saber, and how wide it is. Works without the game.
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <unordered_map>
#include <vector>

#include "bundle.hpp"
#include "physics.hpp"

namespace AvatarExtender {
    /// Bones of a human in Unity's order. Joint numbers, -1 where there is none.
    enum Human { Hips, LeftUpperLeg, RightUpperLeg, LeftLowerLeg, RightLowerLeg, LeftFoot, RightFoot, Spine, Chest, UpperChest, Neck, Head, LeftShoulder, RightShoulder, LeftUpperArm, RightUpperArm, LeftLowerArm, RightLowerArm, LeftHand, RightHand, LeftToes, RightToes, HumanCount };

    /// A mesh that bends, as far as it matters here
    struct Skin {
        std::vector<Vec> points;
        std::vector<uint32_t> indices;
        /// Joint numbers, and for each how a point of the mesh is in it: three rows of four
        std::vector<int> bones;
        std::vector<std::array<float, 12>> binds;
        std::vector<std::array<uint16_t, 4>> joints;
        std::vector<std::array<float, 4>> weights;
    };

    /// A waist is about this many times as far around as it is across
    constexpr float AROUND = 2.75f;

    struct Figure {
        /// Everything of the avatar as its maker left it: in the one above, and in the space of the topmost object
        std::vector<Joint> joints;
        std::vector<Pose> rest;
        std::array<int, HumanCount> bones;
        /// Thumb, index, middle, ring and little finger, three each from the hand out. The left hand first.
        std::array<std::array<int, 15>, 2> fingers;
        /// What CustomAvatars puts at the head and the hands, and how the maker held the hands there
        int trackedHead = -1;
        std::array<int, 2> trackedHand{-1, -1}, target{-1, -1};
        std::vector<Skin> skins;

        /// How large its maker made the topmost object. Everything else here is without that, as the game has it in how large the object is.
        float size = 1;

        /// How high the eyes are, and how far it is all around the waist, in the avatar's own size
        float eyes = 0, waist = 0;

        struct Arm {
            bool ready = false;
            /// Whether the hollow of the fist was found in the mesh
            bool measured = false;
            int shoulder = -1, upper = -1, lower = -1, hand = -1;
            /// The wrist and the hand's turn on a saber, in the saber's space and the avatar's size, and the middle of the handle, which the hand turns around
            Vec grip; Quat turn; Vec middle;
            /// From the shoulder to the elbow and from there to the wrist, as made
            float lengths[2]{};
            /// How much longer the arm is for a player with eyes at that height, as many models have arms too short for one
            float longer = 1;
            /// Bones that turn the forearm's skin on the way to the wrist
            std::vector<int> twists;
            /// All that moves out when the arm gets longer: the forearm, the hand and twist bones
            std::vector<int> parts;
            /// The closed fist: joints and how they are turned in the one above. Empty when the mesh is closed already
            std::vector<std::pair<int, Quat>> fist;
        };
        std::array<Arm, 2> arms;

        Figure() { bones.fill(-1); for (auto& hand : fingers) hand.fill(-1); }
        /// Works out everything after `skins`. False when it isn't a whole human.
        bool Measure();
    };

    /// Unity's class numbers of what ReadFigure needs: meshes, renderers that bend them, skeletons and what plays them
    inline std::vector<int32_t> const FigureKinds{MeshKind, 90, 95, 137};
    /// The human in a bundle, or nothing. numbers and owners: the joint of a Transform and of a GameObject.
    std::shared_ptr<Figure const> ReadFigure(std::map<int64_t, Object> const& objects, std::vector<Joint> const& joints, float size, std::unordered_map<int64_t, int> const& numbers, std::unordered_map<int64_t, int> const& owners);
}
