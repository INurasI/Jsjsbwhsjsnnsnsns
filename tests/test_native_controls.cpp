#include "input/input.h"
#include "input/edge_latch.h"
#include "game/gameplay.h"
#include <cmath>
#include <iostream>

namespace {
bool near(float a, float b, float epsilon = 0.02f) { return std::fabs(a - b) <= epsilon; }
}

int main() {
    using namespace tmnt::input;
    InputEdgeLatch edgeLatch;
    InputState edgeSample;
    edgeLatch.observe(edgeSample);
    edgeSample.attack = edgeSample.jump = edgeSample.dodge = edgeSample.special = edgeSample.pause = true;
    edgeLatch.observe(edgeSample);
    edgeSample.attack = edgeSample.jump = edgeSample.dodge = edgeSample.special = edgeSample.pause = false;
    edgeLatch.observe(edgeSample); // all buttons were released before a fixed simulation tick
    const InputState latchedPulse = edgeLatch.consumeForTick(edgeSample);
    if (!latchedPulse.attack || !latchedPulse.jump || !latchedPulse.dodge ||
        !latchedPulse.special || !latchedPulse.pause) return 20;
    const InputState afterPulse = edgeLatch.consumeForTick(edgeSample);
    if (afterPulse.attack || afterPulse.jump || afterPulse.dodge ||
        afterPulse.special || afterPulse.pause) return 21;

    InputManager input(InputConfig{});
    input.setScreenSize(400, 800); // portrait: equal physical circles despite normalized coordinates
    input.onTouchDown(11, 0.33f, 0.78f);
    InputState state = input.tick();
    if (state.move.x < 0.99f || !near(state.move.y, 0)) return 1;
    input.onTouchMove(11, 0.18f, 0.705f);
    state = input.tick();
    if (!near(state.move.y, -1.0f)) return 2;

    input.onTouchDown(1, 0.87f, 0.78f); // attack
    input.onTouchDown(2, 0.66f, 0.78f); // jump, simultaneously held
    state = input.tick();
    if (!state.attack || !state.jump) return 3;
    input.onTouchUp(1);
    state = input.tick();
    if (state.attack || !state.jump) return 4;
    input.onTouchUp(2);
    input.onTouchUp(11);
    state = input.tick();
    if (state.jump || !near(state.move.x, 0) || !near(state.move.y, 0)) return 5;

    input.onTouchDown(3, 0.90f, 0.36f); // camera
    input.onTouchDown(4, 0.72f, 0.56f); // dodge
    input.onTouchDown(5, 0.91f, 0.56f); // special
    input.onTouchDown(6, 0.94f, 0.13f); // pause
    state = input.tick();
    if (state.camera.x < 0.45f || !state.dodge || !state.special || !state.pause) return 6;
    input.resetTouches();
    state = input.tick();
    if (state.dodge || state.special || state.pause || !near(state.camera.x, 0)) return 7;

    input.onGamepadStick(true, 1, 1);
    input.onGamepadDpad(-1, 0);
    input.onGamepadStick(false, -1, 0.5f);
    input.onGamepadButton(Action::Jump, true);
    state = input.tick();
    if (!state.jump || state.move.x >= 0 || state.camera.x > -0.8f || state.camera.y < 0.3f) return 8;
    input.onGamepadButton(Action::Jump, false);
    input.onGamepadStick(true, 0.03f, 0);
    input.onGamepadDpad(0, 0);
    state = input.tick();
    if (state.jump || !near(state.move.x, 0) || !near(state.move.y, 0)) return 9;
    input.onGamepadButton(Action::Attack, true);
    input.onGamepadDpad(1, 0);
    input.reset();
    state = input.tick();
    if (state.attack || !near(state.move.x, 0)) return 10;

    // A positive stick X is screen-right; the mirrored native camera basis maps
    // this to negative world X when the camera is at yaw zero.
    tmnt::game::Gameplay moveRight(InputConfig{}, tmnt::game::PhysicsConfig{}, tmnt::game::CameraConfig{});
    InputState lateral;
    lateral.move = {1.0f, 0.0f};
    moveRight.tick(1.0f / 60.0f, lateral);
    if (moveRight.playerPos().x >= 0.0f || !near(moveRight.facingYaw(), -1.5707963f)) return 11;
    tmnt::game::PhysicsConfig fastPhysics;
    fastPhysics.moveSpeed = 8.0f;
    tmnt::game::Gameplay fastMove(InputConfig{}, fastPhysics, tmnt::game::CameraConfig{});
    lateral.move = {1.0f, 0.0f};
    fastMove.tick(1.0f / 60.0f, lateral);
    if (!(fastMove.playerPos().x < moveRight.playerPos().x * 1.9f)) return 23;
    tmnt::game::Gameplay moveLeft(InputConfig{}, tmnt::game::PhysicsConfig{}, tmnt::game::CameraConfig{});
    lateral.move.x = -1.0f;
    moveLeft.tick(1.0f / 60.0f, lateral);
    if (moveLeft.playerPos().x <= 0.0f || !near(moveLeft.facingYaw(), 1.5707963f)) return 12;

    // Verify gameplay consumes camera-relative move and rising-edge dodge/special inputs.
    tmnt::game::Gameplay gameplay(InputConfig{}, tmnt::game::PhysicsConfig{}, tmnt::game::CameraConfig{});
    InputState action;
    action.move = {0, -1};
    action.camera = {1, 0};
    action.dodge = true;
    gameplay.tick(1.0f / 60.0f, action);
    if (!gameplay.dodging() || gameplay.cameraYaw() <= 0 || gameplay.playerPos().z <= 0 ||
        gameplay.facingYaw() >= 0) return 13;
    action.dodge = false;
    action.special = true;
    gameplay.tick(1.0f / 60.0f, action);
    if (!gameplay.specialActive()) return 14;

    tmnt::game::CameraConfig cameraConfig;
    cameraConfig.followSharpness = 8.0f;
    tmnt::game::Camera smoothingCamera(cameraConfig);
    smoothingCamera.lookAt({0,2,-4}, {0,1,0});
    smoothingCamera.update(1.0f / 60.0f);
    smoothingCamera.lookAt({4,2,-4}, {1,1,0});
    smoothingCamera.update(1.0f / 60.0f);
    const float intermediateCameraX = smoothingCamera.eye().x;
    smoothingCamera.update(1.0f / 60.0f);
    if (!(intermediateCameraX > 0.0f && intermediateCameraX < 4.0f) ||
        !(smoothingCamera.eye().x > intermediateCameraX)) return 22;

    tmnt::game::PhysicsConfig customPhysics;
    customPhysics.jumpVelocity = 8.0f;
    tmnt::game::Gameplay configuredJump(InputConfig{}, customPhysics, tmnt::game::CameraConfig{});
    InputState jumpInput;
    jumpInput.jump = true;
    configuredJump.tick(1.0f / 60.0f, jumpInput);
    if (configuredJump.playerState().vel.y < 7.0f || configuredJump.playerPos().y <= 0.0f) return 19;

    tmnt::game::Gameplay pauseGame(InputConfig{}, tmnt::game::PhysicsConfig{}, tmnt::game::CameraConfig{});
    InputState pauseInput;
    pauseInput.move = {1.0f, 0.0f};
    pauseInput.pause = true;
    pauseGame.tick(1.0f / 60.0f, pauseInput);
    if (!pauseGame.paused() || !near(pauseGame.playerPos().x, 0.0f)) return 15;
    pauseInput.pause = false;
    pauseGame.tick(1.0f / 60.0f, pauseInput);
    if (!pauseGame.paused() || !near(pauseGame.playerPos().x, 0.0f)) return 16;
    pauseInput.pause = true;
    pauseGame.tick(1.0f / 60.0f, pauseInput);
    if (pauseGame.paused() || pauseGame.playerPos().x >= 0.0f) return 17;
    pauseInput.pause = false;
    pauseGame.tick(1.0f / 60.0f, pauseInput);
    pauseInput.pause = true;
    pauseGame.tick(1.0f / 60.0f, pauseInput);
    pauseGame.resetPlayer({1.0f, 2.0f, 3.0f});
    if (pauseGame.paused() || !near(pauseGame.playerPos().x, 1.0f) ||
        !near(pauseGame.playerPos().y, 2.0f) || !near(pauseGame.playerPos().z, 3.0f)) return 18;

    std::cout << "Native controls tests passed: aspect ratio, multitouch, gamepad, camera-relative movement, actions and pause\n";
    return 0;
}
