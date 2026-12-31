#pragma once
// What the player chose, and what the player's body makes of an avatar. Works without the game.
#include <istream>
#include <optional>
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
        /// In multiplayer, the avatar sent to other players with this mod, and theirs shown
        bool share = true;
        /// Hands on the sabers as HighSaber's replay viewer puts them there
        bool hands = false;
        /// The avatar as large as the player
        bool fit = false;
        /// The waist is all around
        float height = 170, waist = 80;
        ArmsBy arms = ArmsBy::Height;
        /// From the shoulder to the wrist, and from fingertip to fingertip with both arms out
        float arm = 55, span = 170;

        /// Whether the human in the avatar is needed
        bool Human() const { return hands || fit; }
    };
    /// What a setting can be, at least and at most
    struct Range { float least, most; };
    constexpr Range HeightRange{100, 230}, WaistRange{40, 180}, ArmRange{30, 90}, SpanRange{100, 240};

    Settings ParseSettings(std::istream& in);
    std::string WriteSettings(Settings const& settings);

    /// How large the avatar's topmost object has to be in the world, so that the avatar is as tall as the player
    float FitScale(Figure const& figure, Settings const& settings);
    /// How much longer than made an arm has to be then, so that it is as long as the player's
    float FitArm(Figure const& figure, int side, Settings const& settings, float scale);
    /// How much larger the hips and the waist
    float FitWaist(Figure const& figure, Settings const& settings, float scale);

    /// Measures the player's arms while they are stretched out to both sides, by where the controllers are. It only says how long they are.
    class Calibration {
    public:
        static constexpr float READY = 3, HOLD = 3;
        enum State { Waiting, Measuring, Done, Missed };
        /// On by some seconds. Hands are nothing while a controller isn't tracked.
        State Move(Vec head, std::optional<Vec> left, std::optional<Vec> right, float seconds);
        /// Seconds until the state changes
        float Left() const { return time < READY ? READY - time : READY + HOLD - time; }
        /// Once done: the arms as they are now known in the settings, which are otherwise left as they are
        void Into(Settings& settings) const;
    private:
        float time = 0, span = 0;
        std::vector<float> seen;
        int frames = 0;
    };
}
