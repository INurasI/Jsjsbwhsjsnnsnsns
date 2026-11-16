#pragma once

#include "resources/wavefront_obj_reader.h"

#include <array>
#include <string>
#include <vector>

namespace tmnt::resources {

// Build hierarchy line segments from a supplied local pose in mesh source space.
bool buildPoseSkeletonSegments(const std::vector<ObjMesh::Bone>& skeleton,
                               const std::vector<std::array<float, 16>>& localPose,
                               std::vector<std::array<float, 6>>& segments,
                               std::string& error);

// Bind-pose convenience wrapper for the static rig diagnostic.
bool buildBindSkeletonSegments(const std::vector<ObjMesh::Bone>& skeleton,
                               std::vector<std::array<float, 6>>& segments,
                               std::string& error);

} // namespace tmnt::resources
