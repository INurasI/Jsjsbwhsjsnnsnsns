#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

struct TmntBig42Entry {
    uint32_t index = 0;
    uint32_t dataOffset = 0;
    uint32_t payloadSize = 0;
    uint32_t directoryIndex = 0;
    std::string path;
    std::string diagnostic;
};

struct TmntBig42HeaderProbe {
    uint64_t fileSize = 0;
    uint32_t version = 0;
    uint32_t fileCount = 0;
    uint32_t directoryCount = 0;
    uint32_t offsetTableSize = 0;
    uint32_t offsetTableOffset = 0;
    uint32_t variantMarker = 0;
    bool headerConsistent = false;
    bool entriesComplete = false;
    std::vector<TmntBig42Entry> entries;
    std::vector<std::string> warnings;
};

/**
 * Read-only candidate index reader for the user's observed TMNT PC BIG header.
 * It accepts the locally observed version-42 header contract and validates all
 * table/data ranges before reporting names and sizes. It never reads payloads.
 */
class TmntBig42Reader {
public:
    TmntBig42Reader() = default;
    ~TmntBig42Reader();
    TmntBig42Reader(const TmntBig42Reader&) = delete;
    TmntBig42Reader& operator=(const TmntBig42Reader&) = delete;

    bool openFd(int sourceFd, uint64_t sizeHint, std::string& error);
    bool probeHeader(TmntBig42HeaderProbe& out, std::string& error);

private:
    bool readAt(uint64_t offset, void* destination, size_t length) const;
    int fd_ = -1;
    uint64_t fileSize_ = 0;
    bool opened_ = false;
};

} // namespace tmnt::resources
