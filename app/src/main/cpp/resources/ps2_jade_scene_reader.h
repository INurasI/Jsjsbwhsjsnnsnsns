#pragma once

#include "resources/ps2_resource_decoder.h"
#include "resources/wavefront_obj_reader.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

struct Ps2JadeSceneInstance {
    std::string name;
    uint32_t objectKey = 0;
    uint32_t geometryKey = 0;
    uint32_t materialKey = 0;
    // Jade column-basis + translation matrix, column-major, in PS2 Z-up axes.
    std::array<float, 16> transform{};
    size_t meshIndex = 0;
};

struct Ps2JadeSceneMesh {
    uint32_t geometryKey = 0;
    ObjMesh mesh;
};

struct Ps2JadeScene {
    std::vector<Ps2JadeSceneMesh> meshes;
    std::vector<Ps2JadeSceneInstance> instances;
    bool hasStartPoint = false;
    std::array<float, 3> startPoint{};
    size_t gameObjectCount = 0;
    size_t geoCandidateCount = 0;
    size_t geoDecodedCount = 0;
    size_t geoRejectedCount = 0;
    std::string commonGeoRejection;
    size_t hierarchyFlags = 0;
    size_t hierarchyLocalsResolved = 0;
    size_t hierarchyParentsResolved = 0;
    size_t hierarchyCycles = 0;
    uint64_t drawVertexCount = 0;
    uint64_t drawTriangleCount = 0;
    bool hasWorldBounds = false;
    std::array<float, 3> worldBoundsMin{};
    std::array<float, 3> worldBoundsMax{};
    size_t instancesWithoutMesh = 0;
};

// Strict reader for version-13 Jade/POP FileEntry scenes used by the PS2 title.
// It keeps original GEO meshes and GAO placements; it does not emulate AI,
// collision scripts, materials, or rendering code from the PS2 runtime.
class Ps2JadeSceneReader {
public:
    static constexpr size_t kMaxSceneMeshes = 2048;
    static constexpr size_t kMaxGeoCandidates = 10000;
    static constexpr size_t kMaxSceneInstances = 2048;
    static constexpr size_t kMaxSceneVertices = 1'000'000;

    bool decodeResource(const uint8_t* decodedEntries, size_t decodedBytes,
                        Ps2JadeScene& scene, std::string& error,
                        std::vector<Ps2JadeSceneMesh>* externalMeshes = nullptr) const;

    // Parses the bounded version-13 Montreal binary OBJ_GameObject prefix and
    // its length-dependent Jade_Matrix. Returns false for unknown versions,
    // malformed names, matrices or ranges.
    bool readGameObjectTransform(const uint8_t* payload, size_t payloadBytes,
                                 std::array<float, 16>& transform,
                                 std::string& error) const;
};

} // namespace tmnt::resources
