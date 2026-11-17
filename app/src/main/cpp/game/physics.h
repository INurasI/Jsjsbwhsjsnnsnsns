#pragma once
#include "game/collision.h"

namespace tmnt::game {

struct PhysicsConfig {
    float gravity = -9.8f * 2.0f; // TMNT platforming needs faster fall than PoP
    float jumpVelocity = 6.0f;
    float moveSpeed = 4.0f;
};

struct PhysicsState {
    Vec3 pos{0,1,0};
    Vec3 vel{0,0,0};
    bool onGround = true;
};

class Physics {
public:
    explicit Physics(const PhysicsConfig& cfg, CollisionWorld* world): cfg_(cfg), world_(world) {}
    bool tryJump(PhysicsState& state) const;
    float moveSpeed() const;
    void tick(float dt, PhysicsState& state);
private:
    PhysicsConfig cfg_;
    CollisionWorld* world_=nullptr;
};

} // namespace tmnt::game
