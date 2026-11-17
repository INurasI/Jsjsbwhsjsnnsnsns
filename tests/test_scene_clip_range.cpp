#include "renderer/scene_clip_range.h"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>

int main() {
    using tmnt::renderer::sceneFarPlane;
    const std::array<float, 3> eye{0, 0, 0};
    if (std::fabs(sceneFarPlane({-2,-2,-2}, {2,2,2}, eye) - 1000.0f) > 1e-4f) {
        std::cerr << "small scene changed the default far plane\n";
        return 1;
    }
    const float largeSceneFar = sceneFarPlane({-10,-5,-20}, {5000,25,40}, eye);
    if (!(largeSceneFar > 5000.0f && largeSceneFar <= 50000.0f)) {
        std::cerr << "large level bounds were not included in the far plane\n";
        return 2;
    }
    const float invalid = sceneFarPlane({5,0,0}, {1,1,1}, eye, 750.0f);
    if (std::fabs(invalid - 750.0f) > 1e-4f) {
        std::cerr << "invalid bounds did not retain the safe default\n";
        return 3;
    }
    const std::array<float, 3> huge{std::numeric_limits<float>::max(), 0, 0};
    if (std::fabs(sceneFarPlane({0,0,0}, huge, eye) - 1000.0f) > 1e-4f) {
        std::cerr << "overflowing distance did not fall back safely\n";
        return 4;
    }
    std::cout << "Scene clip-range tests passed: default, large bounds, invalid and overflow fallback\n";
    return 0;
}
