#pragma once

#include <array>
#include <cmath>
#include <cstddef>

namespace tmnt::renderer {

// Conservative homogeneous clip-space test for a transformed local AABB. The
// eight corners are sufficient to reject only when every corner is outside a
// common clip plane; uncertain/non-finite input remains visible (no false cull).
inline bool aabbOutsideClip(const std::array<float, 3>& boundsMin,
                            const std::array<float, 3>& boundsMax,
                            const float* mvp) {
    if (!mvp) return false;
    for (std::size_t axis = 0; axis < 3; ++axis) {
        if (!std::isfinite(boundsMin[axis]) || !std::isfinite(boundsMax[axis]) ||
            boundsMin[axis] > boundsMax[axis]) return false;
    }
    for (std::size_t i = 0; i < 16; ++i) if (!std::isfinite(mvp[i])) return false;

    std::array<bool, 6> allOutside{true, true, true, true, true, true};
    for (std::size_t corner = 0; corner < 8; ++corner) {
        const float x = (corner & 1u) ? boundsMax[0] : boundsMin[0];
        const float y = (corner & 2u) ? boundsMax[1] : boundsMin[1];
        const float z = (corner & 4u) ? boundsMax[2] : boundsMin[2];
        const float clip[4] = {
            mvp[0]*x + mvp[4]*y + mvp[8]*z + mvp[12],
            mvp[1]*x + mvp[5]*y + mvp[9]*z + mvp[13],
            mvp[2]*x + mvp[6]*y + mvp[10]*z + mvp[14],
            mvp[3]*x + mvp[7]*y + mvp[11]*z + mvp[15]
        };
        for (float value : clip) if (!std::isfinite(value)) return false;
        allOutside[0] = allOutside[0] && clip[0] < -clip[3];
        allOutside[1] = allOutside[1] && clip[0] >  clip[3];
        allOutside[2] = allOutside[2] && clip[1] < -clip[3];
        allOutside[3] = allOutside[3] && clip[1] >  clip[3];
        allOutside[4] = allOutside[4] && clip[2] < -clip[3];
        allOutside[5] = allOutside[5] && clip[2] >  clip[3];
    }
    for (bool outside : allOutside) if (outside) return true;
    return false;
}

} // namespace tmnt::renderer
