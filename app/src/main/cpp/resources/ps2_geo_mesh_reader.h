#pragma once

#include "resources/wavefront_obj_reader.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

// Bounded importer for the observed PS2 type-1 GEO subset (skinned Black Gator
// plus the tested unskinned sibling meshes). It applies DMA/VIF/VU staging,
// not VU machine code or skeletal animation.
class Ps2GeoMeshReader {
public:
    static constexpr uint64_t kMaxPayloadBytes = 64ull * 1024ull * 1024ull;
    bool decode(const uint8_t* bytes, size_t size, ObjMesh& out, std::string& error) const;
};

} // namespace tmnt::resources
