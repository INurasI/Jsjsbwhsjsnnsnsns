#include "game/gameplay.h"

namespace tmnt::game {

Gameplay::Gameplay(tmnt::input::InputConfig inCfg, PhysicsConfig phyCfg, CameraConfig camCfg)
: character_(), collision_(), physics_(phyCfg, &collision_), camera_(camCfg) {
    (void)inCfg;
    // GameSpot: TMNT streamlined input/animation — faster, fluid
    collision_.setGround(0.f);
    phyState_.pos={0,0,0}; phyState_.vel={0,0,0}; phyState_.onGround=true;
}

void Gameplay::tick(float dt, const tmnt::input::InputState& input){
    // input → physics
    phyState_.vel.x = input.move.x * 4.0f;
    phyState_.vel.z = -input.move.y * 4.0f; // invert
    if(input.jump && phyState_.onGround){
        phyState_.vel.y = 6.0f;
        phyState_.onGround=false;
    }
    if(input.attack){
        // Leo family attack ripple stub — no damage calc yet
    }
    physics_.tick(dt, phyState_);
    character_.tick(dt);
    // camera follow player
    Vec3 eye{phyState_.pos.x+0, phyState_.pos.y+2, phyState_.pos.z-5};
    camera_.lookAt(eye, phyState_.pos);
    camera_.update(dt);
}

} // namespace tmnt::game
