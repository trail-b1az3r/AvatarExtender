// Tests everything that doesn't need the game: physics_test [avatars...]. For each avatar it says what is set up, and swings it.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#include "bundle.hpp"
#include "hands.hpp"
#include "physics.hpp"
#include "settings.hpp"

using namespace AvatarExtender;
static int failed = 0;
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::printf("FAILED line %d: %s\n", __LINE__, #__VA_ARGS__); failed++; } } while (0)

static Row Chain(int count, Vec step) {
    Row row{};
    row.rate = 60; row.damping = .1f; row.elasticity = .05f; row.stiffness = .1f;
    for (int i = 0; i < count; i++) row.bones.push_back({{}, i - 1, i ? step : Vec{}, {}, 1});
    return row;
}
/// Where the turns put the bones, worked out as the game does it
static std::vector<Vec> Placed(Swing const& swing, Pose holder) {
    auto const& bones = swing.Settings().bones;
    std::vector<Vec> at; std::vector<Quat> turn; std::vector<float> scale;
    for (size_t i = 0; i < bones.size(); i++) {
        int const p = bones[i].parent;
        Vec own = bones[i].position;
        for (auto const& [bone, place] : swing.Places()) if (bone == int(i)) own = place;
        Quat const q = p < 0 ? holder.rotation : turn[p]; float const s = p < 0 ? holder.scale : scale[p];
        at.push_back((p < 0 ? holder.position : at[p]) + Rotate(q, own * s)); turn.push_back(q * swing.Turns()[i]); scale.push_back(s * bones[i].scale);
    }
    return at;
}
static bool Fine(Vec v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }


static float Angle(Quat a, Quat b) { a = Unit(a); b = Unit(b); return 2 * std::acos(std::min(1.f, std::abs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w))); }

/// A human out of highsaber.txt, and the lines about it that say what HighSaber makes of it
static std::pair<Figure, std::vector<std::vector<float>>> ReadHuman(char const* file) {
    Figure figure;
    std::vector<std::vector<float>> says;
    std::ifstream in(file);
    std::string line;
    static char const* const names[] = {"hips", "leftUpperLeg", "rightUpperLeg", "leftLowerLeg", "rightLowerLeg", "leftFoot", "rightFoot", "spine", "chest", "upperChest", "neck", "head", "leftShoulder", "rightShoulder", "leftUpperArm", "rightUpperArm", "leftLowerArm", "rightLowerArm", "leftHand", "rightHand", "leftToes", "rightToes"};
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string kind, name;
        words >> kind;
        if (kind == "node") words >> name;
        std::vector<float> v;
        for (float one; words >> one;) v.push_back(one);
        if (kind == "node") {
            int const i = int(figure.joints.size());
            figure.joints.push_back({{}, name, int(v[0]), {v[1], v[2], v[3]}, Unit(Quat{v[4], v[5], v[6], v[7]}), 1});
            for (int b = 0; b < HumanCount; b++) if (name == names[b]) figure.bones[b] = i;
            // Only the knuckles: these hands are closed in the mesh, and have no finger bones to close
            for (int k = 0; k < 2; k++) { if (name == (k ? "rightIndex" : "leftIndex")) figure.fingers[k][3] = i; if (name == (k ? "rightLittle" : "leftLittle")) figure.fingers[k][12] = i; }
        } else if (kind == "mesh") {
            Skin skin;
            skin.bones = {int(v[0])}; skin.binds.emplace_back(); std::copy(v.begin() + 1, v.begin() + 13, skin.binds[0].begin());
            figure.skins.push_back(std::move(skin));
        } else if (kind == "point") {
            auto& skin = figure.skins.back();
            skin.points.push_back({v[0], v[1], v[2]}); skin.joints.push_back({}); skin.weights.push_back({1, 0, 0, 0});
        } else { v.insert(v.begin(), kind == "grip" ? 0.f : kind == "eyes" ? 1.f : 2.f); says.push_back(std::move(v)); }
    }
    return {figure, says};
}

