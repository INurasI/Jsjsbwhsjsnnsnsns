#include "resources/ps2_animation_pose.h"
#include "resources/ps2_animation_reader.h"
#include "resources/ps2_geo_mesh_reader.h"
#include "resources/ps2_skeleton_reader.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace {
using Matrix4 = tmnt::resources::Ps2CpuSkinner::Matrix4;
constexpr float kSqrtHalf = 0.7071067811865475f;

Matrix4 identity() {
    Matrix4 result{};
    result[0] = result[5] = result[10] = result[15] = 1.0f;
    return result;
}

tmnt::resources::ObjMesh::AnimationKey key(uint32_t frame, uint8_t components,
                                             float x, float y, float z, float w = 0.0f) {
    tmnt::resources::ObjMesh::AnimationKey result;
    result.frame = frame;
    result.componentCount = components;
    result.value = {x, y, z, w};
    return result;
}

bool runOriginalCandidateSweep(const char* resourcePath, const char* geoPath) {
    std::ifstream resourceFile(resourcePath, std::ios::binary), geoFile(geoPath, std::ios::binary);
    if (!resourceFile || !geoFile) { std::cerr << "cannot open candidate resource or GEO sample\n"; return false; }
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(resourceFile)), {});
    std::vector<uint8_t> geo((std::istreambuf_iterator<char>(geoFile)), {});
    tmnt::resources::ObjMesh decoded;
    std::string error;
    tmnt::resources::Ps2GeoMeshReader geoReader;
    if (!geoReader.decode(geo.data(), geo.size(), decoded, error)) {
        std::cerr << "original GEO parse failed: " << error << '\n'; return false;
    }
    tmnt::resources::Ps2SkeletonReader skeletonReader;
    if (!skeletonReader.decodeModel(bytes.data(), bytes.size(),
            tmnt::resources::Ps2SkeletonReader::kBlackGatorModelKey,
            tmnt::resources::Ps2SkeletonReader::kBlackGatorBoneReferencesOffset,
            decoded, error)) {
        std::cerr << "original GAO parse failed: " << error << '\n'; return false;
    }
    tmnt::resources::Ps2AnimationLoadReport loadReport;
    tmnt::resources::Ps2AnimationReader reader;
    if (!reader.decodeActionKit(bytes.data(), bytes.size(),
            tmnt::resources::Ps2AnimationReader::kBlackGatorActionKitKey,
            decoded, loadReport, error)) {
        std::cerr << "candidate ACT/EVE parse failed: " << error << '\n'; return false;
    }
    tmnt::resources::Ps2AnimationPoseEvaluator evaluator;
    tmnt::resources::Ps2CpuSkinner skinner;
    size_t evaluated = 0;
    float largestCandidateDisplacement = 0.0f;
    uint32_t largestClipKey = 0, largestFrame = 0;
    size_t largestVertex = 0;
    std::array<uint16_t, 4> largestJoints{};
    std::array<float, 4> largestWeights{};
    std::vector<Matrix4> largestPose, largestSkinMatrices;
    for (const auto& animation : decoded.animations) {
        const uint32_t sampleFrames[] = {0, animation.durationFrames / 2, animation.durationFrames};
        for (uint32_t frame : sampleFrames) {
            std::vector<Matrix4> pose, skinMatrices;
            tmnt::resources::Ps2CandidatePoseReport report;
            tmnt::resources::ObjMesh posed;
            if (!evaluator.evaluateLocalPose(decoded.skeleton, animation, frame, pose, report, error) ||
                !skinner.buildSkinMatrices(decoded.skeleton, pose, skinMatrices, error) ||
                !skinner.apply(decoded, skinMatrices, posed, error)) {
                std::cerr << "candidate pose/skin failed for clip " << animation.actionKey
                          << " at frame " << frame << ": " << error << '\n'; return false;
            }
            for (size_t i = 0; i < decoded.vertices.size(); i += 6) {
                for (size_t axis = 0; axis < 3; ++axis) {
                    const float delta = std::fabs(posed.vertices[i + axis] - decoded.vertices[i + axis]);
                    if (!std::isfinite(delta)) return false;
                    if (delta > largestCandidateDisplacement) {
                        largestCandidateDisplacement = delta;
                        largestClipKey = animation.actionKey;
                        largestFrame = frame;
                        largestVertex = i / 6;
                        largestJoints = decoded.boneIndices[i / 6];
                        largestWeights = decoded.boneWeights[i / 6];
                        largestPose = pose;
                        largestSkinMatrices = skinMatrices;
                    }
                }
            }
        }
        ++evaluated;
    }
    std::cout << "Candidate local-pose + CPU-skin sweep on original Black Gator data: "
              << evaluated << " clips sampled at start/mid/end; largest sampled vertex-axis delta="
              << largestCandidateDisplacement << " at action 0x" << std::hex << largestClipKey
              << std::dec << " frame " << largestFrame << " expanded vertex " << largestVertex
              << " (candidate gizmo/TRS/interpolation assumptions, not runtime validation)\n";
    for (size_t influence = 0; influence < 4; ++influence) {
        const size_t bone = largestJoints[influence];
        if (largestWeights[influence] <= 1e-6f || bone >= largestPose.size()) continue;
        std::cout << "  joint " << bone << " weight " << largestWeights[influence]
                  << " localT=" << largestPose[bone][12] << ',' << largestPose[bone][13] << ','
                  << largestPose[bone][14] << " skinT=" << largestSkinMatrices[bone][12] << ','
                  << largestSkinMatrices[bone][13] << ',' << largestSkinMatrices[bone][14] << '\n';
    }
    return true;
}
}

