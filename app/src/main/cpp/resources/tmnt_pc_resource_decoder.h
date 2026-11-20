#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

struct TmntPcDecodeStats {
    size_t chunkCount = 0;
    // Blocks whose declared output is larger than kChunkBytes. The 128 KiB envelope is what the corpus of
    // 1,702 `.bin` resources showed; it is not a documented rule of the container, and the first device run
    // of the walk path met real level resources whose blocks step outside it. Those blocks are now decoded
    // under the identical exact-consumption checks and *counted*, so "framing partly outside the observed
    // envelope" is a reported fact about a resource instead of a reason to reject it.
    size_t oversizedBlockCount = 0;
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
    // Ceiling for one block that steps outside kChunkBytes. 64x the observed envelope, and deliberately
    // below the per-resource output cap so no single block can exhaust memory by itself: the total is still
    // bounded by kDefaultMaxDecodedBytes and by kMaxChunks. Accepting a larger block costs nothing extra to
    // trust, because lzokay must produce exactly the declared byte count from exactly the stored bytes.
    static constexpr size_t kMaxOversizedBlockBytes = 64 * kChunkBytes;
    static constexpr size_t kMaxStoredBytes = 64 * 1024 * 1024;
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
