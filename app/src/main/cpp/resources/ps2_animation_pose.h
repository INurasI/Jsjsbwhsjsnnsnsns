#pragma once

#include "resources/ps2_skinning.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

struct Ps2CandidatePoseReport {
    size_t appliedRotationTracks = 0;
    size_t appliedTranslationTracks = 0;
    size_t ignoredNonBoneTracks = 0;
};

// Experimental host/runtime bridge for the currently decoded candidate ACT/EVE
// channels. It assumes gizmo N addresses skeleton bone N, 0x4010 is a local
// quaternion override, and 0x0001 is a local translation override. Those
// channel semantics are not verified against the original game's runtime;
// callers must keep this path explicitly marked as candidate playback.
class Ps2AnimationPoseEvaluator {
public:
    bool evaluateLocalPose(const std::vector<ObjMesh::Bone>& skeleton,
                           const ObjMesh::AnimationClip& clip,
                           uint32_t frame,
                           std::vector<Ps2CpuSkinner::Matrix4>& localPose,
                           Ps2CandidatePoseReport& report,
                           std::string& error) const;
};

} // namespace tmnt::resources
