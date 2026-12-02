#include "game/physics.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace tmnt::game {

float Physics::moveSpeed() const {
    return std::isfinite(cfg_.moveSpeed) && cfg_.moveSpeed > 0.0f ? cfg_.moveSpeed : 4.0f;
}

bool Physics::tryJump(PhysicsState& state) const {
    if (!state.onGround || !std::isfinite(cfg_.jumpVelocity) || cfg_.jumpVelocity <= 0.0f)
        return false;
    state.vel.y = cfg_.jumpVelocity;
    state.onGround = false;
    return true;
}

void Physics::tick(float dt, PhysicsState& s){
    // gravity
    if(!s.onGround) s.vel.y += cfg_.gravity * dt;
    // integrate
    Vec3 next = s.pos;
    next.x += s.vel.x * dt;
    next.y += s.vel.y * dt;
    next.z += s.vel.z * dt;

    if(world_){
        bool landedOnMesh = false;
        if (s.vel.y <= 0.0f) {
            float floorHeight = 0.0f;
            constexpr float kStepHeight = 0.35f;
            const bool wasGrounded = s.onGround;
            const float maxY = std::max(s.pos.y, next.y) + (wasGrounded ? kStepHeight : 0.12f);
            if (world_->groundHeightAt(next.x, next.z,
                                      std::numeric_limits<float>::lowest(), maxY, floorHeight)) {
                const bool steppedAlongSurface = wasGrounded &&
                    std::fabs(s.vel.y) <= 0.1f && std::fabs(floorHeight - s.pos.y) <= kStepHeight;
                const bool landedDuringFall = next.y <= floorHeight + 0.06f &&
                                              s.pos.y >= floorHeight - 0.20f;
                if (steppedAlongSurface || landedDuringFall) {
                    next.y = floorHeight;
                    s.vel.y = 0.0f;
                    s.onGround = true;
                    landedOnMesh = true;
                }
            }
        }
        if (!landedOnMesh) {
            auto col = world_->check(s.pos, s.vel, dt);
            if(col.hit){
                if(s.vel.y < 0){
                    next.y = 0;
                    s.vel.y = 0;
                    s.onGround = true;
                }
            } else {
                // The original zero-height floor remains a safe fallback when
                // no decoded walkable scene triangle exists under the player.
                if(!world_->hasGroundTriangles() && world_->isOnGround(next)){
                    if(next.y < 0.05f) next.y = 0;
                    s.onGround = true;
                    if(s.vel.y <0) s.vel.y=0;
                } else {
                    s.onGround = false;
                }
            }
        }
    }
    // ground clamp fallback
    if(next.y < 0 && (!world_ || !world_->hasGroundTriangles())) {
        next.y=0;
        s.vel.y=0;
        s.onGround=true;
    }
    s.pos = next;
}

} // namespace tmnt::game
