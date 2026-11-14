#include "game/collision.h"

namespace tmnt::game {

CollisionResult CollisionWorld::check(Vec3 pos, Vec3 vel, float dt) const {
    CollisionResult r;
    Vec3 next{pos.x+vel.x*dt, pos.y+vel.y*dt, pos.z+vel.z*dt};
    if(next.y < groundY_){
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
