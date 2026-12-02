#pragma once

#include "resources/wavefront_obj_reader.h"

#include <array>
#include <string>
#include <vector>

namespace tmnt::resources {

// CPU linear-blend skinning for the recovered PS2 GEO vertex streams. Matrices
// are column-major and transform bind-space positions/normals into the requested
// pose. This module is independent of the still-unverified EVE animation parser.
class Ps2CpuSkinner {
public:
    using Matrix4 = std::array<float, 16>;

    bool buildSkinMatrices(const std::vector<ObjMesh::Bone>& skeleton,
                           const std::vector<Matrix4>& localPose,
                           std::vector<Matrix4>& skinMatrices, std::string& error) const;
    bool apply(const ObjMesh& bindMesh, const std::vector<Matrix4>& boneMatrices,
               ObjMesh& posedMesh, std::string& error) const;
};

} // namespace tmnt::resources
