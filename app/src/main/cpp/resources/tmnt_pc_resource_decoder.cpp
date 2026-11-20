#include "tmnt_pc_resource_decoder.h"

#include "../vendor/lzokay/lzokay.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>
#include <string>

namespace tmnt::resources {
namespace {
uint32_t readLe32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
           (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
// A rejection that quotes the header it rejected. Every bound in this file is an observation about a corpus
// rather than a rule of the container, so when one fires the only useful thing a log can carry is the pair
// of numbers that violated it: `block 4 declares 1048576 from 1048577 stored` distinguishes a bigger block
// from a misparsed offset, and the device cannot be re-run on a hunch.
std::string blockText(size_t index, uint32_t decodedBytes, uint32_t storedBytes,
                      const std::string& tail) {
    char lead[128];
    const int written = std::snprintf(lead, sizeof lead, "PC resource block %zu declares %u decoded bytes "
                                                         "and %u stored bytes,", index, decodedBytes,
                                      storedBytes);
    return written > 0 ? std::string(lead) + tail : "PC resource block rejected," + tail;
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
    const auto fail = [&](const std::string& message) {
        decoded.clear();
        opaqueTail.clear();
        stats = TmntPcDecodeStats{};
        error = message;
        return false;
    };

    if (!input || inputBytes < 8) return fail("PC resource is shorter than one block header");
    if (inputBytes > kMaxStoredBytes) {
        return fail("PC resource is " + std::to_string(inputBytes) + " stored bytes, above the " +
                    std::to_string(kMaxStoredBytes) + " byte per-resource budget");
    }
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
            if (decodedBytes > kChunkBytes) {
                // Out-of-envelope but decodable: accept it under the same checks and count it. The old code
                // rejected the whole resource here, which is how a real level became an error line instead
                // of a floor.
                ++stats.oversizedBlockCount;
            }
            stats.largestStoredBlockBytes = std::max(stats.largestStoredBlockBytes,
                                                     static_cast<size_t>(storedBytes));
            stats.largestBlockBytes = std::max(stats.largestBlockBytes, static_cast<size_t>(decodedBytes));
            stats.largestBlockRatio = std::max(stats.largestBlockRatio,
                                               static_cast<size_t>(decodedBytes) / storedBytes);
            // Reported, never judged: how far outside the envelope this resource reached and how hard it
            // compressed. A caller that wants to refuse an outlier can read these; the decoder does not get
            // to invent a threshold and call it a format rule.
            if (storedBytes > inputBytes - pos) return fail("PC resource block extends beyond the stored resource");
            if (decoded.size() > maxDecodedBytes ||
                decodedBytes > maxDecodedBytes - decoded.size()) {
                return fail(blockText(stats.chunkCount, decodedBytes, storedBytes,
                                      " would exceed the " + std::to_string(maxDecodedBytes) +
                                      " byte output budget at " + std::to_string(decoded.size() + decodedBytes) +
                                      " cumulative bytes"));
            }
            if (stats.chunkCount >= kMaxChunks) {
                return fail("PC resource needs more than the " + std::to_string(kMaxChunks) +
                            " block limit (block " + std::to_string(stats.chunkCount) + ")");
            }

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
