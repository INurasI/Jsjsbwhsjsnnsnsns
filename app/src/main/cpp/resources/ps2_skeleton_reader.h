#pragma once

#include "resources/wavefront_obj_reader.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace tmnt::resources {

// Reconstructs the tested GAO reference hierarchy from one decoded FileEntry
// stream, using the inverse-bind table already recovered from the selected GEO.
// The reference-array offset is build-specific; this is not a general Jade GAO parser.
class Ps2SkeletonReader {
public:
    static constexpr uint32_t kBlackGatorModelKey = 0x81000217u;
    static constexpr uint32_t kBlackGatorGeoKey = 0x8100020fu;
    static constexpr size_t kBlackGatorBoneReferencesOffset = 0x21d7;

    bool decodeModel(const uint8_t* decodedEntries, size_t decodedBytes,
                     uint32_t modelKey, size_t boneReferencesOffset,
                     ObjMesh& mesh, std::string& error) const;
};

} // namespace tmnt::resources
