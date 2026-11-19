#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::resources {

struct TmntPcFileEntry {
    uint32_t index = 0;
    uint32_t key = 0;
    uint32_t type = 0;
    uint32_t payloadSize = 0;
    size_t recordOffset = 0;
    size_t payloadOffset = 0;
};

/** Bounds-checked reader for the FileEntry stream observed in decoded TMNT PC .bin resources. */
class TmntPcFileEntryReader {
public:
    static constexpr uint32_t kObservedMagic = 0xeeffc099;
    static constexpr size_t kHeaderBytes = 12;
    static constexpr size_t kMaxEntries = 250000;

    bool read(const uint8_t* data, size_t dataBytes,
              std::vector<TmntPcFileEntry>& entries,
              std::string& error,
              size_t maxEntries = kMaxEntries) const;
};

} // namespace tmnt::resources
