#include "resources/pop_lzo_stream.h"

#include "lzokay.hpp"

#include <algorithm>
#include <cstring>

namespace tmnt::resources {
namespace {
constexpr uint32_t kChunkBytes = 0x20000;
uint32_t readLe32(const uint8_t* data) {
    return uint32_t(data[0]) | (uint32_t(data[1]) << 8) |
           (uint32_t(data[2]) << 16) | (uint32_t(data[3]) << 24);
}
bool allZero(const uint8_t* data, size_t size) {
    return std::all_of(data, data + size, [](uint8_t byte) { return byte == 0; });
}
}

bool decodePopLzoStream(const uint8_t* input, size_t inputBytes,
                        std::vector<uint8_t>& output,
                        PopLzoStreamStats& stats,
                        std::string& error,
                        size_t maxDecodedBytes) {
    output.clear();
    stats = {};
    if (!input || inputBytes < 8) {
        error = "POP LZO stream is null or shorter than one chunk header";
        return false;
    }

    size_t pos = 0;
    bool finalChunk = false;
    while (pos + 8 <= inputBytes) {
        const uint32_t decodedBytes = readLe32(input + pos);
        const uint32_t encodedBytes = readLe32(input + pos + 4);
        pos += 8;
        if (decodedBytes == 0 || encodedBytes == 0) {
            if (decodedBytes != 0 || encodedBytes != 0 || !allZero(input + pos - 8, inputBytes - (pos - 8))) {
                error = "invalid POP LZO terminator or nonzero trailing data";
                output.clear();
                return false;
            }
            stats.trailingPaddingBytes = inputBytes - (pos - 8);
            finalChunk = true;
            break;
        }
        if (decodedBytes > kChunkBytes || encodedBytes > inputBytes - pos) {
            error = "POP LZO chunk exceeds the 128 KiB output or input bounds";
            output.clear();
            return false;
        }
        if (decodedBytes > maxDecodedBytes || output.size() > maxDecodedBytes - decodedBytes) {
            error = "decoded PC resource exceeds the configured memory limit";
            output.clear();
            return false;
        }

        const size_t outOffset = output.size();
        output.resize(outOffset + decodedBytes);
        if (decodedBytes == encodedBytes) {
            std::memcpy(output.data() + outOffset, input + pos, encodedBytes);
        } else {
            size_t actual = 0;
            const auto result = lzokay::decompress(input + pos, encodedBytes,
                                                    output.data() + outOffset, decodedBytes, actual);
            if (result < lzokay::EResult::Success || actual != decodedBytes) {
                output.resize(outOffset);
                error = "LZO1X rejected a POP chunk (decoder code " +
                        std::to_string(static_cast<int>(result)) + ")";
                return false;
            }
        }
        pos += encodedBytes;
        ++stats.chunkCount;
        stats.decodedBytes += decodedBytes;
        if (decodedBytes < kChunkBytes) {
            if (!allZero(input + pos, inputBytes - pos)) {
                error = "unexpected data follows the final short POP LZO chunk";
                output.clear();
                return false;
            }
            stats.trailingPaddingBytes = inputBytes - pos;
            finalChunk = true;
            break;
        }
    }
    if (!finalChunk || stats.chunkCount == 0 || output.size() != stats.decodedBytes) {
        error = "POP LZO stream has no complete final chunk";
        output.clear();
        return false;
    }
    error.clear();
    return true;
}

} // namespace tmnt::resources
