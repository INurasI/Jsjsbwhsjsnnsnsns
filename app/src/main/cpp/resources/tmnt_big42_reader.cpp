#include "tmnt_big42_reader.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <functional>
#include <limits>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace tmnt::resources {
namespace {
constexpr uint64_t kHeaderSize = 68;
constexpr uint32_t kObservedVersion = 42;
constexpr uint32_t kFileRecordSize = 0x7c; // 0x54 base + 0x28 for BIG 0x2a
constexpr uint32_t kMaxRecords = 1'000'000;
constexpr size_t kMaxFolderDepth = 128;

uint32_t le32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
           (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
bool rangeFits(uint64_t offset, uint64_t length, uint64_t size) {
    return offset <= size && length <= size - offset;
}
bool checkedMultiply(uint64_t a, uint64_t b, uint64_t& result) {
    if (b != 0 && a > UINT64_MAX / b) return false;
    result = a * b;
    return true;
}
bool checkedAdd(uint64_t a, uint64_t b, uint64_t& result) {
    if (a > UINT64_MAX - b) return false;
    result = a + b;
    return true;
}

std::string decodeName(const uint8_t* data, size_t size) {
    size_t length = 0;
    while (length < size && data[length] != 0) ++length;
    std::string out;
    out.reserve(length);
    for (size_t i = 0; i < length; ++i) {
        const uint8_t c = data[i];
        if (c < 0x20 || c == 0x7f || c >= 0x80) out.push_back('_');
        else if (c == '/' || c == '\\') out.push_back('_');
        else out.push_back(static_cast<char>(c));
    }
    while (!out.empty() && (out == "." || out == "..")) out.pop_back();
    return out;
}

struct Range { uint64_t begin; uint64_t end; const char* label; };
}

TmntBig42Reader::~TmntBig42Reader() {
    if (fd_ >= 0) ::close(fd_);
}

bool TmntBig42Reader::openFd(int sourceFd, uint64_t sizeHint, std::string& error) {
    if (sourceFd < 0) { error = "invalid file descriptor"; return false; }
    const int fd = ::fcntl(sourceFd, F_DUPFD_CLOEXEC, 0);
    if (fd < 0) { error = "cannot duplicate file descriptor"; return false; }
    struct stat st{};
    if (::fstat(fd, &st) != 0 || st.st_size < 0) {
        ::close(fd); error = "cannot stat file descriptor"; return false;
    }
    const uint64_t actual = static_cast<uint64_t>(st.st_size);
    if (actual != 0 && sizeHint != UINT64_MAX && actual != sizeHint) {
        ::close(fd); error = "file size hint mismatch"; return false;
    }
    if (fd_ >= 0) ::close(fd_);
    fd_ = fd;
    fileSize_ = sizeHint == UINT64_MAX ? actual : sizeHint;
    opened_ = true;
    return true;
}

bool TmntBig42Reader::readAt(uint64_t offset, void* destination, size_t length) const {
    if (!opened_ || fd_ < 0 || !rangeFits(offset, length, fileSize_) ||
        offset > static_cast<uint64_t>(std::numeric_limits<off_t>::max())) return false;
    size_t done = 0;
    while (done < length) {
        const ssize_t n = ::pread(fd_, static_cast<uint8_t*>(destination) + done,
                                  length - done, static_cast<off_t>(offset + done));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        done += static_cast<size_t>(n);
    }
    return true;
}

bool TmntBig42Reader::readIndex(TmntBig42Index& out, std::string& error, size_t maxEntries) {
    out = TmntBig42Index{};
    if (!opened_) { error = "archive is not open"; return false; }
    if (fileSize_ < kHeaderSize) { error = "truncated 68-byte header"; return false; }

    std::array<uint8_t, kHeaderSize> h{};
    if (!readAt(0, h.data(), h.size())) { error = "header read failed"; return false; }
    if (std::memcmp(h.data(), "BIG\0", 4) != 0) { error = "not a BIG signature"; return false; }

    out.fileSize = fileSize_;
    out.version = le32(h.data() + 4);
    out.fileCount = le32(h.data() + 8);
    out.directoryCount = le32(h.data() + 12);
    out.skipCount = le32(h.data() + 32);
    out.fileIndexCount = le32(h.data() + 36);
    out.startResourceKey = le32(h.data() + 40);
    const uint32_t headerFileCount = le32(h.data() + 44);
    const uint32_t headerDirectoryCount = le32(h.data() + 48);
    out.listingOffset = le32(h.data() + 52);
    if (out.version != kObservedVersion) {
        error = "unsupported BIG version; only the observed version-42 candidate is supported";
        return false;
    }
    if (out.fileCount > kMaxRecords || out.directoryCount > kMaxRecords || out.skipCount > kMaxRecords) {
        error = "header count exceeds safe reader limit";
        return false;
    }
    if (out.fileIndexCount != 1) {
        error = "multi-part BIG file indexes are not supported";
        return false;
    }

    // A single file-index descriptor follows the first 44 bytes. Its fields are
    // repeated file/dir counts, listing offset, next-descriptor sentinel, and
    // two version-specific values. Only the observed single-descriptor form is
    // interpreted; count/offset mismatches are rejected before table reads.
    std::array<uint8_t, 24> descriptor{};
    if (!readAt(44, descriptor.data(), descriptor.size())) {
        error = "file-index descriptor read failed";
        return false;
    }
    const uint32_t descriptorFiles = le32(descriptor.data());
    const uint32_t descriptorDirectories = le32(descriptor.data() + 4);
    const uint32_t descriptorListingOffset = le32(descriptor.data() + 8);
    const uint32_t nextDescriptor = le32(descriptor.data() + 12);
    out.headerConsistent = headerFileCount == out.fileCount &&
        headerDirectoryCount == out.directoryCount &&
        descriptorFiles == out.fileCount && descriptorDirectories == out.directoryCount &&
        descriptorListingOffset == out.listingOffset && out.listingOffset == kHeaderSize &&
        nextDescriptor == 0xffffffffu;
    if (!out.headerConsistent) {
        error = "BIG v42 candidate count/descriptor invariants mismatch";
        return false;
    }

    uint64_t listingBytes = 0, fileSkipBytes = 0, recordSkipBytes = 0;
    if (!checkedMultiply(out.fileCount, 8, listingBytes) ||
        !checkedMultiply(out.skipCount, 8, fileSkipBytes) ||
        !checkedMultiply(out.skipCount, kFileRecordSize, recordSkipBytes)) {
        error = "BIG v42 table arithmetic overflow";
        return false;
    }
    out.fileRecordsOffset = 0;
    if (!checkedAdd(out.listingOffset, fileSkipBytes, out.fileRecordsOffset) ||
        !checkedAdd(out.fileRecordsOffset, recordSkipBytes, out.directoryRecordsOffset)) {
        error = "BIG v42 record table offset overflow";
        return false;
    }
    uint64_t fileRecordBytes = 0, directoryRecordBytes = 0;
    if (!checkedMultiply(out.fileCount, kFileRecordSize, fileRecordBytes) ||
        !checkedMultiply(out.directoryCount, kFileRecordSize, directoryRecordBytes)) {
        error = "BIG v42 record table size overflow";
        return false;
    }

    const Range ranges[] = {
        {out.listingOffset, uint64_t(out.listingOffset) + listingBytes, "file list"},
        {out.fileRecordsOffset, out.fileRecordsOffset + fileRecordBytes, "file records"},
        {out.directoryRecordsOffset, out.directoryRecordsOffset + directoryRecordBytes, "directory records"}
    };
    for (const auto& range : ranges) {
        if (range.end < range.begin || !rangeFits(range.begin, range.end - range.begin, fileSize_)) {
            error = std::string("BIG v42 ") + range.label + " table is outside archive";
            return false;
        }
    }
    std::array<Range, 3> ordered{ranges[0], ranges[1], ranges[2]};
    std::sort(ordered.begin(), ordered.end(), [](const Range& a, const Range& b) { return a.begin < b.begin; });
    for (size_t i = 1; i < ordered.size(); ++i) {
        if (ordered[i].begin < ordered[i - 1].end) {
            error = std::string("BIG v42 ") + ordered[i - 1].label + " overlaps " + ordered[i].label;
            return false;
        }
    }

    struct Directory { uint32_t parent; std::string name; };
    std::vector<Directory> directories;
    directories.reserve(out.directoryCount);
    std::array<uint8_t, kFileRecordSize> record{};
    for (uint32_t i = 0; i < out.directoryCount; ++i) {
        const uint64_t at = out.directoryRecordsOffset + uint64_t(i) * kFileRecordSize;
        if (!readAt(at, record.data(), record.size())) {
            error = "directory record read failed";
            return false;
        }
        directories.push_back({le32(record.data() + 16), decodeName(record.data() + 20, 64)});
    }

    auto directoryPath = [&directories](uint32_t id, std::string& path) {
        std::vector<uint32_t> chain;
        std::vector<bool> seen(directories.size(), false);
        while (id != 0xffffffffu) {
            if (id >= directories.size() || chain.size() >= kMaxFolderDepth || seen[id]) return false;
            seen[id] = true;
            chain.push_back(id);
            id = directories[id].parent;
        }
        for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
            const std::string& name = directories[*it].name;
            if (name.empty()) continue;
            if (!path.empty()) path.push_back('/');
            path += name;
        }
        return true;
    };

