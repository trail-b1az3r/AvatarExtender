#include "settings.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace AvatarExtender {
    // The eyes are this far up a person, and from the shoulder to the wrist is about a third of that, as in HighSaber's replay viewer.
    // A person's arms reach about as far to both sides as the person is tall, so the same share is right for the span.
    static constexpr float EYES = .936f, ARM = .345f * EYES;

    Settings ParseSettings(std::istream& in) {
        Settings made;
        auto on = [](std::string const& value) { return !(value == "off" || value == "0" || value == "false" || value == "no"); };
        auto number = [](std::string const& value, Range range, float& into) { try { float const read = std::stof(value); if (std::isfinite(read)) into = std::clamp(read, range.least, range.most); } catch (...) {} };
        std::string line;
        while (std::getline(in, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            auto const is = line.find('=');
            if (line.empty() || line[0] == '#' || is == std::string::npos) continue;
            std::string const key = line.substr(0, is), value = line.substr(is + 1);
            if (key == "jiggle") number(value, {0, 2}, made.jiggle);
            else if (key == "replays") made.replays = on(value);
            else if (key == "handcorrection") made.hands = on(value);
            else if (key == "fit") made.fit = on(value);
            else if (key == "height") number(value, HeightRange, made.height);
            else if (key == "waist") number(value, WaistRange, made.waist);
            else if (key == "arms") made.arms = value == "length" ? ArmsBy::Length : value == "span" ? ArmsBy::Span : ArmsBy::Height;
            else if (key == "arm") number(value, ArmRange, made.arm);
            else if (key == "span") number(value, SpanRange, made.span);
        }
        return made;
    }

    std::string WriteSettings(Settings const& s) {
        auto number = [](float value) { char text[32]; std::snprintf(text, sizeof text, "%g", double(value)); return std::string(text); };
        auto on = [](bool value) { return value ? "on" : "off"; };
        return std::string() +
            "# AvatarExtender. Changes in this file count once the avatar is put on again, or the game starts again.\n"
            "# How much breasts and bottoms jiggle when the avatar's maker didn't set them up: 0 for not at all, 1 as it comes, up to 2\n"
            "jiggle=" + number(s.jiggle) + "\n"
            "# In replays, the avatar where the player was instead of where the camera is, and the replay's own figure hidden\n"
            "replays=" + on(s.replays) + "\n"
            "# Hands closed around the sabers' handles, and arms that reach there, as in HighSaber's replay viewer\n"
            "handcorrection=" + on(s.hands) + "\n"
            "# The avatar as large as you, by the lengths below in centimeters\n"
            "fit=" + on(s.fit) + "\n"
            "height=" + number(s.height) + "\n"
            "# How wide your waist is from side to side, not around\n"
            "waist=" + number(s.waist) + "\n"
            "# Where the length of your arms comes from: height, length (the line arm) or span (the line span)\n"
            "arms=" + (s.arms == ArmsBy::Length ? "length" : s.arms == ArmsBy::Span ? "span" : "height") + "\n"
            "# From the shoulder to the wrist\n"
            "arm=" + number(s.arm) + "\n"
            "# From fingertip to fingertip with both arms out\n"
            "span=" + number(s.span) + "\n";
    }

    float FitScale(Figure const& figure, Settings const& settings) { return figure.eyes > 1e-4f ? settings.height / 100 * EYES / figure.eyes : 0; }

    float FitArm(Figure const& figure, int side, Settings const& settings, float scale) {
        auto const& arm = figure.arms[side];
        float const whole = (arm.lengths[0] + arm.lengths[1]) * scale;
        float const wanted = settings.arms == ArmsBy::Length ? settings.arm : ARM * (settings.arms == ArmsBy::Span ? settings.span : settings.height);
        return whole > 1e-5f ? std::clamp(wanted / 100 / whole, .4f, 3.f) : 1;
    }

    float FitWaist(Figure const& figure, Settings const& settings, float scale) {
        float const wide = figure.waist * scale;
        // Hips that get larger than this no longer look like the avatar's
        return wide > 1e-5f ? std::clamp(settings.waist / 100 / wide, .6f, 1.6f) : 1;
    }
}
