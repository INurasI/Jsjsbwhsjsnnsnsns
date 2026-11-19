#pragma once

#include "tmnt_pc_file_entry_reader.h"
#include "wavefront_obj_reader.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace tmnt::resources {

struct TmntPcSceneDiagnostics {
    size_t fileEntries = 0;
    size_t version13Objects = 0;
    size_t linkedObjects = 0;
    size_t materialReferencesUnresolvedLocally = 0;
    size_t renderedObjects = 0;
    size_t rejectedGeometry = 0;
    uint64_t triangles = 0;
    uint64_t geometryOpaqueTailBytes = 0;
};

/**
 * Conservative static-geometry assembler for decoded TMNT PC resource streams.
 * It only draws version-13 GAOs whose bounded candidate geometry link resolves
 * uniquely to a type-1 revision-13 geometry record and whose 4x4 placement is
 * finite and affine. The companion material key may live in another resource;
 * it is counted when unresolved locally but never interpreted. Materials, textures, scene
 * membership, animated objects, collision, world/gameplay logic, and unknown
 * GAO/geometry fields are intentionally not interpreted.
 */
class TmntPcSceneReader {
public:
    static constexpr size_t kMaxInstances = 4096;
    static constexpr size_t kMaxExpandedVertices = 450000;

    bool decodeStaticGeometry(const uint8_t* decodedEntries, size_t decodedBytes,
                              ObjMesh& combinedMesh, TmntPcSceneDiagnostics& diagnostics,
                              std::string& error) const;
};

} // namespace tmnt::resources
