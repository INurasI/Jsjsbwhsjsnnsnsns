// PC level geometry -> walkable ground, and the gameplay loop standing on it.
//
// Three things are checked, because each can be true while the others are false: the triangle filter
// accepts the floor (a slope limit is easy to get backwards), the up axis is chosen from the geometry
// rather than assumed (the PC stream's up direction has not been confirmed from authored data, so a fixed
// choice would be a guess wearing a constant), and the extracted set actually holds a player up in
// Physics::tick at a height where a fallback plane could not have done it. Physics stops clamping to
// y=0 as soon as any ground triangle exists, which is what makes the last two assertions worth having:
// stand off the floor and the player falls without limit, so resting on the floor can only mean one of
// these triangles caught them.
//
// Synthetic meshes only, in the exact stream layout the readers produce: triangle-expanded, six floats per
// vertex (position XYZ then flat normal XYZ), one winding per face.

#include "game/pc_scene_collision.h"
#include "game/gameplay.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <vector>

using namespace tmnt::game;
using tmnt::resources::ObjMesh;

namespace {

void pushTriangle(std::vector<float>& out,
                  float ax, float ay, float az,
                  float bx, float by, float bz,
                  float cx, float cy, float cz) {
    const float v[3][3] = {{ax, ay, az}, {bx, by, bz}, {cx, cy, cz}};
    const float ux = bx - ax, uy = by - ay, uz = bz - az;
    const float vx = cx - ax, vy = cy - ay, vz = cz - az;
    const float n[3] = {uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx};
    for (size_t i = 0; i < 3; ++i)
        out.insert(out.end(), {v[i][0], v[i][1], v[i][2], n[0], n[1], n[2]});
}

// A 40x40 floor at native height `y`, from two quads, spanning [-20,20] in x and z.
void addFloorY(ObjMesh& mesh, float y) {
    pushTriangle(mesh.vertices, -20, y, -20,  20, y, -20,  20, y, 20);
    pushTriangle(mesh.vertices, -20, y, -20,  20, y, 20, -20, y, 20);
}

// The same slab in the source Z-up convention: flat in x/y, at height z, asymmetric in y so the axis
// reflection can be checked instead of being lost in a symmetric shape.
void addFloorZ(ObjMesh& mesh, float z) {
    pushTriangle(mesh.vertices, -20, 0, z,  20, 0, z,  20, 40, z);
    pushTriangle(mesh.vertices, -20, 0, z,  20, 40, z, -20, 40, z);
}

void addBox(ObjMesh& mesh, float half) {
    const float c[8][3] = {{-half, -half, -half}, {half, -half, -half}, {half, half, -half},
                           {-half, half, -half}, {-half, -half, half}, {half, -half, half},
                           {half, half, half}, {-half, half, half}};
    const int f[12][3] = {{0, 1, 2}, {0, 2, 3}, {4, 6, 5}, {4, 7, 6}, {0, 4, 5}, {0, 5, 1},
                          {2, 6, 7}, {2, 7, 3}, {1, 5, 6}, {1, 6, 2}, {0, 3, 7}, {0, 7, 4}};
    for (const auto& face : f)
        pushTriangle(mesh.vertices,
                     c[face[0]][0], c[face[0]][1], c[face[0]][2],
                     c[face[1]][0], c[face[1]][1], c[face[1]][2],
                     c[face[2]][0], c[face[2]][1], c[face[2]][2]);
}

// The readers fill these from the positions they emit; reproduce that so the bounds path is exercised.
void finish(ObjMesh& mesh) {
    float mn[3] = {1e30f, 1e30f, 1e30f}, mx[3] = {-1e30f, -1e30f, -1e30f};
    for (size_t at = 0; at + 6 <= mesh.vertices.size(); at += 6)
        for (int i = 0; i < 3; ++i) {
            mn[i] = std::min(mn[i], mesh.vertices[at + size_t(i)]);
            mx[i] = std::max(mx[i], mesh.vertices[at + size_t(i)]);
        }
    for (int i = 0; i < 3; ++i) {
        mesh.boundsMin[i] = mn[i];
        mesh.boundsMax[i] = mx[i];
    }
}

bool nearly(float a, float b, float tol = 1e-3f) { return std::fabs(a - b) <= tol; }

} // namespace

