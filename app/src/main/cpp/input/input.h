#pragma once
// Native input abstraction: virtual sticks/buttons plus Android gamepads.
// Coordinates are normalized to the active game's view, not the phone screen.
#include <array>
#include <cstdint>
#include <string>

namespace tmnt::input {

struct Vec2 { float x=0, y=0; };

enum class Action : int { Move=0, Attack=1, Jump=2, Dodge=3, Special=4, Pause=5, Camera=6 };

struct InputState {
    Vec2 move;        // left stick, -1..1; screen-up is negative y
    Vec2 camera;      // right stick / camera drag
    bool attack=false, jump=false, dodge=false, special=false, pause=false;
    uint64_t frame=0;
};

struct VirtualJoystickConfig {
    float deadZone = 0.08f;
    float centerX = 0.18f, centerY = 0.78f;
    // Radius is a fraction of the shorter screen dimension.
    float radius = 0.15f;
};

struct TouchButtonConfig { float centerX, centerY, radius; };

struct InputConfig {
    VirtualJoystickConfig leftStick{0.08f, 0.18f, 0.78f, 0.15f};
    VirtualJoystickConfig rightStick{0.08f, 0.80f, 0.36f, 0.12f};
    TouchButtonConfig attackButton{0.87f, 0.78f, 0.095f};
    TouchButtonConfig jumpButton{0.66f, 0.78f, 0.095f};
    TouchButtonConfig dodgeButton{0.72f, 0.56f, 0.088f};
    TouchButtonConfig specialButton{0.91f, 0.56f, 0.088f};
    TouchButtonConfig pauseButton{0.94f, 0.13f, 0.070f};
    bool invertY=false;
    float touchSensitivity=1.0f;
};

// Pure logic; independent of Android APIs and host-testable.
class InputManager {
public:
    static constexpr int kMaxPointers = 32; // Android pointer ids are in [0, 31].
    explicit InputManager(const InputConfig& cfg): cfg_(cfg) {}
    void reset();
    void resetTouches();
    void setScreenSize(int width, int height);
    void onTouchDown(int pointerId, float nx, float ny);
    void onTouchMove(int pointerId, float nx, float ny);
    void onTouchUp(int pointerId);
    // left=true maps to movement; right=false maps to camera.
    void onGamepadStick(bool left, float x, float y);
    void onGamepadAxis(Action action, float value);
    void onGamepadDpad(float x, float y);
    void onGamepadButton(Action action, bool pressed);
    InputState tick();
    std::string debug() const;
private:
    enum class TouchRole { None, Move, Camera, Attack, Jump, Dodge, Special, Pause };
    struct Touch { bool down=false; TouchRole role=TouchRole::None; float x=0, y=0; };
    InputConfig cfg_;
    InputState state_{};
    std::array<Touch, kMaxPointers> touches_{};
    std::array<bool, 5> gamepadButtons_{}; // attack, jump, dodge, special, pause
    Vec2 gamepadMove_{}, gamepadCamera_{}, gamepadDpad_{};
    float heightOverWidth_ = 1.0f;

    float shorterDimensionScale() const;
    Vec2 stickVector(const Touch& touch, const VirtualJoystickConfig& cfg) const;
    bool insideButton(float x, float y, const TouchButtonConfig& button) const;
    void refreshState();
};

} // namespace tmnt::input
