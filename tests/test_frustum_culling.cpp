#include "renderer/frustum_culling.h"

#include <array>
#include <iostream>
#include <limits>

int main() {
    using tmnt::renderer::aabbOutsideClip;
    const std::array<float, 16> identity{
        1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1
    };
    if (aabbOutsideClip({-0.5f,-0.5f,-0.5f}, {0.5f,0.5f,0.5f}, identity.data())) {
        std::cerr << "visible AABB was culled\n";
        return 1;
    }
    if (!aabbOutsideClip({2.0f,-0.5f,-0.5f}, {3.0f,0.5f,0.5f}, identity.data())) {
        std::cerr << "fully offscreen AABB was retained\n";
        return 2;
    }
    if (aabbOutsideClip({-2.0f,-0.5f,-0.5f}, {2.0f,0.5f,0.5f}, identity.data())) {
        std::cerr << "AABB crossing the viewport was incorrectly culled\n";
        return 3;
    }
    auto translated = identity;
    translated[13] = 4.0f;
    if (!aabbOutsideClip({-0.25f,-0.25f,-0.25f}, {0.25f,0.25f,0.25f}, translated.data())) {
        std::cerr << "transformed AABB was not tested in clip space\n";
        return 4;
    }
    auto invalid = identity;
    invalid[0] = std::numeric_limits<float>::quiet_NaN();
    if (aabbOutsideClip({2,2,2}, {3,3,3}, invalid.data()) ||
        aabbOutsideClip({3,0,0}, {2,1,1}, identity.data())) {
        std::cerr << "invalid bounds or matrix must fail open\n";
        return 5;
    }
    std::cout << "Frustum-culling tests passed: visible, outside, crossing, transformed and fail-open cases\n";
    return 0;
}
