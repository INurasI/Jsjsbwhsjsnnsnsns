#pragma once

#include <cstddef>
#include <cstdint>

namespace tmnt::resources {

/**
 * How a probe of the colour array inside one PC geometry record ended. The names are the census:
 * a record that stops at `trailing_bytes` is one where the array would fit but the reader would
 * still be leaving bytes unexplained, and a record that stops at `colors_out_of_range` is one
 * where the offsets worked but the numbers there are not colours.
 */
enum TmntPcColorSectionVerdict : uint32_t {
    kColorSectionAccepted = 0,
    kColorSectionNotProbeable,
    kColorSectionBodyOutOfBounds,
    kColorSectionGroupTableInvalid,
    kColorSectionTrailingBytes,
    kColorSectionCoordinatesNotFinite,
    kColorSectionColorsOutOfRange,
    kColorSectionFaceIndicesOutOfRange,
    kColorSectionVerdictCount
};

/**
 * The step a probe reached before it ended. Each probe walks the body in this order, and the stage it
 * reports is the last step it *entered*: a probe that fails a bounds check at the group table reports
 * `kStageGroupTable`, and an accepted probe reports `kStageAccepted`. Where the verdict says what was
 * wrong, the stage says how far the walk got, which is what separates a record whose header counts are
 * wrong (it stops at the first bounds check) from one whose layout is right until a late value check.
 */
enum TmntPcColorSectionStage : uint32_t {
    kStageFlag = 0,
    kStageColourBeforePositions,
    kStagePositions,
    kStageNormals,
    kStageUvs,
    kStageColourBeforeGroups,
    kStageGroupTable,
    kStageGroupValues,
    kStageFaces,
    kStageComponents,
    kStageIndices,
    kStageAccepted,
    kStageCount
};

/**
 * Measured answer to one question about a PC geometry record that the static reader refuses for its
 * colour requirement: does the record's own body carry a per-vertex colour array, and if so, where
 * does it sit and how wide is it?
 *
 * This reads nothing into a mesh. It walks the same section order the geometry reader walks, with a
 * colour array inserted at one candidate position, and asks the record to contradict it: the group
 * table and face table read *through* that candidate must still be self-consistent — every group
 * non-empty with a non-negative material slot, every face index inside the vertex array — and the payload
 * must end where the candidate says it does. A candidate that puts the array in the wrong place moves
 * the group table off the group table, so it fails on structure rather than on faith. On top of that,
 * every colour component has to be a finite number inside [0,1], the range a per-vertex tint occupies
 * and the range a position or an index does not.
 *
 * So `kColorSectionAccepted` is the archive agreeing with a reading, not this file asserting a format.
 * The geometry reader's acceptance rules are untouched by it, which is what keeps the refusal census
 * comparable before and after.
 */
struct TmntPcColorSectionLayout {
    // Where the array sits in the body, in the order the geometry reader walks it.
    static constexpr uint32_t kPlacementBeforePositions = 0;
    static constexpr uint32_t kPlacementBeforeGroups = 1;
    static constexpr uint32_t kPlacementTail = 2;
    static constexpr uint32_t kPlacementCount = 3;
    // The control: the same body with no colour array at all, read the way the plain geometry reader
    // would read it, and required to end exactly where the record ends. It is not a colour candidate and
    // findTmntPcColorSection never considers it; it exists so the census can say how far the record gets
    // when no array is assumed.
    static constexpr uint32_t kPlacementNone = 3;
    // Two widths are worth asking about: the colour container downstream holds four floats per vertex
    // and the object reader that feeds it stores three or four, so float3 and float4 are the shape of
    // what a reader could actually use.
    static constexpr uint32_t kStrideCount = 2;
    static constexpr uint32_t kStrides[kStrideCount] = {12, 16};
    // Census rows: the six colour candidates in placement-major order (placement * 2 + stride), then the
    // no-array control.
    static constexpr uint32_t kCandidateRows = 7;
    static constexpr uint32_t kPlainRow = 6;

