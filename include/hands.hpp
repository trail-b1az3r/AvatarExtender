#pragma once
// Arms that reach for a saber and hands that hold it, as HighSaber's replay viewer moves them (body.js there), and arms that reach where another mod wants the hands. Works without the game.
// Space is Unity's: x right, y up, z forward. A saber points along its z.
#include <array>
#include <optional>
#include <utility>
#include <vector>

#include "figure.hpp"
#include "physics.hpp"

namespace AvatarExtender {
    /// The rotation whose z looks along a direction, with its y as near to up as it can be
    Quat Facing(Vec forward, Vec up);
    /// A turn by an angle in radians around an axis of length 1
    Quat Around(Vec axis, float angle);

    /// Where each joint of an avatar stands as its maker left it, in the space of its topmost object
    std::vector<Pose> Standing(std::vector<Joint> const& joints);

    /// Two bones from a shoulder, of lengths a and b, whose end has to be at a place. way: where the elbow goes. The elbow's place and the end's, which is short of it when too far.
    std::pair<Vec, Vec> Reach(Vec from, float a, float b, Vec to, Vec way);

    /// How much longer an arm has to be to get somewhere, by how far that is as a share of it. More than 1 a little before it's quite straight, so that elbows don't snap into place at the end.
    float Stretched(float share);

    /// Where a hand on a saber is, in the world. scale: how large the avatar's topmost object is.
    Pose OnHandle(Figure::Arm const& arm, Pose const& saber, float scale);

    /// What a player's body gives an arm in this moment, in the world
    struct ArmAt {
        Pose saber;
        /// The bone above the upper arm, turned as the avatar's maker left it in the chest, and where the upper arm is then
        std::optional<Pose> shoulder;
        Vec joint;
        /// Where the chest looks, turned around up only
        Quat chest;
        float scale = 1;
        /// How much longer the arm is than made
        float longer = 1;
    };
    /// How the bones of an arm are turned then, in the world
    struct ArmPose {
        std::optional<Quat> shoulder;
        Quat upper, lower, hand;
        /// For the twist bones, before how each is turned in the avatar at rest
        Quat twist;
        Vec joint, elbow, wrist;
        /// How much longer the arm is than made, also so that the hand is always at the saber
        float longer = 1;
    };

    /// An arm that holds a saber over time. A wrist only turns and bends as far as a person's: first the elbow gives way, then the handle turns in the hand.
    /// HighSaber knows the whole replay ahead. Here nobody knows what comes, so everything that it evens out over the time around, this evens out over the time before.
    class Holding {
    public:
        ArmPose Move(Figure const& figure, int side, ArmAt const& at, float seconds);
        void Reset() { started = false; }

    private:
        bool started = false;
        Vec calm, way;
        float swing = 0, roll = 0, twist = 0, before = 0;
        std::array<float, 3> costs{};
        Quat hold;
    };

    /// An arm that another mod has posed, for a hand that has to be somewhere else: its elbow stays on the side where it is
    struct Bent { Quat upper, lower; Vec elbow, wrist; float longer; };
    /// upper, lower: how they are turned now. joint, elbow, wrist: where they are now. a, b: how long its bones are to be. way: where the elbow goes when the arm is straight now, a little.
    Bent Bend(Quat upper, Quat lower, Vec joint, Vec elbow, Vec wrist, float a, float b, Vec to, Vec way = {0, -.02f, 0});

    /// The turn of a whole avatar around up and its move, so that what stands at a camera stands where the head of the player was.
    /// For replays, where the head of the player isn't where the camera is.
    Pose Moved(Pose const& avatar, Pose const& camera, Pose const& head);

    /// Turns a pose around up only: what is left of where it looks
    Quat Upright(Quat q);
}
