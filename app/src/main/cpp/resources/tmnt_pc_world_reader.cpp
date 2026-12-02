#include "tmnt_pc_world_reader.h"

#include <cmath>
#include <cstring>
#include <limits>

namespace tmnt::resources {
namespace {
uint32_t le32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
           (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
float leFloat(const uint8_t* p) {
    const uint32_t bits = le32(p);
    float result = 0.0f;
    std::memcpy(&result, &bits, sizeof(result));
    return result;
}
std::string fixedAscii(const uint8_t* p, size_t size) {
    size_t length = 0;
    while (length < size && p[length] != 0) ++length;
    std::string result;
    result.reserve(length);
    for (size_t i = 0; i < length; ++i) {
        const uint8_t c = p[i];
        result.push_back(c >= 0x20 && c <= 0x7e ? static_cast<char>(c) : '_');
    }
    return result;
}
}

bool TmntPcWorldReader::parseWowHeader(const uint8_t* data, size_t size,
                                      TmntPcWowHeader& out, std::string& error) {
    out = TmntPcWowHeader{};
    if (!data) { error = "null WOW data"; return false; }
    if (size < kHeaderBytes) { error = "truncated PC WOW v3 header"; return false; }
    if (std::memcmp(data, ".wow", 4) != 0) { error = "WOW magic mismatch"; return false; }
    out.version = le32(data + 4);
    if (out.version != 3) { error = "unsupported PC WOW version"; return false; }

    out.stateFlags = le32(data + 8);
    out.ambientColor = le32(data + 12);
    out.name = fixedAscii(data + 16, 60);
    for (size_t i = 0; i < out.transform.size(); ++i) {
        out.transform[i] = leFloat(data + 76 + i * 4);
        if (!std::isfinite(out.transform[i])) {
            error = "non-finite transform matrix";
            out = TmntPcWowHeader{};
            return false;
        }
    }
    out.matrixType = le32(data + 140);
    out.fov = leFloat(data + 148);
    if (!std::isfinite(out.fov)) {
        error = "non-finite WOW field of view";
        out = TmntPcWowHeader{};
        return false;
    }
    out.backgroundColor = le32(data + 152);
    out.ambientColor2 = le32(data + 156);
    out.lodCut = static_cast<int32_t>(le32(data + 160));
    out.worldGrid1Key = le32(data + 164);
    out.worldGrid2Key = le32(data + 168);
    out.gameObjectGroupKey = le32(data + 172);
    out.allNetworksKey = le32(data + 176);
    out.worldTextKey = le32(data + 180);
    return true;
}

} // namespace tmnt::resources
