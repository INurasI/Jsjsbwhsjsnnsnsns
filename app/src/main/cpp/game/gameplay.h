#pragma once
// Stage 8 — Gameplay tick integrating input+physics+character+camera+collision
// Task §7.9 combat/gameplay logic — family attacks per turtle (Leo ripple, Mikey helicopter etc.) stub

#include "input/input.h"
#include "game/physics.h"
#include "game/character.h"
#include "game/camera.h"
#include "game/scene.h"
#include "input/input.h"

namespace tmnt::game {

class Gameplay {
public:
    Gameplay(tmnt::input::InputConfig inCfg, PhysicsConfig phyCfg, CameraConfig camCfg);
    void setScene(const Scene& sc) { scene_=sc; }
    PhysicsState& playerState() { return phyState_; }
    Character& character() { return character_; }
    void setTurtle(Turtle t){ character_.loadSynthetic(t); }
    // Called each frame
    void tick(float dt, const tmnt::input::InputState& input);
    Vec3 playerPos() const { return phyState_.pos; }
    float cameraYaw() const { return cameraYaw_; }
    bool dodging() const { return dodgeTimer_ > 0.0f; }
    bool specialActive() const { return specialTimer_ > 0.0f; }
private:
    Character character_;
    PhysicsState phyState_;
    CollisionWorld collision_;
    Physics physics_;
    Camera camera_;
    Scene scene_;
    float cameraYaw_ = 0.0f;
    float dodgeTimer_ = 0.0f;
    float specialTimer_ = 0.0f;
    bool jumpWasDown_ = false;
    bool dodgeWasDown_ = false;
    bool specialWasDown_ = false;
};

} // namespace tmnt::game
