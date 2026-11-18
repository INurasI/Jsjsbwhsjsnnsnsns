#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace tmnt::resources {

struct TmntPcWowHeader {
    uint32_t version = 0;
    uint32_t stateFlags = 0;
    uint32_t ambientColor = 0;
    uint32_t matrixType = 0;
    std::array<float, 16> transform{};
    float fov = 0.0f;
    uint32_t backgroundColor = 0;
    uint32_t ambientColor2 = 0;
    int32_t lodCut = 0;
    uint32_t worldGrid1Key = 0xffffffffu;
    uint32_t worldGrid2Key = 0xffffffffu;
    uint32_t gameObjectGroupKey = 0xffffffffu;
    uint32_t allNetworksKey = 0;
    uint32_t worldTextKey = 0;
    std::string name;
};

/** Read-only candidate parser for a PC Jade .wow v3 world header. */
class TmntPcWorldReader {
public:
    static constexpr size_t kHeaderBytes = 184;
    static bool parseWowHeader(const uint8_t* data, size_t size,
                               TmntPcWowHeader& out, std::string& error);
};

} // namespace tmnt::resources