static void test_axis_sensitivity_of_the_filter() {
    ObjMesh yFloor;
    addFloorY(yFloor, 0.0f);
    finish(yFloor);
    auto flat = buildPcSceneGround(yFloor, PcUpAxis::NativeYUp);
    assert(flat.groundTriangles.size() == 2);
    assert(flat.skippedNonWalkable == 0);
    assert(!flat.truncated);
    assert(flat.trianglesConsidered == 2);

    // the same numbers with Z called "up" describe a vertical wall: nothing may be accepted, or the filter
    // is measuring something other than "near-horizontal in the world it was told about"
    auto wall = buildPcSceneGround(yFloor, PcUpAxis::SourceZUpToYUp);
    assert(wall.groundTriangles.empty());
    assert(wall.skippedNonWalkable == 2);

    ObjMesh zFloor;
    addFloorZ(zFloor, 0.0f);
    finish(zFloor);
    assert(buildPcSceneGround(zFloor, PcUpAxis::SourceZUpToYUp).groundTriangles.size() == 2);
    assert(buildPcSceneGround(zFloor, PcUpAxis::NativeYUp).groundTriangles.empty());
    std::cout << "axis sensitivity of the walkable filter: ok\n";
}

static void test_up_axis_is_measured_not_assumed() {
    ObjMesh yFloor;
    addFloorY(yFloor, 0.0f);
    finish(yFloor);
    auto yAssessment = assessPcUpAxis(yFloor);
    assert(yAssessment.usable);
    assert(yAssessment.chosen == PcUpAxis::NativeYUp);
    assert(!yAssessment.ambiguous);
    assert(nearly(yAssessment.upwardAreaFraction[0], 1.0f));
    assert(nearly(yAssessment.upwardAreaFraction[1], 0.0f));

    ObjMesh zFloor;
    addFloorZ(zFloor, 0.0f);
    finish(zFloor);
    auto zAssessment = assessPcUpAxis(zFloor);
    assert(zAssessment.chosen == PcUpAxis::SourceZUpToYUp);
    assert(!zAssessment.ambiguous);

    // a box has as much floor-facing area along Y as along Z: no reading is better, and saying so is the
    // point — the app must not present a coin flip as a measurement
    ObjMesh box;
    addBox(box, 10.0f);
    finish(box);
    auto boxAssessment = assessPcUpAxis(box);
    assert(boxAssessment.usable);
    assert(boxAssessment.ambiguous);
    assert(nearly(boxAssessment.upwardAreaFraction[0], 1.0f / 3.0f, 0.01f));
    assert(nearly(boxAssessment.upwardAreaFraction[1], 1.0f / 3.0f, 0.01f));

    ObjMesh empty;
    assert(!assessPcUpAxis(empty).usable);
    ObjMesh degenerate;
    pushTriangle(degenerate.vertices, 0, 0, 0, 1e-9f, 0, 0, 0, 0, 1e-9f);
    assert(!assessPcUpAxis(degenerate).usable);
    std::cout << "up axis measured from face area, ambiguity reported: ok\n";
}

static void test_reversed_winding_is_still_floor() {
    // the PC reader emits one winding per face and the order authors used is unverified, so winding must
    // not decide acceptance: skipping backwards floor faces would look like holes in the floor
    ObjMesh forwards, backwards;
    pushTriangle(forwards.vertices, -20, 3, -20,  20, 3, -20,  20, 3, 20);
    pushTriangle(backwards.vertices, -20, 3, -20,  20, 3, 20, -20, 3, 20);
    finish(forwards);
    finish(backwards);
    auto a = buildPcSceneGround(forwards, PcUpAxis::NativeYUp);
    auto b = buildPcSceneGround(backwards, PcUpAxis::NativeYUp);
    assert(a.groundTriangles.size() == 1);
    assert(b.groundTriangles.size() == 1);
    // and both are usable by the height query, which is why the accepted set is winding-normalized
    CollisionWorld world;
    world.setGroundTriangles(b.groundTriangles);
    float height = 0.0f;
    assert(world.groundHeightAt(0.0f, 0.0f, -100.0f, 100.0f, height));
    assert(nearly(height, 3.0f));
    std::cout << "reversed winding still counts as floor: ok\n";
}

