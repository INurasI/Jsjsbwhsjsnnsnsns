#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

struct TmntPcIndexedMip {
    uint32_t width = 0;
    uint32_t height = 0;
    size_t byteOffset = 0;
    size_t byteCount = 0;
};

struct TmntPcIndexedTexture {
    uint32_t key = 0;
    uint32_t paletteKey = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t maxMipLevel = 0;
    // Raw 256-entry, four-byte palette body; channel ordering is not inferred.
    std::array<uint8_t, 1024> paletteBytes{};
    // Bounded byte-per-texel mip chain; values are not converted to colors here.
    std::vector<uint8_t> indices;
    std::vector<TmntPcIndexedMip> mipLevels;
};

/**
 * Reader for the empirically validated PC indexed-texture subset. A self-keyed
 * 60-byte descriptor must exactly match the header of its same-key pixel record;
 * width/height/mip extents must exactly account for the payload, and the
 * descriptor's palette key must resolve to a self-keyed 1,028-byte record.
 * Palette channel order and GPU sampling semantics remain intentionally raw.
 */
class TmntPcIndexedTextureReader {
public:
    static constexpr size_t kDescriptorBytes = 60;
    static constexpr size_t kPaletteRecordBytes = 1028;
    static constexpr size_t kPaletteBodyBytes = 1024;
    static constexpr uint32_t kMaxDimension = 8192;
    static constexpr uint32_t kMaxMipLevel = 13;
    static constexpr size_t kMaxIndexBytes = 64u * 1024u * 1024u;

    bool parse(const uint8_t* decodedEntries, size_t decodedBytes, uint32_t textureKey,
               TmntPcIndexedTexture& out, std::string& error) const;
};

} // namespace tmnt::resources
