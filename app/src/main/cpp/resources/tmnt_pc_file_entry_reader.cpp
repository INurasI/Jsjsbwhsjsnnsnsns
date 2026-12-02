#include "tmnt_pc_file_entry_reader.h"

#include <algorithm>
#include <new>

namespace tmnt::resources {
namespace {
uint32_t readLe32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
           (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
}

bool TmntPcFileEntryReader::read(const uint8_t* data, size_t dataBytes,
                                 std::vector<TmntPcFileEntry>& entries,
                                 std::string& error,
                                 size_t maxEntries) const {
    entries.clear();
    error.clear();
    if (!data || dataBytes < kHeaderBytes) {
        error = "decoded PC resource is shorter than one FileEntry header";
        return false;
    }
    maxEntries = std::min(maxEntries, kMaxEntries);
    if (maxEntries == 0) {
        error = "FileEntry count limit must be positive";
        return false;
    }

    size_t pos = 0;
    try {
        while (pos < dataBytes) {
            const size_t remaining = dataBytes - pos;
            if (remaining < kHeaderBytes) {
                error = "decoded PC resource ends with a partial FileEntry header";
                entries.clear();
                return false;
            }
            if (entries.size() >= maxEntries) {
                error = "decoded PC resource exceeds the FileEntry count limit";
                entries.clear();
                return false;
            }

            const uint32_t payloadBytes = readLe32(data + pos);
            const uint32_t magic = readLe32(data + pos + 4);
            const uint32_t key = readLe32(data + pos + 8);
            if (magic != kObservedMagic) {
                error = "decoded PC resource has an unknown FileEntry marker";
                entries.clear();
                return false;
            }
            if (payloadBytes > remaining - kHeaderBytes) {
                error = "FileEntry payload extends beyond the decoded PC resource";
                entries.clear();
                return false;
            }

            const size_t payloadOffset = pos + kHeaderBytes;
            const uint32_t type = payloadBytes >= 4 ? readLe32(data + payloadOffset) : 0;
            entries.push_back({static_cast<uint32_t>(entries.size()), key, type,
                               payloadBytes, pos, payloadOffset});
            pos = payloadOffset + payloadBytes;
        }
    } catch (const std::bad_alloc&) {
        entries.clear();
        error = "FileEntry index allocation failed";
        return false;
    }

    if (entries.empty()) {
        error = "decoded PC resource contains no FileEntry records";
        return false;
    }
    return true;
}

} // namespace tmnt::resources
