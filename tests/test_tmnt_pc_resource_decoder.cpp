#include "../app/src/main/cpp/resources/tmnt_pc_resource_decoder.h"
#include "../app/src/main/cpp/vendor/lzokay/lzokay.hpp"

#include <cassert>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

using tmnt::resources::TmntPcDecodeStats;
using tmnt::resources::TmntPcResourceDecoder;

namespace {
void put32(std::vector<uint8_t>& out, uint32_t value) {
    out.push_back(static_cast<uint8_t>(value));
    out.push_back(static_cast<uint8_t>(value >> 8));
    out.push_back(static_cast<uint8_t>(value >> 16));
    out.push_back(static_cast<uint8_t>(value >> 24));
}

void appendBlock(std::vector<uint8_t>& stream, const std::vector<uint8_t>& decoded,
                 bool compress) {
    std::vector<uint8_t> stored;
    if (compress) {
        stored.resize(lzokay::compress_worst_size(decoded.size()));
        size_t storedSize = stored.size();
        const auto result = lzokay::compress(decoded.data(), decoded.size(),
                                              stored.data(), stored.size(), storedSize);
        assert(result == lzokay::EResult::Success);
        stored.resize(storedSize);
    } else {
        stored = decoded;
    }
    put32(stream, static_cast<uint32_t>(decoded.size()));
    put32(stream, static_cast<uint32_t>(stored.size()));
    stream.insert(stream.end(), stored.begin(), stored.end());
}

bool reject(const std::vector<uint8_t>& stream, std::string& error,
            size_t maxDecoded = TmntPcResourceDecoder::kDefaultMaxDecodedBytes) {
    TmntPcResourceDecoder decoder;
    std::vector<uint8_t> decoded{0x11};
    std::vector<uint8_t> tail{0x22};
    TmntPcDecodeStats stats;
    return !decoder.decode(stream.data(), stream.size(), decoded, tail, stats, error, maxDecoded) &&
           decoded.empty() && tail.empty() && stats.chunkCount == 0 && !error.empty();
}
}

int main() {
    TmntPcResourceDecoder decoder;
    std::string error;
    std::vector<uint8_t> encoded;
    std::vector<uint8_t> expected;

    std::vector<uint8_t> compressed(TmntPcResourceDecoder::kChunkBytes);
    for (size_t i = 0; i < compressed.size(); ++i) compressed[i] = static_cast<uint8_t>((i / 7) % 13);
    std::vector<uint8_t> verbatim(TmntPcResourceDecoder::kChunkBytes);
    for (size_t i = 0; i < verbatim.size(); ++i) verbatim[i] = static_cast<uint8_t>(i * 37);
    std::vector<uint8_t> final(337);
    for (size_t i = 0; i < final.size(); ++i) final[i] = static_cast<uint8_t>(255 - i);

    appendBlock(encoded, compressed, true);
    appendBlock(encoded, verbatim, false);
    appendBlock(encoded, final, true);
    const std::vector<uint8_t> opaque{0xde, 0xad, 0xbe, 0xef, 0x00};
    encoded.insert(encoded.end(), opaque.begin(), opaque.end());
    expected.insert(expected.end(), compressed.begin(), compressed.end());
    expected.insert(expected.end(), verbatim.begin(), verbatim.end());
    expected.insert(expected.end(), final.begin(), final.end());

    std::vector<uint8_t> decoded, tail;
    TmntPcDecodeStats stats;
    assert(decoder.decode(encoded.data(), encoded.size(), decoded, tail, stats, error));
    assert(decoded == expected);
    assert(tail == opaque);
    assert(stats.chunkCount == 3);
    assert(stats.compressedChunkCount == 2);
    assert(stats.verbatimChunkCount == 1);
    assert(stats.decodedBytes == expected.size());
    assert(stats.opaqueTailBytes == opaque.size());

    std::vector<uint8_t> malformed{1, 2, 3};
    assert(reject(malformed, error));
    malformed.clear(); put32(malformed, 0); put32(malformed, 4); malformed.insert(malformed.end(), 4, 0);
    assert(reject(malformed, error));
    malformed.clear(); put32(malformed, 1); put32(malformed, 0); assert(reject(malformed, error));
    malformed.clear(); put32(malformed, TmntPcResourceDecoder::kChunkBytes + 1); put32(malformed, 1); put32(malformed, 0);
    assert(reject(malformed, error));
    malformed.clear(); put32(malformed, 1024); put32(malformed, 1024); malformed.push_back(0x01);
    assert(reject(malformed, error));
    malformed.clear(); put32(malformed, 128); put32(malformed, 1); malformed.push_back(0xff);
    assert(reject(malformed, error));
    malformed.clear(); appendBlock(malformed, compressed, true);
    assert(reject(malformed, error, compressed.size() - 1));
    malformed.clear(); appendBlock(malformed, verbatim, false); malformed.insert(malformed.end(), {1, 2, 3});
    assert(reject(malformed, error));

    std::vector<uint8_t> terminated;
    appendBlock(terminated, verbatim, false);
    put32(terminated, 0); put32(terminated, 0);
    terminated.insert(terminated.end(), opaque.begin(), opaque.end());
    assert(decoder.decode(terminated.data(), terminated.size(), decoded, tail, stats, error));
    assert(decoded == verbatim && tail == opaque && stats.explicitTerminator);

    std::vector<uint8_t> noBlocks;
    put32(noBlocks, 0); put32(noBlocks, 0);
    assert(reject(noBlocks, error));

    std::cout << "TMNT PC resource decoder tests passed\n";
    return 0;
}
