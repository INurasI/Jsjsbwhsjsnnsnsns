#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

struct Ps2FatEntry {
    uint32_t recordOffset = 0;
    uint32_t dataOffset = 0;
    uint32_t dataSize = 0;
    uint32_t flags = 0;
    std::string path;
};

struct Ps2FatReport {
    uint64_t tableBytes = 0;
    uint64_t requiredBigBytes = 0;
    size_t entriesParsed = 0;
    std::vector<Ps2FatEntry> entries;
    std::vector<std::string> errors;
};

// Reader for the observed PS2 SOUNDPS2.FAT record layout. It parses metadata only;
// it never reads bytes from SOUNDPS2.BIG or decodes audio payloads.
class Ps2FatReader {
public:
    static constexpr uint64_t kMaxTableBytes = 64ULL * 1024ULL * 1024ULL;
    static constexpr size_t kMaxEntries = 100000;

    bool parseFd(int fd, uint64_t tableSize, Ps2FatReport& out, std::string& error) const;
    bool parseFdRange(int fd, uint64_t baseOffset, uint64_t tableSize,
                      Ps2FatReport& out, std::string& error) const;
    static std::string formatReport(const Ps2FatReport& report, uint64_t bigSize,
                                    size_t maxVisibleEntries = 120);
};

} // namespace tmnt::resources
