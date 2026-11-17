#pragma once

#include "resources/ps2_jade_scene_reader.h"

#include <array>
#include <cstdint>
#include <string>

namespace tmnt::resources {

struct Ps2IsoSceneLoadReport {
    uint32_t resourceIndex = 0;
    size_t storedResourceBytes = 0;
    size_t decodedResourceBytes = 0;
    size_t geoCandidates = 0;
    size_t geoDecoded = 0;
    size_t geoRejected = 0;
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
    size_t gameObjects = 0;
    size_t sceneInstances = 0;
    size_t instancesWithoutMesh = 0;
    size_t referencedGeometryKeys = 0;
    size_t externalGeometryKeysFound = 0;
    size_t unresolvedGeometryKeys = 0;
    std::string commonExternalGeoRejection;
    size_t externalGeometryRefsResolved = 0;
    size_t externalResourcesScanned = 0;
    bool hasStartPoint = false;
};

// Opens one original TURTLES.BF resource from a seekable SAF fd, decodes its
// original type-1 GEO meshes and version-13 GAO placements, and never copies
// the disc image itself.
class Ps2IsoSceneLoader {
public:
    static constexpr uint32_t kMaxStoredResourceBytes = 16u * 1024u * 1024u;
    static constexpr size_t kMaxDecodedResourceBytes = 64u * 1024u * 1024u;

    bool load(int isoFd, uint64_t isoBytes, uint32_t resourceIndex,
              Ps2JadeScene& scene, Ps2IsoSceneLoadReport& report,
              std::string& error) const;
};

} // namespace tmnt::resources
