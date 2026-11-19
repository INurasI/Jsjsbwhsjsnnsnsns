#pragma once

#include "resources/wavefront_obj_reader.h"

#include <cstdint>
#include <string>

namespace tmnt::game {

// Runtime-generated, low-poly training character. This is original placeholder
// artwork for the native gameplay slice, not an extracted TMNT 2007 asset.
bool buildTrainingTurtleMesh(uint32_t maskVariant,
                             tmnt::resources::ObjMesh& out,
                             std::string& error);

} // namespace tmnt::game
