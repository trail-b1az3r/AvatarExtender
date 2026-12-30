#include "figure.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <numbers>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>

#include "hands.hpp"

namespace AvatarExtender {
    // As HighSaber's replay viewer has them: where a wrist is on a handle when the hand can't be measured and how far it is tilted there,
    // how far a saber leans forward in a fist, and from the shoulder to the wrist as a share of how high the eyes are
    static constexpr float GRIP = .07f, TILT = .6f, LEAN = .35f, ARM = .345f;

    static bool Has(std::string const& name, std::initializer_list<char const*> words) {
        std::string low = name;
        std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return std::tolower(c); });
        return std::any_of(words.begin(), words.end(), [&](char const* word) { return low.find(word) != std::string::npos; });
    }
    static bool Twists(std::string const& name) { return Has(name, {"twist", "roll"}); }
    static Vec Through(std::array<float, 12> const& m, Vec p) { return {m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3], m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7], m[8] * p.x + m[9] * p.y + m[10] * p.z + m[11]}; }
    static Vec Out(Pose const& of, Vec p) { return of.position + Rotate(of.rotation, p * of.scale); }

    /// Many avatars have closed hands in their mesh while the bones inside are straight. Closing those again would open them.
    static bool Closed(Figure const& figure, std::array<int, 15> const& list) {
        int closed = 0, seen = 0;
        for (int finger = 1; finger < 5; finger++) {
            int const bone = list[finger * 3 + 2];
            if (bone < 0) continue;
            Vec sum;
            for (auto const& skin : figure.skins) {
                auto const found = std::find(skin.bones.begin(), skin.bones.end(), bone);
                if (found == skin.bones.end()) continue;
                size_t const joint = found - skin.bones.begin();
                for (size_t v = 0; v < skin.points.size(); v++) for (int k = 0; k < 4; k++)
                    if (skin.joints[v][k] == joint && skin.weights[v][k] > .5f) sum = sum + Through(skin.binds[joint], skin.points[v]) * skin.weights[v][k];
            }
            // From its last joint, a straight finger goes on the way it came
            Vec const came = Rotate(Back(figure.joints[bone].rotation), figure.joints[bone].position);
            float const tip = Length(sum), far = Length(came);
            if (!(tip > 0 && far > 0)) continue;
            seen++;
            if (Dot(sum, came) / tip / far < .3f) closed++;
        }
        return seen > 0 && closed * 2 > seen;
    }

    /// Closes a hand that is open: the turns of its fingers in the avatar's space
    static std::vector<std::pair<int, Quat>> Fist(Figure const& figure, std::array<int, 15> const& list, float sign) {
        std::vector<std::pair<int, Quat>> made;
        auto at = [&](int k) { return list[k] >= 0 ? &figure.rest[list[k]] : nullptr; };
        auto const *index = at(3), *little = at(12) ? at(12) : at(9), *next = at(4);
        if (!index || !little || !next) return made;
        Vec const along = Unit(next->position - index->position), palm = Unit(Cross(little->position - index->position, along)) * sign;
        for (int finger = 0; finger < 5; finger++) {
            auto const *a = at(finger * 3), *b = at(finger * 3 + 1), *c = at(finger * 3 + 2);
            if (!a || !b) continue;
            Vec const first = Unit(b->position - a->position), last = c ? Unit(c->position - b->position) : first;
            // It holds something already
            if (Dot(first, last) < .8f) continue;
            if (!finger) {
                // The thumb goes across, over the other fingers
                Vec const side = Unit(Cross(along, palm));
                float const own = Dot(side, first) < 0 ? -1.f : 1.f;
                static constexpr float towards[3][3] = {{.85f, .4f, .15f}, {.95f, .3f, -.05f}, {.95f, .1f, -.25f}};
                for (int k = 0; k < 3; k++) if (int const i = list[k]; i >= 0) made.emplace_back(i, Unit(Between(k ? last : first, along * towards[k][0] + palm * towards[k][1] + side * (towards[k][2] * own)) * figure.rest[i].rotation));
                continue;
            }
            Vec const axis = Unit(Cross(first, palm));
            static constexpr float bend[3] = {.8f, 1.35f, 1};
            float all = 0;
            for (int k = 0; k < 3; k++) if (int const i = list[finger * 3 + k]; i >= 0) { all += bend[k]; made.emplace_back(i, Unit(Around(axis, all) * figure.rest[i].rotation)); }
        }
        return made;
    }

    struct Hollow { Vec along, across, hollow; };
    /// The hollow of a closed hand, where a handle goes: the widest round space between the palm and the fingers, looked at from the side of the thumb.
    /// Measured on the mesh, because hands are often closed in there while their bones are straight. now: every joint with the fist closed.
    static std::optional<Hollow> HollowOf(Figure const& figure, std::vector<Pose> const& now, int k, float sign) {
        auto const& joints = figure.joints;
        int const hand = figure.bones[LeftHand + k], count = int(joints.size());
        Vec const wrist = figure.rest[hand].position;
        // Which bone right on the hand each of its bones hangs on
        std::vector<int> inside(count, -1);
        inside[hand] = hand;
        for (int i = 0; i < count; i++) if (int const p = joints[i].parent; p >= 0 && inside[p] >= 0) inside[i] = p == hand ? i : inside[p];
        auto named = [&](int given, std::initializer_list<char const*> words) {
            if (given >= 0) return given;
            for (int i = 0; i < count; i++) if (joints[i].parent == hand && Has(joints[i].name, words)) return i;
            return -1;
        };
        auto const& list = figure.fingers[k];
        int const index = named(list[3], {"index"}), little = named(list[12] >= 0 ? list[12] : list[9], {"little", "pinky"});
        if (index < 0 || little < 0) return std::nullopt;
        Vec const i = figure.rest[index].position, l = figure.rest[little].position, across = Unit(i - l), middle = (i + l) * .5f - wrist, along = Unit(middle - across * Dot(middle, across)), palm = Cross(along, across) * sign;

        std::vector<bool> thumb(count);
        for (int n = 0; n < count; n++) thumb[n] = inside[n] >= 0 && (Has(joints[n].name, {"thumb"}) || Has(joints[inside[n]].name, {"thumb"}));
        struct Spot { float a, p, c; };
        std::vector<Spot> points;
        for (auto const& skin : figure.skins) {
            std::vector<int> placed(skin.points.size(), -1);
            for (size_t v = 0; v < skin.points.size(); v++) {
                Vec sum; float much = 0, thumbs = 0;
                for (int n = 0; n < 4; n++) {
                    size_t const joint = skin.joints[v][n]; float const w = skin.weights[v][n];
                    if (!(w > 0) || joint >= skin.bones.size() || skin.bones[joint] < 0 || inside[skin.bones[joint]] < 0) continue;
                    int const bone = skin.bones[joint];
                    sum = sum + Out(now[bone], Through(skin.binds[joint], skin.points[v])) * w;
                    much += w; if (thumb[bone]) thumbs += w;
                }
                if (!(much > .6f && thumbs < .3f)) continue;
                Vec const p = sum * (1 / much) - wrist;
                placed[v] = int(points.size());
                points.push_back({Dot(p, along), Dot(p, palm), Dot(p, across)});
            }
            // Simple models have few corners, so the middles of the edges count too
            for (size_t n = 0; n < skin.indices.size(); n++) {
                size_t const from = skin.indices[n], other = n % 3 == 2 ? n - 2 : n + 1;
                if (other >= skin.indices.size() || from >= placed.size() || skin.indices[other] >= placed.size()) continue;
                int const a = placed[from], b = placed[skin.indices[other]];
                if (a >= 0 && b >= 0) { Spot const p = points[a], q = points[b]; points.push_back({(p.a + q.a) / 2, (p.p + q.p) / 2, (p.c + q.c) / 2}); }
            }
        }
        if (points.size() < 60) return std::nullopt;
        auto range = [&](float Spot::*which) {
            std::vector<float> all; all.reserve(points.size());
            for (auto const& p : points) all.push_back(p.*which);
            std::sort(all.begin(), all.end());
            return std::pair{all[size_t(double(all.size()) * .01)], all[size_t(double(all.size()) * .99)]};
        };
        auto const [a0, a1] = range(&Spot::a); auto const [p0, p1] = range(&Spot::p); auto const [c0, c1] = range(&Spot::c);
        // Closed in on most sides, or it would find the open air next to the wrist. How large a hand is comes from its length
        constexpr int sides = 16;
        float const reach = std::pow((a1 - a0) * .45f, 2.f);
        float best = -1, bestA = 0, bestP = 0;
        for (int n = 0; n <= 30; n++) for (int j = 0; j <= 20; j++) {
            float const a = a0 + (a1 - a0) * (.3f + .65f * n / 30), p = p0 + (p1 - p0) * (.15f + .75f * j / 20);
            bool around[sides]{}; float near = std::numeric_limits<float>::infinity();
            for (auto const& q : points) {
                float const x = q.a - a, y = q.p - p, d = x * x + y * y;
                near = std::min(near, d);
                if (d < reach) around[int(std::floor((std::atan2(y, x) / std::numbers::pi_v<float> + 1) * sides / 2)) % sides] = true;
            }
            int gap = 0, open = 0;
            for (int s = 0; s < sides * 2; s++) { open = around[s % sides] ? 0 : open + 1; gap = std::max(gap, open); }
            if (gap <= 4 && near > best) { best = near; bestA = a; bestP = p; }
        }
        if (best < 0) return std::nullopt;
        return Hollow{along, across, along * bestA + palm * bestP + across * ((c0 + c1) / 2)};
    }

    /// How far it is around these places, as a tape would go
    static float Girth(std::vector<std::pair<float, float>> all) {
        std::sort(all.begin(), all.end());
        std::vector<std::pair<float, float>> hull;
        for (int half = 0; half < 2; half++) {
            size_t const from = hull.size();
            for (auto const& p : all) {
                while (hull.size() >= from + 2) {
                    auto const a = hull[hull.size() - 2], b = hull.back();
                    if ((b.first - a.first) * (p.second - a.second) - (b.second - a.second) * (p.first - a.first) > 0) break;
                    hull.pop_back();
                }
                hull.push_back(p);
            }
            hull.pop_back();
            std::reverse(all.begin(), all.end());
        }
        float far = 0;
        for (size_t i = 0; i < hull.size(); i++) { auto const a = hull[i], b = hull[(i + 1) % hull.size()]; far += std::hypot(b.first - a.first, b.second - a.second); }
        return far;
    }

    /// How far it is around the body at its narrowest between the hips and the chest
    static float WaistOf(Figure const& figure) {
        auto const& bones = figure.bones;
        // Without a mesh to measure: hips are about this much wider than the legs are apart, and around it is about AROUND times as far as across
        float const apart = std::abs(figure.rest[bones[LeftUpperLeg]].position.x - figure.rest[bones[RightUpperLeg]].position.x) * 1.65f;
        int const top = bones[Chest] >= 0 ? bones[Chest] : bones[Neck] >= 0 ? bones[Neck] : bones[Head];
        float const low = figure.rest[bones[Hips]].position.y, high = figure.rest[top].position.y;
        std::set<int> const torso{bones[Hips], bones[Spine], bones[Chest], bones[UpperChest]};
        constexpr int slices = 8;
        std::vector<std::pair<float, float>> across[slices];
        if (high > low) for (auto const& skin : figure.skins) for (size_t v = 0; v < skin.points.size(); v++) {
            Vec sum; float much = 0;
            for (int n = 0; n < 4; n++) {
                size_t const joint = skin.joints[v][n]; float const w = skin.weights[v][n];
                if (!(w > 0) || joint >= skin.bones.size() || skin.bones[joint] < 0 || !torso.contains(skin.bones[joint])) continue;
                sum = sum + Out(figure.rest[skin.bones[joint]], Through(skin.binds[joint], skin.points[v])) * w; much += w;
            }
            if (much < .8f) continue;
            sum = sum * (1 / much);
            int const slice = int(std::floor((sum.y - low) / (high - low) * slices));
            if (slice >= 0 && slice < slices) across[slice].emplace_back(sum.x, sum.z);
        }
        float narrow = std::numeric_limits<float>::infinity();
        for (auto& all : across) {
            if (all.size() < 12) continue;
            // Without the few that stick out
            float ends[2][2];
            for (int way = 0; way < 2; way++) {
                std::vector<float> one;
                for (auto const& p : all) one.push_back(way ? p.second : p.first);
                std::sort(one.begin(), one.end());
                ends[way][0] = one[size_t(double(one.size() - 1) * .02)]; ends[way][1] = one[size_t(double(one.size() - 1) * .98)];
            }
            // Something small in front, such as a buckle, isn't the waist
            if (!(ends[0][1] - ends[0][0] > apart * .5f)) continue;
            for (auto& p : all) p = {std::clamp(p.first, ends[0][0], ends[0][1]), std::clamp(p.second, ends[1][0], ends[1][1])};
            narrow = std::min(narrow, Girth(all));
        }
        return std::isfinite(narrow) ? std::min(narrow, std::max(apart, figure.eyes * .12f) * 2.5f * AROUND) : apart * AROUND;
    }

    bool Figure::Measure() {
        rest = Standing(joints); arms[0] = arms[1] = {};
        for (int need : {int(Hips), int(Spine), int(Head), int(LeftUpperArm), int(LeftLowerArm), int(LeftHand), int(LeftUpperLeg), int(LeftLowerLeg), int(LeftFoot), int(RightUpperArm), int(RightLowerArm), int(RightHand), int(RightUpperLeg), int(RightLowerLeg), int(RightFoot)}) if (bones[need] < 0) return false;
        eyes = trackedHead >= 0 ? rest[trackedHead].position.y : rest[bones[Head]].position.y + .06f / size;
        waist = WaistOf(*this);

        // Both hands close before either is measured
        std::vector<Quat> turned(joints.size());
        for (size_t i = 0; i < joints.size(); i++) turned[i] = joints[i].rotation;
        for (int k = 0; k < 2; k++) {
            if (Closed(*this, fingers[k])) continue;
            auto const fist = Fist(*this, fingers[k], k ? 1.f : -1.f);
            std::map<int, Quat> now(fist.begin(), fist.end());
            for (auto const& [i, turn] : fist) {
                // How the one above is turned by then: as closed, or as something between it and a closed one makes it
                Quat below;
                int p = joints[i].parent;
                for (; p >= 0 && !now.contains(p); p = joints[p].parent) below = joints[p].rotation * below;
                turned[i] = Unit(Back(Unit((p >= 0 ? now.at(p) : Quat{}) * below)) * turn);
                arms[k].fist.emplace_back(i, turned[i]);
            }
        }
        auto bent = joints;
        for (size_t i = 0; i < bent.size(); i++) bent[i].rotation = turned[i];
        auto const now = Standing(bent);

        for (int k = 0; k < 2; k++) {
            float const sign = k ? 1.f : -1.f;
            auto& arm = arms[k];
            arm.shoulder = bones[LeftShoulder + k]; arm.upper = bones[LeftUpperArm + k]; arm.lower = bones[LeftLowerArm + k]; arm.hand = bones[LeftHand + k];
            Pose const &hand = rest[arm.hand], &lower = rest[arm.lower];
            Vec const way = hand.position - lower.position;
            auto handle = [&] { Vec const along = Rotate(arm.turn, Rotate(Back(hand.rotation), way)); arm.middle = {0, 0, arm.grip.z + along.z * GRIP / size}; };
            if (auto const fist = HollowOf(*this, now, k, sign)) {
                Quat const turn = Unit(Facing({0, -std::cos(LEAN), std::sin(LEAN)}, {0, std::sin(LEAN), std::cos(LEAN)}) * Back(Facing(fist->along, fist->across)));
                arm.middle = {0, 0, -.02f / size};
                arm.grip = arm.middle - Rotate(turn, fist->hollow);
                arm.turn = Unit(turn * hand.rotation);
                arm.measured = true;
            } else if (target[k] >= 0 && trackedHand[k] >= 0) {
                // As the avatar's maker held it
                Pose const &device = rest[trackedHand[k]], &held = rest[target[k]];
                arm.grip = Rotate(Back(device.rotation), held.position - device.position);
                arm.turn = Unit(Back(device.rotation) * held.rotation);
                handle();
            } else {
                // A fist around the handle: the thumb's side towards the blade, the palm inwards
                Vec const point{0, -std::cos(TILT), std::sin(TILT)}, thumb{0, std::sin(TILT), std::cos(TILT)};
                Quat const turn = Unit(Facing(point, thumb) * Back(Facing(Unit(way), {0, 0, 1})));
                arm.grip = (Vec{sign * .015f, 0, 0} - point * GRIP) * (1 / size);
                arm.turn = Unit(turn * hand.rotation);
                handle();
            }
            arm.lengths[0] = Length(lower.position - rest[arm.upper].position);
            arm.lengths[1] = Length(way);
            float const whole = arm.lengths[0] + arm.lengths[1];
            if (!(arm.lengths[0] > 1e-5f && arm.lengths[1] > 1e-5f)) continue;
            arm.longer = std::clamp(ARM * eyes / whole, 1.f, 1.4f);
            // Some models have more bones on the way from the shoulder to the wrist. An arm only gets longer when all of them move out
            std::set<int> along{arm.upper};
            for (int i = arm.hand; i >= 0 && i != arm.upper; i = joints[i].parent) along.insert(i);
            for (int i = 0; i < int(joints.size()); i++) {
                bool const twist = Twists(joints[i].name);
                if (i != arm.upper && (along.contains(i) || (twist && joints[i].parent != arm.hand && along.contains(joints[i].parent)))) arm.parts.push_back(i);
                if (twist && joints[i].parent == arm.lower && i != arm.hand) arm.twists.push_back(i);
            }
            arm.ready = true;
        }
        return true;
    }

    // ---- Out of the bundle ----

    static float Half(uint16_t bits) {
        int const exponent = bits >> 10 & 31, part = bits & 1023;
        float const size = exponent == 0 ? std::ldexp(float(part), -24) : exponent == 31 ? (part ? NAN : INFINITY) : std::ldexp(1 + part / 1024.f, exponent - 15);
        return bits & 0x8000 ? -size : size;
    }
    template <typename T> static T Load(uint8_t const* at) { T value; std::memcpy(&value, at, sizeof value); return value; }

    /// By Unity's number for the format: bytes for one value, and how to read it
    static constexpr int Sizes[] = {4, 2, 1, 1, 2, 2, 1, 1, 2, 2, 4, 4};
    static float Number(int format, uint8_t const* at) {
        switch (format) {
            case 0: return Load<float>(at);
            case 1: return Half(Load<uint16_t>(at));
            case 2: return *at / 255.f;
            case 3: return std::max(-1.f, Load<int8_t>(at) / 127.f);
            case 4: return Load<uint16_t>(at) / 65535.f;
            case 5: return std::max(-1.f, Load<int16_t>(at) / 32767.f);
            case 6: return *at;
            case 7: return Load<int8_t>(at);
            case 8: return Load<uint16_t>(at);
            case 9: return Load<int16_t>(at);
            case 10: return float(Load<uint32_t>(at));
            default: return float(Load<int32_t>(at));
        }
    }

    /// Corners, triangles and weights of a mesh. Nothing when it is packed in a way that isn't known, or doesn't bend.
    /// shapes: how far each blend shape is on, as the avatar's maker chose. Hands are closed by one sometimes.
    static std::optional<Skin> ReadSkin(Value const& mesh, std::vector<int> bones, std::vector<Value> const& shapes) {
        auto const& data = mesh["m_VertexData"];
        auto const& bytes = data["m_DataSize"].raw;
        size_t const count = size_t(std::max<int64_t>(0, data["m_VertexCount"].whole));
        if (mesh["m_MeshCompression"].whole || !count || bytes.empty() || count > 4'000'000) return std::nullopt;
        // 14 channels, the last two for weights and bones. Before Unity 2018.2 there were fewer, and weights were kept in a list of their own
        auto const& channels = data["m_Channels"].items;
        auto const& listed = mesh["m_Skin"].raw;
        bool const apart = channels.size() < 14;
        if (channels.empty() || (apart && listed.size() != count * 32)) return std::nullopt;
        // Before Unity 2019 formats had other numbers, with one for colors
        bool const before = mesh["unity"].whole < 2019;
        struct Channel { int stream, offset, format, size; };
        std::vector<Channel> all;
        for (auto const& c : channels) all.push_back({int(c["stream"].whole), int(c["offset"].whole), int(c["format"].whole) - (before && c["format"].whole > 2), int(c["dimension"].whole) & 15});
        std::vector<int> strides, starts;
        for (auto const& c : all) {
            if (!c.size) continue;
            if (c.format < 0 || c.format > 11 || c.stream < 0 || c.stream > 7) return std::nullopt;
            if (int(strides.size()) <= c.stream) strides.resize(c.stream + 1);
            strides[c.stream] = std::max(strides[c.stream], (c.offset + Sizes[c.format] * c.size + 3) / 4 * 4);
        }
        size_t at = 0;
        std::vector<size_t> begins;
        for (int stride : strides) { begins.push_back(at); at = (at + count * stride + 15) / 16 * 16; }
        auto read = [&](Channel const& c, size_t v, int i) -> float {
            size_t const from = begins[c.stream] + v * strides[c.stream] + c.offset + size_t(i) * Sizes[c.format];
            return from + Sizes[c.format] <= bytes.size() ? Number(c.format, bytes.data() + from) : 0;
        };
        Channel const &place = all[0], weight = apart ? Channel{} : all[12], bone = apart ? Channel{0, 0, 0, 4} : all[13];
        if (place.size < 3 || !bone.size) return std::nullopt;
        Skin skin;
        skin.bones = std::move(bones);
        for (auto const& m : mesh["m_BindPose"].items) skin.binds.push_back({m["e00"].Real(), m["e01"].Real(), m["e02"].Real(), m["e03"].Real(), m["e10"].Real(), m["e11"].Real(), m["e12"].Real(), m["e13"].Real(), m["e20"].Real(), m["e21"].Real(), m["e22"].Real(), m["e23"].Real()});
        if (skin.binds.empty()) return std::nullopt;
        // Bones without a bind can't be used
        skin.bones.resize(std::min(skin.bones.size(), skin.binds.size()));
        skin.points.resize(count); skin.joints.resize(count); skin.weights.resize(count);
        for (size_t v = 0; v < count; v++) {
            skin.points[v] = {read(place, v, 0), read(place, v, 1), read(place, v, 2)};
            for (int k = 0; k < 4; k++) {
                if (apart) {
                    skin.weights[v][k] = Load<float>(listed.data() + v * 32 + k * 4);
                    skin.joints[v][k] = uint16_t(std::clamp(Load<int32_t>(listed.data() + v * 32 + 16 + k * 4), 0, 65535));
                } else {
                    skin.joints[v][k] = k < bone.size ? uint16_t(std::clamp(std::round(read(bone, v, k)), 0.f, 65535.f)) : 0;
                    skin.weights[v][k] = k >= bone.size ? 0.f : weight.size ? k < weight.size ? read(weight, v, k) : 0.f : k ? 0.f : 1.f;
                }
                if (skin.joints[v][k] >= skin.bones.size()) skin.weights[v][k] = 0;
            }
        }
        auto const &shaped = mesh["m_Shapes"], &channel = shaped["channels"], &frames = shaped["shapes"], &full = shaped["fullWeights"];
        auto const& moved = shaped["vertices"].raw;
        for (size_t i = 0; i < std::min(shapes.size(), channel.items.size()); i++) {
            float const on = shapes[i].Real();
            int64_t const frame = channel.items[i]["frameIndex"].whole + channel.items[i]["frameCount"].whole - 1;
            if (!(std::abs(on) > .01f) || frame < 0 || size_t(frame) >= frames.items.size()) continue;
            float const all = size_t(frame) < full.items.size() ? full.items[size_t(frame)].Real() : 0, much = on / (all != 0 ? all : 100);
            size_t const first = size_t(frames.items[size_t(frame)]["firstVertex"].whole), many = size_t(frames.items[size_t(frame)]["vertexCount"].whole);
            for (size_t v = first; v < first + many && (v + 1) * 40 <= moved.size(); v++) {
                auto const* one = moved.data() + v * 40;
                if (uint32_t const corner = Load<uint32_t>(one + 36); corner < count) skin.points[corner] = skin.points[corner] + Vec{Load<float>(one), Load<float>(one + 4), Load<float>(one + 8)} * much;
            }
        }
        auto const& raw = mesh["m_IndexBuffer"].raw;
        bool const wide = mesh["m_IndexFormat"].whole == 1;
        size_t const each = wide ? 4 : 2;
        skin.indices.assign(raw.size() / each, 0);
        for (auto const& part : mesh["m_SubMeshes"].items) {
            size_t const start = size_t(part["firstByte"].whole) / each, many = size_t(part["indexCount"].whole);
            uint32_t const base = uint32_t(part["baseVertex"].whole);
            for (size_t i = start; i < std::min(start + many, skin.indices.size()); i++) skin.indices[i] = (wide ? Load<uint32_t>(raw.data() + i * 4) : Load<uint16_t>(raw.data() + i * 2)) + base;
        }
        return skin;
    }

    std::shared_ptr<Figure const> ReadFigure(std::map<int64_t, Object> const& objects, std::vector<Joint> const& joints, float size, std::unordered_map<int64_t, int> const& numbers, std::unordered_map<int64_t, int> const& owners) try {
        enum { Avatar = 90, Animator = 95, MonoBehaviour = 114, SkinnedMeshRenderer = 137 };
        auto at = [&](Value const& reference, int kind) -> Value const* {
            auto const found = reference["m_FileID"].whole == 0 ? objects.find(reference["m_PathID"].whole) : objects.end();
            return found != objects.end() && found->second.kind == kind ? &found->second.value : nullptr;
        };
        auto numbered = [&](std::unordered_map<int64_t, int> const& all, Value const& reference) { auto const found = all.find(reference["m_PathID"].whole); return reference["m_FileID"].whole || found == all.end() ? -1 : found->second; };
        auto figure = std::make_shared<Figure>();
        figure->joints = joints;
        if (size > 1e-4f) figure->size = size;

        for (int i = 0; i < int(joints.size()); i++) if (joints[i].parent == 0) {
            if (joints[i].name == "Head" && figure->trackedHead < 0) figure->trackedHead = i;
            if (joints[i].name == "LeftHand" && figure->trackedHand[0] < 0) figure->trackedHand[0] = i;
            if (joints[i].name == "RightHand" && figure->trackedHand[1] < 0) figure->trackedHand[1] = i;
        }
        // How the avatar's maker placed the hands
        static constexpr char const* targets[2][2] = {{"LeftHandTarget", "solver_leftArm_target"}, {"RightHandTarget", "solver_rightArm_target"}};
        for (auto const& [id, object] : objects) if (object.kind == MonoBehaviour)
            for (int k = 0; k < 2; k++) for (auto const* field : targets[k]) if (figure->target[k] < 0) figure->target[k] = object.value.Has(field) ? numbered(numbers, object.value[field]) : -1;
        for (int k = 0; k < 2; k++) for (int i = 0; i < int(joints.size()) && figure->target[k] < 0; i++) if (joints[i].name == targets[k][0] && joints[i].parent == figure->trackedHand[k]) figure->target[k] = i;

        // Which of the joints is which part of a human
        bool human = false;
        for (auto const& [id, object] : objects) {
            if (object.kind != Animator || human) continue;
            int const from = numbered(owners, object.value["m_GameObject"]);
            auto const* avatar = at(object.value["m_Avatar"], Avatar);
            if (!avatar || from < 0) continue;
            auto const& body = (*avatar)["m_Avatar"]["m_Human"]["data"];
            auto const& list = body["m_HumanBoneIndex"].items;
            if (list.empty() || list[0].whole < 0) continue;
            std::unordered_map<std::string, int64_t> hashes;
            for (auto const& pair : (*avatar)["m_TOS"].items) if (pair.fields.size() == 2) hashes.emplace(pair.fields[1].second.text, pair.fields[0].second.whole);
            std::unordered_map<int64_t, int> here;
            size_t const deep = joints[from].path.size();
            for (int i = from + 1; i < int(joints.size()); i++) {
                auto const& path = joints[i].path;
                // Joints come with all that is below right after them
                if (path.size() <= deep) break;
                std::string name;
                for (size_t n = deep; n < path.size(); n++) { if (n > deep) name += '/'; name += path[n].name; }
                if (auto const found = hashes.find(name); found != hashes.end()) here[found->second] = i;
            }
            auto const& ids = body["m_Skeleton"]["data"]["m_ID"].items;
            auto joint = [&](int64_t i) { if (i < 0 || size_t(i) >= ids.size()) return -1; auto const found = here.find(ids[size_t(i)].whole); return found == here.end() ? -1 : found->second; };
            // Before Unity 5.6 nobody had an upper chest
            bool const old = list.size() < 25;
            for (int i = 0, bone = 0; bone < HumanCount && i < int(list.size()); bone++) { if (old && bone == UpperChest) continue; figure->bones[bone] = joint(list[i++].whole); }
            for (int k = 0; k < 2; k++) {
                auto const& fingers = body[k ? "m_RightHand" : "m_LeftHand"]["data"]["m_HandBoneIndex"].items;
                for (int i = 0; i < 15 && i < int(fingers.size()); i++) figure->fingers[k][i] = joint(fingers[i].whole);
            }
            human = true;
        }
        if (!human) return nullptr;

        std::vector<bool> shown(joints.size(), true);
        for (auto const& [object, joint] : owners) if (auto const found = objects.find(object); found == objects.end() || !found->second.value["m_IsActive"].whole) shown[joint] = false;
        for (size_t i = 0; i < joints.size(); i++) if (joints[i].parent >= 0 && !shown[joints[i].parent]) shown[i] = false;
        for (auto const& [id, object] : objects) {
            if (object.kind != SkinnedMeshRenderer || !object.value["m_Enabled"].whole) continue;
            int const on = numbered(owners, object.value["m_GameObject"]);
            // What the maker switched off isn't seen
            auto const* mesh = on >= 0 && shown[on] ? at(object.value["m_Mesh"], MeshKind) : nullptr;
            if (!mesh) continue;
            std::vector<int> bones;
            for (auto const& bone : object.value["m_Bones"].items) bones.push_back(numbered(numbers, bone));
            // Without a mesh the bones still say enough for a size
            try { if (auto skin = ReadSkin(*mesh, std::move(bones), object.value["m_BlendShapeWeights"].items)) figure->skins.push_back(std::move(*skin)); } catch (std::exception const&) {}
        }
        if (!figure->Measure()) return nullptr;
        // They were only needed for that
        figure->skins = {};
        return figure;
    } catch (std::exception const&) { return nullptr; }
}
