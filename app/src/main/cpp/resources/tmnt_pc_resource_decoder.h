#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

struct TmntPcDecodeStats {
    size_t chunkCount = 0;
    size_t compressedChunkCount = 0;
    size_t verbatimChunkCount = 0;
    size_t decodedBytes = 0;
    size_t opaqueTailBytes = 0;
    bool explicitTerminator = false;
};

/**
 * Bounded decoder for the block envelope observed directly in TMNT PC BIG v42
 * resources. This is not a generic Jade or PS2 codec. Unknown framing is
 * rejected; bytes after a short final block are returned unchanged as an opaque
 * tail for a format-specific caller to validate or retain.
 */
class TmntPcResourceDecoder {
public:
    static constexpr size_t kChunkBytes = 0x20000;
    static constexpr size_t kMaxStoredBytes = 16 * 1024 * 1024;
    static constexpr size_t kDefaultMaxDecodedBytes = 64 * 1024 * 1024;
    static constexpr size_t kMaxChunks = 8192;

    bool decode(const uint8_t* input, size_t inputBytes,
                std::vector<uint8_t>& decoded,
                std::vector<uint8_t>& opaqueTail,
                TmntPcDecodeStats& stats,
                std::string& error,
                size_t maxDecodedBytes = kDefaultMaxDecodedBytes) const;
};

} // namespace tmnt::resources
