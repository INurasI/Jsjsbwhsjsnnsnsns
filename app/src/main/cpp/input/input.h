#pragma once
// Stage 8 — Android басқаруы: virtual joystick + buttons + gamepad
// Task §8: movement, attack, jump, dodge, special, pause, camera — экран өлшеміне бейімделсін
// Басқару ойын логикасынан бөлек модуль (input).

#include <cstdint>
#include <string>

namespace tmnt::input {

struct Vec2 { float x=0,y=0; };

enum class Action { Move, Attack, Jump, Dodge, Special, Pause, Camera };

struct InputState {
    Vec2 move;        // joystick -1..1
    Vec2 camera;      // right stick / touch drag
    bool attack=false, jump=false, dodge=false, special=false, pause=false;
    uint64_t frame=0;
};

struct VirtualJoystickConfig {
    float deadZone = 0.05f;  // must be < radius, else stick deadzone exceeds its radius
    float centerX = 0.12f, centerY = 0.82f; // normalized 0..1 (left-bottom)
    float radius = 0.12f; // relative to screen width
};

struct InputConfig {
    VirtualJoystickConfig leftStick;
    VirtualJoystickConfig rightStick; // camera
    bool invertY=false;
    float touchSensitivity=1.0f;
};

// Pure-logic, no Android API — testable on host
class InputManager {
public:
    explicit InputManager(const InputConfig& cfg): cfg_(cfg) {}
    void reset();
    // Called from Java via JNI with normalized touch coords
    void onTouchDown(int pointerId, float nx, float ny);
    void onTouchMove(int pointerId, float nx, float ny);
    void onTouchUp(int pointerId);
    // Gamepad sticks — left → move, right → camera. Values -1..1 raw axis.
    void onGamepadStick(bool left, float x, float y);
    // Legacy single-axis: Map Action::Move → move.x, Action::Camera → camera.x
    void onGamepadAxis(Action act, float value);
    void onGamepadButton(Action act, bool pressed);
    InputState tick(); // call per frame, increments frame
    std::string debug() const;
private:
    InputConfig cfg_;
    InputState state_{};
    struct Touch { bool down=false; float x=0,y=0; Vec2 origin; };
    Touch touches_[10]{};
    bool isInStick(const Touch& t, const VirtualJoystickConfig& jc, Vec2& outDir) const;
};

} // namespace tmnt::input
