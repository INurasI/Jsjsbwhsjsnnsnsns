#include "game/physics.h"

namespace tmnt::game {

void Physics::applyInput(Vec3 moveDir){
    // called externally to set vel.x/z
    (void)moveDir;
}
void Physics::jump(){
    // handled in tick via flag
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
        auto col = world_->check(s.pos, s.vel, dt);
        if(col.hit){
            if(s.vel.y < 0){
                next.y = 0;
                s.vel.y = 0;
                s.onGround = true;
            }
        } else {
            // isOnGround uses 0.05 threshold — clamp to 0 when close
            if(world_->isOnGround(next)){
                if(next.y < 0.05f) next.y = 0;
                s.onGround = true;
                if(s.vel.y <0) s.vel.y=0;
            } else {
                s.onGround = false;
            }
        }
    }
    // ground clamp fallback
    if(next.y < 0){ next.y=0; s.vel.y=0; s.onGround=true; }
    s.pos = next;
}

} // namespace tmnt::game
