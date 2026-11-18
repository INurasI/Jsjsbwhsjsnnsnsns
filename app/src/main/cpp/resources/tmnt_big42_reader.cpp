#include "tmnt_big42_reader.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <set>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace tmnt::resources {
namespace {
constexpr uint64_t kHeaderSize = 68;
constexpr uint32_t kObservedVersion = 42;
constexpr uint32_t kMaxRecords = 1'000'000;
constexpr uint64_t kMaxIndexBytes = 32ULL * 1024 * 1024;

uint32_t le32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
           (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
bool rangeFits(uint64_t offset, uint64_t length, uint64_t size) {
    return offset <= size && length <= size - offset;
}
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

bool TmntBig42Reader::probeHeader(TmntBig42HeaderProbe& out, std::string& error) {
    out = TmntBig42HeaderProbe{};
    if (!opened_) { error = "archive is not open"; return false; }
    if (fileSize_ < kHeaderSize) { error = "truncated 68-byte header"; return false; }
    std::array<uint8_t, kHeaderSize> h{};
    if (!readAt(0, h.data(), h.size())) { error = "header read failed"; return false; }
    if (std::memcmp(h.data(), "BIG\0", 4) != 0) { error = "not a BIG signature"; return false; }

    out.fileSize = fileSize_;
    out.version = le32(h.data() + 4);
    out.fileCount = le32(h.data() + 8);
    out.directoryCount = le32(h.data() + 12);
    out.offsetTableSize = le32(h.data() + 32);
    out.variantMarker = le32(h.data() + 40);
    out.offsetTableOffset = le32(h.data() + 52);
    if (out.version != kObservedVersion) {
        error = "unsupported BIG version; observed layout is only a version-42 candidate";
        return false;
    }
    if (out.fileCount > kMaxRecords || out.directoryCount > kMaxRecords) {
        error = "record count exceeds safe limit"; return false;
    }

    // The candidate contract follows the observed metadata only: two repeated
    // counts, an offset of 68 and offsetTableSize=0x31020 on turtles.bf.
    // Validate but do not presume directory/file layouts from unrelated games.
    const uint32_t repeatedFileCount = le32(h.data() + 44);
    const uint32_t repeatedDirectoryCount = le32(h.data() + 48);
    out.headerConsistent = out.offsetTableOffset == kHeaderSize &&
        out.fileCount == repeatedFileCount && out.directoryCount == repeatedDirectoryCount;
    if (!out.headerConsistent) {
        out.warnings.emplace_back("observed count/offset invariants differ; no index interpretation attempted");
        return true;
    }
    if (out.fileCount == 0) { out.entriesComplete = true; return true; }
    if (out.offsetTableSize < 4 || out.offsetTableSize > kMaxIndexBytes ||
        !rangeFits(out.offsetTableOffset, out.offsetTableSize, fileSize_)) {
        out.warnings.emplace_back("candidate offset-table range is invalid; payloads not inspected");
        return true;
    }

    // Preserve a strict diagnostic-only boundary until the actual table schema
    // has been evidenced: expose header invariants, not guessed file records.
    out.warnings.emplace_back("BIG v42 header validated; record-table encoding remains unconfirmed");
    return true;
}

} // namespace tmnt::resources