int main(int count, char** given) {
    {
        // "hello hello hello hello" in LZ4
        uint8_t const packed[] = {0x6D, 'h', 'e', 'l', 'l', 'o', ' ', 6, 0, 0x00};
        auto const text = [&] { try { return UnpackLz4(packed, 9, 23); } catch (std::exception const&) { return std::vector<uint8_t>{}; } }();
        CHECK(text.size() == 23 && !std::memcmp(text.data(), "hello hello hello hello", 23));
        bool thrown = false;
        uint8_t const wrong[] = {0x0F, 9, 0, 1};
        try { UnpackLz4(wrong, 4, 30); } catch (std::exception const&) { thrown = true; }
        CHECK(thrown);
        // "hello" as one deflate block that is stored as it is, as a zip can have it
        uint8_t const block[] = {0x01, 5, 0, 0xFA, 0xFF, 'h', 'e', 'l', 'l', 'o'};
        auto const inflated = [&] { try { return Inflate(block, sizeof block, 5); } catch (std::exception const&) { return std::vector<uint8_t>{}; } }();
        CHECK(inflated.size() == 5 && !std::memcmp(inflated.data(), "hello", 5));
    }
    {
        Curve const line{{{0, 0, 1, 1}, {1, 1, 1, 1}}}, step{{{0, .2f, 0, INFINITY}, {1, 1, INFINITY, 0}}};
        CHECK(std::abs(line.At(.25f) - .25f) < 1e-5f && line.At(2) == 1 && Curve{}.At(.3f) == 1 && step.At(.9f) == .2f);
    }
    {
        // It lags behind, comes back to its own shape, and keeps its length
        Swing swing(Chain(6, {0, -.1f, 0}));
        Pose holder{{0, 2, 0}, {}, 1};
        swing.Reset(holder);
        float behind = 0;
        for (int i = 0; i < 30; i++) { holder.position.x += .02f; swing.Move(holder, {}, {}, 1 / 72.f); behind = std::max(behind, holder.position.x - swing.Points().back().x); auto const p = swing.Points(); for (int k = 1; k < 6; k++) CHECK(std::abs(Length(p[k] - p[k - 1]) - .1f) < 1e-4f); }
        CHECK(behind > .05f);
        for (int i = 0; i < 72 * 8; i++) swing.Move(holder, {}, {}, 1 / 72.f);
        CHECK(Length(swing.Points().back() - Vec{holder.position.x, 1.5f, 0}) < .005f);
        // Turns lead to the same places as the points
        holder.rotation = Unit(Quat{.2f, .5f, -.1f, .8f});
        for (int i = 0; i < 5; i++) swing.Move(holder, {}, {}, 1 / 72.f);
        auto const a = Placed(swing, holder), b = swing.Points();
        for (size_t i = 0; i < a.size(); i++) CHECK(Length(a[i] - b[i]) < 1e-3f);
        // Far away at once: no whip
        holder.position.z += 5;
        swing.Move(holder, {}, {}, 1 / 72.f);
        CHECK(Length(swing.Points().back() - Placed(swing, holder).back()) < 1e-3f && Length(swing.Points().back() - holder.position) < .51f);
    }
    {
        // About as far behind at every frame rate
        float at[3]; int n = 0;
        for (int rate : {72, 90, 120}) { Swing swing(Chain(5, {0, -.1f, 0})); Pose holder{{}, {}, 1}; swing.Reset(holder); for (int i = 0; i < rate; i++) { holder.position.x += 1.f / rate; swing.Move(holder, {}, {}, 1.f / rate); } at[n++] = holder.position.x - swing.Points().back().x; }
        std::printf("behind at 72, 90 and 120: %.4f %.4f %.4f\n", at[0], at[1], at[2]);
        CHECK(std::abs(at[0] - at[2]) < .15f * at[0] && std::abs(at[1] - at[2]) < .1f * at[0]);
    }
    {
        // Sideways bones hang under gravity, and stay out of a ball below them
        auto row = Chain(6, {.1f, 0, 0}); row.gravity = {0, -.01f, 0}; row.elasticity = 0; row.stiffness = 0; row.radius = .01f;
        Swing free(row); row.colliders = {0}; Swing held(row);
        std::vector<Collider> const kinds{{{}, false, 1, {}, false, .12f, 0, .12f}}; std::vector<Pose> const balls{{{.25f, -.2f, 0}, {}, 1}};
        Pose holder;
        free.Reset(holder); held.Reset(holder);
        for (int i = 0; i < 400; i++) { free.Move(holder, kinds, balls, 1 / 72.f); held.Move(holder, kinds, balls, 1 / 72.f); }
        CHECK(free.Points().back().y < -.45f);
        for (auto const& p : held.Points()) CHECK(Length(p - balls[0].position) > .115f);
    }
    {
        // Two bones on one: both end up where their points are
        Row row = Chain(2, {0, -.1f, 0}); row.bones.push_back({{}, 1, {.05f, -.1f, 0}, {}, 1}); row.bones.push_back({{}, 1, {-.05f, -.1f, 0}, {}, 1});
        Swing swing(row); Pose holder{{}, {}, 2}; swing.Reset(holder);
        for (int i = 0; i < 20; i++) { holder.position.z += .03f; swing.Move(holder, {}, {}, 1 / 72.f); }
        auto const a = Placed(swing, holder), b = swing.Points();
        CHECK(swing.Places().size() == 2);
        for (size_t i = 0; i < a.size(); i++) CHECK(Length(a[i] - b[i]) < 1e-3f);
    }
    {
        // A script on the whole skeleton: the body's own bones are left alone, and what hangs on them swings by itself
        Row row = Chain(4, {0, .1f, 0}); row.holder = {{0, "Armature"}};
        char const* names[] = {"Hips", "Spine", "Head", "Hair"};
        for (int i = 0; i < 4; i++) { row.bones[i].path = row.holder; for (int k = 0; k <= i; k++) row.bones[i].path.push_back({0, names[k]}); }
        row.bones.push_back({row.bones[3].path, 3, {0, -.1f, 0}, {}, 1}); row.bones[4].path.push_back({0, "Hair2"}); row.tips = {{4, {0, -.05f, 0}}};
        auto const parts = Apart(row, {0, 1, 2});
        CHECK(parts.size() == 1 && parts[0].bones.size() == 2 && parts[0].holder.back().name == "Head" && parts[0].bones[0].parent == -1 && parts[0].bones[1].parent == 0 && parts[0].tips.size() == 1 && parts[0].tips[0].bone == 1);
        CHECK(Apart(row, {}).size() == 1 && Apart(row, {}).at(0).bones.size() == 5 && Apart(row, {0, 1, 2, 3, 4}).empty());
    }
    {
        // The same hands and arms as HighSaber's replay viewer has for the same human and sabers
        auto [figure, says] = ReadHuman(HUMAN);
        CHECK(figure.joints.size() > 20 && figure.Measure());
        int side = 0, poses = 0;
        for (auto const& v : says) {
            auto vec = [&](size_t i) { return Vec{v[i], v[i + 1], v[i + 2]}; };
            auto quat = [&](size_t i) { return Quat{v[i], v[i + 1], v[i + 2], v[i + 3]}; };
            if (v[0] == 0) {
                auto const& arm = figure.arms[side++];
                CHECK(arm.ready && arm.measured && Length(arm.grip - vec(1)) < 1e-4f && Angle(arm.turn, quat(4)) < 2e-3f && std::abs(arm.lengths[0] * arm.longer - v[8]) < 1e-3f);
            } else if (v[0] == 1) CHECK(std::abs(figure.eyes - v[1]) < 1e-4f);
            else {
                int const k = int(v[1]);
                Holding holding;
                ArmAt const at{{vec(2), quat(5)}, Pose{vec(9), quat(12)}, vec(16), Around({0, 1, 0}, v[19]), v[20], v[21]};
                ArmPose made;
                for (int i = 0; i < 20; i++) made = holding.Move(figure, k, at, 1 / 72.f);
                CHECK(Angle(made.upper, quat(25)) < .01f && Angle(made.lower, quat(32)) < .01f && Angle(made.hand, quat(39)) < .01f);
                CHECK(Length(made.joint - vec(22)) < 2e-3f && Length(made.elbow - vec(29)) < 2e-3f && Length(made.wrist - vec(36)) < 2e-3f);
                poses++;
            }
        }
        CHECK(side == 2 && poses == 40);

        // Sabers that whirl, from close to the shoulder to further than the arm goes: the hand is on the handle all the time, however far it is, nothing jumps, and wrists stay a person's
        for (int k = 0; k < 2; k++) {
            float const sign = k ? 1.f : -1.f;
            Holding holding;
            ArmPose last;
            auto const& arm = figure.arms[k];
            Vec const joint = figure.rest[arm.upper].position;
            for (int i = 0; i < 72 * 20; i++) {
                float const t = i / 72.f;
                Pose const saber{joint + Vec{sign * .2f * std::sin(t * 2), -.2f + .3f * std::sin(t * 3), .55f + .35f * std::sin(t)}, Unit(Around({1, 0, 0}, std::sin(t * 2) * 1.5f) * Around({0, 0, 1}, sign * t * 3))};
                auto const made = holding.Move(figure, k, {saber, figure.rest[arm.shoulder], joint, {}, 1, arm.longer}, 1 / 72.f);
                // Around the middle of the handle: as far from it as the hollow of the fist is from the wrist
                float const off = Length(made.wrist - saber.position - Rotate(saber.rotation, arm.middle)), hollow = Length(arm.grip - arm.middle);
                CHECK(std::abs(off - hollow) < 1e-3f);
                float const reach = Length(made.elbow - made.joint) + Length(made.wrist - made.elbow), whole = (arm.lengths[0] + arm.lengths[1]) * made.longer;
                CHECK(std::abs(reach - whole) < whole * .002f && Fine(made.wrist) && Fine(made.elbow));
                Quat const wrist = made.hand * Back(figure.rest[arm.hand].rotation) * Back(made.lower * Back(figure.rest[arm.lower].rotation));
                Vec const along = Unit(made.wrist - made.elbow);
                CHECK(std::abs(std::remainder(2 * std::atan2(Dot({wrist.x, wrist.y, wrist.z}, along), wrist.w), 6.2831853f)) < 1.2f);
                if (i) CHECK(Length(made.elbow - last.elbow) < .08f && Angle(made.hand, last.hand) < .9f);
                last = made;
            }
        }

        // An avatar half as tall as its player: with the player's size its straight arms end where the player's do, and don't have to stretch
        auto small = figure;
        for (auto& joint : small.joints) joint.position = joint.position * .5f;
        // And with arms that are short even for it
        for (int const b : {LeftLowerArm, RightLowerArm, LeftHand, RightHand}) small.joints[small.bones[b]].position = small.joints[small.bones[b]].position * .7f;
        small.skins.clear();
        CHECK(small.Measure() && !small.arms[0].measured);
        Settings mine;
        mine.fit = true; mine.height = 182; mine.waist = 33; mine.arms = ArmsBy::Length; mine.arm = 58;
        float const scale = FitScale(small, mine), longer = FitArm(small, 1, mine, scale), whole = (small.arms[1].lengths[0] + small.arms[1].lengths[1]) * scale;
        CHECK(std::abs(small.eyes * scale - 1.82f * .936f) < 1e-3f && std::abs(whole * longer - .58f) < 1e-3f);
        CHECK(std::abs(small.waist * scale * FitWaist(small, mine, scale) - .33f) < 1e-3f);
        // By height and by an arm span that is the same, arms are as long
        mine.arms = ArmsBy::Height; float const tall = FitArm(small, 0, mine, scale);
        mine.arms = ArmsBy::Span; mine.span = 182; CHECK(std::abs(FitArm(small, 0, mine, scale) - tall) < 1e-5f);
        Vec const joint{.2f, 1.45f, 0};
        auto reached = [&](float far) { Vec const elbow = joint + Vec{whole / 2, 0, 0}, wrist = joint + Vec{whole, 0, 0}; return Bend({}, {}, joint, elbow, wrist, small.arms[1].lengths[0] * scale * longer, small.arms[1].lengths[1] * scale * longer, joint + Vec{0, 0, far}); };
        CHECK(Length(reached(.53f).wrist - (joint + Vec{0, 0, .53f})) < 1e-3f && reached(.53f).longer < 1.001f);
        // As far as the arm goes, and a little further than what was typed in: the hand is still there
        CHECK(Length(reached(.58f).wrist - (joint + Vec{0, 0, .58f})) < 1e-3f && reached(.58f).longer < 1.02f && Length(reached(.66f).wrist - (joint + Vec{0, 0, .66f})) < 1e-3f);
        // Turned with it: what was along the arm still is
        auto const front = reached(.5f);
        CHECK(Length(Unit(Rotate(front.upper, {1, 0, 0})) - Unit(front.elbow - joint)) < 1e-3f && Length(Unit(Rotate(front.lower, {1, 0, 0})) - Unit(front.wrist - front.elbow)) < 1e-3f && front.elbow.y < joint.y);
    }
    {
        // Settings: what is written is read again, older files keep what they had, and nonsense changes nothing
        Settings mine; mine.jiggle = .5f; mine.hands = mine.fit = true; mine.height = 163; mine.waist = 28; mine.arms = ArmsBy::Span; mine.arm = 51; mine.span = 161;
        std::istringstream in(WriteSettings(mine));
        auto const read = ParseSettings(in);
        CHECK(WriteSettings(read) == WriteSettings(mine) && read.hands && read.fit && read.arms == ArmsBy::Span && read.height == 163);
        std::istringstream old("# old\r\nhands=on\r\nlonger=on\r\njiggle=1.5\r\nreplays=off\r\nheight=nan\r\nwaist=\r\narm=9000\r\n");
        auto const was = ParseSettings(old);
        CHECK(!was.hands && !was.fit && was.jiggle == 1.5f && !was.replays && was.height == 170 && was.waist == 30 && was.arm == ArmRange.most);
    }
    {
        // An arm reaches a place it can, and keeps its lengths; one too far stays as long as it is
        auto [elbow, end] = Reach({0, 1.4f, 0}, .28f, .26f, {.3f, 1.2f, .25f}, {0, -1, -1});
        CHECK(Length(end - Vec{.3f, 1.2f, .25f}) < 1e-4f && std::abs(Length(elbow - Vec{0, 1.4f, 0}) - .28f) < 1e-4f && std::abs(Length(end - elbow) - .26f) < 1e-4f && elbow.y < 1.4f);
        auto [elbow2, end2] = Reach({0, 1.4f, 0}, .28f, .26f, {2, 1.4f, 0}, {0, -1, 0});
        CHECK(std::abs(Length(end2 - Vec{0, 1.4f, 0}) - .54f) < 1e-3f && Fine(elbow2));
        // Facing looks where it is told
        Quat const f = Facing({1, 0, 0}, {0, 1, 0});
        CHECK(Length(Rotate(f, {0, 0, 1}) - Vec{1, 0, 0}) < 1e-4f && Length(Rotate(f, {0, 1, 0}) - Vec{0, 1, 0}) < 1e-4f);
        // In a replay: the avatar stands where the player was, turned as they were, and not where the camera is
        Pose const camera{{1, 1.6f, -2}, Around({0, 1, 0}, .5f), 1}, head{{0, 1.7f, 0}, Around({0, 1, 0}, -.3f), 1}, avatar{{1, 0, -2.1f}, Around({0, 1, 0}, .5f), 1};
        Pose const moved = Moved(avatar, camera, head);
        CHECK(Length(moved.position - Vec{-.1f * std::sin(-.8f), .1f, -.1f * std::cos(-.8f)}) < 1e-3f);
        CHECK(Length(Rotate(moved.rotation, {0, 0, 1}) - Rotate(head.rotation, {0, 0, 1})) < 1e-3f);
    }
    {
        // Breasts the maker didn't set up bounce: they lag behind, go past where they belong, and settle
        Physics physics;
        physics.joints = {{{}, "Root", -1, {}, {}, 1}, {{{0, "Chest"}}, "Chest", 0, {0, 1.3f, 0}, {}, 1}, {{{0, "Chest"}, {0, "Breast_L"}}, "Breast_L", 1, {-.06f, 0, .08f}, {}, 1}};
        CHECK(Jiggles("BreastUpper2_L") && Jiggles("Butt_R") && !Jiggles("Hips") && !Jiggles("Button") && !Jiggles("BreastUpper2_L_end"));
        CHECK(Jiggles("\u5de6\u4e73") && Jiggles("\u304a\u3063\u3071\u3044_R") && Jiggles("\u5c3b_L") && !Jiggles("\u5c3b\u5c3e1"));
        AddJiggle(physics, 1);
        CHECK(physics.rows.size() == 1 && physics.rows[0].holder.back().name == "Chest" && physics.rows[0].tips.size() == 1);
        AddJiggle(physics, 1);
        CHECK(physics.rows.size() == 1);
        if (physics.rows.size() == 1) {
            Swing swing(physics.rows[0]);
            Pose holder{{0, 1.3f, 0}, {}, 1};
            swing.Reset(holder);
            Vec const rest = swing.Points().back();
            // Up quickly, then still
            for (int i = 0; i < 10; i++) { holder.position.y += .015f; swing.Move(holder, {}, {}, 1 / 72.f); }
            float low = 1e9f, high = -1e9f;
            int crossed = 0; float last = 0, lateLow = 1e9f, lateHigh = -1e9f;
            for (int i = 0; i < 300; i++) {
                swing.Move(holder, {}, {}, 1 / 72.f);
                float const off = swing.Points().back().y - (rest.y + .15f);
                low = std::min(low, off); high = std::max(high, off);
                if (i && (off > 0) != (last > 0)) crossed++;
                if (i >= 260) { lateLow = std::min(lateLow, off); lateHigh = std::max(lateHigh, off); }
                last = off;
            }
            CHECK(crossed >= 2);                  // it bounces
            CHECK(lateHigh - lateLow < .002f);    // and comes to rest, hanging a little lower than it was made
            CHECK(high - low > .01f && high - low < .2f);
        }
    }
    for (int i = 1; i < count; i++) try {
        auto const start = std::chrono::steady_clock::now();
        auto const physics = ReadPhysics(given[i], true);
        double const took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        size_t bones = 0; for (auto const& row : physics.rows) bones += row.bones.size();
        std::vector<Swing> swings(physics.rows.begin(), physics.rows.end());
        std::vector<Pose> const far(physics.colliders.size(), Pose{{100, 100, 100}, {}, 1});
        Pose holder{{0, 1.5f, 0}, {}, 1}; float most = 0;
        for (int f = 0; f < 1000; f++) {
            float const t = f / 72.f; Vec const before = holder.position;
            holder.position = {.3f * std::sin(t * 5), 1.5f + .1f * std::sin(t * 9), 0}; holder.rotation = Unit(Quat{.2f * std::sin(t * 3), .4f * std::sin(t * 4), 0, 1}); (void)before;
            for (auto& swing : swings) {
                swing.Move(holder, physics.colliders, far, 1 / 72.f);
                auto const a = Placed(swing, holder), b = swing.Points();
                for (size_t k = 0; k < a.size(); k++) { if (!Fine(a[k])) { CHECK(false); f = 1000; break; } most = std::max(most, Length(a[k] - b[k])); }
            }
        }
        {
            auto more = physics; AddJiggle(more, 1);
            std::printf("%s: %zu joints, %zu rows set up by the maker, %zu more for jiggling:", given[i], physics.joints.size(), physics.made, more.rows.size() - more.made);
            for (size_t r = more.made; r < more.rows.size(); r++) std::printf(" %s", more.rows[r].bones[0].path.back().name.c_str());
            std::puts("");
            if (auto const* figure = physics.figure.get()) {
                Settings mine;
                float const scale = FitScale(*figure, mine);
                std::printf("   eyes %.3f up, waist %.3f wide; for a player of 170 cm: %.2f times as large, waist %.2f times as wide\n", figure->eyes, figure->waist, scale, FitWaist(*figure, mine, scale));
                for (int k = 0; k < 2; k++) {
                    auto const& arm = figure->arms[k];
                    std::printf("   %s hand: fist %s, %zu finger bones close, %zu twist bones, wrist %.3f %.3f %.3f from the saber, arm %.3f long, %.2f times that for the player\n", k ? "right" : "left", arm.measured ? "measured" : "not measured", arm.fist.size(), arm.twists.size(), arm.grip.x, arm.grip.y, arm.grip.z, arm.lengths[0] + arm.lengths[1], FitArm(*figure, k, mine, scale));
                    CHECK(arm.ready && Fine(arm.grip) && figure->waist > 0 && scale > 0);
                }
            } else std::puts("   no whole human in it");
        }
        std::printf("%s: root \"%s\", %zu rows, %zu bones, %zu colliders, read in %.0f ms, bones and points differ by up to %.4f\n", given[i], physics.root.c_str(), physics.rows.size(), bones, physics.colliders.size(), took, most);
        if (!physics.rows.empty()) { auto const& r = physics.rows[0]; std::printf("   first: holder %s, bone %s, damping %.2f, elasticity %.2f, stiffness %.2f, inert %.2f, gravity %.4f, %zu colliders\n", r.holder.empty() ? "-" : r.holder.back().name.c_str(), r.bones[0].path.back().name.c_str(), r.damping, r.elasticity, r.stiffness, r.inert, r.gravity.y, r.colliders.size()); }
    } catch (std::exception const& error) { std::printf("%s: %s\n", given[i], error.what()); }
    std::puts(failed ? "Some checks failed" : "All checks passed");
    return failed ? 1 : 0;
}
