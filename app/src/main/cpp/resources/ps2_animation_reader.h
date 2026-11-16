#pragma once

#include "resources/wavefront_obj_reader.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

struct Ps2AnimationLoadReport {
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
