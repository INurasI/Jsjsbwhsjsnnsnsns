#include "tmnt_pc_scene_reader.h"

#include "tmnt_pc_geometry_color_section.h"
#include "tmnt_pc_geometry_reader.h"
#include "tmnt_pc_indexed_texture_reader.h"
#include "tmnt_pc_material_reader.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <new>
#include <unordered_map>
#include <unordered_set>

namespace tmnt::resources {
namespace {
constexpr uint32_t kGaoType = 0x6f61672e; // ".gao" in little-endian bytes
constexpr size_t kGaoHeaderBytes = 20;
constexpr size_t kGaoMatrixBytes = 64;
constexpr uint32_t kGaoExtendedLinkFlag = 0x00080000;
// OBJ_GameObject_IdentityFlags.Visu. Ray1Map serializes a GeometricObject only when this bit is set, so a GAO
// without it has no geometry link at the link offset and must not be asked for geometry.
constexpr uint32_t kGaoVisuFlag = 0x00004000;
constexpr size_t kMaxIndexedTextureCandidateAttempts = 256;
constexpr uint64_t kMaxRetainedIndexedTextureBytes = 8u * 1024u * 1024u;
struct IndexedTextureCandidateInfo {
    bool accepted = false;
    uint32_t textureKey = 0;
    uint32_t paletteKey = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t maxMipLevel = 0;
    uint64_t indexBytes = 0;
    uint32_t retainedTextureIndex = 0;
    bool retained = false;
};

uint32_t readLe32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
           (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
float readLeFloat(const uint8_t* p) {
    const uint32_t bits = readLe32(p);
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

bool checkedRange(size_t offset, size_t bytes, size_t total) {
    return offset <= total && bytes <= total - offset;
}

bool validName(const uint8_t* p, size_t bytes) {
    if (bytes < 5 || p[bytes - 1] != 0) return false;
    if (std::memcmp(p + bytes - 5, ".gao", 4) != 0) return false;
    for (size_t i = 0; i + 1 < bytes; ++i)
        if (p[i] < 0x20 || p[i] > 0x7e) return false;
    return true;
}

enum class PlacementRefusal { kNone, kUnreadable, kNonFinite, kNotAffine };

PlacementRefusal readPlacement(const uint8_t* object, size_t objectBytes, uint32_t nameBytes,
                                uint32_t flags, float matrix[16]) {
    const size_t matrixOffset = static_cast<size_t>(nameBytes) + 30;
    const size_t linkOffset = static_cast<size_t>(nameBytes) + 122 +
        ((flags & kGaoExtendedLinkFlag) ? 24 : 0);
    const size_t typeOffset = matrixOffset + kGaoMatrixBytes;
    if (!checkedRange(matrixOffset, kGaoMatrixBytes, objectBytes) ||
        !checkedRange(typeOffset, 4, objectBytes) ||
        !checkedRange(linkOffset, 8, objectBytes)) return PlacementRefusal::kUnreadable;
    for (size_t i = 0; i < 16; ++i) {
        matrix[i] = readLeFloat(object + matrixOffset + i * 4);
        if (!std::isfinite(matrix[i])) return PlacementRefusal::kNonFinite;
    }
    // Ray1Map's Jade_Matrix stores a rotation in the I/J/K columns, the per-axis scale in the homogeneous lane
    // (Sx, Sy, Sz), and the translation in T with w = 1. Its TypeFlags say which parts are present; Scale is 1 << 3.
    // The transform is T + R*(S*p), which is the same as scaling each rotation column by its axis before the affine
    // check. Without the Scale flag the lane has to be zero, as before.
    constexpr uint32_t kMatrixScaleFlag = 1u << 3;
    const uint32_t matrixType = readLe32(object + typeOffset);
    if (matrixType & kMatrixScaleFlag) {
        const float sx = matrix[3], sy = matrix[7], sz = matrix[11];
        for (size_t i = 0; i < 3; ++i) {
            matrix[i] *= sx;
            matrix[4 + i] *= sy;
            matrix[8 + i] *= sz;
        }
        matrix[3] = matrix[7] = matrix[11] = 0.0f;
        // Ray1Map reads a placement only through GetPosition, GetRotation and GetScale, and none of them uses the
        // last component w. The 13 scaled placements refused under the affine check all carry w values other than 1
        // (-0.15, 0.08, -0.44, ...) with plausible scales and unit rotation columns, so w is not a transform
        // parameter here and is not checked.
        return PlacementRefusal::kNone;
    }
    // The observed PC static placement is a column-major affine 3x4 matrix.
    // Some static GAOs serialize a zero in the unused final homogeneous lane;
    // accepting only 0 or 1 avoids treating arbitrary data as a transform.
    constexpr float kAffineTolerance = 1.0e-4f;
    if (std::fabs(matrix[3]) > kAffineTolerance ||
        std::fabs(matrix[7]) > kAffineTolerance ||
        std::fabs(matrix[11]) > kAffineTolerance ||
        (std::fabs(matrix[15]) > kAffineTolerance &&
         std::fabs(matrix[15] - 1.0f) > kAffineTolerance)) return PlacementRefusal::kNotAffine;
    return PlacementRefusal::kNone;
}

bool transformPoint(const float matrix[16], const float in[3], float out[3]) {
    out[0] = matrix[0] * in[0] + matrix[4] * in[1] + matrix[8] * in[2] + matrix[12];
    out[1] = matrix[1] * in[0] + matrix[5] * in[1] + matrix[9] * in[2] + matrix[13];
    out[2] = matrix[2] * in[0] + matrix[6] * in[1] + matrix[10] * in[2] + matrix[14];
    return std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2]);
}

void normalForTriangle(const float* a, const float* b, const float* c, float normal[3]) {
    const float ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2];
    const float vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
    normal[0] = uy * vz - uz * vy;
    normal[1] = uz * vx - ux * vz;
    normal[2] = ux * vy - uy * vx;
    const float length = std::sqrt(normal[0]*normal[0] + normal[1]*normal[1] + normal[2]*normal[2]);
    if (length > 1.0e-20f && std::isfinite(length)) {
        normal[0] /= length; normal[1] /= length; normal[2] /= length;
    } else {
        normal[0] = 0.0f; normal[1] = 0.0f; normal[2] = 1.0f;
    }
}

bool expandInstance(const ObjMesh& source, const float matrix[16], ObjMesh& combined) {
    std::vector<float> expanded;
    expanded.reserve(source.vertices.size());
    float instanceMin[3]{}, instanceMax[3]{};
    for (size_t tri = 0; tri < source.vertices.size() / 18; ++tri) {
        float points[3][3]{};
        for (size_t corner = 0; corner < 3; ++corner) {
            const float* v = source.vertices.data() + tri * 18 + corner * 6;
            if (!transformPoint(matrix, v, points[corner])) return false;
        }
        float normal[3];
        normalForTriangle(points[0], points[1], points[2], normal);
        for (size_t corner = 0; corner < 3; ++corner) {
            for (size_t axis = 0; axis < 3; ++axis) {
                if (expanded.empty()) {
                    instanceMin[axis] = points[corner][axis];
                    instanceMax[axis] = points[corner][axis];
                } else {
                    instanceMin[axis] = std::min(instanceMin[axis], points[corner][axis]);
                    instanceMax[axis] = std::max(instanceMax[axis], points[corner][axis]);
                }
            }
            expanded.insert(expanded.end(), {points[corner][0], points[corner][1], points[corner][2],
                                             normal[0], normal[1], normal[2]});
        }
    }
    if (combined.vertices.empty()) {
        std::copy(instanceMin, instanceMin + 3, combined.boundsMin);
        std::copy(instanceMax, instanceMax + 3, combined.boundsMax);
    } else {
        for (size_t axis = 0; axis < 3; ++axis) {
            combined.boundsMin[axis] = std::min(combined.boundsMin[axis], instanceMin[axis]);
            combined.boundsMax[axis] = std::max(combined.boundsMax[axis], instanceMax[axis]);
        }
    }
    combined.vertices.insert(combined.vertices.end(), expanded.begin(), expanded.end());
    if (!combined.textureCoordinates.empty() || !source.textureCoordinates.empty()) {
        if (combined.textureCoordinates.empty()) {
            combined.textureCoordinates.resize(static_cast<size_t>(combined.triangleCount) * 3,
                {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::quiet_NaN()});
        }
        if (source.textureCoordinates.empty()) {
            combined.textureCoordinates.insert(combined.textureCoordinates.end(),
                static_cast<size_t>(source.triangleCount) * 3,
                {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::quiet_NaN()});
        } else {
            combined.textureCoordinates.insert(combined.textureCoordinates.end(),
                source.textureCoordinates.begin(), source.textureCoordinates.end());
        }
    }
    for (const auto& group : source.geometryGroups) {
        auto combinedGroup = group;
        combinedGroup.firstTriangle += combined.triangleCount;
        combined.geometryGroups.push_back(combinedGroup);
    }
    combined.sourceVertexCount += source.sourceVertexCount;
    combined.triangleCount += source.triangleCount;
    return true;
}
}

