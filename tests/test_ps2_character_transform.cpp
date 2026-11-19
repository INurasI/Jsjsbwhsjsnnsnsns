#include "game/ps2_character_transform.h"

#include <array>
#include <cassert>
#include <cmath>

namespace {
std::array<float,3> transform(const std::array<float,16>& m, float x, float y, float z) {
    return {m[0]*x + m[4]*y + m[8]*z + m[12],
            m[1]*x + m[5]*y + m[9]*z + m[13],
            m[2]*x + m[6]*y + m[10]*z + m[14]};
}
bool close(float a, float b) { return std::fabs(a-b) < 1.0e-5f; }
}

int main() {
    constexpr float sourceMinZ = -2.25f;
    const auto yaw0 = tmnt::game::ps2CharacterModelMatrix(4.0f, 3.0f, 5.0f, 0.0f, sourceMinZ);
    const auto foot = transform(yaw0, 0.0f, 0.0f, sourceMinZ);
    assert(close(foot[0], 4.0f));
    assert(close(foot[1], 3.0f));
    assert(close(foot[2], 5.0f));

    // PS2 source +Z maps to native up, while source -Y is local forward +Z.
    const auto head = transform(yaw0, 0.0f, 0.0f, sourceMinZ + 2.0f);
    const auto forward = transform(yaw0, 0.0f, -1.0f, sourceMinZ);
    assert(close(head[1], 5.0f));
    assert(close(forward[0], 4.0f));
    assert(close(forward[2], 6.0f));

    constexpr float halfPi = 1.57079632679489661923f;
    const auto yaw90 = tmnt::game::ps2CharacterModelMatrix(4.0f, 3.0f, 5.0f, halfPi, sourceMinZ);
    const auto rotatedForward = transform(yaw90, 0.0f, -1.0f, sourceMinZ);
    assert(close(rotatedForward[0], 3.0f));
    assert(close(rotatedForward[1], 3.0f));
    assert(close(rotatedForward[2], 5.0f));
}
