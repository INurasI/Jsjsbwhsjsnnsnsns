#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

struct PopLzoStreamStats {
    size_t chunkCount = 0;
    size_t decodedBytes = 0;
    size_t trailingPaddingBytes = 0;
};

// Decode the Jade-family POP LZO chunk stream used inside PC BIG resources.
// Unlike the PS2 resource wrapper, this form starts directly with chunk pairs
// (decodedBytes, encodedBytes) and has no total-length word.
bool decodePopLzoStream(const uint8_t* input, size_t inputBytes,
                        std::vector<uint8_t>& output,
                        PopLzoStreamStats& stats,
                        std::string& error,
                        size_t maxDecodedBytes = 64u * 1024u * 1024u);

} // namespace tmnt::resources
