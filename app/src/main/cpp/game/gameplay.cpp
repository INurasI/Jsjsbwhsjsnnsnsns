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

void Gameplay::resetPlayer(Vec3 position) {
    if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z))
        position = {0,0,0};
    phyState_.pos = position;
    phyState_.vel = {0,0,0};
    phyState_.onGround = true;
    cameraYaw_ = 0.0f;
    facingYaw_ = 0.0f;
    cameraPitch_ = 0.12f;
    camera_.reset();
    dodgeTimer_ = specialTimer_ = 0.0f;
    jumpWasDown_ = dodgeWasDown_ = specialWasDown_ = pauseWasDown_ = false;
    paused_ = false;
}

void Gameplay::tick(float dt, const tmnt::input::InputState& input){
    if (input.pause && !pauseWasDown_) paused_ = !paused_;
    pauseWasDown_ = input.pause;
    if (paused_) {
        jumpWasDown_ = input.jump;
        dodgeWasDown_ = input.dodge;
        specialWasDown_ = input.special;
        return;
    }
    const float safeDt = std::clamp(dt, 0.0f, 0.05f);
    cameraYaw_ += input.camera.x * 2.2f * safeDt;
    cameraYaw_ = std::remainder(cameraYaw_, 6.28318530718f);
    cameraPitch_ = std::clamp(cameraPitch_ - input.camera.y * 1.5f * safeDt, -0.75f, 0.85f);

    // One jump per press, rather than repeated auto-bunny-hops while held.
    if (input.jump && !jumpWasDown_) physics_.tryJump(phyState_);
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
    if (magnitude > 0.08f) facingYaw_ = std::atan2(worldX, worldForward);
    const float speed = physics_.moveSpeed() * (dodgeTimer_ > 0.0f ? 2.25f : 1.0f);
    phyState_.vel.x = worldX * speed;
    phyState_.vel.z = worldForward * speed;

    physics_.tick(safeDt, phyState_);
    character_.tick(safeDt);

    // Orbiting follow-camera target used by the native game camera subsystem.
    const float cameraDistance = 4.2f;
    const float horizontalDistance = cameraDistance * std::cos(cameraPitch_);
    const Vec3 target{phyState_.pos.x, phyState_.pos.y + 0.85f, phyState_.pos.z};
    const Vec3 eye{target.x + std::sin(cameraYaw_) * horizontalDistance,
                   target.y + std::sin(cameraPitch_) * cameraDistance,
                   target.z - std::cos(cameraYaw_) * horizontalDistance};
    camera_.lookAt(eye, target);
    camera_.update(safeDt);
}

} // namespace tmnt::game
