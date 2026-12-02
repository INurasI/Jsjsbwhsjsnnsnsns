#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

struct PopLzoStats {
    uint32_t storedLength = 0;
    size_t chunkCount = 0;
    size_t decodedBytes = 0;
    size_t trailingPaddingBytes = 0;
};

struct JadeFileEntryTypeCount {
    uint32_t type = 0;
    size_t count = 0;
};

struct JadeFileEntryRecord {
    size_t fileEntryIndex = 0;
    uint32_t key = 0;
    uint32_t type = 0;
    uint32_t payloadBytes = 0;
    size_t recordOffset = 0;
    size_t payloadOffset = 0;
};

struct JadeGameObjectEntry {
    size_t fileEntryIndex = 0;
    size_t recordOffset = 0;
    size_t payloadOffset = 0;
    uint32_t payloadBytes = 0;
    uint32_t referenceA = 0;
    uint32_t referenceB = 0;
    bool hasReferencePair = false;
    std::string name;
};

struct JadeFileEntryReport {
    size_t entryCount = 0;
    size_t consumedBytes = 0;
    std::vector<JadeFileEntryTypeCount> types;
    std::vector<JadeFileEntryRecord> records;
    std::vector<JadeGameObjectEntry> gameObjects;
};

// Decoder for the observed Jade/POP-style 4-byte size prefix followed by
// 128-KiB LZO1X chunks. Output is bounded and all chunk ranges are validated.
class Ps2ResourceDecoder {
public:
    static constexpr uint32_t kChunkBytes = 0x20000;
    static constexpr size_t kMaxDecodedBytes = 512U * 1024U * 1024U;
    static constexpr size_t kMaxFileEntries = 250000;
    static constexpr uint32_t kFileEntryMagic = 0xeeffc099;

    bool decodePopLzo(const uint8_t* input, size_t inputBytes,
                      std::vector<uint8_t>& output, PopLzoStats& stats,
                      std::string& error, size_t maxDecodedBytes = kMaxDecodedBytes) const;
    bool inspectFileEntries(const uint8_t* data, size_t dataBytes,
                            JadeFileEntryReport& report, std::string& error) const;
    // Extracts an exact outer FileEntry record (12-byte wrapper plus its .gao payload).
    bool extractGameObjectRecord(const uint8_t* data, size_t dataBytes,
                                 size_t gameObjectIndex, std::vector<uint8_t>& record,
                                 std::string& error) const;
    bool extractFileEntryPayloadByKey(const uint8_t* data, size_t dataBytes, uint32_t key,
                                      std::vector<uint8_t>& payload, std::string& error) const;
    static std::string formatReport(const PopLzoStats& stats,
                                    const JadeFileEntryReport& entries);
};

} // namespace tmnt::resources
