#pragma once

#include "resources/wavefront_obj_reader.h"

#include <array>
#include <string>
#include <vector>

namespace tmnt::resources {

// Bind-pose skeleton line segments in the mesh's source coordinate system.
// This is a visual diagnostic only; it does not evaluate animation tracks.
bool buildBindSkeletonSegments(const std::vector<ObjMesh::Bone>& skeleton,
                               std::vector<std::array<float, 6>>& segments,
                               std::string& error);

} // namespace tmnt::resources
