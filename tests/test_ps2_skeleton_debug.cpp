#include "resources/ps2_skeleton_debug.h"

#include <array>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace {
using Bone = tmnt::resources::ObjMesh::Bone;

Bone translated(float x, float y, float z, int16_t parent) {
    Bone bone;
    bone.parentIndex = parent;
    bone.localBindMatrix = {1,0,0,0, 0,1,0,0, 0,0,1,0, x,y,z,1};
    return bone;
}
}

int main() {
    std::vector<Bone> skeleton = {
        translated(1.0f, 2.0f, 3.0f, -1),
        translated(0.5f, -1.0f, 2.0f, 0),
        translated(-2.0f, 0.25f, 1.0f, 1),
    };
    std::vector<std::array<float, 6>> segments;
    std::string error;
    if (!tmnt::resources::buildBindSkeletonSegments(skeleton, segments, error) || segments.size() != 2) {
        std::cerr << "valid bind hierarchy failed: " << error << '\n';
        return 1;
    }
    const std::array<float, 6> expectedFirst{1.0f,2.0f,3.0f, 1.5f,1.0f,5.0f};
    const std::array<float, 6> expectedSecond{1.5f,1.0f,5.0f, -0.5f,1.25f,6.0f};
    for (size_t i = 0; i < 6; ++i) {
        if (std::fabs(segments[0][i] - expectedFirst[i]) > 1e-6f ||
            std::fabs(segments[1][i] - expectedSecond[i]) > 1e-6f) {
            std::cerr << "bind skeleton segment does not compose parent and local translations\n";
            return 2;
        }
    }

    std::vector<std::array<float, 16>> animatedPose;
    for (const auto& bone : skeleton) animatedPose.push_back(bone.localBindMatrix);
    animatedPose[0][12] += 5.0f;
    if (!tmnt::resources::buildPoseSkeletonSegments(skeleton, animatedPose, segments, error) ||
        segments.size() != 2) {
        std::cerr << "valid animated pose hierarchy failed: " << error << '\n';
        return 3;
    }
    const std::array<float, 6> expectedAnimatedFirst{6.0f,2.0f,3.0f, 6.5f,1.0f,5.0f};
    const std::array<float, 6> expectedAnimatedSecond{6.5f,1.0f,5.0f, 4.5f,1.25f,6.0f};
    for (size_t i = 0; i < 6; ++i) {
        if (std::fabs(segments[0][i] - expectedAnimatedFirst[i]) > 1e-6f ||
            std::fabs(segments[1][i] - expectedAnimatedSecond[i]) > 1e-6f) {
            std::cerr << "animated skeleton segments do not follow posed parent transforms\n";
            return 4;
        }
    }

    skeleton[0].parentIndex = 2;
    if (tmnt::resources::buildBindSkeletonSegments(skeleton, segments, error) || error.empty() || !segments.empty()) {
        std::cerr << "cyclic bind hierarchy was not rejected\n";
        return 3;
    }
    skeleton[0].parentIndex = -1;
    skeleton[1].parentIndex = 99;
    if (tmnt::resources::buildBindSkeletonSegments(skeleton, segments, error) || error.empty()) {
        std::cerr << "out-of-range bind parent was not rejected\n";
        return 4;
    }
    std::cout << "PS2 bind-skeleton debug segment tests passed\n";
    return 0;
}
