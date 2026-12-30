#pragma once
#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "figure.hpp"

/// A human out of highsaber.txt, and the lines about it that say what HighSaber makes of it
static std::pair<AvatarExtender::Figure, std::vector<std::vector<float>>> ReadHuman(char const* file) {
    using namespace AvatarExtender;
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
