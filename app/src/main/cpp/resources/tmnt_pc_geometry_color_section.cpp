#include "tmnt_pc_geometry_color_section.h"

#include <cmath>
#include <cstring>

namespace tmnt::resources {
namespace {

constexpr uint64_t kBodyStart = 44;  // ten header words, then the normal-section flag
constexpr uint32_t kFloatBytes = 4;
constexpr uint32_t kMaxProbeVertices = 65535;
constexpr uint32_t kMaxProbeGroups = 256;

uint32_t readLe32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

uint16_t readLe16(const uint8_t* p) {
    return uint16_t(p[0]) | (uint16_t(p[1]) << 8);
}

float readLeFloat(const uint8_t* p) {
    const uint32_t bits = readLe32(p);
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

uint32_t strideIndexOf(uint32_t bytesPerVertex) {
    for (uint32_t i = 0; i < TmntPcColorSectionLayout::kStrideCount; ++i)
        if (TmntPcColorSectionLayout::kStrides[i] == bytesPerVertex) return i;
    return TmntPcColorSectionLayout::kStrideCount;
}

} // namespace

bool probeTmntPcColorSection(const uint8_t* data, size_t size,
                             uint32_t vertexCount, uint32_t uvCount, uint32_t groupCount,
                             uint32_t bytesPerVertex, uint32_t placement,
                             TmntPcColorSectionLayout& out) {
    using L = TmntPcColorSectionLayout;
    out = L{};
    out.placement = placement;
    const bool plain = placement == L::kPlacementNone;
    out.strideIndex = plain ? 0 : strideIndexOf(bytesPerVertex);
    const bool usable = plain || (out.strideIndex < L::kStrideCount && placement < L::kPlacementCount);
    if (!data || !usable || vertexCount == 0 || vertexCount > kMaxProbeVertices ||
        groupCount == 0 || groupCount > kMaxProbeGroups || uvCount > kMaxProbeVertices ||
        size < kBodyStart) {
        out.verdict = kColorSectionNotProbeable;
        out.stage = kStageFlag;
        return false;
    }
    // The control carries no array, so it has no width either; a colour candidate carries its own.
    const uint32_t width = plain ? 0u : bytesPerVertex;
    out.bytesPerVertex = width;
    out.components = width / kFloatBytes;

    // Every offset below is derived from the record's declared counts and the candidate, so a
    // candidate that names the wrong place or the wrong width moves the group table off the group
    // table — which is what makes the structural checks below able to tell candidates apart.
    const uint64_t colorBytes = uint64_t(vertexCount) * width;
    const auto inBounds = [&](uint64_t at, uint64_t bytes) {
        return at <= size && bytes <= size - at;
    };
    uint64_t at = kBodyStart;
    const uint32_t normalFlag = readLe32(data + 40);
    if (normalFlag > 1) { out.verdict = kColorSectionNotProbeable; out.stage = kStageFlag; return false; }
    out.normalSectionPresent = normalFlag != 0;

    uint64_t colorAt = 0;
    if (placement == L::kPlacementBeforePositions) {
        out.stage = kStageColourBeforePositions;
        colorAt = at;
        if (!inBounds(at, colorBytes)) { out.verdict = kColorSectionBodyOutOfBounds; return false; }
        at += colorBytes;
    }
    const uint64_t positionAt = at;
    const uint64_t positionBytes = uint64_t(vertexCount) * 3 * kFloatBytes;
    out.stage = kStagePositions;
    if (!inBounds(at, positionBytes)) { out.verdict = kColorSectionBodyOutOfBounds; return false; }
    at += positionBytes;
    const uint64_t normalAt = out.normalSectionPresent ? at : 0;
    if (out.normalSectionPresent) {
        out.stage = kStageNormals;
        if (!inBounds(at, positionBytes)) { out.verdict = kColorSectionBodyOutOfBounds; return false; }
        at += positionBytes;
    }
    const uint64_t uvAt = at;
    const uint64_t uvBytes = uint64_t(uvCount) * 2 * kFloatBytes;
    out.stage = kStageUvs;
    if (!inBounds(at, uvBytes)) { out.verdict = kColorSectionBodyOutOfBounds; return false; }
    at += uvBytes;
    if (placement == L::kPlacementBeforeGroups) {
        out.stage = kStageColourBeforeGroups;
        colorAt = at;
        if (!inBounds(at, colorBytes)) { out.verdict = kColorSectionBodyOutOfBounds; return false; }
        at += colorBytes;
    }
    const uint64_t groupAt = at;
    out.stage = kStageGroupTable;
    if (!inBounds(at, uint64_t(groupCount) * 8)) {
        out.verdict = kColorSectionBodyOutOfBounds;
        return false;
    }
    at += uint64_t(groupCount) * 8;

    // The face table's length is not in the header — it follows from the group counts, which is why a
    // candidate that misplaces the array usually shows up here as a nonsense group table.
    uint64_t triangles = 0;
    out.stage = kStageGroupValues;
    for (uint32_t group = 0; group < groupCount; ++group) {
        const uint64_t entry = groupAt + uint64_t(group) * 8;
        const uint32_t count = readLe32(data + entry);
        const int32_t materialSlot = static_cast<int32_t>(readLe32(data + entry + 4));
        // The same two rules the geometry reader applies to a group, and no others: a group with no
        // triangles, or a negative material slot, is not a group. Upper bounds on the count or the slot
        // were tried here and removed — they were numbers this file had not measured, and a probe stricter
        // than the reader would refuse records the reader's own walk would take.
        if (count == 0 || materialSlot < 0) {
            out.verdict = kColorSectionGroupTableInvalid;
            return false;
        }
        triangles += count;
    }
    out.triangles = triangles;

    const uint64_t faceAt = at;
    const uint64_t faceBytes = triangles * 8 * sizeof(uint16_t);
    out.stage = kStageFaces;
    if (size >= faceAt + faceBytes) {
        out.tailMeasured = true;
        out.tailBytesAfterFaceTable = size - faceAt - faceBytes;
    }
    if (placement == L::kPlacementTail || plain) {
        // In the tail the array has no neighbours to hide behind: it has to be what is left, exactly. The
        // control has to end exactly too, with nothing left over, because that is the reader's own rule
        // for a record it accepts.
        if (size - faceAt != faceBytes + colorBytes) {
            out.trailingBytes = size - faceAt;
            out.verdict = kColorSectionTrailingBytes;
            return false;
        }
        colorAt = faceAt + faceBytes;
        out.trailingBytes = 0;
    } else {
        if (!inBounds(faceAt, faceBytes)) {
            out.verdict = kColorSectionBodyOutOfBounds;
            return false;
        }
        out.trailingBytes = size - (faceAt + faceBytes);
    }
    out.colorOffset = colorAt;
    out.positionOffset = positionAt;
    out.normalOffset = normalAt;
    out.uvOffset = uvAt;
    out.groupOffset = groupAt;
    out.faceOffset = faceAt;
    out.structureFits = true;

    out.stage = kStageComponents;
    for (uint64_t section = 0; section < 3; ++section) {
        const uint64_t start = section == 0 ? positionAt : section == 1 ? normalAt : uvAt;
        const uint64_t count = section == 2 ? uint64_t(uvCount) * 2
                             : section == 1 ? (out.normalSectionPresent
                                                   ? uint64_t(vertexCount) * 3 : 0)
                                            : uint64_t(vertexCount) * 3;
        for (uint64_t i = 0; i < count; ++i) {
            if (!std::isfinite(readLeFloat(data + start + i * kFloatBytes))) {
                out.verdict = kColorSectionCoordinatesNotFinite;
                return false;
            }
        }
    }

    bool inRange = true;
    for (uint64_t i = 0; i < uint64_t(vertexCount) * out.components; ++i) {
        const float value = readLeFloat(data + colorAt + i * kFloatBytes);
        if (!std::isfinite(value) || value < 0.0f || value > 1.0f) { inRange = false; break; }
    }
    out.componentsBounded = inRange;
    if (!inRange) { out.verdict = kColorSectionColorsOutOfRange; return false; }

    out.stage = kStageIndices;
    bool indices = true;
    for (uint64_t face = 0; face < triangles && indices; ++face) {
        const uint64_t entry = faceAt + face * 16;
        for (uint32_t corner = 0; corner < 3; ++corner) {
            if (readLe16(data + entry + corner * 2) >= vertexCount) { indices = false; break; }
        }
        if (!indices) break;
        if (uvCount != 0) {
            for (uint32_t corner = 0; corner < 3; ++corner) {
                if (readLe16(data + entry + 6 + corner * 2) >= uvCount) { indices = false; break; }
            }
        }
    }
    out.indicesInRange = indices;
    if (!indices) { out.verdict = kColorSectionFaceIndicesOutOfRange; return false; }
    out.stage = kStageAccepted;
    out.verdict = kColorSectionAccepted;
    return true;
}

bool findTmntPcColorSection(const uint8_t* data, size_t size,
                            uint32_t vertexCount, uint32_t uvCount, uint32_t groupCount,
                            TmntPcColorSectionLayout& out, uint32_t& candidates) {
    candidates = 0;
    TmntPcColorSectionLayout found{};
    for (uint32_t placement = 0; placement < TmntPcColorSectionLayout::kPlacementCount; ++placement) {
        for (uint32_t s = 0; s < TmntPcColorSectionLayout::kStrideCount; ++s) {
            TmntPcColorSectionLayout probe{};
            if (probeTmntPcColorSection(data, size, vertexCount, uvCount, groupCount,
                                        TmntPcColorSectionLayout::kStrides[s], placement, probe)) {
                ++candidates;
                found = probe;
            }
        }
    }
    if (candidates != 1) return false;
    out = found;
    return true;
}

void measureTmntPcColorSection(const uint8_t* data, size_t size,
                               uint32_t vertexCount, uint32_t uvCount, uint32_t groupCount,
                               TmntPcColorSectionCensus& census) {
    using Census = TmntPcColorSectionCensus;
    using L = TmntPcColorSectionLayout;
    ++census.records;
    uint32_t accepted = 0;
    uint32_t tailRowsRead = 0;
    for (uint32_t placement = 0; placement < L::kPlacementCount; ++placement) {
        for (uint32_t s = 0; s < L::kStrideCount; ++s) {
            TmntPcColorSectionLayout probe{};
            probeTmntPcColorSection(data, size, vertexCount, uvCount, groupCount,
                                    L::kStrides[s], placement, probe);
            const uint32_t row = placement * L::kStrideCount + s;
            ++census.stages[row][probe.stage];
            if (probe.verdict < kColorSectionVerdictCount) ++census.verdicts[probe.verdict];
            if (probe.verdict == kColorSectionAccepted) ++accepted;
            // The leftover after the face table does not depend on the stride (the tail array is read
            // after the face table whatever its width), so one tail candidate says it for both widths.
            if (placement == L::kPlacementTail && tailRowsRead == 0) {
                ++tailRowsRead;
                uint32_t bucket = Census::kWidthNotReached;
                if (probe.tailMeasured) {
                    const uint64_t left = probe.tailBytesAfterFaceTable;
                    if (vertexCount == 0 || left % vertexCount != 0 ||
                        left / vertexCount >= Census::kWidthNotWhole) {
                        bucket = Census::kWidthNotWhole;
                    } else {
                        bucket = static_cast<uint32_t>(left / vertexCount);
                    }
                }
                ++census.tailWidths[bucket];
            }
        }
    }
    {
        TmntPcColorSectionLayout plain{};
        probeTmntPcColorSection(data, size, vertexCount, uvCount, groupCount,
                                L::kStrides[0], L::kPlacementNone, plain);
        ++census.stages[L::kPlainRow][plain.stage];
    }
    if (accepted == 1) ++census.accepted;
    else if (accepted > 1) ++census.ambiguous;
}

void measureTmntPcColorRefusalShape(const uint8_t* data, size_t size,
                                    uint32_t vertexCount, uint32_t uvCount, uint32_t groupCount,
                                    TmntPcColorRefusalShape& shape) {
    using S = TmntPcColorRefusalShape;
    ++shape.records;
    const uint32_t normal = (data && size >= kBodyStart) ? readLe32(data + 40) : 0u;
    ++shape.normalBucket[normal == 0 ? 0 : normal == 1 ? 1 : 2];
    ++shape.uvBucket[uvCount == 0 ? 0 : uvCount == vertexCount ? 1 : 2];
    uint32_t vertexLog2 = 0;
    for (uint32_t v = vertexCount; v > 1; v >>= 1) ++vertexLog2;
    ++shape.vertexBucket[vertexCount == 0 ? 0 : vertexLog2 < S::kVertexBuckets ? vertexLog2 : S::kVertexBuckets - 1];
    uint32_t groupBucket = 6;
    if (groupCount == 0) groupBucket = 0;
    else if (groupCount == 1) groupBucket = 1;
    else if (groupCount == 2) groupBucket = 2;
    else if (groupCount <= 4) groupBucket = 3;
    else if (groupCount <= 16) groupBucket = 4;
    else if (groupCount <= 256) groupBucket = 5;
    ++shape.groupBucket[groupBucket];
    if (!data || size < kBodyStart || normal > 1) return;
    static const uint32_t kShapeWidths[S::kWidths] = {0, 4, 8, 12, 16, 20, 24};
    static const uint32_t kSweepBytes[S::kSweepSizes] = {0, 4, 8, 12, 16};
    const uint64_t fixed = kBodyStart + uint64_t(vertexCount) * 3 * kFloatBytes * (1 + normal);
    for (uint32_t g = 0; g < S::kSweepSizes; ++g) {
        for (uint32_t u = 0; u < S::kSweepSizes; ++u) {
            const uint64_t pairBase = fixed + uint64_t(uvCount) * kSweepBytes[u] + uint64_t(groupCount) * kSweepBytes[g];
            for (uint32_t i = 0; i < S::kWidths; ++i) {
                const uint64_t spent = pairBase + uint64_t(kShapeWidths[i]) * vertexCount;
                if (size < spent) continue;
                if ((size - spent) % (8 * sizeof(uint16_t)) == 0) ++shape.sweep[g][u][i];
            }
        }
    }
    const uint64_t base = kBodyStart + uint64_t(vertexCount) * 3 * kFloatBytes * (1 + normal) +
                          uint64_t(uvCount) * 2 * kFloatBytes + uint64_t(groupCount) * 8;
    for (uint32_t i = 0; i < S::kWidths; ++i) {
        const uint64_t spent = base + uint64_t(kShapeWidths[i]) * vertexCount;
        if (size < spent) continue;
        if ((size - spent) % (8 * sizeof(uint16_t)) == 0) ++shape.fitsByWidth[i];
    }
}

} // namespace tmnt::resources
