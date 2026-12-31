#include "settings.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace AvatarExtender {
    // The eyes are this far up a person, and from the shoulder to the wrist is about a third of that, as in HighSaber's replay viewer.
    // A person's arms reach about as far to both sides as the person is tall, so the same share is right for the span.
    static constexpr float EYES = .936f, ARM = .345f * EYES;
    // Controllers are held this share of the way from fingertip to fingertip: fingers go on for about a fifteenth of a person's height behind a handle
    static constexpr float HELD = .87f;

    Settings ParseSettings(std::istream& in) {
        Settings made;
        auto on = [](std::string const& value) { return !(value == "off" || value == "0" || value == "false" || value == "no"); };
        auto number = [](std::string const& value, Range range, float& into) { try { float const read = std::stof(value); if (std::isfinite(read)) into = std::clamp(read, range.least, range.most); } catch (...) {} };
        std::string line;
        bool around = false;
        while (std::getline(in, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            auto const is = line.find('=');
            if (line.empty() || line[0] == '#' || is == std::string::npos) continue;
            std::string const key = line.substr(0, is), value = line.substr(is + 1);
            if (key == "jiggle") number(value, {0, 2}, made.jiggle);
            else if (key == "replays") made.replays = on(value);
            else if (key == "share") made.share = on(value);
            else if (key == "handcorrection") made.hands = on(value);
            else if (key == "fit") made.fit = on(value);
            else if (key == "height") number(value, HeightRange, made.height);
            else if (key == "waistaround") { number(value, WaistRange, made.waist); around = true; }
            // Version 1.3.1 had it from side to side
            else if (key == "waist" && !around) { float across = made.waist / AROUND; number(value, {15, 70}, across); made.waist = std::round(across * AROUND); }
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
            "# In multiplayer, your avatar sent to other players with this mod, and theirs shown instead of the game's figures\n"
            "share=" + on(s.share) + "\n"
            "# Hands closed around the sabers' handles, and arms that reach there, as in HighSaber's replay viewer\n"
            "handcorrection=" + on(s.hands) + "\n"
            "# The avatar as large as you, by the lengths below in centimeters\n"
            "fit=" + on(s.fit) + "\n"
            "height=" + number(s.height) + "\n"
            "# All around your waist\n"
            "waistaround=" + number(s.waist) + "\n"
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

    Calibration::State Calibration::Move(Vec head, std::optional<Vec> left, std::optional<Vec> right, float seconds) {
        time += seconds;
        if (time < READY) return Waiting;
        if (time < READY + HOLD) {
            frames++;
            if (!left || !right) return Measuring;
            Vec a = *left - head, b = *right - head;
            // Out to both sides, about as high as the shoulders
            bool const high = std::abs(a.y + .2f) < .35f && std::abs(b.y + .2f) < .35f;
            a.y = b.y = 0;
            if (high && Length(a) > .3f && Length(b) > .3f && Dot(Unit(a), Unit(b)) < -.85f) seen.push_back(Length(*left - *right));
            return Measuring;
        }
        if (seen.size() < 10 || int(seen.size()) * 3 < frames) return Missed;
        // The longest they were, without the few moments when a controller was lost
        std::sort(seen.begin(), seen.end());
        span = seen[size_t(double(seen.size() - 1) * .9)] * 100 / HELD;
        return span >= SpanRange.least && span <= SpanRange.most ? Done : Missed;
    }
    void Calibration::Into(Settings& settings) const {
        settings.arms = ArmsBy::Length;
        settings.span = std::round(span);
        settings.arm = std::clamp(std::round(span * ARM), ArmRange.least, ArmRange.most);
    }
}
