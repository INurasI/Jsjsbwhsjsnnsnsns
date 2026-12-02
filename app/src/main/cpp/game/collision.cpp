#include "game/collision.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace tmnt::game {
namespace {

constexpr float kGroundGridCellSize = 4.0f;
uint64_t groundGridKey(int32_t x, int32_t z) {
    return (uint64_t(static_cast<uint32_t>(x)) << 32) | static_cast<uint32_t>(z);
}

} // namespace

void CollisionWorld::setGroundTriangles(std::vector<GroundTriangle> triangles) {
    groundTriangles_ = std::move(triangles);
    groundGrid_.clear();
    largeGroundTriangles_.clear();
    for (size_t index = 0; index < groundTriangles_.size(); ++index) {
        const GroundTriangle& triangle = groundTriangles_[index];
        const float minX = std::min({triangle.a.x, triangle.b.x, triangle.c.x});
        const float maxX = std::max({triangle.a.x, triangle.b.x, triangle.c.x});
        const float minZ = std::min({triangle.a.z, triangle.b.z, triangle.c.z});
        const float maxZ = std::max({triangle.a.z, triangle.b.z, triangle.c.z});
        if (!std::isfinite(minX) || !std::isfinite(maxX) ||
            !std::isfinite(minZ) || !std::isfinite(maxZ)) continue;
        const double gx0d = std::floor(double(minX) / kGroundGridCellSize);
        const double gx1d = std::floor(double(maxX) / kGroundGridCellSize);
        const double gz0d = std::floor(double(minZ) / kGroundGridCellSize);
        const double gz1d = std::floor(double(maxZ) / kGroundGridCellSize);
        constexpr double kIntMin = static_cast<double>(std::numeric_limits<int32_t>::min());
        constexpr double kIntMax = static_cast<double>(std::numeric_limits<int32_t>::max());
        if (gx0d < kIntMin || gx1d > kIntMax || gz0d < kIntMin || gz1d > kIntMax) {
            largeGroundTriangles_.push_back(index);
            continue;
        }
        const int64_t gx0 = static_cast<int64_t>(gx0d), gx1 = static_cast<int64_t>(gx1d);
        const int64_t gz0 = static_cast<int64_t>(gz0d), gz1 = static_cast<int64_t>(gz1d);
        const uint64_t width = uint64_t(gx1 - gx0 + 1);
        const uint64_t depth = uint64_t(gz1 - gz0 + 1);
        if (width > 64 || depth > 64 || width * depth > 64) {
            largeGroundTriangles_.push_back(index);
            continue;
        }
        for (int64_t x = gx0; x <= gx1; ++x)
            for (int64_t z = gz0; z <= gz1; ++z)
                groundGrid_[groundGridKey(static_cast<int32_t>(x), static_cast<int32_t>(z))].push_back(index);
    }
}

bool CollisionWorld::groundHeightAt(float x, float z, float minY, float maxY,
                                   float& height) const {
    if (!std::isfinite(x) || !std::isfinite(z) || !std::isfinite(minY) ||
        !std::isfinite(maxY) || minY > maxY) return false;
    bool found = false;
    float highest = std::numeric_limits<float>::lowest();
    constexpr float kEdgeTolerance = 1e-4f;
    const auto testTriangle = [&](size_t index) {
        const GroundTriangle& triangle = groundTriangles_[index];
        const float minX = std::min({triangle.a.x, triangle.b.x, triangle.c.x});
        const float maxX = std::max({triangle.a.x, triangle.b.x, triangle.c.x});
        const float minZ = std::min({triangle.a.z, triangle.b.z, triangle.c.z});
        const float maxZ = std::max({triangle.a.z, triangle.b.z, triangle.c.z});
        if (x < minX - kEdgeTolerance || x > maxX + kEdgeTolerance ||
            z < minZ - kEdgeTolerance || z > maxZ + kEdgeTolerance) return;
        const float denominator = (triangle.b.z - triangle.c.z) *
                                  (triangle.a.x - triangle.c.x) +
                                  (triangle.c.x - triangle.b.x) *
                                  (triangle.a.z - triangle.c.z);
        if (!std::isfinite(denominator) || std::fabs(denominator) < 1e-8f) return;
        const float wa = ((triangle.b.z - triangle.c.z) * (x - triangle.c.x) +
                          (triangle.c.x - triangle.b.x) * (z - triangle.c.z)) / denominator;
        const float wb = ((triangle.c.z - triangle.a.z) * (x - triangle.c.x) +
                          (triangle.a.x - triangle.c.x) * (z - triangle.c.z)) / denominator;
        const float wc = 1.0f - wa - wb;
        if (wa < -kEdgeTolerance || wb < -kEdgeTolerance || wc < -kEdgeTolerance) return;
        const float candidate = wa * triangle.a.y + wb * triangle.b.y + wc * triangle.c.y;
        if (!std::isfinite(candidate) || candidate < minY || candidate > maxY) return;
        if (!found || candidate > highest) {
            found = true;
            highest = candidate;
        }
    };
    const double gx = std::floor(double(x) / kGroundGridCellSize);
    const double gz = std::floor(double(z) / kGroundGridCellSize);
    constexpr double kIntMin = static_cast<double>(std::numeric_limits<int32_t>::min());
    constexpr double kIntMax = static_cast<double>(std::numeric_limits<int32_t>::max());
    if (gx >= kIntMin && gx <= kIntMax && gz >= kIntMin && gz <= kIntMax) {
        const auto cell = groundGrid_.find(groundGridKey(static_cast<int32_t>(gx),
                                                         static_cast<int32_t>(gz)));
        if (cell != groundGrid_.end())
            for (size_t index : cell->second) testTriangle(index);
    }
    for (size_t index : largeGroundTriangles_) testTriangle(index);
    if (found) height = highest;
    return found;
}

CollisionResult CollisionWorld::check(Vec3 pos, Vec3 vel, float dt) const {
    CollisionResult r;
    Vec3 next{pos.x+vel.x*dt, pos.y+vel.y*dt, pos.z+vel.z*dt};
    if(groundTriangles_.empty() && next.y < groundY_){
        r.hit=true; r.normal={0,1,0}; r.depth=groundY_-next.y;
    }
    // Static AABBs (simple)
    for(auto &b: statics_){
        if(next.x>=b.min.x && next.x<=b.max.x &&
           next.z>=b.min.z && next.z<=b.max.z &&
           next.y>=b.min.y && next.y<=b.max.y){
            r.hit=true; r.normal={0,1,0};
            break;
        }
    }
    return r;
}

} // namespace tmnt::game
