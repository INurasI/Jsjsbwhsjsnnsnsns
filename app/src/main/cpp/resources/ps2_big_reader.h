#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

struct Ps2BigEntry {
    uint32_t offset = 0;
    uint32_t size = 0;
    std::string name;
    std::string prefixHex;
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

// Reader for the PS2 TMNT 2007 TURTLES.BF layout described by the published
// tmnt_2007 QuickBMS script. Metadata only: resource payloads are never read.
class Ps2BigReader {
public:
    static constexpr uint64_t kOffsetTable = 0x44;
    static constexpr uint64_t kNamesTable = 0x182670;
    static constexpr uint64_t kNameRecordBytes = 124;
    static constexpr uint32_t kMaxEntries = 100000;
    static constexpr size_t kMaxListedEntries = 64;

    bool inspectFdRange(int fd, uint64_t baseOffset, uint64_t archiveBytes,
                        Ps2BigReport& out, std::string& error) const;
    static std::string formatReport(const Ps2BigReport& report);
};

} // namespace tmnt::resources
