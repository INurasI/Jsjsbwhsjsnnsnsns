#include "../app/src/main/cpp/resources/tmnt_pc_resource_decoder.h"
#include "../app/src/main/cpp/vendor/lzokay/lzokay.hpp"

#include <cassert>
#include <cstdint>
#include <string>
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

// Decode and hand back the stats as well, so a test can assert what was *counted* and not only that the
// call returned. `reject` cannot express "accepted, but flagged", which is the whole point of the
// oversized-block path.
bool accept(TmntPcResourceDecoder& decoder, const std::vector<uint8_t>& stream,
            std::vector<uint8_t>& decoded, TmntPcDecodeStats& stats, std::string& error,
            size_t maxDecoded = TmntPcResourceDecoder::kDefaultMaxDecodedBytes) {
    std::vector<uint8_t> tail;
    return decoder.decode(stream.data(), stream.size(), decoded, tail, stats, error, maxDecoded);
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
    // The corpus framing must not be relabelled as an exception: 128 KiB blocks are inside the envelope,
    // so the counter has to read zero here even though the final block is 337 bytes.
    assert(stats.oversizedBlockCount == 0);

    // --- a block outside the observed envelope: accepted, decoded, and counted -------------------------
    // This is the case a real device produced on 2026-11-20. Rejecting the whole resource for it turned
    // two levels into an error line; the fix is to hold the block to the same exact-consumption rule and
    // report that it was not the validated framing.
    {
        std::vector<uint8_t> big(TmntPcResourceDecoder::kChunkBytes * 8, 0);
        for (size_t i = 0; i < big.size(); ++i) big[i] = static_cast<uint8_t>((i / 11) % 7);
        std::vector<uint8_t> stream;
        appendBlock(stream, big, false);                     // verbatim: stored == decoded == 1 MiB
        std::vector<uint8_t> out;
        TmntPcDecodeStats st;
        std::string err;
        assert(accept(decoder, stream, out, st, err));
        assert(out == big);
        assert(st.chunkCount == 1 && st.verbatimChunkCount == 1);
        assert(st.oversizedBlockCount == 1);
        assert(st.decodedBytes == big.size());
        // compressible, so the LZO path (not just memcpy) is exercised above the envelope too
        std::vector<uint8_t> packed;
        appendBlock(packed, big, true);
        std::vector<uint8_t> out2;
        TmntPcDecodeStats st2;
        assert(accept(decoder, packed, out2, st2, err));
        assert(out2 == big && st2.compressedChunkCount == 1 && st2.oversizedBlockCount == 1);
        // and a declared output that lies by one byte is still fatal: the count buys nothing away
        std::vector<uint8_t> liar = packed;
        const uint32_t lie = static_cast<uint32_t>(big.size() + 1);   // this file's put32 appends, so patch in place
        for (int i = 0; i < 4; ++i) liar[static_cast<size_t>(i)] = static_cast<uint8_t>(lie >> (8 * i));
        std::vector<uint8_t> out3;
        TmntPcDecodeStats st3;
        assert(reject(liar, err));
        assert(err.find("LZO1X") != std::string::npos);
    }

    // --- above every ceiling the code has ever invented: the two device resources ----------------------
    {
        // A level whose block is 9 MiB was refused by the 128 KiB rule and then by the 8 MiB replacement,
        // which is the whole reason a per-block *absolute* bound was the wrong shape: each version rejected
        // real data because a sample had not contained it. Now the only absolute bound on a block is the
        // resource's output budget, so this decodes, and the deviation is counted and sized.
        const size_t bigBytes = 9u * 1024u * 1024u;
        std::vector<uint8_t> big(bigBytes, 0);
        std::vector<uint8_t> stream;
        appendBlock(stream, big, false);                     // verbatim: stored == decoded == 9 MiB
        std::vector<uint8_t> out;
        TmntPcDecodeStats st;
        std::string err;
        assert(accept(decoder, stream, out, st, err));
        assert(out == big);
        assert(st.oversizedBlockCount == 1);
        assert(st.largestBlockBytes == bigBytes);
        assert(st.largestBlockRatio == 1u);
        assert(st.decodedBytes == bigBytes);
        // …and the same resource one byte over the caller's output budget is refused by the budget, which is
        // the bound that has to stay: the block itself is legal, the total is not.
        std::vector<uint8_t> overBudget;
        put32(overBudget, static_cast<uint32_t>(bigBytes));
        put32(overBudget, static_cast<uint32_t>(bigBytes));
        overBudget.insert(overBudget.end(), bigBytes, 0);
        std::string errBudget;
        assert(reject(overBudget, errBudget, bigBytes - 1));
        assert(errBudget.find("output budget") != std::string::npos);
        assert(errBudget.find(std::to_string(bigBytes - 1)) != std::string::npos);
    }

    // --- nothing refuses a block for its size any more: only the bytes themselves do ------------------
    {
        // A 1 GiB claim out of 4 stored bytes. There is no size rule left to catch it, so the two checks
        // that are not size rules must: the caller's output budget when the budget is tight, and the
        // exactness of the decompression when the budget is loose. Both are asserted here because a future
        // "safety" bound would most likely be reintroduced as a rejection and silently stop being measured.
        std::vector<uint8_t> claim;
        put32(claim, 1u << 30);
        put32(claim, 4);
        claim.insert(claim.end(), {1, 2, 3, 4});
        std::string errTight;
        assert(reject(claim, errTight, 8u * 1024u * 1024u));
        assert(errTight.find("output budget") != std::string::npos);
        assert(errTight.find(std::to_string(1u << 30)) != std::string::npos);
        std::string errLoose;
        assert(reject(claim, errLoose));  // the default 64 MiB budget still refuses a 1 GiB block
        assert(errLoose.find("output budget") != std::string::npos);
        // and inside the budget, the claim is refused by the data: 1 MiB of output cannot come from 4 bytes.
        std::vector<uint8_t> small;
        put32(small, 1024u * 1024u);
        put32(small, 4);
        small.insert(small.end(), {1, 2, 3, 4});
        std::string errExact;
        assert(reject(small, errExact));
        assert(errExact.find("output budget") == std::string::npos);
        assert(!errExact.empty());
    }

    std::vector<uint8_t> malformed{1, 2, 3};
    assert(reject(malformed, error));
    malformed.clear(); put32(malformed, 0); put32(malformed, 4); malformed.insert(malformed.end(), 4, 0);
    assert(reject(malformed, error));
    malformed.clear(); put32(malformed, 1); put32(malformed, 0); assert(reject(malformed, error));
    // one byte above the observed envelope, declared from a single stored byte
    malformed.clear(); put32(malformed, TmntPcResourceDecoder::kChunkBytes + 1); put32(malformed, 1); put32(malformed, 0);
    assert(reject(malformed, error));

    // 128 KiB + 1 of output declared from 1 stored byte: refused because the bytes cannot produce it, and
    // *not* because of a size rule — which is the property that makes this fixture say something. If a
    // future edit reintroduces an absolute per-block bound, this assertion is where it becomes visible.
    assert(!error.empty());
    assert(error.find("output budget") == std::string::npos);
    assert(error.find("block limit") == std::string::npos);
    assert(error.find("envelope") == std::string::npos);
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
