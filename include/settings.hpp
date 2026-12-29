#pragma once
// What the player chose, and what the player's body makes of an avatar. Works without the game.
#include <istream>
#include <string>

#include "figure.hpp"

namespace AvatarExtender {
    /// Where the length of the player's arms comes from
    enum class ArmsBy { Height, Length, Span };

    /// settings.txt in the mod's own folder. It is written with these when it isn't there. Lengths are in centimeters.
    struct Settings {
        /// 1 as it comes, 0 for none, up to 2 for more
        float jiggle = 1;
        /// In replays, the avatar where the player was, and the replay's own figure hidden
        bool replays = true;
        /// Hands on the sabers as HighSaber's replay viewer puts them there
        bool hands = false;
        /// The avatar as large as the player
        bool fit = false;
        float height = 170, waist = 30;
        ArmsBy arms = ArmsBy::Height;
        /// From the shoulder to the wrist, and from fingertip to fingertip with both arms out
        float arm = 55, span = 170;

        /// Whether the human in the avatar is needed
        bool Human() const { return hands || fit; }
    };
    /// What a setting can be, at least and at most
    struct Range { float least, most; };
    constexpr Range HeightRange{100, 230}, WaistRange{15, 70}, ArmRange{30, 90}, SpanRange{100, 240};

    Settings ParseSettings(std::istream& in);
    std::string WriteSettings(Settings const& settings);

    /// How large the avatar's topmost object has to be in the world, so that the avatar is as tall as the player
    float FitScale(Figure const& figure, Settings const& settings);
    /// How much longer than made an arm has to be then, so that it is as long as the player's
    float FitArm(Figure const& figure, int side, Settings const& settings, float scale);
    /// How much wider the hips and the waist
    float FitWaist(Figure const& figure, Settings const& settings, float scale);
}
