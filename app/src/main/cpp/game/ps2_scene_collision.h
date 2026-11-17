#pragma once

#include "game/collision.h"
#include "resources/ps2_jade_scene_reader.h"

#include <cstddef>
#include <vector>

namespace tmnt::game {

struct Ps2SceneCollisionResult {
    std::vector<GroundTriangle> groundTriangles;
    size_t skippedNonWalkable = 0;
    bool truncated = false;
};

// Extract upward-facing triangles from the scene's duplicated two-sided GEO
// stream, apply each GAO transform, and convert PS2 Z-up coordinates to the
// native Y-up gameplay world. This is walkable-surface collision only; walls,
// ceilings and scripted Jade collision maps are intentionally not inferred.
Ps2SceneCollisionResult buildPs2SceneGround(const resources::Ps2JadeScene& scene,
                                            size_t maxTriangles = 250000);

} // namespace tmnt::game
