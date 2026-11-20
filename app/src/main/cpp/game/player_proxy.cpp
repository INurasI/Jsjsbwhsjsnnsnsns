#include "game/player_proxy.h"

#include <algorithm>
#include <cmath>

namespace tmnt::game {
namespace {

struct Tri { float p[3][3]; };

void faceNormal(const Tri& t, float out[3]) {
    const float u[3] = {t.p[1][0] - t.p[0][0], t.p[1][1] - t.p[0][1], t.p[1][2] - t.p[0][2]};
    const float v[3] = {t.p[2][0] - t.p[0][0], t.p[2][1] - t.p[0][1], t.p[2][2] - t.p[0][2]};
    out[0] = u[1] * v[2] - u[2] * v[1];
    out[1] = u[2] * v[0] - u[0] * v[2];
    out[2] = u[0] * v[1] - u[1] * v[0];
}

} // namespace

resources::ObjMesh buildPlayerProxyMesh(const PlayerProxyConfig& cfg) {
    resources::ObjMesh mesh;
    const float hx = std::isfinite(cfg.width) ? std::max(cfg.width, 0.0f) * 0.5f : 0.3f;
    const float hy = std::isfinite(cfg.height) ? std::max(cfg.height, 0.0f) : 0.0f;
    const float hz = std::isfinite(cfg.depth) ? std::max(cfg.depth, 0.0f) * 0.5f : 0.2f;
    const float y0 = std::isfinite(cfg.footOffset) ? cfg.footOffset : 0.0f;
    const float y1 = y0 + hy;

    const float c[8][3] = {
        {-hx, y0, -hz}, {hx, y0, -hz}, {hx, y1, -hz}, {-hx, y1, -hz},
        {-hx, y0, hz}, {hx, y0, hz}, {hx, y1, hz}, {-hx, y1, hz},
    };
    // Quads in either order; the winding is fixed per face below rather than trusted here, because the
    // renderer has GL_CULL_FACE enabled and a back-facing side would make the proxy visibly hollow.
    const int quads[6][4] = {
        {0, 1, 2, 3}, // -z
        {5, 4, 7, 6}, // +z
        {4, 5, 1, 0}, // -y
        {3, 2, 6, 7}, // +y
        {4, 0, 3, 7}, // -x
        {1, 5, 6, 2}, // +x
    };
    const float centre[3] = {0.0f, (y0 + y1) * 0.5f, 0.0f};

    const int triangles[2][3] = {{0, 1, 2}, {0, 2, 3}};
    for (const auto& quad : quads) {
        for (const auto& tri : triangles) {
            Tri t;
            for (int i = 0; i < 3; ++i)
                for (int axis = 0; axis < 3; ++axis)
                    t.p[i][axis] = c[quad[tri[i]]][axis];
            float normal[3];
            faceNormal(t, normal);
            float centroid[3] = {0.0f, 0.0f, 0.0f};
            for (int i = 0; i < 3; ++i)
                for (int axis = 0; axis < 3; ++axis)
                    centroid[axis] += t.p[i][axis] / 3.0f;
            // outward = away from the centre of a convex box; flip if this triangle faces inward
            const float inward = normal[0] * (centroid[0] - centre[0]) +
                                 normal[1] * (centroid[1] - centre[1]) +
                                 normal[2] * (centroid[2] - centre[2]);
            if (inward < 0.0f) std::swap(t.p[1][0], t.p[2][0]), std::swap(t.p[1][1], t.p[2][1]),
                std::swap(t.p[1][2], t.p[2][2]);
            faceNormal(t, normal);
            const float scale = std::sqrt(normal[0] * normal[0] + normal[1] * normal[1] +
                                           normal[2] * normal[2]);
            const float unit[3] = {scale > 0.0f ? normal[0] / scale : 0.0f,
                                   scale > 0.0f ? normal[1] / scale : 0.0f,
                                   scale > 0.0f ? normal[2] / scale : 0.0f};
            // position XYZ then flat normal XYZ, exactly the stream layout the decoded levels use, so the
            // renderer needs no special case for the placeholder
            for (int i = 0; i < 3; ++i) {
                mesh.vertices.insert(mesh.vertices.end(),
                                     {t.p[i][0], t.p[i][1], t.p[i][2], unit[0], unit[1], unit[2]});
            }
        }
    }

    mesh.boundsMin[0] = -hx; mesh.boundsMax[0] = hx;
    mesh.boundsMin[1] = y0;  mesh.boundsMax[1] = y1;
    mesh.boundsMin[2] = -hz; mesh.boundsMax[2] = hz;
    mesh.sourceVertexCount = mesh.vertices.size() / 6;
    return mesh;
}

} // namespace tmnt::game
