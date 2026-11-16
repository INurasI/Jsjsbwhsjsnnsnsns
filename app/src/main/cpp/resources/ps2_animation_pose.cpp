#include "resources/ps2_animation_pose.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace tmnt::resources {
namespace {
using Matrix4 = Ps2CpuSkinner::Matrix4;
using Quaternion = std::array<float, 4>;

bool finiteMatrix(const Matrix4& matrix) {
    return std::all_of(matrix.begin(), matrix.end(), [](float value) { return std::isfinite(value); });
}

bool normalizedQuaternion(const ObjMesh::AnimationKey& key, Quaternion& result) {
    if (key.componentCount != 4) return false;
    float squared = 0.0f;
    for (size_t i = 0; i < 4; ++i) {
        if (!std::isfinite(key.value[i])) return false;
        result[i] = key.value[i];
        squared += result[i] * result[i];
    }
    if (!std::isfinite(squared) || squared < 1e-12f) return false;
    const float inverseLength = 1.0f / std::sqrt(squared);
    for (float& value : result) value *= inverseLength;
    return true;
}

bool sampleQuaternion(const ObjMesh::AnimationTrack& track, uint32_t frame,
                      Quaternion& result) {
    if (track.keys.empty()) return false;
    auto next = std::upper_bound(track.keys.begin(), track.keys.end(), frame,
        [](uint32_t value, const ObjMesh::AnimationKey& key) { return value < key.frame; });
    if (next == track.keys.begin()) return normalizedQuaternion(*next, result);
    const auto previous = next - 1;
    Quaternion a{}, b{};
    if (!normalizedQuaternion(*previous, a)) return false;
    if (next == track.keys.end()) { result = a; return true; }
    if (!normalizedQuaternion(*next, b)) return false;
    const uint32_t span = next->frame - previous->frame;
    if (span == 0) { result = b; return true; }
    const float t = static_cast<float>(frame - previous->frame) / static_cast<float>(span);
    float dot = 0.0f;
    for (size_t i = 0; i < 4; ++i) dot += a[i] * b[i];
    if (dot < 0.0f) {
        dot = -dot;
        for (float& value : b) value = -value;
    }
    dot = std::clamp(dot, -1.0f, 1.0f);
    if (dot > 0.9995f) {
        float squared = 0.0f;
        for (size_t i = 0; i < 4; ++i) {
            result[i] = a[i] + t * (b[i] - a[i]);
            squared += result[i] * result[i];
        }
        if (!std::isfinite(squared) || squared < 1e-12f) return false;
        const float inverseLength = 1.0f / std::sqrt(squared);
        for (float& value : result) value *= inverseLength;
        return true;
    }
    const float angle = std::acos(dot);
    const float sine = std::sin(angle);
    if (!std::isfinite(sine) || std::fabs(sine) < 1e-8f) return false;
    const float weightA = std::sin((1.0f - t) * angle) / sine;
    const float weightB = std::sin(t * angle) / sine;
    for (size_t i = 0; i < 4; ++i) result[i] = weightA * a[i] + weightB * b[i];
    return true;
}

bool sampleTranslation(const ObjMesh::AnimationTrack& track, uint32_t frame,
                       std::array<float, 3>& result) {
    if (track.keys.empty()) return false;
    auto next = std::upper_bound(track.keys.begin(), track.keys.end(), frame,
        [](uint32_t value, const ObjMesh::AnimationKey& key) { return value < key.frame; });
    if (next == track.keys.begin()) {
        if (next->componentCount != 3) return false;
        for (size_t i = 0; i < 3; ++i) result[i] = next->value[i];
        return true;
    }
    const auto previous = next - 1;
    if (previous->componentCount != 3) return false;
    if (next == track.keys.end()) {
        for (size_t i = 0; i < 3; ++i) result[i] = previous->value[i];
        return true;
    }
    if (next->componentCount != 3) return false;
    const uint32_t span = next->frame - previous->frame;
    if (span == 0) {
        for (size_t i = 0; i < 3; ++i) result[i] = next->value[i];
        return true;
    }
    const float t = static_cast<float>(frame - previous->frame) / static_cast<float>(span);
    for (size_t i = 0; i < 3; ++i) {
        if (!std::isfinite(previous->value[i]) || !std::isfinite(next->value[i])) return false;
        result[i] = previous->value[i] + (next->value[i] - previous->value[i]) * t;
    }
    return true;
}

void applyRotation(Matrix4& matrix, const Quaternion& q) {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    matrix[0] = 1.0f - 2.0f * (y * y + z * z);
    matrix[1] = 2.0f * (x * y + z * w);
    matrix[2] = 2.0f * (x * z - y * w);
    matrix[4] = 2.0f * (x * y - z * w);
    matrix[5] = 1.0f - 2.0f * (x * x + z * z);
    matrix[6] = 2.0f * (y * z + x * w);
    matrix[8] = 2.0f * (x * z + y * w);
    matrix[9] = 2.0f * (y * z - x * w);
    matrix[10] = 1.0f - 2.0f * (x * x + y * y);
}
}

