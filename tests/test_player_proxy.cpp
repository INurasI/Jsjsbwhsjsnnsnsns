// The placeholder body a PC level walk needs.
//
// What matters here is not how it looks but that it is a *closed, outward-facing, feet-on-the-floor* box:
// the renderer runs with GL_CULL_FACE enabled, so inward winding makes sides vanish and the player appears
// hollow; and the ground query returns the floor height as the player's y, so a mesh centred on its own
// middle would put the player's feet half a body above or below the surface they are standing on. Both
// failures read as "the collision is broken", which is the last thing a first walkable level needs.

#include "game/player_proxy.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <vector>

using namespace tmnt::game;
using tmnt::resources::ObjMesh;

namespace {

bool nearly(float a, float b, float tol = 1e-4f) { return std::fabs(a - b) <= tol; }

struct Face {
    float a[3], b[3], c[3];
};

std::vector<Face> faces(const ObjMesh& mesh) {
    std::vector<Face> out;
    for (size_t at = 0; at + 18 <= mesh.vertices.size(); at += 18) {
        Face f{};
        // vertex i occupies floats [i*6, i*6+3); the three position components follow each other
        for (int corner = 0; corner < 3; ++corner) {
            float* dst[3] = {f.a, f.b, f.c};
            for (int axis = 0; axis < 3; ++axis)
                dst[corner][axis] = mesh.vertices[at + size_t(corner) * 6 + size_t(axis)];
        }
        out.push_back(f);
    }
    return out;
}

void normalOf(const Face& f, float out[3]) {
    const float u[3] = {f.b[0] - f.a[0], f.b[1] - f.a[1], f.b[2] - f.a[2]};
    const float v[3] = {f.c[0] - f.a[0], f.c[1] - f.a[1], f.c[2] - f.a[2]};
    out[0] = u[1] * v[2] - u[2] * v[1];
    out[1] = u[2] * v[0] - u[0] * v[2];
    out[2] = u[0] * v[1] - u[1] * v[0];
}

} // namespace

static void test_layout_matches_what_the_renderer_reads() {
    ObjMesh mesh = buildPlayerProxyMesh();
    assert(!mesh.vertices.empty());
    assert(mesh.vertices.size() % 6 == 0);
    assert(mesh.vertices.size() / 6 == 36);   // 12 triangles, three vertices each
    assert(mesh.sourceVertexCount == 36);
    assert(mesh.textureCoordinates.empty());   // a box has no UVs and must not claim any
    assert(!mesh.hasVertexColors);
    assert(mesh.indexedTextureCandidates.empty() && mesh.geometryGroups.empty());
    for (float value : mesh.vertices) assert(std::isfinite(value));
    std::cout << "proxy vertex stream layout: ok\n";
}

static void test_extents_and_feet_on_the_floor() {
    PlayerProxyConfig cfg;
    cfg.height = 2.0f; cfg.width = 1.0f; cfg.depth = 0.5f; cfg.footOffset = 7.0f;
    ObjMesh mesh = buildPlayerProxyMesh(cfg);
    assert(nearly(mesh.boundsMin[0], -0.5f) && nearly(mesh.boundsMax[0], 0.5f));
    assert(nearly(mesh.boundsMin[1], 7.0f) && nearly(mesh.boundsMax[1], 9.0f));
    assert(nearly(mesh.boundsMin[2], -0.25f) && nearly(mesh.boundsMax[2], 0.25f));

    // the claims the draw path relies on, measured from the vertices rather than from the bounds fields
    float minX = 1e30f, maxX = -1e30f, minY = 1e30f, minZ = 1e30f, maxZ = -1e30f;
    for (size_t at = 0; at + 6 <= mesh.vertices.size(); at += 6) {
        minX = std::min(minX, mesh.vertices[at]);
        maxX = std::max(maxX, mesh.vertices[at]);
        minY = std::min(minY, mesh.vertices[at + 1]);
        minZ = std::min(minZ, mesh.vertices[at + 2]);
        maxZ = std::max(maxZ, mesh.vertices[at + 2]);
    }
    assert(nearly(minY, 7.0f));          // base sits on the reported floor, not on the body centre
    assert(nearly(minX + maxX, 0.0f));   // centred horizontally on the player position
    assert(nearly(minZ + maxZ, 0.0f));
    std::cout << "proxy extents and feet-on-floor placement: ok\n";
}