bool TmntPcSceneReader::decodeStaticGeometry(const uint8_t* decodedEntries,
                                            size_t decodedBytes,
                                            ObjMesh& combinedMesh,
                                            TmntPcSceneDiagnostics& diagnostics,
                                            std::string& error,
                                            TmntPcExternalRecordSource* external) const {
    combinedMesh = ObjMesh{};
    diagnostics = TmntPcSceneDiagnostics{};
    error.clear();
    // The mesh is always dropped: a caller must never draw a scene this reader does not understand. The
    // diagnostics are deliberately kept, because they are the only record of where the scan stopped, and a
    // caller that reports a refusal needs to say which of its requirements went unmet. Zeroing them made
    // every refusal in the committed whole-archive walk read as "no FileEntry chain", which was a fact about
    // this lambda rather than about the game data — the same class of error as a bound nobody measured.
    const auto fail = [&](const char* message) {
        combinedMesh = ObjMesh{};
        error = message;
        return false;
    };
    if (!decodedEntries || decodedBytes == 0) return fail("decoded PC resource is empty");

    std::vector<TmntPcFileEntry> entries;
    TmntPcFileEntryReader entryReader;
    if (!entryReader.read(decodedEntries, decodedBytes, entries, error)) return false;
    diagnostics.fileEntries = entries.size();

    try {
        std::unordered_map<uint32_t, std::vector<const TmntPcFileEntry*>> byKey;
        byKey.reserve(entries.size());
        for (const auto& entry : entries) byKey[entry.key].push_back(&entry);

        const auto unique = [&](uint32_t key) -> const TmntPcFileEntry* {
            const auto found = byKey.find(key);
            return found != byKey.end() && found->second.size() == 1 ? found->second.front() : nullptr;
        };
        // The same key legitimately appears twice in these streams — a payload and a sibling record share it,
        // which is how the texture descriptor and its pixels are stored here. Resolving a link by key alone
        // therefore refused whole levels: measured over the real archive, 284 of the 748 `_wow`-named
        // resources contain version-13 GAOs whose geometry key is not globally unique, and not one triangle
        // from those levels was ever attempted. Filtering by the record type the caller already demands uses
        // the container's own discriminator instead of an assumption about how many records a key may own.
        // Two records of the same key *and* type stay refused: that is genuine ambiguity, and it is the
        // conservative half of this change.
        const auto uniqueOfType = [&](uint32_t key, uint32_t type) -> const TmntPcFileEntry* {
            const auto found = byKey.find(key);
            if (found == byKey.end()) return nullptr;
            const TmntPcFileEntry* match = nullptr;
            for (const TmntPcFileEntry* candidate : found->second) {
                if (candidate->type != type) continue;
                if (match != nullptr) return nullptr;
                match = candidate;
            }
            return match;
        };
        TmntPcGeometryReader geometryReader;
        TmntPcMaterialReader materialReader;
        TmntPcIndexedTextureReader indexedTextureReader;
        std::unordered_map<uint32_t, IndexedTextureCandidateInfo> textureCandidatesByMaterialKey;
        std::unordered_map<uint32_t, IndexedTextureCandidateInfo> textureCandidatesByTextureKey;
        const auto resolveIndexedTextureCandidate = [&](uint32_t materialKey) {
            IndexedTextureCandidateInfo candidateInfo;
            const TmntPcFileEntry* materialRecordEntry =
                uniqueOfType(materialKey, TmntPcMaterialReader::kMaterialRecordType);
            if (!materialRecordEntry ||
                materialRecordEntry->payloadSize != TmntPcMaterialReader::kMaterialRecordBytes)
                return candidateInfo;
            TmntPcMaterialRecord materialRecord;
            std::string materialRecordError;
            if (!materialReader.parseMaterialRecord(
                    decodedEntries + materialRecordEntry->payloadOffset,
                    materialRecordEntry->payloadSize, materialRecord, materialRecordError))
                return candidateInfo;

            const uint32_t textureKey = materialRecord.observedReferenceKey;
            const auto existingTexture = textureCandidatesByTextureKey.find(textureKey);
            if (existingTexture != textureCandidatesByTextureKey.end()) return existingTexture->second;
            const auto textureEntries = byKey.find(textureKey);
            if (textureEntries == byKey.end()) return candidateInfo;
            size_t descriptorCount = 0;
            for (const TmntPcFileEntry* entry : textureEntries->second) {
                if (entry->type == textureKey &&
                    entry->payloadSize == TmntPcIndexedTextureReader::kDescriptorBytes &&
                    readLe32(decodedEntries + entry->payloadOffset) == textureKey)
                    ++descriptorCount;
            }
            if (descriptorCount != 1 || diagnostics.indexedTextureCandidateAttempts >=
                    kMaxIndexedTextureCandidateAttempts) return candidateInfo;

            ++diagnostics.indexedTextureCandidateAttempts;
            TmntPcIndexedTexture texture;
            std::string textureError;
            if (indexedTextureReader.parse(decodedEntries, decodedBytes, textureKey,
                                           texture, textureError)) {
                candidateInfo.accepted = true;
                candidateInfo.textureKey = texture.key;
                candidateInfo.paletteKey = texture.paletteKey;
                candidateInfo.width = texture.width;
                candidateInfo.height = texture.height;
                candidateInfo.maxMipLevel = texture.maxMipLevel;
                candidateInfo.indexBytes = texture.indices.size();
                if (candidateInfo.indexBytes <= kMaxRetainedIndexedTextureBytes -
                        diagnostics.retainedTextureIndexBytes) {
                    ObjMesh::IndexedTextureCandidate retainedTexture;
                    retainedTexture.key = texture.key;
                    retainedTexture.paletteKey = texture.paletteKey;
                    retainedTexture.width = texture.width;
                    retainedTexture.height = texture.height;
                    retainedTexture.maxMipLevel = texture.maxMipLevel;
                    retainedTexture.paletteBytes = texture.paletteBytes;
                    retainedTexture.indices = std::move(texture.indices);
                    retainedTexture.mipLevels.reserve(texture.mipLevels.size());
                    for (const auto& mip : texture.mipLevels)
                        retainedTexture.mipLevels.push_back(
                            {mip.width, mip.height, mip.byteOffset, mip.byteCount});
                    candidateInfo.retainedTextureIndex = static_cast<uint32_t>(
                        combinedMesh.indexedTextureCandidates.size());
                    candidateInfo.retained = true;
                    combinedMesh.indexedTextureCandidates.push_back(std::move(retainedTexture));
                    diagnostics.retainedTextureIndexBytes += candidateInfo.indexBytes;
                    ++diagnostics.indexedTexturesRetained;
                }
            }
            textureCandidatesByTextureKey.emplace(textureKey, candidateInfo);
            return candidateInfo;
        };
        // Which geometry keys some version-13 GAO in this resource actually asks for. Collected
        // during the loop and only read after it, because "named" is a property of the whole record set.
        std::unordered_set<uint32_t> namedGeometryKeys;
        for (const auto& objectEntry : entries) {
            if (objectEntry.type != kGaoType || objectEntry.payloadSize < kGaoHeaderBytes) continue;
            const uint8_t* object = decodedEntries + objectEntry.payloadOffset;
            const size_t objectBytes = objectEntry.payloadSize;
            if (readLe32(object + 4) != 13) continue;
            const uint32_t flags = readLe32(object + 12);
            const uint32_t nameBytes = readLe32(object + 16);
            if (nameBytes == 0 || !checkedRange(kGaoHeaderBytes, nameBytes, objectBytes) ||
                !validName(object + kGaoHeaderBytes, nameBytes)) continue;
            ++diagnostics.version13Objects;
            if (!(flags & kGaoVisuFlag)) {
                // No visual, so no GeometricObject and no geometry link: the two DWORDs at the link offset are
                // something else, and reading them as keys is what refused levels for the wrong reason.
                ++diagnostics.gaoWithoutVisual;
                continue;
            }
            ++diagnostics.visualObjects;

            const size_t linkOffset = static_cast<size_t>(nameBytes) + 122 +
                ((flags & kGaoExtendedLinkFlag) ? 24 : 0);
            if (!checkedRange(linkOffset, 8, objectBytes)) {
                ++diagnostics.gaoLinkBytesUnreadable;
                continue;
            }
            const uint32_t geometryKey = readLe32(object + linkOffset);
            const uint32_t materialKey = readLe32(object + linkOffset + 4);
            if (geometryKey == 0xffffffffu) {
                ++diagnostics.gaoWithoutGeometryLink;
                continue;
            }
            namedGeometryKeys.insert(geometryKey);
            // "no material named" is not "no object": the geometry this GAO names is still its own record, and
            // a level does not stop existing because one of its objects has no material link. Refusing here
            // was the stricter of two rules about the same absent thing — the same reader draws an object
            // whose material key is non-zero and names no pack here, counting it as an unresolved reference —
            // and the archive walk shows what it cost: of the 479 refused `_wow` levels, 63 hold a type-1
            // record their own GAOs name and still assemble nothing. Whether drawing those records recovers
            // those levels is what the next run measures; what is measured already is that the 177 levels
            // whose GAOs name *no* geometry key are unaffected, because they ask for nothing.
            const bool namesNoMaterial = materialKey == 0;
            if (namesNoMaterial) {
                ++diagnostics.gaoWithoutMaterialLink;
            }
            const TmntPcFileEntry* geometryEntry =
                uniqueOfType(geometryKey, TmntPcGeometryReader::kPayloadType);
            if (!geometryEntry) ++diagnostics.geometryKeyMissingHere;
            // The bytes handed to the geometry reader, and who owns them: a local record borrows the decoded
            // buffer, an external one is copied because nothing keeps a source's buffer alive past the call
            // that filled it.
            const uint8_t* geometryBytes = nullptr;
            size_t geometryBytesCount = 0;
            std::vector<uint8_t> externalGeometry;
            if (geometryEntry) {
                geometryBytes = decodedEntries + geometryEntry->payloadOffset;
                geometryBytesCount = geometryEntry->payloadSize;
            } else if (external != nullptr) {
                // Asked only when this resource cannot answer for itself, which is the measured shape of the
                // 284 refusals: the key is not duplicated here, it is absent here.
                std::vector<uint32_t> holderTypes;
                if (external->typesHeldBy(geometryKey, holderTypes) && !holderTypes.empty() &&
                    std::find(holderTypes.begin(), holderTypes.end(), TmntPcGeometryReader::kPayloadType) ==
                        holderTypes.end()) {
                    ++diagnostics.externalNonGeometryLinks;
                    continue;
                }
                std::string externalError;
                if (!external->findRecord(geometryKey, TmntPcGeometryReader::kPayloadType,
                                          externalGeometry, externalError) || externalGeometry.empty()) {
                    // An empty record is not a geometry payload, and accepting one would let the reader
                    // claim it resolved a link it did not.
                    ++diagnostics.externalRecordsRefused;
                    continue;
                }
                geometryBytes = externalGeometry.data();
                geometryBytesCount = externalGeometry.size();
                ++diagnostics.externalRecordsResolved;
                diagnostics.externalBytes += externalGeometry.size();
            } else {
                continue;
            }
            // A zero material key names nothing, so no record may be attached under it: `unique(0)` would
            // happily return whatever single record happens to live under key 0 in this stream.
            const TmntPcFileEntry* materialEntry = namesNoMaterial ? nullptr : unique(materialKey);
            const bool materialUniqueLocally = materialEntry != nullptr;

            float matrix[16]{};
            const PlacementRefusal placement = readPlacement(object, objectBytes, nameBytes, flags, matrix);
            if (placement != PlacementRefusal::kNone) {
                if (placement == PlacementRefusal::kUnreadable) ++diagnostics.placementUnreadable;
                else if (placement == PlacementRefusal::kNonFinite) ++diagnostics.placementNonFinite;
                else ++diagnostics.placementNotAffine;
                if (diagnostics.firstPlacementRefusal.empty() && placement == PlacementRefusal::kNotAffine) {
                    // The raw lane and columns, read again so the sample is the bytes and not the folded matrix.
                    const size_t mo = static_cast<size_t>(nameBytes) + 30;
                    const uint32_t rawType = objectBytes >= mo + kGaoMatrixBytes + 4 ? readLe32(object + mo + 64) : 0;
                    float raw[16]{};
                    for (size_t i = 0; i < 16 && mo + i * 4 + 4 <= objectBytes; ++i) raw[i] = readLeFloat(object + mo + i * 4);
                    char text[256];
                    std::snprintf(text, sizeof text,
                        "flags=0x%08x nameBytes=%u type=0x%08x lanes=(%g,%g,%g) w=%g |I|=%g |J|=%g |K|=%g",
                        flags, nameBytes, rawType, raw[3], raw[7], raw[11], raw[15],
                        std::sqrt(raw[0]*raw[0]+raw[1]*raw[1]+raw[2]*raw[2]),
                        std::sqrt(raw[4]*raw[4]+raw[5]*raw[5]+raw[6]*raw[6]),
                        std::sqrt(raw[8]*raw[8]+raw[9]*raw[9]+raw[10]*raw[10]));
                    diagnostics.firstPlacementRefusal = text;
                }
                continue;
            }
            ++diagnostics.linkedObjects;
            if (!materialUniqueLocally && !namesNoMaterial) ++diagnostics.materialReferencesUnresolvedLocally;
            ObjMesh sourceMesh;
            TmntPcGeometryDiagnostics geometryDiagnostics;
            std::string geometryError;
            if (!geometryReader.parse(geometryBytes, geometryBytesCount,
                                      sourceMesh, geometryDiagnostics, geometryError)) {
                ++diagnostics.rejectedGeometry;
                ++diagnostics.geometryParseFailures;
                for (uint32_t bit = 0; bit < 8; ++bit) {
                    if (geometryDiagnostics.headerRejectCauses & (1u << bit))
                        ++diagnostics.rejectedGeometryCauses[bit];
                }
                // The record's own cause set, as one number. A refusal that fires two bits raises both per-cause
                // counts and one signature count, which is exactly why the per-cause numbers alone cannot say
                // how much work one reader change is.
                {
                    const uint32_t mask = geometryDiagnostics.headerRejectCauses &
                                          (TmntPcSceneDiagnostics::kCauseSignatureCount - 1);
                    ++diagnostics.rejectedGeometrySignatures[mask];
                    if (mask != 0 && (mask & (mask - 1)) == 0) {  // exactly one bit set
                        uint32_t bit = 0;
                        while (((mask >> bit) & 1u) == 0u) ++bit;
                        ++diagnostics.rejectedGeometryAlone[bit];
                    }
                }
                if (geometryDiagnostics.headerRejectCauses & TmntPcGeometryDiagnostics::kCauseGroupCount) {
                    if (geometryDiagnostics.headerGroupCount == 0xF0CEFACEu) ++diagnostics.rejectGroupSentinel;
                    else if (geometryDiagnostics.headerGroupCount == 0) ++diagnostics.rejectGroupZero;
                    else ++diagnostics.rejectGroupOther;
                }
                if (geometryDiagnostics.headerRejectCauses & TmntPcGeometryDiagnostics::kCauseMetadata) {
                    if (geometryDiagnostics.headerMetadata == 1u) ++diagnostics.rejectMetadataOne;
                    else ++diagnostics.rejectMetadataOther;
                }
                if (geometryDiagnostics.headerRejectCauses & TmntPcGeometryDiagnostics::kCauseColors) {
                    if (geometryDiagnostics.headerHasColors == 1u) ++diagnostics.rejectColorsFlagOne;
                    else ++diagnostics.rejectColorsOther;  // colorCount>vertexCount with no flag is this one
                    // …which is the conflation the four reasons below undo: the flag and the count are two
                    // requirements, and only the first could be met by parsing a colour section.
                    const bool flagged = geometryDiagnostics.headerHasColors != 0u;
                    const bool overCount =
                        geometryDiagnostics.headerColorCount > geometryDiagnostics.headerVertexCount;
                    uint32_t reason = TmntPcGeometryDiagnostics::kColorReasonCountAlone;
                    if (flagged)
                        reason = geometryDiagnostics.headerColorCount == 0u
                                     ? TmntPcGeometryDiagnostics::kColorReasonFlagNoCount
                                     : (geometryDiagnostics.headerColorCount ==
                                                geometryDiagnostics.headerVertexCount
                                            ? TmntPcGeometryDiagnostics::kColorReasonFlagPerVertex
                                            : TmntPcGeometryDiagnostics::kColorReasonFlagOther);
                    (void)overCount;  // the flag case takes precedence; overCount only names the fourth bucket
                    ++diagnostics.rejectColorsReason[reason];
                    // The one shape a colour array would actually take, in a record whose header is otherwise
                    // trustworthy: ask the record where its array is, and count what it says. Nothing here
                    // changes what the geometry reader accepts, so the refusal census above stays comparable.
                    if (reason == TmntPcGeometryDiagnostics::kColorReasonFlagPerVertex &&
                        geometryDiagnostics.headerRejectCauses ==
                            TmntPcGeometryDiagnostics::kCauseColors) {
                        TmntPcColorSectionLayout section{};
                        uint32_t candidates = 0;
                        ++diagnostics.colorSectionsProbed;
                        {
                            TmntPcColorSectionCensus census{};
                            measureTmntPcColorSection(geometryBytes, geometryBytesCount,
                                                      geometryDiagnostics.headerVertexCount,
                                                      geometryDiagnostics.headerUvCount,
                                                      geometryDiagnostics.headerGroupCount, census);
                            static_assert(TmntPcColorSectionCensus::kWidthBuckets == 33,
                                          "scene diagnostics size the width census by hand");
                            static_assert(kColorSectionVerdictCount == 8,
                                          "scene diagnostics size the verdict census by hand");
                            static_assert(TmntPcColorSectionLayout::kCandidateRows == 7 &&
                                          kStageCount == 12,
                                          "scene diagnostics size the stage census by hand");
                            for (uint32_t i = 0; i < 8; ++i)
                                diagnostics.colorSectionVerdicts[i] += census.verdicts[i];
                            for (uint32_t i = 0; i < 33; ++i)
                                diagnostics.colorSectionTailWidths[i] += census.tailWidths[i];
                            for (uint32_t r = 0; r < 7; ++r)
                                for (uint32_t i = 0; i < 12; ++i)
                                    diagnostics.colorSectionStages[r][i] += census.stages[r][i];
                            if (geometryBytes && geometryBytesCount >= 44) {
                                std::array<size_t, 12> header{};
                                for (uint32_t w = 0; w < 11; ++w) {
                                    const uint8_t* p = geometryBytes + 4 * w;
                                    header[w] = static_cast<size_t>(uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
                                                                    (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24));
                                }
                                header[11] = geometryBytesCount;
                                diagnostics.colorRefusalHeaders.push_back(header);
                            }
                            TmntPcColorRefusalShape shape{};
                            measureTmntPcColorRefusalShape(geometryBytes, geometryBytesCount,
                                                           geometryDiagnostics.headerVertexCount,
                                                           geometryDiagnostics.headerUvCount,
                                                           geometryDiagnostics.headerGroupCount, shape);
                            static_assert(TmntPcColorRefusalShape::kFlatSlots == 213,
                                          "scene diagnostics size the refusal shape by hand");
                            size_t* out = diagnostics.colorRefusalShape;
                            for (uint32_t g = 0; g < 5; ++g)
                                for (uint32_t u = 0; u < 5; ++u)
                                    for (uint32_t i = 0; i < 7; ++i)
                                        out[38 + (g * 5 + u) * 7 + i] += shape.sweep[g][u][i];
                            out[0] += shape.records;
                            for (uint32_t i = 0; i < 7; ++i) out[1 + i] += shape.fitsByWidth[i];
                            for (uint32_t i = 0; i < 3; ++i) out[8 + i] += shape.uvBucket[i];
                            for (uint32_t i = 0; i < 17; ++i) out[11 + i] += shape.vertexBucket[i];
                            for (uint32_t i = 0; i < 7; ++i) out[28 + i] += shape.groupBucket[i];
                            for (uint32_t i = 0; i < 3; ++i) out[35 + i] += shape.normalBucket[i];
                        }
                        // Census of the retired colour-array probe, measured against the pre-Ray1Map layout. Its counts say
                        // what that probe finds in the bytes; they are not a statement about the colours the Ray1Map reader
                        // reads at their Ray1Map place. parseWithColorSection below reads the same place as parse.
                        if (findTmntPcColorSection(geometryBytes, geometryBytesCount,
                                                   geometryDiagnostics.headerVertexCount,
                                                   geometryDiagnostics.headerUvCount,
                                                   geometryDiagnostics.headerGroupCount,
                                                   section, candidates)) {
                            ++diagnostics.colorSectionsAccepted;
                            if (section.placement < 3) ++diagnostics.colorSectionPlacements[section.placement];
                            if (section.strideIndex < 2) ++diagnostics.colorSectionStrides[section.strideIndex];
                            ObjMesh recovered;
                            TmntPcGeometryDiagnostics recoveredDiagnostics;
                            std::string recoveredError;
                            if (geometryReader.parseWithColorSection(
                                    geometryBytes, geometryBytesCount, recovered,
                                    recoveredDiagnostics, recoveredError)) {
                                ++diagnostics.colorAwareRecoveries;
                                diagnostics.colorAwareTriangles += recoveredDiagnostics.sourceTriangleCount;
                                diagnostics.colorAwareSourceVertices +=
                                    recoveredDiagnostics.sourceVertexCount;
                            } else {
                                ++diagnostics.colorAwareRecoveryShortfalls;
                            }
                        } else if (candidates > 1) {
                            ++diagnostics.colorSectionsAmbiguous;
                        } else {
                            ++diagnostics.colorSectionsRefused;
                        }
                    }
                }
                continue;
            }
            if (materialEntry &&
                materialEntry->type == TmntPcMaterialReader::kMaterialPackType) {
                std::vector<uint32_t> materialKeys;
                std::string materialError;
                if (materialReader.parseMaterialPack(
                        decodedEntries + materialEntry->payloadOffset,
                        materialEntry->payloadSize, materialKeys, materialError)) {
                    ++diagnostics.supportedMaterialPacks;
                    for (auto& group : sourceMesh.geometryGroups) {
                        const uint32_t slot = static_cast<uint32_t>(group.sourceMaterialSlot);
                        if (slot < materialKeys.size()) {
                            group.candidateMaterialKey = materialKeys[slot];
                            group.hasCandidateMaterialKey = true;
                            ++diagnostics.groupMaterialKeysCandidateResolved;

                            auto textureInfo = textureCandidatesByMaterialKey.find(group.candidateMaterialKey);
                            if (textureInfo == textureCandidatesByMaterialKey.end()) {
                                const IndexedTextureCandidateInfo candidateInfo =
                                    resolveIndexedTextureCandidate(group.candidateMaterialKey);
                                textureInfo = textureCandidatesByMaterialKey.emplace(
                                    group.candidateMaterialKey, candidateInfo).first;
                            }
                            if (textureInfo != textureCandidatesByMaterialKey.end() &&
                                textureInfo->second.accepted) {
                                group.hasCandidateIndexedTexture = true;
                                group.candidateTextureKey = textureInfo->second.textureKey;
                                group.candidatePaletteKey = textureInfo->second.paletteKey;
                                group.candidateTextureWidth = textureInfo->second.width;
                                group.candidateTextureHeight = textureInfo->second.height;
                                group.candidateTextureMaxMipLevel = textureInfo->second.maxMipLevel;
                                group.candidateTextureIndexBytes = textureInfo->second.indexBytes;
                                group.hasRetainedIndexedTexture = textureInfo->second.retained;
                                group.indexedTextureCandidateIndex = textureInfo->second.retainedTextureIndex;
                                ++diagnostics.groupIndexedTextureCandidates;
                            }
                        } else {
                            ++diagnostics.groupMaterialKeysCandidateUnresolved;
                        }
                    }
                }
            }
            if (sourceMesh.vertices.empty() ||
                sourceMesh.vertices.size() / 6 > kMaxExpandedVertices - combinedMesh.vertices.size() / 6) {
                ++diagnostics.rejectedGeometry;
                continue;
            }
            if (diagnostics.renderedObjects >= kMaxInstances)
                return fail("PC static scene exceeds the object-count limit");
            if (!expandInstance(sourceMesh, matrix, combinedMesh)) {
                ++diagnostics.rejectedGeometry;
                continue;
            }
            ++diagnostics.renderedObjects;
            diagnostics.geometryOpaqueTailBytes += geometryDiagnostics.opaqueTailBytes;
        }
        // The counts that tell "this level's geometry lives in another file" apart from "this level holds
        // geometry that no GAO asks for". A refused level with unnamed type-1 records here is a naming
        // question, not a cross-resource one, and only the archive can say which it is — so the reader says
        // it rather than the walk guessing at the record stream a second time.
        for (const auto& entry : entries) {
            if (entry.type != TmntPcGeometryReader::kPayloadType) continue;
            ++diagnostics.geometryRecordsHere;
            if (namedGeometryKeys.count(entry.key) != 0) ++diagnostics.geometryRecordsNamedHere;
        }
    } catch (const std::bad_alloc&) {
        return fail("PC static scene allocation failed");
    } catch (...) {
        return fail("PC static scene assembly failed unexpectedly");
    }

    if (diagnostics.renderedObjects == 0 || combinedMesh.vertices.empty())
        return fail("no supported linked PC static geometry was found in this decoded resource");
    diagnostics.triangles = combinedMesh.triangleCount;
    return true;
}

} // namespace tmnt::resources
