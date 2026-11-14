#include "game/camera.h"
#include <cmath>

namespace tmnt::game {

void Camera::lookAt(Vec3 eye, Vec3 target, Vec3 up){
    eye_=eye; target_=target; up_=up;
}
void Camera::update(float dt){
    (void)dt;
    // placeholder: lerp toward target — future gameplay follow
}

} // namespace tmnt::game
