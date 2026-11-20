#pragma once
// Placeholder body for a player that has no decoded character model.
//
// The PC path has a level, a camera and ground collision, but no turtle: character meshes come from the PS2
// GEO/skeleton pipeline, which is outside the current scope. Without *something* at the player position the
// screen is a floating camera and it is impossible to tell whether the floor is under you or 30 metres
// away, so this module emits a crude box in the exact vertex layout the renderer already consumes.
//
// This is deliberately ugly and deliberately a box. It is a spatial reference, not a character: no
// animation, no facing, no size derived from the source game.

#include "resources/wavefront_obj_reader.h"

namespace tmnt::game {

struct PlayerProxyConfig {
    float height = 1.7f;  // standing human-ish, in native world units (the levels are in metres)
    float width = 0.6f;
    float depth = 0.4f;
    // The box is drawn from the feet up, because that is what the ground query returns: a height whose
    // origin is the floor keeps a proxy and a character model in the same place when one replaces the other.
    float footOffset = 0.0f;
};

// Triangle-expanded position+normal mesh (six floats per vertex, three vertices per face), centred on
// x/z, base at `footOffset`, bounds filled the way the resource readers fill them.
resources::ObjMesh buildPlayerProxyMesh(const PlayerProxyConfig& cfg = {});

} // namespace tmnt::game
