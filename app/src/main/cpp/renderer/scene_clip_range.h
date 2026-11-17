#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace tmnt::renderer {

// Derive a conservative far clip plane from the transformed scene AABB. The
// default remains appropriate for character-only previews; large source-world
// extents no longer get silently clipped at an arbitrary 1000-unit distance.
inline float sceneFarPlane(const std::array<float, 3>& boundsMin,
                           const std::array<float, 3>& boundsMax,
                           const std::array<float, 3>& eye,
                           float defaultFar = 1000.0f,
                           float maximumFar = 50000.0f) {
    if (!std::isfinite(defaultFar) || defaultFar <= 0.0f ||
        !std::isfinite(maximumFar) || maximumFar < defaultFar) return 1000.0f;
    for (std::size_t axis = 0; axis < 3; ++axis) {
        if (!std::isfinite(boundsMin[axis]) || !std::isfinite(boundsMax[axis]) ||
            !std::isfinite(eye[axis]) || boundsMin[axis] > boundsMax[axis])
            return defaultFar;
    }
    float farPlane = defaultFar;
    for (std::size_t corner = 0; corner < 8; ++corner) {
        float distanceSquared = 0.0f;
        for (std::size_t axis = 0; axis < 3; ++axis) {
            const float point = (corner & (1u << axis)) ? boundsMax[axis] : boundsMin[axis];
            const float delta = point - eye[axis];
            distanceSquared += delta * delta;
        }
        if (!std::isfinite(distanceSquared)) return defaultFar;
        const float distance = std::sqrt(distanceSquared);
        farPlane = std::max(farPlane, distance * 1.05f + 10.0f);
    }
    return std::clamp(farPlane, defaultFar, maximumFar);
}

} // namespace tmnt::renderer
