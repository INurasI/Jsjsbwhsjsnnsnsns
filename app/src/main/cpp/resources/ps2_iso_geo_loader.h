#pragma once

#include "resources/ps2_geo_mesh_reader.h"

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
};

// Loads one selected GEO payload from a user-provided, seekable PS2 ISO fd.
// All source reads are positional (pread); the ISO itself is never copied.
class Ps2IsoGeoLoader {
public:
    static constexpr uint32_t kMaxStoredResourceBytes = 16u * 1024u * 1024u;
    static constexpr size_t kMaxDecodedResourceBytes = 64u * 1024u * 1024u;

    bool load(int isoFd, uint64_t isoBytes, uint32_t resourceIndex, uint32_t geoKey,
              ObjMesh& mesh, Ps2IsoGeoLoadReport& report, std::string& error) const;
};

} // namespace tmnt::resources
