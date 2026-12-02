#include "resources/ps2_jade_scene_reader.h"

#include "resources/ps2_geo_mesh_reader.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <sstream>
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

bool readJadeMatrixAt(const uint8_t* payload, size_t payloadBytes, size_t matrixAt,
                      std::array<float, 16>& transform, std::string& error) {
    if (!payload || matrixAt > payloadBytes || payloadBytes - matrixAt < 68) {
        error = "truncated Jade_Matrix";
        return false;
    }
    const uint32_t matrixFlags = readU32(payload + matrixAt + 64);
    if (matrixFlags & ~kMatrixKnownFlags) {
        error = "GAO matrix contains unsupported TypeFlags";
        return false;
    }
    const float basis[9] = {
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
    if (!std::isfinite(readF32(payload + matrixAt + 60))) {
        error = "GAO Jade_Matrix W field is non-finite";
        return false;
    }
    transform = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    if (matrixFlags & kMatrixRotation) {
        for (float v : basis) if (!std::isfinite(v) || std::fabs(v) > 2.0f) {
            error = "GAO rotation basis is non-finite or outside rigid-matrix bounds";
            return false;
        }
        for (size_t column = 0; column < 3; ++column)
            for (size_t row = 0; row < 3; ++row)
                transform[column * 4 + row] = basis[column * 3 + row];
    }
    if (matrixFlags & kMatrixScale) {
        for (float scale : scales) if (!std::isfinite(scale) || std::fabs(scale) < 1e-5f || std::fabs(scale) > 1e4f) {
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

std::array<float, 16> multiplyMatrix(const std::array<float, 16>& a,
                                    const std::array<float, 16>& b) {
    std::array<float, 16> result{};
    for (size_t column = 0; column < 4; ++column)
        for (size_t row = 0; row < 4; ++row)
            for (size_t k = 0; k < 4; ++k)
                result[column * 4 + row] += a[k * 4 + row] * b[column * 4 + k];
    return result;
}

struct SceneObjectTransform {
    uint32_t key = 0;
    size_t payloadOffset = 0;
    uint32_t payloadBytes = 0;
    uint32_t parentKey = 0;
    bool hierarchyFlag = false;
    bool hasLocalHierarchy = false;
    bool hasMainTransform = false;
    bool hasWorldTransform = false;
    std::array<float, 16> mainTransform{};
    std::array<float, 16> localTransform{};
    std::array<float, 16> worldTransform{};
};

bool findHierarchyLocal(const uint8_t* payload, size_t payloadBytes,
                        const std::unordered_set<uint32_t>& objectKeys,
                        uint32_t selfKey, uint32_t& parentKey,
                        std::array<float, 16>& localTransform) {
    if (!payload || payloadBytes < 30 + 68 || readU32(payload) != kGaoType ||
        readU32(payload + 4) != kGaoVersion13 ||
        (readU32(payload + 12) & 0x00400000U) == 0) return false;
    const uint32_t nameBytes = readU32(payload + 16);
    if (nameBytes == 0 || nameBytes > kMaxGaoNameBytes ||
        nameBytes > payloadBytes - 20) return false;
    const size_t matrixEnd = 30 + size_t(nameBytes) + 68;
    if (matrixEnd > payloadBytes || payloadBytes - matrixEnd < 72) return false;

    size_t hits = 0;
    for (size_t offset = matrixEnd; offset + 72 <= payloadBytes; ++offset) {
        const uint32_t candidateParent = readU32(payload + offset);
        if (candidateParent == selfKey || objectKeys.find(candidateParent) == objectKeys.end()) continue;
        std::array<float, 16> candidateMatrix{};
        std::string ignored;
        if (!readJadeMatrixAt(payload, payloadBytes, offset + 4, candidateMatrix, ignored)) continue;
        ++hits;
        parentKey = candidateParent;
        localTransform = candidateMatrix;
        if (hits > 1) return false;
    }
    return hits == 1;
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
    // Jade serializes W, but the documented transform helpers derive TRS
    // from TypeFlags and I/J/K/Tx/Ty/Tz; normalize the affine homogeneous row.
    return readJadeMatrixAt(payload, payloadBytes, matrixAt, transform, error);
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
    std::map<std::string, size_t> geoRejections;
    size_t totalVertices = 0;
    for (const JadeFileEntryRecord* record : geoRecords) {
        if (meshByKey.find(record->key) != meshByKey.end()) continue;
        if (record->payloadOffset > decodedBytes || record->payloadBytes > decodedBytes - record->payloadOffset) continue;
        ObjMesh mesh;
        std::string geoError;
        if (!geoReader.decode(decodedEntries + record->payloadOffset, record->payloadBytes, mesh, geoError)) {
            ++geoRejections[geoError.empty() ? "unspecified GEO parser rejection" : geoError];
            continue;
        }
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
    for (const auto& rejection : geoRejections) scene.geoRejectedCount += rejection.second;
    if (!geoRejections.empty()) {
        const auto common = std::max_element(geoRejections.begin(), geoRejections.end(),
            [](const auto& left, const auto& right) {
                if (left.second != right.second) return left.second < right.second;
                return left.first > right.first;
            });
        scene.commonGeoRejection = common->first;
    }
    std::vector<SceneObjectTransform> objectTransforms;
    objectTransforms.reserve(entries.gameObjects.size());
    std::unordered_map<uint32_t, size_t> objectTransformByKey;
    std::unordered_set<uint32_t> objectKeys;
    for (const JadeGameObjectEntry& object : entries.gameObjects) {
        if (object.fileEntryIndex >= entries.records.size() ||
            object.payloadOffset > decodedBytes || object.payloadBytes > decodedBytes - object.payloadOffset)
            continue;
        const uint32_t key = entries.records[object.fileEntryIndex].key;
        objectKeys.insert(key);
        SceneObjectTransform node;
        node.key = key;
        node.payloadOffset = object.payloadOffset;
        node.payloadBytes = object.payloadBytes;
        const uint8_t* payload = decodedEntries + object.payloadOffset;
        if (object.payloadBytes >= 16)
            node.hierarchyFlag = (readU32(payload + 12) & 0x00400000U) != 0;
        std::string matrixError;
        node.hasMainTransform = readGameObjectTransform(payload, object.payloadBytes,
                                                        node.mainTransform, matrixError);
        node.worldTransform = node.mainTransform;
        node.hasWorldTransform = node.hasMainTransform;
        if (node.hierarchyFlag) ++scene.hierarchyFlags;
        objectTransformByKey[key] = objectTransforms.size();
        objectTransforms.push_back(node);
    }
    for (SceneObjectTransform& node : objectTransforms) {
        if (!node.hierarchyFlag) continue;
        const uint8_t* payload = decodedEntries + node.payloadOffset;
        node.hasLocalHierarchy = findHierarchyLocal(payload, node.payloadBytes, objectKeys,
                                                    node.key, node.parentKey,
                                                    node.localTransform);
        if (node.hasLocalHierarchy) ++scene.hierarchyLocalsResolved;
    }

    std::vector<uint8_t> transformState(objectTransforms.size(), 0);
    std::vector<uint8_t> cyclicHierarchy(objectTransforms.size(), 0);
    const auto buildWorldTransform = [&](auto&& self, size_t index) -> bool {
        SceneObjectTransform& node = objectTransforms[index];
        if (transformState[index] == 2) return node.hasWorldTransform;
        if (transformState[index] == 1) {
            cyclicHierarchy[index] = 1;
            ++scene.hierarchyCycles;
            return false;
        }
        transformState[index] = 1;
        if (node.hasMainTransform) {
            node.worldTransform = node.mainTransform;
            node.hasWorldTransform = true;
        }
        if (node.hasLocalHierarchy) {
            const auto parent = objectTransformByKey.find(node.parentKey);
            if (parent != objectTransformByKey.end() && parent->second != index) {
                const bool parentReady = self(self, parent->second);
                if (cyclicHierarchy[parent->second]) cyclicHierarchy[index] = 1;
                if (parentReady && !cyclicHierarchy[index]) {
                    const auto world = multiplyMatrix(objectTransforms[parent->second].worldTransform,
                                                      node.localTransform);
                    if (validAffine(world)) {
                        node.worldTransform = world;
                        node.hasWorldTransform = true;
                        ++scene.hierarchyParentsResolved;
                    }
                }
            }
        }
        transformState[index] = 2;
        return node.hasWorldTransform;
    };
    for (size_t i = 0; i < objectTransforms.size(); ++i)
        buildWorldTransform(buildWorldTransform, i);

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
        const uint32_t objectKey = object.fileEntryIndex < entries.records.size()
            ? entries.records[object.fileEntryIndex].key : 0;
        const auto transformIt = objectTransformByKey.find(objectKey);
        const bool hasTransform = transformIt != objectTransformByKey.end() &&
            objectTransforms[transformIt->second].hasWorldTransform;
        std::array<float, 16> transform{};
        if (hasTransform) transform = objectTransforms[transformIt->second].worldTransform;
        if (hasStartPointName(object.name) && hasTransform) {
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
        if (!hasTransform) {
            ++rejectedObjectTransforms;
            std::string transformError;
            readGameObjectTransform(payload, object.payloadBytes, transform, transformError);
            ++transformFailureCounts[transformError.empty() ? "GAO transform unavailable" : transformError];
            continue;
        }
        if (scene.instances.size() >= kMaxSceneInstances) {
            error = "level resource exceeds the bounded GAO instance count";
            scene = {};
            return false;
        }
        scene.instances.push_back({object.name,
            objectKey, object.referenceA, object.referenceB, transform, meshIt->second});
    }

    scene.worldBoundsMin.fill(std::numeric_limits<float>::max());
    scene.worldBoundsMax.fill(std::numeric_limits<float>::lowest());
    for (const Ps2JadeSceneInstance& instance : scene.instances) {
        if (instance.meshIndex >= scene.meshes.size()) continue;
        const ObjMesh& mesh = scene.meshes[instance.meshIndex].mesh;
        if (mesh.vertices.empty() || mesh.vertices.size() % 6 != 0) continue;
        const uint64_t vertexCount = mesh.vertices.size() / 6;
        scene.drawVertexCount += vertexCount;
        scene.drawTriangleCount += vertexCount / 3;
        for (size_t corner = 0; corner < 8; ++corner) {
            const float x = (corner & 1u) ? mesh.boundsMax[0] : mesh.boundsMin[0];
            const float y = (corner & 2u) ? mesh.boundsMax[1] : mesh.boundsMin[1];
            const float z = (corner & 4u) ? mesh.boundsMax[2] : mesh.boundsMin[2];
            const auto& m = instance.transform;
            const float world[3] = {
                m[0]*x + m[4]*y + m[8]*z + m[12],
                m[1]*x + m[5]*y + m[9]*z + m[13],
                m[2]*x + m[6]*y + m[10]*z + m[14]
            };
            bool finite = true;
            for (float value : world) finite = finite && std::isfinite(value);
            if (!finite) continue;
            for (size_t axis = 0; axis < 3; ++axis) {
                scene.worldBoundsMin[axis] = std::min(scene.worldBoundsMin[axis], world[axis]);
                scene.worldBoundsMax[axis] = std::max(scene.worldBoundsMax[axis], world[axis]);
            }
            scene.hasWorldBounds = true;
        }
    }

    if (scene.meshes.empty() || scene.instances.empty()) {
        error = "level resource has no GEO mesh instances (decoded GEO meshes=" +
                std::to_string(scene.meshes.size()) + ", GAO geometry references=" +
                std::to_string(objectsWithGeometryReference) + ", references with mesh=" +
                std::to_string(referencedObjectsWithMesh) + ", references without mesh=" +
                std::to_string(scene.instancesWithoutMesh) + ", malformed referenced GAOs=" +
                std::to_string(malformedReferencedObjects) + ", rejected GAO transforms=" +
                std::to_string(rejectedObjectTransforms) + ", rejected GEO candidates=" +
                std::to_string(scene.geoRejectedCount);
        if (!scene.commonGeoRejection.empty())
            error += "; common GEO parser error: " + scene.commonGeoRejection;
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
