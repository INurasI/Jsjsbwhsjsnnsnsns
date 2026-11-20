#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

struct TmntBig42Entry {
    uint32_t index = 0;
    uint32_t key = 0;
    uint32_t dataOffset = 0;
    uint32_t recordedSize = 0;
    uint32_t payloadSize = 0;
    uint32_t directoryIndex = 0xffffffffu;
    bool dataRangeValid = false;
    std::string name;
    std::string path;
    std::string diagnostic;
};

struct TmntBig42Index {
    uint64_t fileSize = 0;
    uint32_t version = 0;
    uint32_t fileCount = 0;
    uint32_t directoryCount = 0;
    uint32_t skipCount = 0;
    uint32_t fileIndexCount = 0;
    uint32_t startResourceKey = 0;
    uint32_t listingOffset = 0;
    uint64_t fileRecordsOffset = 0;
    uint64_t directoryRecordsOffset = 0;
    uint32_t validDataRanges = 0;
    uint32_t recordedSizeMatches = 0;
    bool headerConsistent = false;
    bool entriesComplete = false;
    std::vector<TmntBig42Entry> entries;
    std::vector<std::string> warnings;
};

/**
 * Bounded, read-only reader for the observed PC BIG v42 / 0x2a candidate.
 * Record layout follows a public Jade-family parser that explicitly lists TMNT,
 * and is still treated as a candidate until checked against the user's archive.
 * It reads index records and validates four-byte resource size prefixes. An
 * explicit bounded API can materialize one complete stored payload for a
 * downstream decoder; the reader itself never extracts files or decodes assets.
 */
class TmntBig42Reader {
public:
    static constexpr size_t kDefaultMaxEntries = 4096;
    // Ceiling on one resource's *stored* bytes held in memory at once. It exists so an untrusted archive
    // entry cannot ask for an unbounded allocation, not because 16 MiB was ever a property of the format:
    // the first device run of the walk path (2026-11-20) found real level resources rejected at the old
    // 16 MiB figure, so the number is now the memory budget it always was and is stated as such. Peak for
    // one load is this plus TmntPcResourceDecoder's decoded cap, so 64 MiB + 64 MiB, and geometry assembly
    // adds its own bounded expansion on top. Anything larger has to be streamed into the geometry reader
    // block by block rather than materialized, which is the shape the reader's error text has always named.
    static constexpr size_t kMaxResourceBytes = 64 * 1024 * 1024;

    TmntBig42Reader() = default;
    ~TmntBig42Reader();
    TmntBig42Reader(const TmntBig42Reader&) = delete;
    TmntBig42Reader& operator=(const TmntBig42Reader&) = delete;

    bool openFd(int sourceFd, uint64_t sizeHint, std::string& error);
    bool readIndex(TmntBig42Index& out, std::string& error,
                   size_t maxEntries = kDefaultMaxEntries);
    bool readPayloadPrefix(const TmntBig42Entry& entry, size_t maxBytes,
                           std::vector<uint8_t>& out, std::string& error) const;
    // Materialize a complete stored resource (without decoding it). This is the
    // bounded byte bridge for downstream format decoders/renderers.
    bool readPayload(const TmntBig42Entry& entry, std::vector<uint8_t>& out,
                     std::string& error) const;

private:
    bool readAt(uint64_t offset, void* destination, size_t length) const;
    int fd_ = -1;
    uint64_t fileSize_ = 0;
    bool opened_ = false;
};

} // namespace tmnt::resources
