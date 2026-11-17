#pragma once
// Stage 8.7-8.8 — Collision + Physics stub (task Stage 7)
// DarkArshyn: no collision yet; our TMNT needs platforming (wall run, jumps)

#include "game/scene.h"
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

namespace tmnt::game {

struct AABB { Vec3 min{-1,-1,-1}, max{1,1,1}; };

struct CollisionResult {
    bool hit=false;
    Vec3 normal{0,1,0};
    float depth=0;
};

struct GroundTriangle {
    Vec3 a{}, b{}, c{};
};

class CollisionWorld {
public:
    void setGround(float y) { groundY_ = y; }
    void addStaticAABB(const AABB& b) { statics_.push_back(b); }
    void setGroundTriangles(std::vector<GroundTriangle> triangles);
    const std::vector<GroundTriangle>& groundTriangles() const { return groundTriangles_; }
    bool hasGroundTriangles() const { return !groundTriangles_.empty(); }
    bool groundHeightAt(float x, float z, float minY, float maxY, float& height) const;
    // Simple ground + AABB check
    CollisionResult check(Vec3 pos, Vec3 vel, float dt) const;
    bool isOnGround(Vec3 pos) const { return pos.y <= groundY_ + 0.05f; }
private:
    float groundY_=0.f;
    std::vector<AABB> statics_;
    std::vector<GroundTriangle> groundTriangles_;
    std::unordered_map<uint64_t, std::vector<size_t>> groundGrid_;
    std::vector<size_t> largeGroundTriangles_;
};

} // namespace tmnt::game