static void test_rejects_steep_degenerate_and_out_of_budget() {
    ObjMesh mesh;
    pushTriangle(mesh.vertices, 0, 0, 0, 10, 0, 0, 5, 20, 5);   // ~76 degrees from horizontal: a wall
    pushTriangle(mesh.vertices, 0, 0, 0, 1e-9f, 0, 0, 0, 0, 1e-9f); // degenerate
    finish(mesh);
    auto result = buildPcSceneGround(mesh, PcUpAxis::NativeYUp);
    assert(result.groundTriangles.empty());
    assert(result.skippedNonWalkable == 2);

    ObjMesh floor;
    addFloorY(floor, 0.0f);
    addFloorY(floor, 1.0f);
    addFloorY(floor, 2.0f);
    finish(floor);
    auto capped = buildPcSceneGround(floor, PcUpAxis::NativeYUp, 2);
    assert(capped.groundTriangles.size() == 2);
    assert(capped.truncated);
    // the counts keep adding up across a truncation, which is what lets the on-screen report be read
    // rather than admired
    assert(capped.trianglesConsidered == capped.groundTriangles.size() + capped.skippedNonWalkable +
           capped.skippedNonFinite && "the budget stops the scan, not just the output");
    assert(capped.trianglesConsidered == 2);
    auto full = buildPcSceneGround(floor, PcUpAxis::NativeYUp);
    assert(full.trianglesConsidered == 6 && !full.truncated);
    assert(full.groundTriangles.size() == 6);
    std::cout << "steep, degenerate and over-budget faces rejected: ok\n";
}

static void test_non_finite_corners_are_counted_not_propagated() {
    ObjMesh mesh;
    const float nan = std::numeric_limits<float>::quiet_NaN();
    pushTriangle(mesh.vertices, 0, 0, 0, 20, 0, 0, 20, 0, 20);
    pushTriangle(mesh.vertices, nan, 0, 0, 20, 0, 0, 20, 0, 20);
    pushTriangle(mesh.vertices, 0, 0, 0, 20, nan, 0, 20, 0, 20);
    mesh.vertices.push_back(nan);   // a trailing partial triangle must not be read as a whole one
    mesh.vertices.push_back(nan);
    mesh.vertices.push_back(nan);
    auto result = buildPcSceneGround(mesh, PcUpAxis::NativeYUp);
    assert(result.groundTriangles.size() == 1);
    assert(result.skippedNonFinite == 2);
    assert(result.trianglesConsidered == 3);
    // bounds are mapped from the mesh's own box, so a NaN inside it must not turn into a NaN-driven
    // "valid" box: either the box is unusable, or it is finite
    assert(!result.hasBounds || std::isfinite(result.boundsMax[1]));
    std::cout << "non-finite corners skipped, partial triangle ignored: ok\n";
}

// One flat right triangle whose centroid is exactly (cx, cz) at height y, with legs 3a and 3b, so its
// area is 4.5ab and the cell it votes for is the cell containing (cx, cz). Placing the centroid directly
// is what lets a test say "this much floor, in this cell, at this height" without arithmetic surprises.
void addFloorPatch(ObjMesh& mesh, float cx, float cz, float y, float a, float b) {
    pushTriangle(mesh.vertices,
                 cx - a, y, cz - b,
                 cx + 2.0f * a, y, cz - b,
                 cx - a, y, cz + 2.0f * b);
}

static void test_spawn_lands_on_the_most_floored_cell() {
    // Two patches in two different cells, with a tall thin balcony parked over the weak one: "highest
    // face in the level" and "highest face in the cell" both point at the balcony, "most faces" points at
    // the tiled patch, and only area points at the real floor.
    ObjMesh strong;
    addFloorPatch(strong, 10.0f, 10.0f, 13.5f, 16.0f, 16.0f);      // area 1152, cell (2,2)
    addFloorPatch(strong, -10.0f, 10.0f, 4.0f, 1.0f, 1.0f);        // area 4.5, cell (-3,2)
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)   // 16 slivers, all inside the weak cell: the most faces, the least
            addFloorPatch(strong, -11.0f + i * 0.25f, 9.0f + j * 0.25f, 30.0f, 0.05f, 0.05f);
    finish(strong);
    auto big = buildPcSceneGround(strong, PcUpAxis::NativeYUp);
    assert(big.hasSpawn);
    assert(big.floorCellsConsidered == 2);
    assert(nearly(big.spawnFloorHeight, 13.5f, 0.51f));
    assert(nearly(big.spawn[0], 10.0f, 0.01f) && nearly(big.spawn[2], 10.0f, 0.01f));
    assert(nearly(big.spawn[1], big.spawnFloorHeight + 1.0f, 1e-4f));
    assert(big.hasBounds && nearly(big.boundsMax[1], 30.0f));

    // Same two cells, opposite areas. The answer has to follow the areas, so a rule that resolved ties by
    // whatever the container handed back first — the shape of this same map in both runs — is caught by one
    // of the two assertions failing. Iteration order is not part of the contract, so neither is an answer
    // that depends on it.
    ObjMesh weak;
    addFloorPatch(weak, 10.0f, 10.0f, 13.5f, 1.0f, 1.0f);
    addFloorPatch(weak, -10.0f, 10.0f, 4.0f, 16.0f, 16.0f);
    finish(weak);
    auto swapped = buildPcSceneGround(weak, PcUpAxis::NativeYUp);
    assert(swapped.hasSpawn);
    assert(nearly(swapped.spawnFloorHeight, 4.0f, 0.51f));
    assert(nearly(swapped.spawn[0], -10.0f, 0.01f) && nearly(swapped.spawn[2], 10.0f, 0.01f));

    // a level whose floor is one face wide in each cell still has a spawn, and an empty mesh has none
    ObjMesh single;
    addFloorPatch(single, 0.0f, 0.0f, 1.0f, 0.5f, 0.5f);
    finish(single);
    assert(buildPcSceneGround(single, PcUpAxis::NativeYUp).hasSpawn);
    ObjMesh empty;
    assert(!buildPcSceneGround(empty, PcUpAxis::NativeYUp).hasSpawn);
    std::cout << "spawn follows floor area per cell, not order, height or face count: ok\n";
}

