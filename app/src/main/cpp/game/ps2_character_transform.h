#pragma once

#include <array>
#include <cmath>

namespace tmnt::game {

// Convert a PS2 Z-up character mesh into the native Y-up world, then rotate it
// to match Gameplay's camera-relative movement yaw. The local mesh origin is
// anchored at sourceMinZ so the lowest source-Z vertex rests on world ground.
inline std::array<float, 16> ps2CharacterModelMatrix(float worldX, float worldY,
                                                      float worldZ, float facingYaw,
                                                      float sourceMinZ) {
    const float c = std::cos(facingYaw);
    const float s = std::sin(facingYaw);
    // Column-major R_y(-yaw) * PS2-to-native (x, y, z) -> (x, z, -y).
    return {c, 0.0f, s, 0.0f,
            s, 0.0f, -c, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            worldX, worldY - sourceMinZ, worldZ, 1.0f};
}

} // namespace tmnt::game
