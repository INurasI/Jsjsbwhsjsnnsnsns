#include "game/pc_scene_collision.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <utility>

namespace tmnt::game {
namespace {

// Same limit the PS2 path uses: a face this far from horizontal is a wall or a slope the provisional
// ground model cannot stand on, and accepting it would let the player walk up a facade.
constexpr float kWalkableNormalUpRatio = 0.35f;
// Shared with CollisionWorld's ground grid so the cell used to pick a spawn is a cell the queries use.
constexpr float kCellSize = 4.0f;
constexpr float kHeightBucket = 0.5f;
// A floor is usually several large quads and a pile of unrelated slivers; 15% apart means the geometry
// did not decide between the two axis policies, only suggested one.
constexpr float kAmbiguityRatio = 1.15f;

uint64_t cellKey(int32_t x, int32_t z) {
    return (uint64_t(static_cast<uint32_t>(x)) << 32) | static_cast<uint32_t>(z);
}

Vec3 toNative(PcUpAxis axis, float x, float y, float z) {
    return axis == PcUpAxis::SourceZUpToYUp ? Vec3{x, z, -y} : Vec3{x, y, z};
}

bool finite(const Vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

struct Extent {
    float mn[3] = {std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                   std::numeric_limits<float>::max()};
    float mx[3] = {std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
                   std::numeric_limits<float>::lowest()};
    size_t count = 0;

    void add(const Vec3& p) {
        mn[0] = std::min(mn[0], p.x); mx[0] = std::max(mx[0], p.x);
        mn[1] = std::min(mn[1], p.y); mx[1] = std::max(mx[1], p.y);
        mn[2] = std::min(mn[2], p.z); mx[2] = std::max(mx[2], p.z);
        ++count;
    }
    bool valid() const { return count >= 8; }
};

} // namespace

namespace {

} // namespace

void pcUpAxisModelMatrix(PcUpAxis axis, float out[16]) {
    // Column-major, no translation: columns are the images of the source basis vectors, so
    // out maps (x, y, z) to (x, z, -y) for a Z-up source and to itself for a Y-up source. Kept next to
    // toNative() on purpose — the two must agree, and the test asserts it.
    if (axis == PcUpAxis::SourceZUpToYUp) {
        const float m[16] = {1, 0, 0, 0,  0, 0, -1, 0,  0, 1, 0, 0,  0, 0, 0, 1};
        std::copy(std::begin(m), std::end(m), out);
    } else {
        const float m[16] = {1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1};
        std::copy(std::begin(m), std::end(m), out);
    }
}

const char* pcUpAxisName(PcUpAxis axis) {
    return axis == PcUpAxis::SourceZUpToYUp ? "source Z-up -> native Y-up" : "source Y (passed through)";
}

PcUpAxisAssessment assessPcUpAxis(const resources::ObjMesh& mesh) {
    PcUpAxisAssessment out;
    float totalArea = 0.0f;
    float facing[2] = {0.0f, 0.0f};
    size_t faces = 0;
    for (size_t at = 0; at + 18 <= mesh.vertices.size(); at += 18) {
        const Vec3 a{mesh.vertices[at], mesh.vertices[at + 1], mesh.vertices[at + 2]};
        const Vec3 b{mesh.vertices[at + 6], mesh.vertices[at + 7], mesh.vertices[at + 8]};
        const Vec3 c{mesh.vertices[at + 12], mesh.vertices[at + 13], mesh.vertices[at + 14]};
        if (!finite(a) || !finite(b) || !finite(c)) continue;
        const Vec3 u{b.x - a.x, b.y - a.y, b.z - a.z};
        const Vec3 v{c.x - a.x, c.y - a.y, c.z - a.z};
        const Vec3 n{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
        const float areaScale = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
        if (!std::isfinite(areaScale) || areaScale < 1e-8f) continue;
        totalArea += areaScale;   // twice the area, uniformly: only ratios are used
        ++faces;
        for (size_t axis = 0; axis < 2; ++axis) {
            const float up = axis == 0 ? std::fabs(n.y) : std::fabs(n.z);
            if (up / areaScale >= kWalkableNormalUpRatio) facing[axis] += areaScale;
        }
    }
    if (faces == 0 || totalArea <= 0.0f) return out;
    out.usable = true;
    out.upwardAreaFraction[0] = facing[0] / totalArea;
    out.upwardAreaFraction[1] = facing[1] / totalArea;
    const float best = std::max(out.upwardAreaFraction[0], out.upwardAreaFraction[1]);
    const float worst = std::min(out.upwardAreaFraction[0], out.upwardAreaFraction[1]);
    out.chosen = out.upwardAreaFraction[1] > out.upwardAreaFraction[0] ? PcUpAxis::SourceZUpToYUp
                                                                        : PcUpAxis::NativeYUp;
    out.ambiguous = worst * kAmbiguityRatio > best;
    return out;
}

PcGroundBuildResult buildPcSceneGround(const resources::ObjMesh& mesh, PcUpAxis axis,
                                       size_t maxTriangles, float spawnClearance) {
    PcGroundBuildResult result;
    result.upAxis = axis;
    pcUpAxisModelMatrix(axis, result.modelMatrix);

    if (std::isfinite(mesh.boundsMin[0]) && std::isfinite(mesh.boundsMax[0])) {
        Extent box;
        for (size_t corner = 0; corner < 8; ++corner)
            box.add(toNative(axis,
                             (corner & 1) ? mesh.boundsMax[0] : mesh.boundsMin[0],
                             (corner & 2) ? mesh.boundsMax[1] : mesh.boundsMin[1],
                             (corner & 4) ? mesh.boundsMax[2] : mesh.boundsMin[2]));
        if (box.valid()) {
            std::copy(std::begin(box.mn), std::end(box.mn), std::begin(result.boundsMin));
            std::copy(std::begin(box.mx), std::end(box.mx), std::begin(result.boundsMax));
            result.hasBounds = true;
        }
    }

    struct Cell {
        float area = 0.0f;
        std::vector<std::pair<float, float>> heights; // (height at cell centre, triangle area)
    };
    std::unordered_map<uint64_t, Cell> cells;
    const size_t floatsPerTriangle = 18;

    for (size_t at = 0; at + floatsPerTriangle <= mesh.vertices.size(); at += floatsPerTriangle) {
        // the budget is checked before the face is counted, so accepted + skipped == considered even when
        // the level was cut short: a reader of the on-screen report can add the numbers up
        if (result.groundTriangles.size() >= maxTriangles) {
            result.truncated = true;
            break;
        }
        ++result.trianglesConsidered;
        const auto corner = [&](size_t index) {
            const size_t base = at + index * 6;
            return toNative(axis, mesh.vertices[base], mesh.vertices[base + 1], mesh.vertices[base + 2]);
        };
        const Vec3 a = corner(0), b = corner(1), c = corner(2);
        if (!finite(a) || !finite(b) || !finite(c)) {
            ++result.skippedNonFinite;
            continue;
        }
        const Vec3 u{b.x - a.x, b.y - a.y, b.z - a.z};
        const Vec3 v{c.x - a.x, c.y - a.y, c.z - a.z};
        const Vec3 n{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
        const float areaScale = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
        if (!std::isfinite(areaScale) || areaScale < 1e-8f) {
            ++result.skippedNonWalkable;
            continue;
        }
        // |n·up|, deliberately not n·up: a single-winding stream whose winding order is unverified would
        // otherwise lose every floor face authored the other way round, which reads as holes in the floor.
        if (std::fabs(n.y) / areaScale < kWalkableNormalUpRatio) {
            ++result.skippedNonWalkable;
            continue;
        }
        // Winding is normalized for the accepted set even though the height query ignores it, so the
        // triangles handed to CollisionWorld stay comparable with the ones the PS2 path produces.
        result.groundTriangles.push_back(n.y >= 0.0f ? GroundTriangle{a, b, c} : GroundTriangle{a, c, b});
        const float area = 0.5f * areaScale;

        // One cell per triangle is enough for spawn selection (a face wider than a cell is a floor, and
        // the query below only needs the cell centre to be inside the triangle to score it).
        const Vec3 centre{(a.x + b.x + c.x) / 3.0f, (a.y + b.y + c.y) / 3.0f, (a.z + b.z + c.z) / 3.0f};
        const int32_t cx = static_cast<int32_t>(std::floor(centre.x / kCellSize));
        const int32_t cz = static_cast<int32_t>(std::floor(centre.z / kCellSize));
        Cell& cell = cells[cellKey(cx, cz)];
        cell.area += area;
        if (cell.heights.size() < 64) {
            // height of this face's plane at the cell centre, not the face's own centroid height: a long
            // triangle crossing a cell should still say what the floor is at that point
            const float px = (cx + 0.5f) * kCellSize, pz = (cz + 0.5f) * kCellSize;
            if (std::fabs(n.y) > 1e-6f) {
                const float height = a.y - (n.x * (px - a.x) + n.z * (pz - a.z)) / n.y;
                if (std::isfinite(height)) cell.heights.emplace_back(height, area);
            }
        }
    }

    result.floorCellsConsidered = cells.size();
    Cell* best = nullptr;
    uint64_t bestKey = 0;
    float bestArea = 0.0f;
    for (auto& entry : cells) {
        if (entry.second.area > bestArea) {
            bestArea = entry.second.area;
            best = &entry.second;
            bestKey = entry.first;
        }
    }
    if (best != nullptr && !best->heights.empty()) {
        std::unordered_map<int64_t, float> buckets;
        for (const auto& sample : best->heights)
            buckets[static_cast<int64_t>(std::llround(sample.first / kHeightBucket))] += sample.second;
        auto winner = std::max_element(buckets.begin(), buckets.end(),
                                       [](const auto& lhs, const auto& rhs) { return lhs.second < rhs.second; });
        const int32_t cx = static_cast<int32_t>(int64_t(uint32_t(bestKey >> 32)));
        const int32_t cz = static_cast<int32_t>(int64_t(uint32_t(bestKey & 0xffffffffull)));
        result.spawn[0] = (cx + 0.5f) * kCellSize;
        result.spawn[2] = (cz + 0.5f) * kCellSize;
        result.spawnFloorHeight = float(winner->first) * kHeightBucket;
        result.spawn[1] = result.spawnFloorHeight + spawnClearance;
        result.hasSpawn = std::isfinite(result.spawn[0]) && std::isfinite(result.spawn[1]) &&
                          std::isfinite(result.spawn[2]);
    }
    return result;
}

} // namespace tmnt::game
