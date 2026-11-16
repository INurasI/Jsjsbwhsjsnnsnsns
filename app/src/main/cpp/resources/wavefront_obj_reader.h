#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

// Triangle-expanded vertices in source coordinates. Each vertex is position XYZ
// followed by a generated flat normal XYZ; material/texture data is not inferred.
struct ObjMesh {
    std::vector<float> vertices;
    uint64_t sourceVertexCount = 0;
    uint64_t triangleCount = 0;
    float boundsMin[3]{};
    float boundsMax[3]{};
};

class WavefrontObjReader {
public:
    static constexpr uint64_t kMaxFileBytes = 32ull * 1024ull * 1024ull;
    static constexpr uint64_t kMaxSourceVertices = 250'000;
    static constexpr uint64_t kMaxTriangles = 300'000;

    bool parseFd(int fd, uint64_t fileBytes, ObjMesh& out, std::string& error) const;
};

} // namespace tmnt::resources