static void test_a_player_walks_and_jumps_on_the_extracted_floor() {
    ObjMesh mesh;
    addFloorY(mesh, 13.5f);
    finish(mesh);
    auto build = buildPcSceneGround(mesh, PcUpAxis::NativeYUp);
    assert(build.groundTriangles.size() == 2 && build.hasSpawn);

    Gameplay gameplay({}, {}, {});
    gameplay.setGroundTriangles(build.groundTriangles);
    gameplay.resetPlayer({build.spawn[0], build.spawn[1], build.spawn[2]});
    tmnt::input::InputState idle{};
    for (int frame = 0; frame < 180; ++frame) gameplay.tick(1.0f / 60.0f, idle);
    const Vec3 rest = gameplay.playerPos();
    assert(nearly(rest.y, 13.5f, 0.02f));

    // walk: the engine's screen-right is -X at yaw 0, and what matters is that the floor keeps holding
    tmnt::input::InputState walking{};
    walking.move.x = 1.0f;
    for (int frame = 0; frame < 60; ++frame) gameplay.tick(1.0f / 60.0f, walking);
    const Vec3 moved = gameplay.playerPos();
    assert(moved.x < rest.x - 1.0f);
    assert(nearly(moved.y, 13.5f, 0.02f));

    // jump and come back down onto the same surface
    tmnt::input::InputState jump{};
    jump.jump = true;
    gameplay.tick(1.0f / 60.0f, jump);
    jump.jump = false;
    float peak = moved.y;
    for (int frame = 0; frame < 90; ++frame) {
        gameplay.tick(1.0f / 60.0f, jump);
        peak = std::max(peak, gameplay.playerPos().y);
    }
    assert(peak > moved.y + 0.5f && "the jump has to leave the floor");
    assert(nearly(gameplay.playerPos().y, 13.5f, 0.02f));

    // off the floor there is nothing: with ground triangles present Physics drops its y=0 fallback, so
    // unlimited falling is the proof that support came from this triangle set and not from a plane
    gameplay.resetPlayer({build.spawn[0] + 200.0f, 13.5f, build.spawn[2]});
    for (int frame = 0; frame < 120; ++frame) gameplay.tick(1.0f / 60.0f, idle);
    assert(gameplay.playerPos().y < 0.0f);
    std::cout << "player stands, walks, jumps and falls off the extracted PC floor: ok\n";
}

static void test_a_z_up_level_is_walkable_after_the_remap() {
    ObjMesh mesh;
    addFloorZ(mesh, 13.5f);   // source: x in [-20,20], y in [0,40], height in z
    finish(mesh);
    auto build = buildPcSceneGround(mesh, PcUpAxis::SourceZUpToYUp);
    assert(build.groundTriangles.size() == 2);

    Gameplay gameplay({}, {}, {});
    gameplay.setGroundTriangles(build.groundTriangles);
    gameplay.resetPlayer({build.spawn[0], build.spawn[1], build.spawn[2]});
    tmnt::input::InputState idle{};
    for (int frame = 0; frame < 180; ++frame) gameplay.tick(1.0f / 60.0f, idle);
    assert(nearly(gameplay.playerPos().y, 13.5f, 0.02f));
    // source y in [0,40] maps to native z = -source y, so the walkable patch must sit at z in [-40,0]:
    // the reflection is the part a future refactor is most likely to flip silently
    assert(build.spawn[2] <= 0.0f && build.spawn[2] >= -40.0f);
    assert(build.boundsMin[2] >= -40.5f && build.boundsMax[2] <= 0.5f);
    std::cout << "Z-up PC level walkable after the same remap as PS2: ok\n";
}

