#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

struct Ps2BigEntry {
    uint32_t offset = 0;
    uint32_t size = 0;
    std::string resourceId;
    std::string storedName;
    std::string prefixHex;
    uint32_t payloadLengthField = 0;
    bool payloadLengthMatches = false;
    std::array<uint32_t, 5> recordPrefixWords{};
    uint32_t recordWord84 = 0;
};

struct Ps2BigReport {
    uint64_t archiveBytes = 0;
    uint32_t opaqueHeaderWord = 0;
    uint32_t entryCount = 0;
    uint64_t offsetsTableEnd = 0;
    uint64_t namesTableEnd = 0;
    std::vector<Ps2BigEntry> entries;
    bool truncatedListing = false;
};

// Reader for the PS2 TMNT 2007 TURTLES.BF index. Inspection reads index metadata
// and at most 16 bytes per block; an explicitly selected single raw entry can be
// streamed to a caller-provided file descriptor. No resource decoding is performed.
class Ps2BigReader {
public:
    static constexpr uint64_t kOffsetTable = 0x44;
    static constexpr uint64_t kNamesTable = 0x182670;
    static constexpr uint64_t kNameRecordBytes = 124; // BIG parameter 0x2a file tab
    static constexpr size_t kIdTailOffset = 20;
    static constexpr size_t kIdTailBytes = 64;
    static constexpr size_t kStoredNameOffset = 88;
    static constexpr size_t kStoredNameBytes = 32;
    static constexpr size_t kRecordWord84Offset = 84;
    static constexpr uint32_t kMaxEntries = 100000;
    // A full PS2 index is small enough to inspect; cap still protects malformed archives.
    static constexpr size_t kMaxListedEntries = kMaxEntries;

    bool inspectFdRange(int fd, uint64_t baseOffset, uint64_t archiveBytes,
                        Ps2BigReport& out, std::string& error) const;
    // Reads one indexed resource into memory (including its observed 4-byte length word).
    // Intended for bounded, selected-entry analysis; it does not load the full ISO/archive.
    bool readEntryFdRange(int sourceFd, uint64_t baseOffset, uint64_t archiveBytes,
                          uint32_t entryIndex, std::vector<uint8_t>& bytes,
                          std::string& error) const;
    // Reads a previously indexed resource range without reparsing the full BIG index.
    bool readRangeFdRange(int sourceFd, uint64_t baseOffset, uint64_t archiveBytes,
                          uint64_t resourceOffset, uint32_t resourceBytes,
                          std::vector<uint8_t>& bytes, std::string& error) const;
    // Streams one raw indexed resource to an output fd in bounded chunks without loading it all.
    bool copyEntryFdRange(int sourceFd, uint64_t baseOffset, uint64_t archiveBytes,
                          uint32_t entryIndex, int outputFd, uint32_t& bytesCopied,
                          std::string& error) const;
    static std::string formatReport(const Ps2BigReport& report);
};

} // namespace tmnt::resources