bool Ps2AnimationPoseEvaluator::evaluateLocalPose(
        const std::vector<ObjMesh::Bone>& skeleton,
        const ObjMesh::AnimationClip& clip,
        uint32_t frame,
        std::vector<Ps2CpuSkinner::Matrix4>& localPose,
        Ps2CandidatePoseReport& report,
        std::string& error) const {
    localPose.clear();
    report = {};
    if (skeleton.empty() || skeleton.size() > 128 || clip.tracks.empty()) {
        error = "candidate pose requires a bounded skeleton and a non-empty clip";
        return false;
    }
    localPose.reserve(skeleton.size());
    for (const auto& bone : skeleton) {
        if (!finiteMatrix(bone.localBindMatrix)) {
            localPose.clear();
            error = "candidate pose skeleton contains a non-finite local bind matrix";
            return false;
        }
        localPose.push_back(bone.localBindMatrix);
    }

    std::vector<uint8_t> rotationSeen(skeleton.size(), 0);
    std::vector<uint8_t> translationSeen(skeleton.size(), 0);
    const uint32_t sampleFrame = std::min(frame, clip.durationFrames);
    for (const auto& track : clip.tracks) {
        if (track.keys.empty()) continue;
        uint32_t previousFrame = 0;
        bool first = true;
        for (const auto& key : track.keys) {
            if (!first && key.frame < previousFrame) {
                localPose.clear();
                error = "candidate EVE track keys are not in nondecreasing frame order";
                return false;
            }
            first = false;
            previousFrame = key.frame;
        }
        if (track.gizmo == 0xffffu || track.gizmo >= skeleton.size()) {
            ++report.ignoredNonBoneTracks;
            continue;
        }
        const size_t boneIndex = track.gizmo;
        if (track.interpolationType == 0x4010u) {
            if (rotationSeen[boneIndex]++) {
                localPose.clear();
                error = "candidate clip contains multiple quaternion tracks for one gizmo";
                return false;
            }
            Quaternion rotation{};
            if (!sampleQuaternion(track, sampleFrame, rotation)) {
                localPose.clear();
                error = "candidate quaternion track has an invalid key or interpolation result";
                return false;
            }
            applyRotation(localPose[boneIndex], rotation);
            ++report.appliedRotationTracks;
        } else if (track.interpolationType == 0x0001u) {
            if (translationSeen[boneIndex]++) {
                localPose.clear();
                error = "candidate clip contains multiple float3 tracks for one gizmo";
                return false;
            }
            std::array<float, 3> translation{};
            if (!sampleTranslation(track, sampleFrame, translation) ||
                !std::all_of(translation.begin(), translation.end(),
                             [](float value) { return std::isfinite(value); })) {
                localPose.clear();
                error = "candidate translation track has an invalid key or interpolation result";
                return false;
            }
            localPose[boneIndex][12] = translation[0];
            localPose[boneIndex][13] = translation[1];
            localPose[boneIndex][14] = translation[2];
            ++report.appliedTranslationTracks;
        } else {
            localPose.clear();
            error = "candidate pose encountered an unsupported decoded interpolation type";
            return false;
        }
        if (!finiteMatrix(localPose[boneIndex])) {
            localPose.clear();
            error = "candidate pose produced a non-finite local matrix";
            return false;
        }
    }
    error.clear();
    return true;
}

} // namespace tmnt::resources