// Apply the column-major matrix to a point the way the renderer's multiply would.
std::array<float, 3> apply(const float m[16], float x, float y, float z) {
    return {m[0] * x + m[4] * y + m[8] * z + m[12],
            m[1] * x + m[5] * y + m[9] * z + m[13],
            m[2] * x + m[6] * y + m[10] * z + m[14],
    };
}

static void test_the_draw_matrix_is_the_collision_transform() {
    // The renderer draws the level with result.modelMatrix while the triangles it stands on were built by
    // toNative(). Those are two expressions of one convention, written at different times: if they ever
    // disagree, the player walks on an invisible floor offset from the visible one, which looks like a
    // broken level and would be diagnosed as such. So the matrix must reproduce toNative exactly.
    for (const PcUpAxis axis : {PcUpAxis::NativeYUp, PcUpAxis::SourceZUpToYUp}) {
        ObjMesh mesh;
        if (axis == PcUpAxis::NativeYUp) addFloorY(mesh, 2.0f); else addFloorZ(mesh, 2.0f);
        finish(mesh);
        auto build = buildPcSceneGround(mesh, axis);
        float standalone[16];
        pcUpAxisModelMatrix(axis, standalone);
        for (size_t i = 0; i < 16; ++i) assert(nearly(standalone[i], build.modelMatrix[i]));

        // the accepted triangle corners must be exactly what the matrix says the source corners are
        const float probe[5][3] = {{0, 0, 0}, {1, 2, 3}, {-20, 40, -7}, {20, -40, 13}, {0.5f, 0.25f, 2.0f}};
        for (const auto& point : probe) {
            const auto mapped = apply(build.modelMatrix, point[0], point[1], point[2]);
            const bool zUp = axis == PcUpAxis::SourceZUpToYUp;
            const Vec3 expected{point[0], zUp ? point[2] : point[1],
                                zUp ? -point[1] : point[2]};
            assert(nearly(mapped[0], expected.x) && nearly(mapped[1], expected.y) &&
                   nearly(mapped[2], expected.z));
        }
        // and the accepted triangles must be exactly the source corners under that matrix. Winding may
        // swap b and c, never a, so the first corner is compared outright rather than "either of these".
        assert(build.groundTriangles.size() == 2);
        const GroundTriangle& first = build.groundTriangles[0];
        for (size_t vertex = 0; vertex < 3; ++vertex) {
            const size_t base = vertex * 6;
            const auto mapped = apply(build.modelMatrix, mesh.vertices[base], mesh.vertices[base + 1],
                                      mesh.vertices[base + 2]);
            const Vec3* corners[3] = {&first.a, &first.b, &first.c};
            bool matched = false;
            for (const Vec3* corner : corners)
                matched = matched || (nearly(corner->x, mapped[0]) && nearly(corner->y, mapped[1]) &&
                                      nearly(corner->z, mapped[2]));
            assert(matched);
            if (vertex == 0)
                assert(nearly(first.a.x, mapped[0]) && nearly(first.a.y, mapped[1]) &&
                       nearly(first.a.z, mapped[2]));
        }
    }
    // the matrix must carry no translation: the level is placed by the mesh itself, and a hidden offset
    // here is exactly the invisible-floor bug above
    float identityCheck[16];
    pcUpAxisModelMatrix(PcUpAxis::NativeYUp, identityCheck);
    for (int i = 12; i < 15; ++i) assert(nearly(identityCheck[i], 0.0f));
    pcUpAxisModelMatrix(PcUpAxis::SourceZUpToYUp, identityCheck);
    for (int i = 12; i < 15; ++i) assert(nearly(identityCheck[i], 0.0f));
    std::cout << "renderer matrix and collision transform agree: ok\n";
}

int main() {
    test_axis_sensitivity_of_the_filter();
    test_up_axis_is_measured_not_assumed();
    test_reversed_winding_is_still_floor();
    test_rejects_steep_degenerate_and_out_of_budget();
    test_non_finite_corners_are_counted_not_propagated();
    test_spawn_lands_on_the_most_floored_cell();
    test_a_player_walks_and_jumps_on_the_extracted_floor();
    test_a_z_up_level_is_walkable_after_the_remap();
    test_the_draw_matrix_is_the_collision_transform();
    std::cout << "PC scene ground extraction: 9 groups passed\n";
    return 0;
}
