#pragma once
// Another player's avatar in multiplayer, which this mod moves all by itself: src/main.cpp poses it, src/remote.cpp says where.
#include <memory>
#include <optional>

#include "UnityEngine/GameObject.hpp"
#include "physics.hpp"

namespace AvatarExtender {
    struct Puppet;
    /// Nothing when the avatar has no whole human, which a puppet needs
    std::shared_ptr<Puppet> MakePuppet(std::shared_ptr<Physics const> physics, UnityEngine::GameObject* object);
    /// Poses it for a player whose head and sabers are there, in the world: its eyes at theirs, its hands on their sabers and its feet above the floor.
    /// height: how tall the player made their avatar, in cm, or 0 for its own size. False when the avatar isn't all there any more.
    bool MovePuppet(Puppet& puppet, Pose const& head, std::optional<Pose> const (&sabers)[2], float floor, float height, float seconds);
}
