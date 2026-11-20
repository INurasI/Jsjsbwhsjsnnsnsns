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
    // Set when the parse succeeded *because* the record's own body confirmed a per-vertex colour array:
    // which of the three places held it, and at which width. Zero and zero mean no colour section was read,
    // which is the only shape this reader accepted before the array was located, so the pair also says
    // whether a mesh's colours came from the file or from the absence of a colour block.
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

    /**
     * The same walk, for the records whose only header refusal is a per-vertex colour array: the array's
     * place and width come from `TmntPcColorSectionLayout` only where the record's own body confirms exactly
     * one reading, so a record that agrees with two of them is refused rather than guessed at. The mesh gains
     * the colours, expanded to the triangle-vertex stream like the other attributes; geometry, groups and
     * bounds come out as the plain parse builds them from the same sections. `parse` above does not read a
     * colour section at all, which keeps the accepted set of the shipped path a decision of its own.
     */
    bool parseWithColorSection(const uint8_t* data, size_t size, ObjMesh& out,
                               TmntPcGeometryDiagnostics& diagnostics, std::string& error) const;

private:
    bool parseInto(const uint8_t* data, size_t size, ObjMesh& out,
                   TmntPcGeometryDiagnostics& diagnostics,
                   std::string& error, bool allowColorSection) const;
};

} // namespace tmnt::resources
