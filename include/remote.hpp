#pragma once
// In multiplayer: your avatar sent to other players with this mod, and theirs shown instead of the game's figures (src/remote.cpp).
#include <filesystem>

#include "UnityEngine/GameObject.hpp"

namespace AvatarExtender {
    /// Once, when the mod is loaded
    void StartSharing();
    /// Each frame: what comes and goes between the players, and which avatars are shown
    void SharingUpdate(float seconds);
    /// Each frame, once the player's own avatar is posed: the other players' avatars
    void SharingFrame(float seconds);

    /// From src/main.cpp: where CustomAvatars keeps the avatars, the file of the one worn, or nothing, and its object in the game
    std::filesystem::path AvatarsFolder();
    std::filesystem::path WornFile();
    UnityEngine::GameObject* WornObject();
}
