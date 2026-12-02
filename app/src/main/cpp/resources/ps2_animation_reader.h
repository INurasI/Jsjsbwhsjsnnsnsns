#pragma once

#include "resources/wavefront_obj_reader.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {
// Decodes a 10:10:10:2 smallest-three quaternion (candidate PS2 layout). Returns false for non-finite or unusable words.
bool decodeQuaternion10(uint32_t word, std::array<float, 4>& result);
} // namespace tmnt::resources

namespace tmnt::resources {

struct Ps2AnimationGizmoProfile {
    uint16_t gizmo = 0xffff;
    size_t actionsWithTranslation = 0;
    size_t translationTracks = 0;
    size_t translationKeys = 0;
    size_t actionsWithRotation = 0;
    size_t rotationTracks = 0;
    size_t rotationKeys = 0;
    size_t nearIdentityRotationKeys = 0;
    float maxRotationFromIdentityDegrees = 0.0f;
};

struct Ps2AnimationLoadReport {
    std::array<Ps2AnimationGizmoProfile, 3> candidateGizmoProfiles{};
    size_t clips = 0;
    size_t tracks = 0;
    size_t keys = 0;
    size_t uniqueTrackLists = 0;
    size_t uniqueTracks = 0;
    size_t uniqueKeys = 0;
    size_t unresolvedActions = 0;
};

// Candidate reader for the observed Black Gator ACT/EVE resource layout. It
// preserves source gizmo IDs and frame counts and does not claim runtime timing,
// interpolation, or joint semantics are fully verified.
class Ps2AnimationReader {
public:
    static constexpr uint32_t kBlackGatorActionKitKey = 0x04008be2u;
    static constexpr uint32_t kBlackGatorRodActionKitKey = 0x04008c0du;

    bool decodeActionKit(const uint8_t* decodedEntries, size_t decodedBytes,
                         uint32_t actionKitKey, ObjMesh& mesh,
                         Ps2AnimationLoadReport& report, std::string& error) const;
};

} // namespace tmnt::resources
