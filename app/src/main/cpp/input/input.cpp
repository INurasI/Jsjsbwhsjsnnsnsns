#include "input/input.h"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace tmnt::input {
namespace {
float axisDeadZone(float value, float deadZone) {
    const float v = std::clamp(value, -1.0f, 1.0f);
    const float magnitude = std::fabs(v);
    if (magnitude <= deadZone) return 0.0f;
    const float range = std::max(0.001f, 1.0f - deadZone);
    return std::copysign((magnitude - deadZone) / range, v);
}
float radialDeadZone(float x, float y, float deadZone, float& outX, float& outY) {
    const float length = std::sqrt(x*x + y*y);
    if (length <= deadZone || length <= 0.00001f) { outX = 0; outY = 0; return 0; }
    const float scaled = std::clamp((std::min(length, 1.0f) - deadZone) /
                                    std::max(0.001f, 1.0f - deadZone), 0.0f, 1.0f);
    outX = x / length * scaled;
    outY = y / length * scaled;
    return length;
}
}

void InputManager::reset() {
    touches_.fill(Touch{});
    gamepadButtons_.fill(false);
    gamepadMove_ = {};
    gamepadCamera_ = {};
    gamepadDpad_ = {};
    state_ = InputState{};
}

void InputManager::resetTouches() {
    touches_.fill(Touch{});
    refreshState();
}

void InputManager::setScreenSize(int width, int height) {
    if (width > 0 && height > 0) {
        heightOverWidth_ = static_cast<float>(height) / static_cast<float>(width);
    }
}

float InputManager::shorterDimensionScale() const {
    return std::min(1.0f, heightOverWidth_);
}

Vec2 InputManager::stickVector(const Touch& touch, const VirtualJoystickConfig& cfg) const {
    const float dx = touch.x - cfg.centerX;
    const float dy = (touch.y - cfg.centerY) * heightOverWidth_;
    const float distance = std::sqrt(dx*dx + dy*dy);
    const float radius = cfg.radius * shorterDimensionScale();
    const float deadZone = std::min(cfg.deadZone * shorterDimensionScale(), radius * 0.8f);
    if (distance <= deadZone || distance <= 0.00001f) return {};
    const float strength = std::clamp((std::min(distance, radius) - deadZone) /
                                      std::max(radius - deadZone, 0.001f), 0.0f, 1.0f);
    Vec2 result{dx / distance * strength, dy / distance * strength};
    if (cfg_.invertY) result.y = -result.y;
    result.x *= cfg_.touchSensitivity;
    result.y *= cfg_.touchSensitivity;
    const float magnitude = std::sqrt(result.x*result.x + result.y*result.y);
    if (magnitude > 1.0f) { result.x /= magnitude; result.y /= magnitude; }
    return result;
}

bool InputManager::insideButton(float x, float y, const TouchButtonConfig& button) const {
    const float dx = x - button.centerX;
    const float dy = (y - button.centerY) * heightOverWidth_;
    const float radius = button.radius * shorterDimensionScale();
    return dx*dx + dy*dy <= radius*radius;
}

void InputManager::onTouchDown(int pointerId, float nx, float ny) {
    if (pointerId < 0 || pointerId >= kMaxPointers) return;
    Touch& touch = touches_[static_cast<size_t>(pointerId)];
    touch = Touch{true, TouchRole::None, std::clamp(nx, 0.0f, 1.0f), std::clamp(ny, 0.0f, 1.0f)};
    if (insideButton(nx, ny, cfg_.pauseButton)) touch.role = TouchRole::Pause;
    else if (insideButton(nx, ny, cfg_.attackButton)) touch.role = TouchRole::Attack;
    else if (insideButton(nx, ny, cfg_.jumpButton)) touch.role = TouchRole::Jump;
    else if (insideButton(nx, ny, cfg_.dodgeButton)) touch.role = TouchRole::Dodge;
    else if (insideButton(nx, ny, cfg_.specialButton)) touch.role = TouchRole::Special;
    else {
        if (insideButton(nx, ny, {cfg_.leftStick.centerX, cfg_.leftStick.centerY,
                                  cfg_.leftStick.radius})) touch.role = TouchRole::Move;
        else if (insideButton(nx, ny, {cfg_.rightStick.centerX, cfg_.rightStick.centerY,
                                       cfg_.rightStick.radius})) touch.role = TouchRole::Camera;
    }
    refreshState();
}

