#pragma once

#include <cmath>

namespace tmnt::renderer {

inline float linearDeterminant(const float model[16]) {
    const float ax = model[0], ay = model[1], az = model[2];
    const float bx = model[4], by = model[5], bz = model[6];
    const float cx = model[8], cy = model[9], cz = model[10];
    return ax * (by * cz - bz * cy) + ay * (bz * cx - bx * cz) +
           az * (bx * cy - by * cx);
}

inline bool reversesWinding(const float model[16]) {
    return linearDeterminant(model) < 0.0f;
}

// Build the column-major inverse-transpose 3x3 used to transform normals by a
// column-major 4x4 model matrix. A singular transform falls back to identity so
// a bad normal basis cannot inject NaNs into an otherwise bounded draw.
inline void inverseTransposeNormalMatrix(const float model[16], float out[9]) {
    const float ax = model[0], ay = model[1], az = model[2];
    const float bx = model[4], by = model[5], bz = model[6];
    const float cx = model[8], cy = model[9], cz = model[10];
    const float c0x = by * cz - bz * cy;
    const float c0y = bz * cx - bx * cz;
    const float c0z = bx * cy - by * cx;
    const float determinant = linearDeterminant(model);
    if (!std::isfinite(determinant) || std::fabs(determinant) < 1e-12f) {
        out[0] = out[4] = out[8] = 1.0f;
        out[1] = out[2] = out[3] = out[5] = out[6] = out[7] = 0.0f;
        return;
    }
    const float inverseDeterminant = 1.0f / determinant;
    out[0] = c0x * inverseDeterminant;
    out[1] = c0y * inverseDeterminant;
    out[2] = c0z * inverseDeterminant;
    out[3] = (cy * az - cz * ay) * inverseDeterminant;
    out[4] = (cz * ax - cx * az) * inverseDeterminant;
    out[5] = (cx * ay - cy * ax) * inverseDeterminant;
    out[6] = (ay * bz - az * by) * inverseDeterminant;
    out[7] = (az * bx - ax * bz) * inverseDeterminant;
    out[8] = (ax * by - ay * bx) * inverseDeterminant;
}

} // namespace tmnt::renderer
