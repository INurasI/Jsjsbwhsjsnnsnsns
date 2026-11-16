#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace tmnt::resources {

struct Ps2IsoBulkScanSummary {
    uint32_t indexedResources = 0;
    uint32_t resourcesRead = 0;
    uint32_t resourcesDecoded = 0;
    uint32_t fileEntryStreamsParsed = 0;
    uint64_t storedBytesIndexed = 0;
    uint64_t decodedBytesScanned = 0;
    uint64_t fileEntryCount = 0;
    uint64_t namedGameObjectCount = 0;
    uint32_t geoCandidates = 0;
    uint32_t geoDecoded = 0;
    uint64_t geoVertices = 0;
    uint64_t geoTriangles = 0;
    uint32_t resourcesSkippedByLimits = 0;
    uint32_t resourcesWithErrors = 0;
    uint64_t omittedReportLines = 0;
};

// Bounded one-pass catalog of every indexed TURTLES.BF resource. The scanner
// decodes each resource only in memory, records its complete FileEntry index,
// names candidate game objects, validates every type-1 GEO payload it can, and
// discards each resource before moving on. It never extracts or modifies the ISO.
class Ps2IsoBulkScanner {
public:
    static constexpr uint32_t kMaxStoredResourceBytes = 16u * 1024u * 1024u;
    static constexpr size_t kMaxDecodedResourceBytes = 64u * 1024u * 1024u;
    static constexpr size_t kMaxReportBytes = 12u * 1024u * 1024u;

    bool scanFd(int isoFd, uint64_t isoBytes, std::string& report,
                Ps2IsoBulkScanSummary& summary, std::string& error) const;
};

} // namespace tmnt::resources
