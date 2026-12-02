#include "game/camera.h"

#include <algorithm>
#include <cmath>

namespace tmnt::game {
namespace {
float lerp(float current, float desired, float alpha) {
    return current + (desired - current) * alpha;
}

Vec3 lerp(Vec3 current, Vec3 desired, float alpha) {
    return {lerp(current.x, desired.x, alpha),
            lerp(current.y, desired.y, alpha),
            lerp(current.z, desired.z, alpha)};
}

bool finite(Vec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}
}

void Camera::lookAt(Vec3 eye, Vec3 target, Vec3 up) {
    if (!finite(eye) || !finite(target) || !finite(up)) return;
    desiredEye_ = eye;
    desiredTarget_ = target;
    up_ = up;
    if (!hasDesiredPose_) {
        eye_ = desiredEye_;
        target_ = desiredTarget_;
        hasDesiredPose_ = true;
    }
}

void Camera::reset() {
    hasDesiredPose_ = false;
}

void Camera::update(float dt) {
    if (!hasDesiredPose_ || !std::isfinite(dt) || dt <= 0.0f) return;
    const float sharpness = std::isfinite(cfg_.followSharpness)
        ? std::clamp(cfg_.followSharpness, 0.0f, 60.0f) : 12.0f;
    const float alpha = 1.0f - std::exp(-sharpness * std::min(dt, 0.1f));
    eye_ = lerp(eye_, desiredEye_, alpha);
    target_ = lerp(target_, desiredTarget_, alpha);
}

} // namespace tmnt::game
