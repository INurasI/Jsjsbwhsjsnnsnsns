#pragma once

#include "resources/ps2_animation_reader.h"
#include "resources/ps2_geo_mesh_reader.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace tmnt::resources {

struct Ps2IsoGeoLoadReport {
    uint32_t resourceIndex = 0;
    uint32_t geoKey = 0;
    size_t storedResourceBytes = 0;
    size_t decodedResourceBytes = 0;
    size_t geoPayloadBytes = 0;
    size_t skeletonBoneCount = 0;
    size_t animationClipCount = 0;
    size_t animationTrackCount = 0;
    size_t animationKeyCount = 0;
    size_t uniqueAnimationListCount = 0;
    size_t uniqueAnimationTrackCount = 0;
    size_t uniqueAnimationKeyCount = 0;
    std::array<Ps2AnimationGizmoProfile, 3> candidateGizmoProfiles{};
};

// Loads one selected GEO payload from a user-provided, seekable PS2 ISO fd.
// All source reads are positional (pread); the ISO itself is never copied.
class Ps2IsoGeoLoader {
public:
    static constexpr uint32_t kMaxStoredResourceBytes = 16u * 1024u * 1024u;
    static constexpr size_t kMaxDecodedResourceBytes = 64u * 1024u * 1024u;

    bool load(int isoFd, uint64_t isoBytes, uint32_t resourceIndex, uint32_t geoKey,
              ObjMesh& mesh, Ps2IsoGeoLoadReport& report, std::string& error,
              uint32_t modelKey = 0, size_t boneReferencesOffset = 0x21d7,
              uint32_t actionKitKey = 0) const;
};

} // namespace tmnt::resources
