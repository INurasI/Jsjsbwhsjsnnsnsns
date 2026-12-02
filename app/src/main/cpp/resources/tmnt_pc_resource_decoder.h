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
    // The widest block and the largest decoded/stored ratio this resource actually needed, so a caller can
    // show how far outside the observed envelope a deviation is instead of only that one existed.
    size_t largestStoredBlockBytes = 0;
    size_t largestBlockBytes = 0;
    size_t largestBlockRatio = 0;
    // The stored half of the same pair, measured and never judged. `decodedBytes > kChunkBytes` is the
    // predicate the envelope rule used, and it is the one that refused real resources on a device; whether
    // incompressible blocks also step outside the envelope on the stored side is a fact about the archive,
    // so it is recorded here instead of being assumed by whoever next wants a bound.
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
    // There is no absolute bound on a single block, and there must not be one added back without a
    // measurement to justify it. Two were tried: 128 KiB rejected real levels on a phone, and its 8 MiB
    // replacement still rejected four resources, while the full walk of the archive
    // (docs/artifacts/pc_big42_walk_host.json) found no block between 128 KiB and 8 MiB at all — both
    // numbers described a sample, not the container. A block is instead held by the checks that are about
    // the bytes: it must fit inside the stored resource, its decompression must yield exactly the declared
    // count, the running total must stay inside the caller's output budget (which is what bounds memory, so
    // a declared size cannot become an allocation bomb), and the block count stays under kMaxChunks. The
    // deviation from the observed envelope is counted and sized for the caller to report.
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
