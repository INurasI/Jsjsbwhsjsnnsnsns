#include "game/ps2_scene_collision.h"

#include <cmath>

namespace tmnt::game {
namespace {

Vec3 transformToNative(const std::array<float, 16>& matrix, float x, float y, float z) {
    const float worldX = matrix[0]*x + matrix[4]*y + matrix[8]*z + matrix[12];
    const float worldY = matrix[1]*x + matrix[5]*y + matrix[9]*z + matrix[13];
    const float worldZ = matrix[2]*x + matrix[6]*y + matrix[10]*z + matrix[14];
    return {worldX, worldZ, -worldY}; // PS2 Z-up -> native Y-up
}

bool finite(const Vec3& value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

} // namespace

Ps2SceneCollisionResult buildPs2SceneGround(const resources::Ps2JadeScene& scene,
                                            size_t maxTriangles) {
    Ps2SceneCollisionResult result;
    if (maxTriangles == 0) {
        result.truncated = !scene.instances.empty();
        return result;
    }
    for (const resources::Ps2JadeSceneInstance& instance : scene.instances) {
        if (instance.meshIndex >= scene.meshes.size()) continue;
        const resources::ObjMesh& mesh = scene.meshes[instance.meshIndex].mesh;
        // emitTriangle stores one front face followed by its reversed backface:
        // six 6-float vertices per source triangle. Use only the front copy.
        const size_t sourceTriangleStride = 6 * 6;
        for (size_t offset = 0; offset + sourceTriangleStride <= mesh.vertices.size();
             offset += sourceTriangleStride) {
            if (result.groundTriangles.size() >= maxTriangles) {
                result.truncated = true;
                return result;
            }
            const auto point = [&](size_t vertex) {
                const size_t at = offset + vertex * 6;
                return transformToNative(instance.transform, mesh.vertices[at],
                                         mesh.vertices[at + 1], mesh.vertices[at + 2]);
            };
            const Vec3 a = point(0), b = point(1), c = point(2);
            if (!finite(a) || !finite(b) || !finite(c)) continue;
            const float ux = b.x - a.x, uy = b.y - a.y, uz = b.z - a.z;
            const float vx = c.x - a.x, vy = c.y - a.y, vz = c.z - a.z;
            const float nx = uy*vz - uz*vy;
            const float ny = uz*vx - ux*vz;
            const float nz = ux*vy - uy*vx;
            const float areaScale = std::sqrt(nx*nx + ny*ny + nz*nz);
            if (!std::isfinite(areaScale) || areaScale < 1e-8f || std::fabs(ny) / areaScale < 0.35f) {
                ++result.skippedNonWalkable;
                continue;
            }
            // GEO records contain both windings, but strip order is not known
            // to be consistent across resources; normalize selected floor faces.
            result.groundTriangles.push_back(ny >= 0.0f
                ? GroundTriangle{a, b, c} : GroundTriangle{a, c, b});
        }
    }
    return result;
}

} // namespace tmnt::game