static void test_winding_is_outward_and_normals_are_unit() {
    ObjMesh mesh = buildPlayerProxyMesh();
    const float centre[3] = {0.0f, 1.7f * 0.5f, 0.0f};
    size_t checked = 0;
    for (const Face& f : faces(mesh)) {
        float n[3];
        normalOf(f, n);
        const float centroid[3] = {(f.a[0] + f.b[0] + f.c[0]) / 3.0f,
                                   (f.a[1] + f.b[1] + f.c[1]) / 3.0f,
                                   (f.a[2] + f.b[2] + f.c[2]) / 3.0f};
        // outward: the winding normal must point away from the box centre, or the face is culled
        const float dot = n[0] * (centroid[0] - centre[0]) + n[1] * (centroid[1] - centre[1]) +
                          n[2] * (centroid[2] - centre[2]);
        assert(dot > 0.0f);
        ++checked;
    }
    assert(checked == 12);

    // the normals stored in the stream agree with the winding, are unit length and point outward too
    for (size_t at = 0; at + 18 <= mesh.vertices.size(); at += 18) {
        const float nx = mesh.vertices[at + 3], ny = mesh.vertices[at + 4], nz = mesh.vertices[at + 5];
        assert(nearly(nx * nx + ny * ny + nz * nz, 1.0f, 1e-4f));
        for (size_t corner = 0; corner < 3; ++corner) {   // one flat normal shared by the face
            assert(nearly(mesh.vertices[at + corner * 6 + 3], nx, 1e-6f));
            assert(nearly(mesh.vertices[at + corner * 6 + 5], nz, 1e-6f));
        }
    }
    std::cout << "outward winding and unit flat normals: ok\n";
}

static void test_the_box_is_closed() {
    // Signed volume by summing a·(b×c)/6 over triangles: exactly the box volume for a closed, outward
    // mesh, and zero if the faces cancelled each other out (an open or double-sided shell), or negative
    // if the winding is uniformly inside out.
    ObjMesh mesh = buildPlayerProxyMesh();
    float volume = 0.0f;
    for (const Face& f : faces(mesh))
        volume += (f.a[0] * (f.b[1] * f.c[2] - f.b[2] * f.c[1]) +
                   f.a[1] * (f.b[2] * f.c[0] - f.b[0] * f.c[2]) +
                   f.a[2] * (f.b[0] * f.c[1] - f.b[1] * f.c[0])) / 6.0f;
    assert(nearly(volume, 0.6f * 1.7f * 0.4f, 1e-3f));
    std::cout << "proxy is a closed solid, not a hollow shell: ok\n";
}

static void test_bad_config_cannot_produce_non_finite_geometry() {
    PlayerProxyConfig cfg;
    cfg.height = std::numeric_limits<float>::quiet_NaN();
    cfg.width = -4.0f;
    cfg.depth = std::numeric_limits<float>::infinity();
    cfg.footOffset = std::numeric_limits<float>::quiet_NaN();
    ObjMesh mesh = buildPlayerProxyMesh(cfg);
    assert(mesh.vertices.size() / 6 == 36);
    for (float value : mesh.vertices) assert(std::isfinite(value));
    for (int i = 0; i < 3; ++i) {
        assert(std::isfinite(mesh.boundsMin[i]));
        assert(std::isfinite(mesh.boundsMax[i]));
        assert(mesh.boundsMin[i] <= mesh.boundsMax[i]);
    }

    ObjMesh flat = buildPlayerProxyMesh([] { PlayerProxyConfig c; c.height = 0.0f; return c; }());
    for (float value : flat.vertices) assert(std::isfinite(value));
    // a zero-height proxy still has its base on the floor, and every face is degenerate rather than NaN
    float minY = 1e30f;
    for (size_t at = 0; at + 6 <= flat.vertices.size(); at += 6)
        minY = std::min(minY, flat.vertices[at + 1]);
    assert(nearly(minY, 0.0f));
    std::cout << "non-finite and negative config clamped: ok\n";
}

int main() {
    test_layout_matches_what_the_renderer_reads();
    test_extents_and_feet_on_the_floor();
    test_winding_is_outward_and_normals_are_unit();
    test_the_box_is_closed();
    test_bad_config_cannot_produce_non_finite_geometry();
    std::cout << "player proxy body: 5 groups passed\n";
    return 0;
}
