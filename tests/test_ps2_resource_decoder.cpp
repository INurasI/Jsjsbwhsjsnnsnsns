#include "resources/ps2_resource_decoder.h"
#include "lzokay.hpp"
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {
void append32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v));
    out.push_back(static_cast<uint8_t>(v >> 8));
    out.push_back(static_cast<uint8_t>(v >> 16));
    out.push_back(static_cast<uint8_t>(v >> 24));
}
std::vector<uint8_t> makeEntry(uint32_t type, const std::string& name,
                               uint32_t identity = 0x042076a6, uint32_t entryKey = 0x04008bb4,
                               uint32_t referenceA = 0, uint32_t referenceB = 0) {
    std::vector<uint8_t> payload;
    append32(payload, type);
    append32(payload, 13); // observed .gao version word
    append32(payload, 8);
    append32(payload, identity);
    append32(payload, static_cast<uint32_t>(name.size()));
    payload.insert(payload.end(), name.begin(), name.end());
    if ((identity & 0x5000U) == 0x5000U) {
        const size_t linksOffset = name.size() + 122 + ((identity & 0x00080000U) ? 24 : 0);
        while (payload.size() < linksOffset) payload.push_back(0);
        append32(payload, referenceA);
        append32(payload, referenceB);
    }
    std::vector<uint8_t> entry;
    append32(entry, static_cast<uint32_t>(payload.size()));
    append32(entry, tmnt::resources::Ps2ResourceDecoder::kFileEntryMagic);
    append32(entry, entryKey);
    entry.insert(entry.end(), payload.begin(), payload.end());
    return entry;
}
std::vector<uint8_t> wrapOneLzoBlock(const std::vector<uint8_t>& decoded) {
    std::vector<uint8_t> compressed(lzokay::compress_worst_size(decoded.size()));
    size_t compressedSize = compressed.size();
    lzokay::Dict<> dict;
    const auto result = lzokay::compress(decoded.data(), decoded.size(), compressed.data(),
                                         compressed.size(), compressedSize, dict);
    assert(result >= lzokay::EResult::Success);
    compressed.resize(compressedSize);
    std::vector<uint8_t> out(4, 0);
    append32(out, static_cast<uint32_t>(decoded.size()));
    append32(out, static_cast<uint32_t>(compressed.size()));
    out.insert(out.end(), compressed.begin(), compressed.end());
    const uint32_t stored = static_cast<uint32_t>(out.size() - 4);
    out[0] = static_cast<uint8_t>(stored);
    out[1] = static_cast<uint8_t>(stored >> 8);
    out[2] = static_cast<uint8_t>(stored >> 16);
    out[3] = static_cast<uint8_t>(stored >> 24);
    return out;
}
}

