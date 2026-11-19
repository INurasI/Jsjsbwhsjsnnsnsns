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
    size_t supportedMaterialPacks = 0;
    size_t groupMaterialKeysCandidateResolved = 0;
    size_t groupMaterialKeysCandidateUnresolved = 0;
    size_t groupIndexedTextureCandidates = 0;
    size_t indexedTextureCandidateAttempts = 0;
    size_t indexedTexturesRetained = 0;
    uint64_t retainedTextureIndexBytes = 0;
    size_t renderedObjects = 0;
    size_t rejectedGeometry = 0;
    uint64_t triangles = 0;
    uint64_t geometryOpaqueTailBytes = 0;
};

/**
 * Conservative static-geometry assembler for decoded TMNT PC resource streams.
 * It only draws version-13 GAOs whose bounded candidate geometry link resolves
 * uniquely to a type-1 revision-13 geometry record and whose 4x4 placement is
 * finite and affine. For a locally unique supported type-4 pack, it attaches a
 * provisional zero-based group-slot-to-key candidate to each in-range group.
 * It also validates local type-5 → indexed-texture candidates and retains
 * metadata/raw bytes under an 8 MiB index-byte cap. Corpus links support these
 * lookups without proving visual assignment; the app may attempt a diagnostic
 * render. It does not infer scene membership, animation, collision, gameplay,
 * or unknown fields.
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
