#pragma once
// The page of this mod among the game's mod settings
#include "settings.hpp"

namespace AvatarExtender {
    /// What is chosen now, and choosing something else: it counts at once and is saved
    Settings const& Chosen();
    void Choose(Settings const& chosen);
    void AddMenu();
    /// Starts measuring the player's arms, and what came of it, or what to do meanwhile
    void Calibrate();
    std::string const& Calibrated();
    /// What is done to the avatar, or why nothing is
    std::string Status();
    /// Puts both on the page, and the settings a calibration has changed
    void ShowState();
}