int main() {
    std::vector<uint8_t> expected = makeEntry(0x6f61672e, "ACT_Enemy_BlackGator.gao");
    const auto another = makeEntry(0x776f772e, "Enemy_BlackGator");
    expected.insert(expected.end(), another.begin(), another.end());
    auto packed = wrapOneLzoBlock(expected);

    tmnt::resources::Ps2ResourceDecoder decoder;
    std::vector<uint8_t> decoded;
    tmnt::resources::PopLzoStats stats;
    tmnt::resources::JadeFileEntryReport entries;
    std::string error;
    assert(decoder.decodePopLzo(packed.data(), packed.size(), decoded, stats, error));
    assert(decoded == expected);
    assert(stats.chunkCount == 1 && stats.decodedBytes == expected.size());
    // POP-LZO blocks can begin at arbitrary ISO offsets; the decoder must not
    // assume 16-bit alignment when reading compressed words.
    std::vector<uint8_t> unaligned(packed.size() + 1, 0xa5);
    std::copy(packed.begin(), packed.end(), unaligned.begin() + 1);
    assert(decoder.decodePopLzo(unaligned.data() + 1, packed.size(), decoded, stats, error));
    assert(decoded == expected);
    assert(!decoder.decodePopLzo(packed.data(), packed.size(), decoded, stats, error, expected.size() - 1));
    assert(decoder.decodePopLzo(packed.data(), packed.size(), decoded, stats, error));
    assert(decoder.inspectFileEntries(decoded.data(), decoded.size(), entries, error));
    assert(entries.entryCount == 2);
    assert(entries.gameObjects.size() == 1);
    assert(entries.gameObjects[0].name == "ACT_Enemy_BlackGator.gao");
    assert(entries.gameObjects[0].fileEntryIndex == 0);
    assert(entries.gameObjects[0].recordOffset == 0);
    assert(entries.gameObjects[0].payloadOffset == 12);
    assert(entries.gameObjects[0].payloadBytes + 12 == expected.size() - another.size());
    assert(tmnt::resources::Ps2ResourceDecoder::formatReport(stats, entries).find(".gao #0") != std::string::npos);
    std::vector<uint8_t> extracted;
    assert(decoder.extractGameObjectRecord(decoded.data(), decoded.size(), 0, extracted, error));
    assert(extracted == makeEntry(0x6f61672e, "ACT_Enemy_BlackGator.gao"));
    assert(!decoder.extractGameObjectRecord(decoded.data(), decoded.size(), 1, extracted, error));
    assert(extracted.empty());

    std::vector<uint8_t> linked = makeEntry(0x6f61672e, "M_Test.gao", 0x5000, 0x99,
                                             0x8100020f, 0x81000210);
    const auto linkedMesh = makeEntry(1, "", 0, 0x8100020f);
    const auto linkedMaterial = makeEntry(5, "", 0, 0x81000210);
    linked.insert(linked.end(), linkedMesh.begin(), linkedMesh.end());
    linked.insert(linked.end(), linkedMaterial.begin(), linkedMaterial.end());
    tmnt::resources::JadeFileEntryReport linkedReport;
    assert(decoder.inspectFileEntries(linked.data(), linked.size(), linkedReport, error));
    assert(linkedReport.entryCount == 3 && linkedReport.gameObjects.size() == 1);
    assert(linkedReport.gameObjects[0].hasReferencePair);
    assert(linkedReport.gameObjects[0].referenceA == 0x8100020f);
    assert(linkedReport.gameObjects[0].referenceB == 0x81000210);
    auto linkedWithObb = makeEntry(0x6f61672e, "M_Box.gao", 0x85000, 0x98,
                                   0x8100020f, 0x81000210);
    tmnt::resources::JadeFileEntryReport obbReport;
    assert(decoder.inspectFileEntries(linkedWithObb.data(), linkedWithObb.size(), obbReport, error));
    assert(obbReport.gameObjects.size() == 1 && obbReport.gameObjects[0].hasReferencePair);
    assert(obbReport.gameObjects[0].referenceA == 0x8100020f);
    assert(obbReport.gameObjects[0].referenceB == 0x81000210);
    std::vector<uint8_t> keyedPayload;
    assert(decoder.extractFileEntryPayloadByKey(linked.data(), linked.size(), 0x8100020f, keyedPayload, error));
    assert(keyedPayload.size() == linkedMesh.size() - 12 && keyedPayload[0] == 1);
    assert(!decoder.extractFileEntryPayloadByKey(linked.data(), linked.size(), 0xdeadbeef, keyedPayload, error));
    assert(keyedPayload.empty());
    const auto duplicate = makeEntry(3, "", 0, 0x8100020f);
    auto ambiguous = linked; ambiguous.insert(ambiguous.end(), duplicate.begin(), duplicate.end());
    assert(!decoder.extractFileEntryPayloadByKey(ambiguous.data(), ambiguous.size(), 0x8100020f, keyedPayload, error));
    const std::string linkedText = tmnt::resources::Ps2ResourceDecoder::formatReport(stats, linkedReport);
    assert(linkedText.find("FileEntry#1/type=0x00000001") != std::string::npos);
    assert(linkedText.find("FileEntry#2/type=0x00000005") != std::string::npos);

    auto broken = packed;
    broken[0] ^= 1;
    assert(!decoder.decodePopLzo(broken.data(), broken.size(), decoded, stats, error));
    const uint8_t invalidEntry[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    assert(!decoder.inspectFileEntries(invalidEntry, sizeof(invalidEntry), entries, error));
    std::cout << "PS2 resource LZO/FileEntry decoder tests passed\n";
    return 0;
}
