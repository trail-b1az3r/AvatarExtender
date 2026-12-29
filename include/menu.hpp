#pragma once
// The page of this mod among the game's mod settings
#include "settings.hpp"

namespace AvatarExtender {
    /// What is chosen now, and choosing something else: it counts at once and is saved
    Settings const& Chosen();
    void Choose(Settings const& chosen);
    void AddMenu();
}