    out.entries.reserve(std::min<size_t>(out.fileCount, maxEntries));
    for (uint32_t i = 0; i < out.fileCount && out.entries.size() < maxEntries; ++i) {
        uint8_t listing[8]{};
        if (!readAt(uint64_t(out.listingOffset) + uint64_t(i) * 8, listing, sizeof(listing))) {
            error = "file listing record read failed";
            return false;
        }
        const uint64_t recordAt = out.fileRecordsOffset + uint64_t(i) * kFileRecordSize;
        if (!readAt(recordAt, record.data(), record.size())) {
            error = "file metadata record read failed";
            return false;
        }

        TmntBig42Entry entry;
        entry.index = i;
        entry.dataOffset = le32(listing);
        entry.key = le32(listing + 4);
        entry.recordedSize = le32(record.data());
        entry.directoryIndex = le32(record.data() + 12);
        entry.name = decodeName(record.data() + 20, 64);
        if (entry.name.empty()) entry.name = "resource_" + std::to_string(entry.key);
        if (entry.directoryIndex != 0xffffffffu &&
            !directoryPath(entry.directoryIndex, entry.path)) {
            entry.diagnostic = "invalid/cyclic directory parent chain";
        }
        if (!entry.path.empty()) entry.path.push_back('/');
        entry.path += entry.name;

        uint8_t sizeBytes[4]{};
        if (readAt(entry.dataOffset, sizeBytes, sizeof(sizeBytes))) {
            entry.payloadSize = le32(sizeBytes);
            if (rangeFits(uint64_t(entry.dataOffset) + 4, entry.payloadSize, fileSize_)) {
                entry.dataRangeValid = true;
                ++out.validDataRanges;
                if (entry.recordedSize == entry.payloadSize) ++out.recordedSizeMatches;
            } else {
                entry.diagnostic = "resource size prefix extends beyond archive";
            }
        } else {
            entry.diagnostic = "resource size prefix outside archive";
        }
        out.entries.push_back(std::move(entry));
    }
    out.entriesComplete = out.entries.size() == out.fileCount;
    if (!out.entriesComplete) {
        out.warnings.emplace_back("entry output limited to " + std::to_string(out.entries.size()) +
                                  " of " + std::to_string(out.fileCount));
    }
    if (out.validDataRanges != out.entries.size()) {
        out.warnings.emplace_back(std::to_string(out.entries.size() - out.validDataRanges) +
                                  " resource data prefixes failed bounds validation");
    }
    if (out.recordedSizeMatches != out.entries.size()) {
        out.warnings.emplace_back(std::to_string(out.entries.size() - out.recordedSizeMatches) +
                                  " recorded sizes differ from resource block prefixes");
    }
    out.warnings.emplace_back("BIG v42 candidate index decoded; verify names and offsets against the user's retail archive");
    return true;
}

