#include "hands.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace AvatarExtender {
    // As HighSaber's replay viewer has them: where a wrist is on a handle, and until where an arm bends before it gets longer
    static constexpr float GRIP = .07f, SOFT = .94f, PI = std::numbers::pi_v<float>;
    /// Where an elbow points, from where the hand is from the shoulder (outwards, up, ahead) in arm's lengths: 1, x, y, z, xx, yy, zz, xy, xz, yz. Learned from how real people move (people.js).
    static constexpr float ELBOW[3][10] = {{.31f, -.22f, .3f, .35f, -.17f, .05f, -.06f, .69f, .33f, -.09f}, {-.44f, -.14f, -.07f, -.56f, -.3f, .43f, .3f, -.28f, .24f, .43f}, {-.55f, -.13f, .47f, .34f, .36f, .07f, .36f, .12f, -.61f, .32f}};

    Quat Facing(Vec forward, Vec up) {
        Vec const f = Unit(forward);
        if (Dot(f, f) < .5f) return {};
        Vec r = Cross(up, f);
        if (Length(r) < 1e-6f) r = Cross(std::abs(f.y) < .9f ? Vec{0, 1, 0} : Vec{0, 0, 1}, f);
        r = Unit(r);
        Vec const u = Cross(f, r);
        float const trace = r.x + u.y + f.z;
        if (trace > 0) { float const s = std::sqrt(trace + 1) * 2; return Unit(Quat{(u.z - f.y) / s, (f.x - r.z) / s, (r.y - u.x) / s, s / 4}); }
        if (r.x > u.y && r.x > f.z) { float const s = std::sqrt(1 + r.x - u.y - f.z) * 2; return Unit(Quat{s / 4, (u.x + r.y) / s, (f.x + r.z) / s, (u.z - f.y) / s}); }
        if (u.y > f.z) { float const s = std::sqrt(1 + u.y - r.x - f.z) * 2; return Unit(Quat{(u.x + r.y) / s, s / 4, (f.y + u.z) / s, (f.x - r.z) / s}); }
        float const s = std::sqrt(1 + f.z - r.x - u.y) * 2;
        return Unit(Quat{(f.x + r.z) / s, (f.y + u.z) / s, s / 4, (r.y - u.x) / s});
    }

    Quat Around(Vec axis, float angle) { float const s = std::sin(angle / 2); return {axis.x * s, axis.y * s, axis.z * s, std::cos(angle / 2)}; }

    std::vector<Pose> Standing(std::vector<Joint> const& joints) {
        std::vector<Pose> made(joints.size());
        for (size_t i = 0; i < joints.size(); i++) {
            auto const& j = joints[i];
            if (j.parent < 0) { made[i] = {}; continue; }
            auto const& up = made[j.parent];
            made[i] = {up.position + Rotate(up.rotation, j.position * up.scale), Unit(up.rotation * j.rotation), up.scale * j.scale};
        }
        return made;
    }

    std::pair<Vec, Vec> Reach(Vec from, float a, float b, Vec to, Vec way) {
        Vec const d = to - from;
        float const far = std::clamp(Length(d), std::abs(a - b) + 1e-4f, (a + b) * .9995f);
        Vec dir = Unit(d);
        if (Dot(dir, dir) < .5f) dir = {0, -1, 0};
        Vec side = Unit(way - dir * Dot(way, dir));
        if (Dot(side, side) < .5f) side = Unit(Cross(dir, std::abs(dir.y) < .9f ? Vec{0, 1, 0} : Vec{1, 0, 0}));
        float const c = std::clamp((a * a + far * far - b * b) / (2 * a * far), -1.f, 1.f);
        return {from + dir * (c * a) + side * (std::sqrt(1 - c * c) * a), from + dir * far};
    }

    float Stretched(float share) { return share > SOFT ? share / (SOFT + (.993f - SOFT) * std::tanh((share - SOFT) / (.993f - SOFT))) : 1; }

    Pose OnHandle(Figure::Arm const& arm, Pose const& saber, float scale) { return {saber.position + Rotate(saber.rotation, arm.grip * scale), Unit(saber.rotation * arm.turn), scale}; }

    static float Near(float angle) { return angle - 2 * PI * std::round(angle / (2 * PI)); }
    /// Up to `from` as it is, then slower and slower up to `most`
    static float Eased(float v, float from, float most) { float const a = std::abs(v); return a <= from ? v : std::copysign(from + (most - from) * std::tanh((a - from) / (most - from)), v); }
    static float Ease(float t) { t = std::clamp(t, 0.f, 1.f); return t * t * (3 - 2 * t); }
    /// The part of a turn that goes around an axis, as an angle in radians
    static float TwistAround(Quat q, Vec axis) { return Near(2 * std::atan2(Dot({q.x, q.y, q.z}, axis), q.w)); }

    /// Where an elbow points, when the hand is that far from the shoulder
    static Vec Elbow(float sign, Quat chest, Vec far, float whole) {
        Vec const v = Rotate(Back(chest), far) * (1 / whole);
        float const x = v.x * sign, y = v.y, z = v.z, all[10] = {1, x, y, z, x * x, y * y, z * z, x * y, x * z, y * z};
        float made[3]{};
        for (int i = 0; i < 3; i++) for (int k = 0; k < 10; k++) made[i] += ELBOW[i][k] * all[k];
        return Rotate(chest, {sign * made[0], made[1], made[2]});
    }

    ArmPose Holding::Move(Figure const& figure, int side, ArmAt const& at, float seconds) {
        auto const& arm = figure.arms[side];
        float const sign = side ? 1.f : -1.f, own[2] = {arm.lengths[0] * at.scale * at.longer, arm.lengths[1] * at.scale * at.longer}, whole = own[0] + own[1];
        Quat const restUpper = figure.rest[arm.upper].rotation, restLower = figure.rest[arm.lower].rotation, restHand = figure.rest[arm.hand].rotation;
        Vec const upperWay = figure.rest[arm.lower].position - figure.rest[arm.upper].position, lowerWay = figure.rest[arm.hand].position - figure.rest[arm.lower].position;
        // Without a moment before, everything is as if it had always been like this
        if (seconds > .25f) started = false;
        seconds = std::clamp(seconds, 1e-4f, .25f);
        auto even = [&](auto& was, auto const& now, float long_) { if (!started) was = now; else was = was + (now - was) * (1 - std::exp(-seconds / long_)); };
        // Both bones for a hand somewhere. As made, an arm bends with its elbow back
        struct Both { Quat upper, lower; Vec elbow, end; };
        auto reach = [&](Vec from, Vec to, Vec way, float longer) {
            auto const [elbow, end] = Reach(from, own[0] * longer, own[1] * longer, to, way);
            auto turn = [&](Vec rested, Vec now) { return Unit(Facing(now, way) * Back(Facing(rested, {0, 0, -1}))); };
            return Both{turn(upperWay, elbow - from), turn(lowerWay, end - elbow), elbow, end};
        };

        // ---- Where the elbow goes, and how the hand holds the saber ----
        Vec const wanted = OnHandle(arm, at.saber, at.scale).position, far = wanted - at.joint, dir = Unit(far), axis = Unit(lowerWay);
        Vec const thumb = Unit(Vec{0, 0, 1} - axis * axis.z);
        Vec palm = Cross(thumb, axis); if (palm.y > 0) palm = palm * -1;
        // Only what is across the arm counts. When there's little of it, the moments before decide
        Vec const points = Elbow(sign, at.chest, far, whole);
        even(calm, points - dir * Dot(points, dir), .08f);
        // How a wrist would be turned (around the arm), bent towards the palm and towards the thumb
        struct Wrist { Quat turn; float twist, flex, side; };
        auto wrist = [&](Vec to, float by) {
            Quat const turn = reach(at.joint, wanted, to, 1).lower, q = Unit(Back(turn) * at.saber.rotation * Around({0, 0, 1}, by) * arm.turn * Back(restHand));
            float const turned = TwistAround(q, axis);
            Vec const b = Rotate(Back(Around(axis, turned)), Rotate(q, axis));
            float const bend = std::acos(std::clamp(Dot(b, axis), -1.f, 1.f)), l = std::hypot(Dot(b, palm), Dot(b, thumb));
            return Wrist{turn, turned, l > 0 ? bend * Dot(b, palm) / l : 0, l > 0 ? bend * Dot(b, thumb) / l : 0};
        };
        auto over = [](float v, float from, float most) { return std::max(0.f, v - from) / (most - from); };
        auto pain = [&](Wrist const& w) { float const a = over(std::abs(w.twist), .8f, 1.5f), b = over(std::hypot(w.flex / 1.2f, w.side / .65f), .6f, 1); return a * a + b * b; };
        auto best = [](auto const& options, auto&& cost) {
            auto costs = options;
            for (size_t i = 0; i < options.size(); i++) costs[i] = cost(options[i]);
            // Against the least one, as all of them can be too large for what is left of them to be more than 0
            float const least = *std::min_element(costs.begin(), costs.end());
            float sum = 0, all = 0;
            for (size_t i = 0; i < options.size(); i++) { float const much = std::exp(-2.5f * (costs[i] - least)); sum += options[i] * much; all += much; }
            return sum / all;
        };
        auto turnedBy = [&](float angle) { return Rotate(Around(dir, angle), calm); };
        even(swing, best(std::array{-.9f, -.6f, -.3f, 0.f, .3f, .6f, .9f}, [&](float a) { return pain(wrist(turnedBy(a), 0)) + (a / .45f) * (a / .45f); }), .07f);
        Vec const out = turnedBy(swing);
        even(roll, best(std::array{-.8f, -.4f, 0.f, .4f, .8f}, [&](float a) { return pain(wrist(out, a)) + (a / .8f) * (a / .8f) * .3f; }), .05f);
        auto const w = wrist(out, roll);
        // A turn of 190 degrees is one of -170 as well. The one that goes on from before and strains less. HighSaber weighs this 30 times a second
        float const share = seconds * 30;
        std::array<float, 3> next{};
        for (int k = 0; k < 3; k++) {
            float const v = w.twist + float(k - 1) * 2 * PI, strain = std::pow(std::max(0.f, std::abs(v) - 1.4f), 2.f) * share;
            float least = started ? std::numeric_limits<float>::infinity() : 0;
            if (started) for (int n = 0; n < 3; n++) { float const b = before + float(n - 1) * 2 * PI; least = std::min(least, costs[n] + (v - b) * (v - b) * 3 / share); }
            next[k] = least + strain;
        }
        auto const least = std::min_element(next.begin(), next.end());
        for (int k = 0; k < 3; k++) costs[k] = next[k] - *least;
        before = w.twist;
        // A saber that keeps turning has to be let go of and taken again: that takes a moment
        even(twist, Eased(w.twist + float(least - next.begin() - 1) * 2 * PI, 1.1f, 1.55f), .025f);
        float const much = std::hypot(w.flex / 1.2f, w.side / .65f), less = much > 0 ? Eased(much, .7f, 1) / much : 1, bend = std::hypot(w.flex, w.side);
        Vec const to = bend > 1e-6f ? Unit(palm * w.flex + thumb * w.side) : palm;
        Quat const held = w.turn * Around(axis, twist) * Around(Unit(Cross(axis, to)), bend * less) * restHand, holds = Unit(Back(at.saber.rotation) * held);
        hold = started ? Mix(hold, holds, 1 - std::exp(-seconds / .035f)) : holds;
        even(way, out, .045f);
        started = true;

        // ---- The arm itself. The hand turns around the middle of the handle in its palm ----
        Vec const from = arm.grip - arm.middle;
        auto place = [&](Quat turn) { return at.saber.position + (Rotate(at.saber.rotation, arm.middle) + Rotate(turn * Back(arm.turn), from)) * at.scale; };
        ArmPose made;
        made.hand = Unit(at.saber.rotation * hold);
        made.wrist = place(made.hand);
        made.joint = at.joint;
        if (at.shoulder) {
            // A shoulder comes forward, up and out as far as a person's to where the hand reaches, at most a third of a right angle
            Pose const& here = *at.shoulder;
            float const need = .7f * Ease((Length(made.wrist - at.joint) / whole - .45f) / .6f) + .3f * Ease((made.wrist.y - at.joint.y) / whole);
            Quat const all = Between(at.joint - here.position, made.wrist - here.position);
            float const angle = 2 * std::acos(std::clamp(all.w, -1.f, 1.f)), part = angle > 1e-6f ? std::min(need * .6f, .52f / angle) : 0;
            Quat const by = Around(Unit(Vec{all.x, all.y, all.z}), angle * part);
            made.shoulder = Unit(by * here.rotation);
            made.joint = here.position + Rotate(by, at.joint - here.position);
        }
        Both both; Vec after; float turn = 0, longer = 1;
        for (int round = 0;; round++) {
            longer = Stretched(Length(made.wrist - made.joint) / whole);
            both = reach(made.joint, made.wrist, way, longer);
            after = Unit(Rotate(both.lower, lowerWay));
            turn = twist + Near(TwistAround(made.hand * Back(restHand) * Back(both.lower), after) - twist);
            float const most = Eased(turn, 1.3f, 1.6f);
            if (round > 1 || std::abs(turn - most) < .002f) break;
            // Further than wanted: the handle turns a little more in the hand
            made.hand = Unit(Around(after, most - turn) * made.hand); made.wrist = place(made.hand);
        }
        made.elbow = both.elbow;
        // The hand is always at the saber, so arms that are too short grow
        made.longer = at.longer * longer;
        // A wrist can't turn on its own: the lower arm turns with it. Some models have a bone of its own for it, near the hand
        Quat const lower = Unit(Around(after, turn * (arm.twists.empty() ? .55f : .4f)) * both.lower);
        made.upper = Unit(both.upper * restUpper); made.lower = Unit(lower * restLower);
        made.twist = Unit(Around(after, turn * .35f) * lower);
        return made;
    }

    Bent Bend(Quat upper, Quat lower, Vec joint, Vec elbow, Vec wrist, float a, float b, Vec to, Vec straight) {
        float const longer = Stretched(Length(to - joint) / std::max(1e-6f, a + b));
        Vec way = elbow - joint, line = Unit(wrist - joint);
        way = way - line * Dot(way, line);
        if (Length(way) < Length(straight)) way = way + straight - line * Dot(straight, line);
        // It goes with the arm when that points somewhere else
        way = Rotate(Between(line, to - joint), way);
        auto const [bend, end] = Reach(joint, a * longer, b * longer, to, Length(way) > 1e-4f ? way : Vec{0, -1, 0});
        return {Unit(Between(elbow - joint, bend - joint) * upper), Unit(Between(wrist - elbow, end - bend) * lower), bend, end, longer};
    }

    Quat Upright(Quat q) {
        Vec look = Rotate(q, {0, 0, 1});
        look.y = 0;
        // Looking straight up or down: where the top of the head points says it
        if (Length(look) < .1f) { look = Rotate(q, {0, 1, 0}) * (Rotate(q, {0, 0, 1}).y > 0 ? -1.f : 1.f); look.y = 0; }
        return Length(look) < 1e-4f ? Quat{} : Facing(look, {0, 1, 0});
    }

    Pose Moved(Pose const& avatar, Pose const& camera, Pose const& head) {
        Quat const turn = Unit(Upright(head.rotation) * Back(Upright(camera.rotation)));
        return {head.position + Rotate(turn, avatar.position - camera.position), Unit(turn * avatar.rotation), avatar.scale};
    }
}
