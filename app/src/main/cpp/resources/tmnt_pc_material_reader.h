#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

struct TmntPcMaterialRecord {
    uint32_t version = 0;
    uint32_t observedReferenceKey = 0;
    std::array<uint8_t, 71> opaquePayload{};
};

struct TmntPcLinked60ByteCandidate {
    uint32_t key = 0;
    uint32_t trailingReferenceKey = 0;
    // Raw words are retained; their field semantics are not yet established.
    std::array<uint32_t, 15> words{};
};

/**
 * Bounded readers for the directly observed PC material-key chain. Supported
 * subsets only: type-4 exact key arrays with zero second word, type-5/version-9
 * 71-byte records, and 60-byte records whose leading word matches the target key.
 * It exposes observed reference words and retains unknown fields as raw values;
 * this does not establish a texture or image format.
 */
class TmntPcMaterialReader {
public:
    static constexpr uint32_t kMaterialPackType = 4;
    static constexpr uint32_t kMaterialRecordType = 5;
    static constexpr uint32_t kObservedMaterialVersion = 9;
    static constexpr size_t kMaterialRecordBytes = 71;
    static constexpr size_t kLinked60ByteCandidateBytes = 60;
    static constexpr size_t kMaxMaterialKeys = 4096;

    bool parseMaterialPack(const uint8_t* payload, size_t size,
                           std::vector<uint32_t>& keys, std::string& error) const;
    bool parseMaterialRecord(const uint8_t* payload, size_t size,
                             TmntPcMaterialRecord& out, std::string& error) const;
    bool parseLinked60ByteCandidate(const uint8_t* payload, size_t size, uint32_t expectedKey,
                                TmntPcLinked60ByteCandidate& out,
                                std::string& error) const;
};

} // namespace tmnt::resources