void InputManager::onTouchMove(int pointerId, float nx, float ny) {
    if (pointerId < 0 || pointerId >= kMaxPointers) return;
    Touch& touch = touches_[static_cast<size_t>(pointerId)];
    if (!touch.down) return;
    touch.x = std::clamp(nx, 0.0f, 1.0f);
    touch.y = std::clamp(ny, 0.0f, 1.0f);
    refreshState(); // pointer keeps the role it acquired on DOWN; no accidental button swaps.
}

void InputManager::onTouchUp(int pointerId) {
    if (pointerId < 0 || pointerId >= kMaxPointers) return;
    touches_[static_cast<size_t>(pointerId)] = Touch{};
    refreshState(); // releasing one finger never clears another finger's action.
}

void InputManager::onGamepadStick(bool left, float x, float y) {
    float outX = 0, outY = 0;
    radialDeadZone(x, y, cfg_.leftStick.deadZone, outX, outY);
    if (left) gamepadMove_ = {outX, outY};
    else gamepadCamera_ = {outX, outY};
    refreshState();
}

void InputManager::onGamepadAxis(Action action, float value) {
    const float filtered = axisDeadZone(value, cfg_.leftStick.deadZone);
    if (action == Action::Move) gamepadMove_.x = filtered;
    else if (action == Action::Camera) gamepadCamera_.x = filtered;
    refreshState();
}

void InputManager::onGamepadDpad(float x, float y) {
    gamepadDpad_.x = std::clamp(x, -1.0f, 1.0f);
    gamepadDpad_.y = std::clamp(y, -1.0f, 1.0f);
    refreshState();
}

void InputManager::onGamepadButton(Action action, bool pressed) {
    const int index = static_cast<int>(action) - static_cast<int>(Action::Attack);
    if (index < 0 || index >= static_cast<int>(gamepadButtons_.size())) return;
    gamepadButtons_[static_cast<size_t>(index)] = pressed;
    refreshState();
}

void InputManager::refreshState() {
    state_.move = {std::clamp(gamepadMove_.x + gamepadDpad_.x, -1.0f, 1.0f),
                   std::clamp(gamepadMove_.y + gamepadDpad_.y, -1.0f, 1.0f)};
    const float moveLength = std::sqrt(state_.move.x*state_.move.x + state_.move.y*state_.move.y);
    if (moveLength > 1.0f) { state_.move.x /= moveLength; state_.move.y /= moveLength; }
    state_.camera = gamepadCamera_;
    state_.attack = gamepadButtons_[0];
    state_.jump = gamepadButtons_[1];
    state_.dodge = gamepadButtons_[2];
    state_.special = gamepadButtons_[3];
    state_.pause = gamepadButtons_[4];
    for (const Touch& touch : touches_) {
        if (!touch.down) continue;
        switch (touch.role) {
            case TouchRole::Move: state_.move = stickVector(touch, cfg_.leftStick); break;
            case TouchRole::Camera: state_.camera = stickVector(touch, cfg_.rightStick); break;
            case TouchRole::Attack: state_.attack = true; break;
            case TouchRole::Jump: state_.jump = true; break;
            case TouchRole::Dodge: state_.dodge = true; break;
            case TouchRole::Special: state_.special = true; break;
            case TouchRole::Pause: state_.pause = true; break;
            case TouchRole::None: break;
        }
    }
}

InputState InputManager::tick() {
    ++state_.frame;
    return state_;
}

std::string InputManager::debug() const {
    std::ostringstream out;
    out << "frame " << state_.frame << " move " << state_.move.x << ',' << state_.move.y
        << " camera " << state_.camera.x << ',' << state_.camera.y
        << " attack " << state_.attack << " jump " << state_.jump
        << " dodge " << state_.dodge << " special " << state_.special
        << " pause " << state_.pause;
    return out.str();
}

} // namespace tmnt::input