int main(int argc, char** argv) {
    std::vector<tmnt::resources::ObjMesh::Bone> skeleton(2);
    skeleton[0].localBindMatrix = identity();
    skeleton[1].localBindMatrix = identity();
    skeleton[1].localBindMatrix[12] = 1.0f;

    tmnt::resources::ObjMesh::AnimationClip clip;
    clip.durationFrames = 10;
    tmnt::resources::ObjMesh::AnimationTrack rotation;
    rotation.gizmo = 1;
    rotation.interpolationType = 0x4010;
    rotation.keys = {key(0, 4, 0, 0, 0, 1), key(10, 4, 0, 0, kSqrtHalf, kSqrtHalf)};
    tmnt::resources::ObjMesh::AnimationTrack translation;
    translation.gizmo = 1;
    translation.interpolationType = 0x0001;
    translation.keys = {key(0, 3, 1, 0, 0), key(10, 3, 3, 2, -1)};
    tmnt::resources::ObjMesh::AnimationTrack actorRoot;
    actorRoot.gizmo = 0xffff;
    actorRoot.interpolationType = 0x0001;
    actorRoot.keys = {key(0, 3, 0, 0, 0)};
    clip.tracks = {rotation, translation, actorRoot};

    tmnt::resources::Ps2AnimationPoseEvaluator evaluator;
    tmnt::resources::Ps2CandidatePoseReport report;
    std::vector<Matrix4> pose;
    std::string error;
    if (!evaluator.evaluateLocalPose(skeleton, clip, 5, pose, report, error)) {
        std::cerr << "synthetic candidate pose failed: " << error << '\n'; return 1;
    }
    if (pose.size() != 2 || std::fabs(pose[1][12] - 2.0f) > 1e-6f ||
        std::fabs(pose[1][13] - 1.0f) > 1e-6f || std::fabs(pose[1][14] + 0.5f) > 1e-6f ||
        std::fabs(pose[1][0] - kSqrtHalf) > 1e-5f ||
        std::fabs(pose[1][1] - kSqrtHalf) > 1e-5f ||
        report.appliedRotationTracks != 1 || report.appliedTranslationTracks != 1 ||
        report.ignoredNonBoneTracks != 1) return 2;

    if (!evaluator.evaluateLocalPose(skeleton, clip, 100, pose, report, error) ||
        std::fabs(pose[1][12] - 3.0f) > 1e-6f || std::fabs(pose[1][13] - 2.0f) > 1e-6f ||
        std::fabs(pose[1][1] - 1.0f) > 1e-5f) return 3;

    auto ambiguous = clip;
    ambiguous.tracks.push_back(rotation);
    if (evaluator.evaluateLocalPose(skeleton, ambiguous, 5, pose, report, error) ||
        !pose.empty() || error.empty()) return 4;
    auto unsorted = clip;
    unsorted.tracks[0].keys[0].frame = 11;
    if (evaluator.evaluateLocalPose(skeleton, unsorted, 5, pose, report, error) ||
        !pose.empty() || error.empty()) return 5;

    std::cout << "Synthetic candidate pose interpolation and bounds tests passed\n";
    if (argc == 3 && !runOriginalCandidateSweep(argv[1], argv[2])) return 6;
    return 0;
}
