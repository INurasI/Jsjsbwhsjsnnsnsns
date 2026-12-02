#pragma once
// PC level geometry -> provisional walkable ground, so a decoded PC static-geometry preview can be
// *walked on* rather than only looked at. Mirrors game/ps2_scene_collision for the PC resource path:
// the accepted triangle set is fed to CollisionWorld::setGroundTriangles and nothing else.
//
// This is walkable-surface collision only. Walls, ceilings, ramps beyond the slope limit, scripted
// Jade collision, visibility and level logic are not inferred — a decoded level's floor is the smallest
// thing that turns "static preview" into "run around, jump, fall off the edge".

#include "game/collision.h"
#include "resources/wavefront_obj_reader.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace tmnt::game {

// Which source axis becomes the native Y (up). The PC geometry stream is emitted in source coordinates,
// and the level's up direction has not been confirmed from authored data, so the choice is an input to
// this module rather than an assumption inside it: the app measures the geometry, picks the policy that
// makes the level a slab rather than a tower, and says which one it picked.
enum class PcUpAxis : uint8_t {
    NativeYUp = 0,      // source Y is up: pass the coordinates through
    SourceZUpToYUp = 1, // source Z is up: {x, y, z}_source -> {x, z, -y}_native, as the PS2 path does
};

const char* pcUpAxisName(PcUpAxis axis);

struct PcUpAxisAssessment {
    // Share of total triangle area that faces upward along each candidate axis, 0..1. A level is mostly
    // floor and mostly *horizontal faces*, so the axis most of the area stands up against is the up
    // direction. Measured on face area rather than on the vertex bounding box on purpose: a synthetic or
    // real flat floor has a zero-height bounding box in both readings, which makes any extent-based
    // flatness ratio meaningless exactly when it is most needed, while area still separates them.
    float upwardAreaFraction[2] = {0.0f, 0.0f};
    PcUpAxis chosen = PcUpAxis::NativeYUp;
    // True when the two are within kAmbiguityRatio of each other, e.g. a box, where the geometry has not
    // chosen an up axis and a caller should present the pick as a guess.
    bool ambiguous = true;
    bool usable = false; // false when there were no finite faces to measure
};

PcUpAxisAssessment assessPcUpAxis(const resources::ObjMesh& mesh);

struct PcGroundBuildResult {
    std::vector<GroundTriangle> groundTriangles;
    size_t skippedNonWalkable = 0;  // too steep, or degenerate
    size_t skippedNonFinite = 0;    // NaN/Inf in any corner; counted separately so a bad transform shows up
    size_t trianglesConsidered = 0;  // always groundTriangles.size() + the two skip counts, truncated or not
    bool truncated = false;         // maxTriangles reached; the level is bigger than the budget
    PcUpAxis upAxis = PcUpAxis::NativeYUp;
    // Native-axis extents of the *whole* mesh, for a camera far plane that does not clip the level away.
    float boundsMin[3] = {0.0f, 0.0f, 0.0f};
    float boundsMax[3] = {0.0f, 0.0f, 0.0f};
    bool hasBounds = false;
    // Column-major 4x4 that carries source coordinates into the native Y-up world, i.e. the matrix form of
    // the same mapping the triangles above were built with. The renderer is meant to multiply this into its
    // model slot instead of reconstructing the axis convention a second time: two independent copies of a
    // coordinate convention drift, and when they do the player walks on an invisible floor offset from the
    // visible one, which looks like a broken level rather than a broken transform.
    float modelMatrix[16];
    float spawn[3] = {0.0f, 0.0f, 0.0f};
    bool hasSpawn = false;
    float spawnFloorHeight = 0.0f;
    size_t floorCellsConsidered = 0;
};

// Extract upward-facing, near-horizontal triangles from a triangle-expanded, world-placed mesh. Vertices
// are read as position XYZ + flat normal XYZ, three per face (the PC geometry reader does not duplicate
// windings), so face winding is not trusted: a face is accepted on |normal·up| and its winding is then
// normalized to match, which keeps the accepted set independent of how the level was authored.
//
// `spawn` drops the player at the centre of the cell holding the most floor area (measured in triangle
// area, not triangle count, so a cluster of slivers cannot outvote a real floor) and at the height most of
// that cell's faces agree on, lifted by `spawnClearance`. Picking "where is there the most floor" is what
// makes the player land on something: the origin is not guaranteed to be inside a level, and on a
// multi-storey level the lowest floor is not necessarily where a doorway is. A spawn with no floor cell at
// all is reported as hasSpawn=false and the caller decides what to do.
PcGroundBuildResult buildPcSceneGround(const resources::ObjMesh& mesh, PcUpAxis axis,
                                       size_t maxTriangles = 250000,
                                       float spawnClearance = 1.0f);

// The same mapping as a matrix, exposed for callers that only need the transform (e.g. re-entering the
// viewer without re-extracting collision).
void pcUpAxisModelMatrix(PcUpAxis axis, float out[16]);

} // namespace tmnt::game
