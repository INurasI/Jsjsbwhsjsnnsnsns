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
    // Which header condition refused the parse, as a bitmask, set before the failure and preserved through
    // the zeroing that `fail` otherwise performs on these diagnostics. This exists so "the reader refused
    // this record" decomposes into "which of the static-subset conditions fired" without the caller
    // re-deriving the format from copies of the reader's comparisons: the bits below are the reader's own
    // checks, and a relaxed condition must drop its bit here in the same breath as it relaxes the parse.
    uint32_t headerRejectCauses = 0;
    // The header words behind those bits, published rather than re-derived: the archive question — whether
    // geometry records shift every field after `0xF0CEFACE` or genuinely carry refused values — is answered
    // by what these words are, not only by which bucket they fired. Set whenever the header was read.
    uint32_t headerGroupCount = 0;
    uint32_t headerMetadata = 0;
    uint32_t headerHasColors = 0;
    uint32_t headerColorCount = 0;
    uint32_t headerVertexCount = 0;
    uint32_t headerUvCount = 0;
    // Retired with the colour-array probe: the Ray1Map layout has one place for the colours, so nothing sets these.
    // They stay zero and are kept only so that existing consumers keep compiling.
    uint32_t colorSectionPlacement = 0;
    uint32_t colorSectionBytesPerVertex = 0;
    static constexpr uint32_t kCauseHeaderTooShort = 1u << 0;
    static constexpr uint32_t kCauseTypeOrRevision = 1u << 1;
    static constexpr uint32_t kCauseVertexCount = 1u << 2;
    static constexpr uint32_t kCauseColors = 1u << 3;
    static constexpr uint32_t kCauseUvCount = 1u << 4;
    static constexpr uint32_t kCauseGroupCount = 1u << 5;
    static constexpr uint32_t kCauseMetadata = 1u << 6;
    static constexpr uint32_t kCauseCount = 7;
    // The `colors` bucket answers to two different requirements — a record can refuse because it declares a
    // colour section at all, or because the colour count it declares cannot be indexed by the vertices it
    // has — and one bucket cannot say which. These name the two so the census can, without a new cause bit
    // that would move every consumer of the seven.
    static constexpr uint32_t kColorReasonFlagNoCount = 0;
    static constexpr uint32_t kColorReasonFlagPerVertex = 1;
    static constexpr uint32_t kColorReasonFlagOther = 2;
    static constexpr uint32_t kColorReasonCountAlone = 3;
    static constexpr uint32_t kColorReasonCount = 4;
};

/**
 * Bounded reader for TMNT BIG v42 geometry records (payload type 1, revision 13), read in the order of Ray1Map's
 * Jade (Montreal) GEO_GeometricObject: header words 4..9 (vertex count, colour count, colour flag, UV count,
 * element count, code), a ponderation block when the code carries the 0xC0DE2002 bits (skipped, bind pose read),
 * the normal flag, positions, normals when flagged (skipped; face normals are computed), colours when flagged,
 * UVs, element headers (triangle count, material), 16-byte triangles, the strip flag (set = refused), the sprites
 * count, and an optional optimized PC object that must end the record exactly. Group slots are not resolved to
 * material or texture resources here.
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

    /**
     * The same walk as `parse`, kept as its own entry point for the scene census. Under the Ray1Map layout the colours
     * are read at their one place whenever the colour flag is set, by both entry points; the separate name is
     * not a second layout.
     */
    bool parseWithColorSection(const uint8_t* data, size_t size, ObjMesh& out,
                               TmntPcGeometryDiagnostics& diagnostics, std::string& error) const;

private:
    bool parseInto(const uint8_t* data, size_t size, ObjMesh& out,
                   TmntPcGeometryDiagnostics& diagnostics,
                   std::string& error, bool allowColorSection) const;
};

} // namespace tmnt::resources
