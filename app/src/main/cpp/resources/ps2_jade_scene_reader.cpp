#include "resources/ps2_jade_scene_reader.h"

#include "resources/ps2_geo_mesh_reader.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace tmnt::resources {
namespace {
constexpr uint32_t kGaoType = 0x6f61672eU; // '.gao'
constexpr uint32_t kGaoVersion13 = 13U;
constexpr uint32_t kMatrixKnownFlags = 0x0fU;
constexpr uint32_t kMatrixTranslation = 1U << 1;
constexpr uint32_t kMatrixRotation = 1U << 2;
constexpr uint32_t kMatrixScale = 1U << 3;
constexpr uint32_t kMaxGaoBytes = 2U * 1024U * 1024U;
constexpr uint32_t kMaxGaoNameBytes = 4096U;

uint32_t readU32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
           (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

float readF32(const uint8_t* p) {
    const uint32_t bits = readU32(p);
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

bool hasStartPointName(const std::string& name) {
    std::string upper = name;
    std::transform(upper.begin(), upper.end(), upper.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return upper.find("STARTPOINT") != std::string::npos;
}

bool validAffine(const std::array<float, 16>& m) {
    for (float v : m) if (!std::isfinite(v)) return false;
    if (std::fabs(m[3]) > 1e-4f || std::fabs(m[7]) > 1e-4f ||
        std::fabs(m[11]) > 1e-4f || std::fabs(m[15] - 1.0f) > 1e-4f) return false;
    const float t[3] = {m[12], m[13], m[14]};
    for (float v : t) if (std::fabs(v) > 1e6f) return false;
    return true;
}

} // namespace

bool Ps2JadeSceneReader::readGameObjectTransform(const uint8_t* payload, size_t payloadBytes,
                                                 std::array<float, 16>& transform,
                                                 std::string& error) const {
    transform.fill(0.0f);
    if (!payload || payloadBytes < 30 + 68 || payloadBytes > kMaxGaoBytes ||
        readU32(payload) != kGaoType || readU32(payload + 4) != kGaoVersion13) {
        error = "GAO is not a bounded version-13 Jade GameObject";
        return false;
    }

    // TMNT is a Montreal/Jade binary .gao: after FileType, version, editor and
    // identity words it stores a length-prefixed object name. The binary status,
    // visibility and design/fix bytes follow, then Jade_Matrix. This offset is
    // therefore data-dependent; never assume a fixed matrix offset.
    const uint32_t nameBytes = readU32(payload + 16);
    if (nameBytes == 0 || nameBytes > kMaxGaoNameBytes ||
        nameBytes > payloadBytes - 20 || payloadBytes < 30 + size_t(nameBytes) + 68) {
        error = "GAO version-13 name length or matrix range is invalid";
        return false;
    }
    const size_t matrixAt = 30 + size_t(nameBytes);
    const uint32_t matrixFlags = readU32(payload + matrixAt + 64);
    if (matrixFlags & ~kMatrixKnownFlags) {
        error = "GAO matrix contains unsupported TypeFlags";
        return false;
    }

    float basis[9] = {
        readF32(payload + matrixAt + 0), readF32(payload + matrixAt + 4), readF32(payload + matrixAt + 8),
        readF32(payload + matrixAt + 16), readF32(payload + matrixAt + 20), readF32(payload + matrixAt + 24),
        readF32(payload + matrixAt + 32), readF32(payload + matrixAt + 36), readF32(payload + matrixAt + 40)
    };
    const float scales[3] = {
        readF32(payload + matrixAt + 12), readF32(payload + matrixAt + 28), readF32(payload + matrixAt + 44)
    };
    const float translation[3] = {
        readF32(payload + matrixAt + 48), readF32(payload + matrixAt + 52), readF32(payload + matrixAt + 56)
    };
    const float serializedW = readF32(payload + matrixAt + 60);
    if (!std::isfinite(serializedW)) {
        error = "GAO Jade_Matrix W field is non-finite";
        return false;
    }

    // Jade_Matrix stores W as a serialized scalar, but Jade's GetPosition and
    // GetRotation helpers consume Tx/Ty/Tz and the I/J/K basis under TypeFlags;
    // they do not require source W == 1. Build a conventional affine matrix
    // from those active components and normalize its homogeneous row to 1.
    transform = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    if (matrixFlags & kMatrixRotation) {
        for (float v : basis) if (!std::isfinite(v) || std::fabs(v) > 2.0f) {
            error = "GAO rotation basis is non-finite or outside rigid-matrix bounds";
            return false;
        }
        // Jade serializes its I/J/K column vectors interleaved with Sx/Sy/Sz;
        // the resulting indices below are already GL column-major.
        for (size_t column = 0; column < 3; ++column)
            for (size_t row = 0; row < 3; ++row)
                transform[column * 4 + row] = basis[column * 3 + row];
    }
    if (matrixFlags & kMatrixScale) {
        for (float s : scales) if (!std::isfinite(s) || std::fabs(s) < 1e-5f || std::fabs(s) > 1e4f) {
            error = "GAO scale is zero, non-finite or exceeds the bounded range";
            return false;
        }
        for (size_t column = 0; column < 3; ++column)
            for (size_t row = 0; row < 3; ++row)
                transform[column * 4 + row] *= scales[column];
    }
    if (matrixFlags & kMatrixTranslation) {
        for (size_t axis = 0; axis < 3; ++axis) {
            if (!std::isfinite(translation[axis]) || std::fabs(translation[axis]) > 1e6f) {
                error = "GAO translation is non-finite or exceeds the bounded range";
                return false;
            }
            transform[12 + axis] = translation[axis];
        }
    }
    if (!validAffine(transform)) {
        error = "GAO transform failed finite affine checks";
        return false;
    }
    error.clear();
    return true;
}

bool Ps2JadeSceneReader::decodeResource(const uint8_t* decodedEntries, size_t decodedBytes,
                                        Ps2JadeScene& scene, std::string& error,
                                        std::vector<Ps2JadeSceneMesh>* externalMeshes) const {
    scene = {};
    if (!decodedEntries || decodedBytes == 0 || decodedBytes > Ps2ResourceDecoder::kMaxDecodedBytes) {
        error = "decoded level resource is empty or exceeds the FileEntry safety limit";
        return false;
    }
    Ps2ResourceDecoder entryReader;
    JadeFileEntryReport entries;
    if (!entryReader.inspectFileEntries(decodedEntries, decodedBytes, entries, error)) return false;
    scene.gameObjectCount = entries.gameObjects.size();

    std::vector<const JadeFileEntryRecord*> geoRecords;
    for (const auto& record : entries.records) {
        // GEO FileEntries do not share one stable four-byte magic across the
        // observed PS2 payloads; retain bounded non-GAO candidates and let the
        // strict GEO framing reader discriminate them.
        if (record.type != kGaoType && record.payloadBytes >= 0x1c)
            geoRecords.push_back(&record);
    }
    scene.geoCandidateCount = geoRecords.size();
    if (geoRecords.size() > kMaxGeoCandidates) {
        error = "level resource exceeds the bounded GEO candidate count";
        return false;
    }

    Ps2GeoMeshReader geoReader;
    std::unordered_map<uint32_t, size_t> meshByKey;
    size_t totalVertices = 0;
    for (const JadeFileEntryRecord* record : geoRecords) {
        if (meshByKey.find(record->key) != meshByKey.end()) continue;
        if (record->payloadOffset > decodedBytes || record->payloadBytes > decodedBytes - record->payloadOffset) continue;
        ObjMesh mesh;
        std::string geoError;
        if (!geoReader.decode(decodedEntries + record->payloadOffset, record->payloadBytes, mesh, geoError)) continue;
        if (scene.meshes.size() >= kMaxSceneMeshes) {
            error = "level resource exceeds the bounded decoded GEO mesh count";
            scene = {};
            return false;
        }
        if (mesh.sourceVertexCount > kMaxSceneVertices - totalVertices) {
            error = "decoded level exceeds the bounded aggregate vertex count";
            scene = {};
            return false;
        }
        totalVertices += static_cast<size_t>(mesh.sourceVertexCount);
        meshByKey.emplace(record->key, scene.meshes.size());
        scene.meshes.push_back({record->key, std::move(mesh)});
    }
    std::unordered_set<uint32_t> referencedGeometryKeys;
    for (const JadeGameObjectEntry& object : entries.gameObjects) {
        if (object.hasReferencePair && object.referenceA != 0)
            referencedGeometryKeys.insert(object.referenceA);
    }
    if (externalMeshes) {
        for (auto& external : *externalMeshes) {
            if (referencedGeometryKeys.find(external.geometryKey) == referencedGeometryKeys.end() ||
                meshByKey.find(external.geometryKey) != meshByKey.end()) continue;
            if (external.mesh.vertices.empty() || external.mesh.vertices.size() % 6 != 0) continue;
            const size_t vertexCount = external.mesh.vertices.size() / 6;
            if (scene.meshes.size() >= kMaxSceneMeshes || vertexCount > kMaxSceneVertices - totalVertices) {
                error = "external referenced GEO meshes exceed the scene safety limits";
                scene = {};
                return false;
            }
            totalVertices += vertexCount;
            meshByKey.emplace(external.geometryKey, scene.meshes.size());
            scene.meshes.push_back(std::move(external));
        }
    }
    scene.geoDecodedCount = scene.meshes.size();
    size_t objectsWithGeometryReference = 0;
    size_t referencedObjectsWithMesh = 0;
    size_t malformedReferencedObjects = 0;
    size_t rejectedObjectTransforms = 0;
    std::map<std::string, size_t> transformFailureCounts;

    for (const JadeGameObjectEntry& object : entries.gameObjects) {
        const bool hasGeometryReference = object.hasReferencePair && object.referenceA != 0;
        if (object.payloadOffset > decodedBytes || object.payloadBytes > decodedBytes - object.payloadOffset) {
            if (hasGeometryReference) {
                ++objectsWithGeometryReference;
                ++malformedReferencedObjects;
            }
            continue;
        }
        const uint8_t* payload = decodedEntries + object.payloadOffset;
        std::array<float, 16> transform{};
        std::string transformError;
        if (hasStartPointName(object.name) &&
            readGameObjectTransform(payload, object.payloadBytes, transform, transformError)) {
            scene.hasStartPoint = true;
            scene.startPoint = {transform[12], transform[13], transform[14]};
        }
        if (!hasGeometryReference) continue;
        ++objectsWithGeometryReference;
        const auto meshIt = meshByKey.find(object.referenceA);
        if (meshIt == meshByKey.end()) {
            ++scene.instancesWithoutMesh;
            continue;
        }
        ++referencedObjectsWithMesh;
        if (!readGameObjectTransform(payload, object.payloadBytes, transform, transformError)) {
            ++rejectedObjectTransforms;
            ++transformFailureCounts[transformError];
            continue;
        }
        if (object.fileEntryIndex >= entries.records.size()) continue;
        if (scene.instances.size() >= kMaxSceneInstances) {
            error = "level resource exceeds the bounded GAO instance count";
            scene = {};
            return false;
        }
        scene.instances.push_back({object.name,
            entries.records[object.fileEntryIndex].key,
            object.referenceA, object.referenceB, transform, meshIt->second});
    }

    if (scene.meshes.empty() || scene.instances.empty()) {
        error = "level resource has no GEO mesh instances (decoded GEO meshes=" +
                std::to_string(scene.meshes.size()) + ", GAO geometry references=" +
                std::to_string(objectsWithGeometryReference) + ", references with mesh=" +
                std::to_string(referencedObjectsWithMesh) + ", references without mesh=" +
                std::to_string(scene.instancesWithoutMesh) + ", malformed referenced GAOs=" +
                std::to_string(malformedReferencedObjects) + ", rejected GAO transforms=" +
                std::to_string(rejectedObjectTransforms);
        if (!transformFailureCounts.empty()) {
            const auto commonFailure = std::max_element(transformFailureCounts.begin(), transformFailureCounts.end(),
                [](const auto& left, const auto& right) { return left.second < right.second; });
            error += "; common transform error: " + commonFailure->first +
                     " (" + std::to_string(commonFailure->second) + "x)";
        }
        error += ")";
        scene = {};
        return false;
    }
    error.clear();
    return true;
}

} // namespace tmnt::resources
