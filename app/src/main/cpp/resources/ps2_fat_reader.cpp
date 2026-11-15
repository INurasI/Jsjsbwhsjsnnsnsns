#include "ps2_fat_reader.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <unistd.h>

namespace tmnt::resources {
namespace {
uint32_t le32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
bool readExactAt(int fd, uint64_t offset, void* target, size_t bytes) {
    auto* out = static_cast<uint8_t*>(target);
    size_t done = 0;
    while (done < bytes) {
        const ssize_t count = ::pread(fd, out + done, bytes - done, static_cast<off_t>(offset + done));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return false;
        done += static_cast<size_t>(count);
    }
    return true;
}
bool safeRelativePath(const std::string& path) {
    if (path.empty() || path.front() == '/' || path.front() == '\\') return false;
    if (path.size() >= 2 && path[1] == ':') return false;
    size_t start = 0;
    while (start <= path.size()) {
        const size_t end = path.find_first_of("/\\", start);
        const std::string part = path.substr(start, end == std::string::npos ? end : end - start);
        if (part == "..") return false;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return true;
}
}

bool Ps2FatReader::parseFd(int fd, uint64_t tableSize, Ps2FatReport& out, std::string& error) const {
    out = Ps2FatReport{};
    out.tableBytes = tableSize;
    if (fd < 0) { error = "invalid SOUNDPS2.FAT descriptor"; return false; }
    if (tableSize < 20) { error = "SOUNDPS2.FAT is shorter than one record"; return false; }
    if (tableSize > kMaxTableBytes) { error = "SOUNDPS2.FAT exceeds the 64 MiB parser limit"; return false; }

    uint64_t position = 0;
    while (position < tableSize) {
        if (out.entries.size() >= kMaxEntries) {
            error = "SOUNDPS2.FAT exceeds the 100000-entry parser limit";
            return false;
        }
        if (tableSize - position < 20) {
            error = "truncated FAT record header at byte " + std::to_string(position);
            return false;
        }
        uint8_t header[20]{};
        if (!readExactAt(fd, position, header, sizeof(header))) {
            error = "failed to read FAT record header at byte " + std::to_string(position);
            return false;
        }
        const uint32_t recordOffset = le32(header);
        const uint32_t dataOffset = le32(header + 4);
        const uint32_t dataSize = le32(header + 8);
        const uint32_t flags = le32(header + 12);
        const uint32_t nameBytes = le32(header + 16);
        if (recordOffset != position) {
            error = "record offset mismatch at byte " + std::to_string(position) +
                    " (header says " + std::to_string(recordOffset) + ")";
            return false;
        }
        if (nameBytes == 0 || nameBytes > 4096 || nameBytes > tableSize - position - 20) {
            error = "invalid path length at FAT record byte " + std::to_string(position);
            return false;
        }
        std::string name(nameBytes, '\0');
        if (!readExactAt(fd, position + 20, name.data(), nameBytes)) {
            error = "failed to read FAT path at byte " + std::to_string(position + 20);
            return false;
        }
        if (name.back() != '\0' || name.find('\0') != name.size() - 1) {
            error = "FAT path is not NUL-terminated at byte " + std::to_string(position + 20);
            return false;
        }
        name.pop_back();
        if (!safeRelativePath(name)) {
            error = "unsafe absolute or parent-traversal path in FAT record at byte " + std::to_string(position);
            return false;
        }
        if (uint64_t(dataOffset) + uint64_t(dataSize) > UINT32_MAX + uint64_t(1)) {
            error = "FAT data range overflows 32-bit offsets";
            return false;
        }
        Ps2FatEntry entry;
        entry.recordOffset = recordOffset;
        entry.dataOffset = dataOffset;
        entry.dataSize = dataSize;
        entry.flags = flags;
        entry.path = std::move(name);
        out.requiredBigBytes = std::max(out.requiredBigBytes, uint64_t(dataOffset) + dataSize);
        out.entries.push_back(std::move(entry));
        position += 20 + nameBytes;
    }
    out.entriesParsed = out.entries.size();
    return true;
}

std::string Ps2FatReader::formatReport(const Ps2FatReport& report, uint64_t bigSize,
                                       size_t maxVisibleEntries) {
    std::ostringstream out;
    out << "PS2 SOUNDPS2.FAT index report\n"
        << "table_bytes=" << report.tableBytes << " entries=" << report.entriesParsed
        << " required_big_bytes=" << report.requiredBigBytes << "\n";
    if (bigSize == UINT64_MAX) out << "SOUNDPS2.BIG=not found\n";
    else out << "SOUNDPS2.BIG_bytes=" << bigSize << "\n"
             << "big_range_check=" << (bigSize >= report.requiredBigBytes ? "pass" : "FAIL: BIG is shorter than FAT data ranges") << "\n";
    out << "index\tdata_offset\tbytes\tflags\tpath\n";
    const size_t visible = std::min(report.entries.size(), maxVisibleEntries);
    for (size_t i = 0; i < visible; ++i) {
        const auto& e = report.entries[i];
        std::string path = e.path;
        std::replace(path.begin(), path.end(), '\n', ' ');
        std::replace(path.begin(), path.end(), '\r', ' ');
        out << i << '\t' << e.dataOffset << '\t' << e.dataSize << '\t' << e.flags << '\t' << path << '\n';
    }
    if (visible < report.entries.size()) out << "... " << (report.entries.size() - visible) << " entries omitted\n";
    return out.str();
}
} // namespace tmnt::resources
