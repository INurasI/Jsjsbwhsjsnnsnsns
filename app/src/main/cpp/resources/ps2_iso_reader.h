#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

struct Ps2IsoFile {
    std::string path;
    uint32_t extentLba = 0;
    uint32_t sizeBytes = 0;
    uint8_t flags = 0;
    bool directory = false;
};

struct Ps2IsoReport {
    uint64_t imageBytes = 0;
    uint32_t volumeBlocks = 0;
    uint16_t logicalBlockBytes = 0;
    std::string volumeId;
    std::string boot2;
    std::string version;
    std::string turtlesBfReport;
    std::string soundIndexReport;
    size_t directoriesVisited = 0;
    size_t filesVisited = 0;
    uint64_t directoryBytesRead = 0;
    bool scanLimited = false;
    std::vector<Ps2IsoFile> recognized;
};

// Bounded ISO9660 metadata reader. It reads directory sectors and SYSTEM.CNF only;
// it never extracts files and never executes the PS2 ELF.
class Ps2IsoReader {
public:
    static constexpr uint32_t kExpectedBlockBytes = 2048;
    static constexpr uint64_t kMaxDirectoryBytes = 16ULL * 1024ULL * 1024ULL;
    static constexpr uint64_t kMaxTotalDirectoryBytes = 64ULL * 1024ULL * 1024ULL;
    static constexpr size_t kMaxDirectories = 20000;
    static constexpr size_t kMaxFiles = 100000;
    static constexpr size_t kMaxDepth = 32;

    bool inspectFd(int fd, uint64_t imageBytes, Ps2IsoReport& out, std::string& error) const;
    static std::string formatReport(const Ps2IsoReport& report);
};

} // namespace tmnt::resources