bool TmntBig42Reader::readPayload(const TmntBig42Entry& entry, std::vector<uint8_t>& out,
                                  std::string& error) const {
    out.clear();
    if (!opened_) { error = "archive is not open"; return false; }
    if (!entry.dataRangeValid) { error = "resource data range was not validated"; return false; }
    if (entry.payloadSize > kMaxResourceBytes) {
        // Name the size that was asked for, not the constant: "exceeds the cap" cannot be acted on, while
        // "this resource is 91 MiB" says whether the budget is wrong or the design (streaming) is.
        error = "resource is " + std::to_string(entry.payloadSize) + " stored bytes, above the " +
                std::to_string(kMaxResourceBytes) + " byte materialization budget; streaming is required";
        return false;
    }

    uint8_t sizeBytes[4]{};
    if (!rangeFits(entry.dataOffset, sizeof(sizeBytes), fileSize_) ||
        !readAt(entry.dataOffset, sizeBytes, sizeof(sizeBytes))) {
        error = "resource size prefix read failed";
        return false;
    }
    if (le32(sizeBytes) != entry.payloadSize) {
        error = "resource size prefix changed since index validation";
        return false;
    }
    const uint64_t payloadOffset = uint64_t(entry.dataOffset) + sizeof(sizeBytes);
    if (!rangeFits(payloadOffset, entry.payloadSize, fileSize_)) {
        error = "resource payload extends beyond archive";
        return false;
    }
    out.resize(entry.payloadSize);
    if (entry.payloadSize != 0 && !readAt(payloadOffset, out.data(), entry.payloadSize)) {
        out.clear();
        error = "resource payload read failed";
        return false;
    }
    return true;
}

bool TmntBig42Reader::readPayloadPrefix(const TmntBig42Entry& entry, size_t maxBytes,
                                        std::vector<uint8_t>& out, std::string& error) const {
    out.clear();
    constexpr size_t kMaxPrefixBytes = 1024 * 1024;
    if (!opened_) { error = "archive is not open"; return false; }
    if (!entry.dataRangeValid) { error = "resource data range was not validated"; return false; }
    if (maxBytes > kMaxPrefixBytes) { error = "resource prefix request exceeds 1 MiB safety cap"; return false; }
    const size_t length = std::min<size_t>(maxBytes, entry.payloadSize);
    const uint64_t payloadOffset = uint64_t(entry.dataOffset) + 4;
    if (!rangeFits(entry.dataOffset, 4, fileSize_) ||
        !rangeFits(payloadOffset, entry.payloadSize, fileSize_) ||
        !rangeFits(payloadOffset, length, fileSize_)) {
        error = "resource prefix extends beyond archive";
        return false;
    }
    out.resize(length);
    if (length != 0 && !readAt(payloadOffset, out.data(), length)) {
        out.clear(); error = "resource prefix read failed"; return false;
    }
    return true;
}

} // namespace tmnt::resources
