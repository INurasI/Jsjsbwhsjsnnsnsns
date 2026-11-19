#include "tmnt_pc_resource_decoder.h"

#include "../vendor/lzokay/lzokay.hpp"

#include <algorithm>
#include <cstring>
#include <new>

namespace tmnt::resources {
namespace {
uint32_t readLe32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
           (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
}

bool TmntPcResourceDecoder::decode(const uint8_t* input, size_t inputBytes,
                                   std::vector<uint8_t>& decoded,
                                   std::vector<uint8_t>& opaqueTail,
                                   TmntPcDecodeStats& stats,
                                   std::string& error,
                                   size_t maxDecodedBytes) const {
    decoded.clear();
    opaqueTail.clear();
    stats = TmntPcDecodeStats{};
    error.clear();
    const auto fail = [&](const char* message) {
        decoded.clear();
        opaqueTail.clear();
        stats = TmntPcDecodeStats{};
        error = message;
        return false;
    };

    if (!input || inputBytes < 8) return fail("PC resource is shorter than one block header");
    if (inputBytes > kMaxStoredBytes) return fail("PC resource exceeds the stored-byte limit");
    if (maxDecodedBytes == 0) return fail("decoded-byte limit must be positive");

    maxDecodedBytes = std::min(maxDecodedBytes, kDefaultMaxDecodedBytes);
    size_t pos = 0;
    try {
        while (pos <= inputBytes - 8) {
            const uint32_t decodedBytes = readLe32(input + pos);
            const uint32_t storedBytes = readLe32(input + pos + 4);
            pos += 8;

            if (decodedBytes == 0 && storedBytes == 0) {
                if (stats.chunkCount == 0) return fail("PC resource has a terminator but no data blocks");
                stats.explicitTerminator = true;
                opaqueTail.assign(input + pos, input + inputBytes);
                stats.opaqueTailBytes = opaqueTail.size();
                return true;
            }
            if (decodedBytes == 0 || storedBytes == 0) return fail("PC resource has a half-empty block size pair");
            if (decodedBytes > kChunkBytes) return fail("PC resource block exceeds the observed 128 KiB output limit");
            if (storedBytes > inputBytes - pos) return fail("PC resource block extends beyond the stored resource");
            if (decoded.size() > maxDecodedBytes ||
                decodedBytes > maxDecodedBytes - decoded.size()) return fail("PC resource exceeds the decoded-byte limit");
            if (stats.chunkCount >= kMaxChunks) return fail("PC resource exceeds the block-count limit");

            const size_t outputOffset = decoded.size();
            decoded.resize(outputOffset + decodedBytes);
            if (decodedBytes == storedBytes) {
                std::memcpy(decoded.data() + outputOffset, input + pos, storedBytes);
                ++stats.verbatimChunkCount;
            } else {
                size_t actualDecodedBytes = 0;
                const lzokay::EResult result = lzokay::decompress(
                    input + pos, storedBytes,
                    decoded.data() + outputOffset, decodedBytes,
                    actualDecodedBytes);
                // Require a clean end marker and exact input/output consumption;
                // InputNotConsumed is not accepted as a successful block.
                if (result != lzokay::EResult::Success ||
                    actualDecodedBytes != decodedBytes) {
                    decoded.resize(outputOffset);
                    return fail("PC resource LZO1X block failed exact bounded decoding");
                }
                ++stats.compressedChunkCount;
            }

            pos += storedBytes;
            ++stats.chunkCount;
            stats.decodedBytes += decodedBytes;

            // In the observed framing a short block ends the decoded stream.
            // Any bytes after it remain opaque and are never silently discarded.
            if (decodedBytes < kChunkBytes) {
                opaqueTail.assign(input + pos, input + inputBytes);
                stats.opaqueTailBytes = opaqueTail.size();
                return true;
            }
        }

        if (stats.chunkCount != 0 && pos == inputBytes) return true;
        return fail("PC resource ends in a partial block header");
    } catch (const std::bad_alloc&) {
        return fail("PC resource decode allocation failed");
    } catch (...) {
        return fail("PC resource decode failed unexpectedly");
    }
}

} // namespace tmnt::resources
