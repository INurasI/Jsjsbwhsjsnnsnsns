#include "resources/pop_lzo_stream.h"

#include <cassert>
#include <cstdint>
#include <string>
#include <vector>

namespace {
void appendLe32(std::vector<uint8_t>& bytes, uint32_t value) {
    bytes.push_back(static_cast<uint8_t>(value));
    bytes.push_back(static_cast<uint8_t>(value >> 8));
    bytes.push_back(static_cast<uint8_t>(value >> 16));
    bytes.push_back(static_cast<uint8_t>(value >> 24));
}
}

int main() {
    std::vector<uint8_t> stream;
    const std::vector<uint8_t> expected{'T','M','N','T','-','P','C','-','B','I','G','-','v','4','2','!'};
    appendLe32(stream, static_cast<uint32_t>(expected.size()));
    appendLe32(stream, static_cast<uint32_t>(expected.size()));
    stream.insert(stream.end(), expected.begin(), expected.end());

    std::vector<uint8_t> decoded;
    tmnt::resources::PopLzoStreamStats stats;
    std::string error;
    assert(tmnt::resources::decodePopLzoStream(stream.data(), stream.size(), decoded, stats, error));
    assert(decoded == expected);
    assert(stats.chunkCount == 1);
    assert(stats.decodedBytes == expected.size());
    assert(stats.trailingPaddingBytes == 0);
    assert(error.empty());

    std::vector<uint8_t> terminated = stream;
    appendLe32(terminated, 0);
    appendLe32(terminated, 0);
    terminated.insert(terminated.end(), {0, 0, 0, 0});
    assert(tmnt::resources::decodePopLzoStream(terminated.data(), terminated.size(), decoded, stats, error));
    assert(decoded == expected);
    assert(stats.trailingPaddingBytes == 12);

    // Header claims more encoded bytes than exist: reject without partial data.
    const std::vector<uint8_t> truncated{16,0,0,0,32,0,0,0,1,2,3};
    assert(!tmnt::resources::decodePopLzoStream(truncated.data(), truncated.size(), decoded, stats, error));
    assert(decoded.empty());
    assert(!error.empty());

    assert(!tmnt::resources::decodePopLzoStream(stream.data(), stream.size(), decoded, stats, error, 8));
    assert(decoded.empty());
}
