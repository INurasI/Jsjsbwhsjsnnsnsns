#pragma once
// Stage 8 — Gameplay tick integrating input+physics+character+camera+collision
// Task §7.9 combat/gameplay logic — turtle-specific abilities remain unimplemented.

#include "input/input.h"
#include "game/physics.h"
#include "game/character.h"
#include "game/camera.h"
#include "game/scene.h"

#include <utility>
#include <vector>

namespace tmnt::game {

class Gameplay {
public:
    Gameplay(tmnt::input::InputConfig inCfg, PhysicsConfig phyCfg, CameraConfig camCfg);
    void setScene(const Scene& sc) { scene_ = sc; }
    void setGroundTriangles(std::vector<GroundTriangle> triangles) {
        collision_.setGroundTriangles(std::move(triangles));
    }
    PhysicsState& playerState() { return phyState_; }
    Character& character() { return character_; }
    void setTurtle(Turtle t) { character_.loadSynthetic(t); }
    void tick(float dt, const tmnt::input::InputState& input);
    void resetPlayer(Vec3 position = {0,0,0});
    Vec3 playerPos() const { return phyState_.pos; }
    float cameraYaw() const { return cameraYaw_; }
    float facingYaw() const { return facingYaw_; }
    Vec3 cameraEye() const { return camera_.eye(); }
    Vec3 cameraTarget() const { return camera_.target(); }
    bool dodging() const { return dodgeTimer_ > 0.0f; }
    bool specialActive() const { return specialTimer_ > 0.0f; }
    bool paused() const { return paused_; }
private:
    Character character_;
    PhysicsState phyState_;
    CollisionWorld collision_;
    Physics physics_;
    Camera camera_;
    Scene scene_;
    float cameraYaw_ = 0.0f;
    float facingYaw_ = 0.0f;
    float cameraPitch_ = 0.12f;
    float dodgeTimer_ = 0.0f;
    float specialTimer_ = 0.0f;
    bool jumpWasDown_ = false;
    bool dodgeWasDown_ = false;
    bool specialWasDown_ = false;
    bool pauseWasDown_ = false;
    bool paused_ = false;
};

} // namespace tmnt::game