    uint32_t placement = kPlacementCount;
    uint32_t strideIndex = kStrideCount;
    uint32_t bytesPerVertex = 0;
    uint32_t components = 0;
    uint64_t triangles = 0;
    uint64_t trailingBytes = 0;
    uint64_t colorOffset = 0;
    uint64_t positionOffset = 0;
    uint64_t normalOffset = 0;
    uint64_t uvOffset = 0;
    uint64_t groupOffset = 0;
    uint64_t faceOffset = 0;
    bool normalSectionPresent = false;
    // The face table ends here, so the bytes left after it are what a colour array could have filled.
    // `tailMeasured` is false when the candidate stopped before reaching the face table; then the number is
    // not a measurement and the census must not read it as one.
    bool tailMeasured = false;
    uint64_t tailBytesAfterFaceTable = 0;
    // Every section the candidate names lies inside the payload and the payload ends with it.
    bool structureFits = false;
    // Every component is finite and inside [0,1].
    bool componentsBounded = false;
    // The face table's vertex indices all fall inside the vertex array, and its texture indices
    // inside the UV array when the record declares one.
    bool indicesInRange = false;
    uint32_t verdict = kColorSectionNotProbeable;
    uint32_t stage = kStageFlag;
};

/**
 * Probes one candidate: `bytesPerVertex` (12 or 16) at `placement`, or no array at all for
 * `TmntPcColorSectionLayout::kPlacementNone`. Fills `out` with what the record said about that candidate
 * and returns whether it is accepted.
 */
bool probeTmntPcColorSection(const uint8_t* data, size_t size,
                             uint32_t vertexCount, uint32_t uvCount, uint32_t groupCount,
                             uint32_t bytesPerVertex, uint32_t placement,
                             TmntPcColorSectionLayout& out);

/**
 * Searches every candidate and returns the one the record accepts, if and only if exactly one does.
 * `candidates` counts how many were accepted: above one means the checks are not strong enough to tell
 * two readings apart, and the caller must not pick.
 */
bool findTmntPcColorSection(const uint8_t* data, size_t size,
                            uint32_t vertexCount, uint32_t uvCount, uint32_t groupCount,
                            TmntPcColorSectionLayout& out, uint32_t& candidates);

/**
 * The probes counted, not decided. `verdicts` is per colour candidate (six per record, so the total is
 * 6 x records), because "why did it not fit" is the question a refusal count leaves open. `stages` is
 * the same six candidates plus the no-array control, one row each, with the step each one reached: a row
 * sums to the probed count, and the colour rows' `kStageAccepted` total is the accepted verdict count.
 * `tailWidths` is the width census: the bytes left after the face table, divided by the record's own
 * vertex count, one record per bucket. Bucket 0 means nothing is left; `kWidthNotWhole` means what is
 * left is not a whole number of bytes per vertex, or more than 30 of them; `kWidthNotReached` means the
 * candidate stopped before the face table. The buckets partition the records.
 */
struct TmntPcColorSectionCensus {
    static constexpr uint32_t kWidthNotWhole = 31;
    static constexpr uint32_t kWidthNotReached = 32;
    static constexpr uint32_t kWidthBuckets = 33;

    uint64_t records = 0;
    uint64_t verdicts[kColorSectionVerdictCount] = {};
    uint64_t stages[TmntPcColorSectionLayout::kCandidateRows][kStageCount] = {};
    uint64_t tailWidths[kWidthBuckets] = {};
    uint64_t accepted = 0;
    uint64_t ambiguous = 0;
};

/** Runs the six colour probes and the no-array control over one record and counts what each said. */
void measureTmntPcColorSection(const uint8_t* data, size_t size,
                               uint32_t vertexCount, uint32_t uvCount, uint32_t groupCount,
                               TmntPcColorSectionCensus& census);

/**
 * The shape of a colour-refused record, read without deciding anything and without reading the group table.
 * For each candidate colour width w (bytes per vertex) it asks one question: after the header, the normal
 * section if the flag says there is one, the positions, the UVs and the groups, do the bytes left over, less
 * w per vertex, come to a whole number of 16-byte faces? A record whose counts describe its body fits the
 * width that is really there, every time; a width that is not there fits by chance about one record in
 * sixteen. The control width 0 is the no-array case. `records` is the number of records measured.
 */
struct TmntPcColorRefusalShape {
    static constexpr uint32_t kWidths = 7;             // 0, 4, 8, 12, 16, 20, 24
    static constexpr uint32_t kVertexBuckets = 17;     // floor(log2(vertex count)), 0 for none, up to 16
    static constexpr uint32_t kGroupBuckets = 7;       // 0, 1, 2, 3-4, 5-16, 17-256, more
    static constexpr uint32_t kNormalBuckets = 3;      // flag 0, flag 1, flag above 1
    static constexpr uint32_t kUvBuckets = 3;          // no UVs, one UV per vertex, other
    static constexpr uint32_t kSlots = 1 + kWidths + kUvBuckets + kVertexBuckets + kGroupBuckets + kNormalBuckets;
    // Entry sizes swept for the group table (bytes per group) and the UV array (bytes per UV). The entry sizes are
    // not known from the archive, so every pair is measured with the same widths; the sweep is the answer, not a guess.
    static constexpr uint32_t kSweepSizes = 5;                       // 0, 4, 8, 12, 16
    static constexpr uint32_t kSweepSlots = kSweepSizes * kSweepSizes * kWidths;
    static constexpr uint32_t kFlatSlots = kSlots + kSweepSlots;

    uint64_t records = 0;
    uint64_t fitsByWidth[kWidths] = {};
    uint64_t uvBucket[kUvBuckets] = {};
    uint64_t vertexBucket[kVertexBuckets] = {};
    uint64_t groupBucket[kGroupBuckets] = {};
    uint64_t normalBucket[kNormalBuckets] = {};
    // [group entry size index][uv entry size index][width index]: records that fit, for every swept pair.
    uint64_t sweep[kSweepSizes][kSweepSizes][kWidths] = {};
};

/** Adds one record's shape to `shape`. Decides nothing. */
void measureTmntPcColorRefusalShape(const uint8_t* data, size_t size,
                                    uint32_t vertexCount, uint32_t uvCount, uint32_t groupCount,
                                    TmntPcColorRefusalShape& shape);

} // namespace tmnt::resources
