#pragma once

#include "wavefront_obj_reader.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace tmnt::resources {

struct TmntPcGeometryDiagnostics {
    uint32_t sourceVertexCount = 0;
    uint32_t sourceTriangleCount = 0;
    size_t opaqueTailBytes = 0;
};

/**
 * Bounded reader for the unskinned, uncolored PC geometry layout directly
 * observed in TMNT BIG v42 resources (payload type 1, geometry revision 13).
 * It converts the validated triangle/index section into a flat ObjMesh stream.
 * UV indices/values and the ordered group range/source-slot words are retained;
 * trailing-byte counts remain opaque. The group slots are not resolved to
 * material or texture resources, and no skinning or unknown-tail semantics are inferred.
 */
class TmntPcGeometryReader {
public:
    static constexpr uint32_t kPayloadType = 1;
    static constexpr uint32_t kRevision = 13;
    static constexpr uint32_t kMaxVertices = 65535;
    static constexpr uint32_t kMaxTriangles = 150000;
    static constexpr uint32_t kMaxGroups = 256;

    bool parse(const uint8_t* data, size_t size, ObjMesh& out,
               TmntPcGeometryDiagnostics& diagnostics, std::string& error) const;
};

} // namespace tmnt::resources
