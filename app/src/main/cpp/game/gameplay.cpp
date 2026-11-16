#include "game/gameplay.h"
#include <algorithm>
#include <cmath>

namespace tmnt::game {

Gameplay::Gameplay(tmnt::input::InputConfig inCfg, PhysicsConfig phyCfg, CameraConfig camCfg)
: character_(), collision_(), physics_(phyCfg, &collision_), camera_(camCfg) {
    (void)inCfg;
    // GameSpot: TMNT streamlined input/animation — faster, fluid
    collision_.setGround(0.f);
    phyState_.pos={0,0,0}; phyState_.vel={0,0,0}; phyState_.onGround=true;
}

void Gameplay::tick(float dt, const tmnt::input::InputState& input){
    const float safeDt = std::clamp(dt, 0.0f, 0.05f);
    cameraYaw_ += input.camera.x * 2.2f * safeDt;
    cameraYaw_ = std::remainder(cameraYaw_, 6.28318530718f);

    // One jump per press, rather than repeated auto-bunny-hops while held.
    if (input.jump && !jumpWasDown_ && phyState_.onGround) {
        phyState_.vel.y = 6.0f;
        phyState_.onGround = false;
    }
    jumpWasDown_ = input.jump;

    // A short, directional dodge starts on the rising edge; holding the button
    // does not extend the burst indefinitely.
    if (input.dodge && !dodgeWasDown_) dodgeTimer_ = 0.24f;
    dodgeWasDown_ = input.dodge;
    dodgeTimer_ = std::max(0.0f, dodgeTimer_ - safeDt);
    if (input.special && !specialWasDown_) specialTimer_ = 0.42f;
    specialWasDown_ = input.special;
    specialTimer_ = std::max(0.0f, specialTimer_ - safeDt);

    // Movement is relative to the camera's screen axes. With this renderer's
    // camera convention, screen-right points toward negative world X at yaw 0.
    const float localRight = input.move.x;
    const float localForward = -input.move.y;
    const float c = std::cos(cameraYaw_), s = std::sin(cameraYaw_);
    float worldX = -localRight * c - localForward * s;
    float worldForward = -localRight * s + localForward * c;
    const float magnitude = std::sqrt(worldX*worldX + worldForward*worldForward);
    if (magnitude > 1.0f) { worldX /= magnitude; worldForward /= magnitude; }
    const float speed = dodgeTimer_ > 0.0f ? 9.0f : 4.0f;
    phyState_.vel.x = worldX * speed;
    phyState_.vel.z = worldForward * speed;

    physics_.tick(safeDt, phyState_);
    character_.tick(safeDt);

    // Orbiting follow-camera target used by the native game camera subsystem.
    const float cameraDistance = 5.0f;
    const float cameraPitch = std::clamp(input.camera.y, -1.0f, 1.0f);
    Vec3 eye{phyState_.pos.x + std::sin(cameraYaw_) * cameraDistance,
             phyState_.pos.y + 2.0f - cameraPitch * 1.8f,
             phyState_.pos.z - std::cos(cameraYaw_) * cameraDistance};
    camera_.lookAt(eye, phyState_.pos);
    camera_.update(safeDt);
}

} // namespace tmnt::game
