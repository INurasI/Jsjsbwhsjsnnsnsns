#pragma once
// Stage 7.6 — Camera (task §6 camera system, DarkArshyn Camera02)
// DarkArshyn: 9-sec Camera02 baked 60Hz poses toward balcony, FOV 59.37908 deg
// TMNT: cinematic camera, need FOV + follow

#include "game/scene.h"

namespace tmnt::game {

struct CameraConfig {
    float fovDeg = 59.37908f; // DarkArshyn provisional
    float nearPlane = 0.1f;
    float farPlane = 1000.f;
    float aspect = 16.f/9.f;
    float followSharpness = 12.0f;
};

class Camera {
public:
    explicit Camera(const CameraConfig& cfg): cfg_(cfg) {}
    void lookAt(Vec3 eye, Vec3 target, Vec3 up={0,1,0});
    void reset();
    void setFov(float fov) { cfg_.fovDeg=fov; }
    void update(float dt);
    Vec3 eye() const { return eye_; }
    Vec3 target() const { return target_; }
    float fov() const { return cfg_.fovDeg; }
private:
    CameraConfig cfg_;
    Vec3 eye_{0,2,-5}, target_{0,0,0}, up_{0,1,0};
    Vec3 desiredEye_{0,2,-5}, desiredTarget_{0,0,0};
    bool hasDesiredPose_ = false;
};

} // namespace tmnt::game
