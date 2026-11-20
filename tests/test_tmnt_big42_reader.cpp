#include "resources/tmnt_big42_reader.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include <fcntl.h>
#include <unistd.h>

using namespace tmnt::resources;
namespace fs = std::filesystem;

static void put32(std::vector<uint8_t>& b, size_t at, uint32_t v) {
    b.at(at) = uint8_t(v);
    b.at(at + 1) = uint8_t(v >> 8);
    b.at(at + 2) = uint8_t(v >> 16);
    b.at(at + 3) = uint8_t(v >> 24);
}
static void putName(std::vector<uint8_t>& b, size_t at, const std::string& value) {
    assert(value.size() <= 64);
    std::memcpy(b.data() + at, value.data(), value.size());
}

static fs::path makeFile(const fs::path& dir, const std::string& name,
                         uint32_t version = 42, bool repeatCounts = true,
                         uint32_t skipCount = 4, uint32_t firstDataOffset = 2048) {
    constexpr uint32_t files = 2, dirs = 1, listOffset = 68, recordSize = 0x7c;
    const uint64_t fileTable = uint64_t(listOffset) + uint64_t(skipCount) * 8;
    const uint64_t dirTable = fileTable + uint64_t(skipCount) * recordSize;
    const uint64_t fixtureSize = std::max<uint64_t>(4096, dirTable + recordSize + 32);
    std::vector<uint8_t> b(static_cast<size_t>(fixtureSize), 0);
    b[0] = 'B'; b[1] = 'I'; b[2] = 'G';
    put32(b, 4, version);
    put32(b, 8, files);
    put32(b, 12, dirs);
    put32(b, 32, skipCount);
    put32(b, 36, 1);
    put32(b, 40, 0xcc00008e);
    put32(b, 44, repeatCounts ? files : files + 1);
    put32(b, 48, dirs);
    put32(b, 52, listOffset);
    put32(b, 56, 0xffffffff);

    // One file-index descriptor, followed by its offset/key listing.
    put32(b, listOffset, firstDataOffset);
    put32(b, listOffset + 4, 0x1001);
    put32(b, listOffset + 8, firstDataOffset + 32);
    put32(b, listOffset + 12, 0x1002);

    // Candidate 0x2a file record: size, neighbor links, folder, time, 64-byte name,
    // then the observed extension fields (4 + 32 + 4 bytes).
    put32(b, fileTable, 12);
    put32(b, fileTable + 12, 0);
    putName(b, fileTable + 20, "Leonardo.geo");
    put32(b, fileTable + recordSize, 8);
    put32(b, fileTable + recordSize + 12, 0);
    putName(b, fileTable + recordSize + 20, "Level01.gao");

    // Folder record's fifth DWORD is its parent; all-ones marks the root.
    put32(b, dirTable + 16, 0xffffffff);
    putName(b, dirTable + 20, "Models");

    // Resource blocks start with the stored-size prefix. Payload bytes remain opaque.
    if (firstDataOffset <= b.size() - 36) {
        put32(b, firstDataOffset, 12);
        for (uint32_t i = 0; i < 12; ++i) b[firstDataOffset + 4 + i] = uint8_t(0xa0 + i);
        put32(b, firstDataOffset + 32, 8);
    }

    const fs::path path = dir / name;
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
    return path;
}

static bool read(const fs::path& path, TmntBig42Index& result, std::string& error,
                 size_t limit = TmntBig42Reader::kDefaultMaxEntries) {
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    assert(fd >= 0);
    TmntBig42Reader reader;
    const bool opened = reader.openFd(fd, UINT64_MAX, error);
    ::close(fd);
    return opened && reader.readIndex(result, error, limit);
}

int main() {
    const fs::path dir = fs::temp_directory_path() / "tmnt_big42_reader_tests";
    fs::create_directories(dir);
    {
        TmntBig42Index index;
        std::string error;
        assert(read(makeFile(dir, "synthetic-v42.bf"), index, error));
        assert(index.version == 42 && index.fileCount == 2 && index.directoryCount == 1);
        assert(index.headerConsistent && index.entriesComplete && index.entries.size() == 2);
        assert(index.fileRecordsOffset == 100 && index.directoryRecordsOffset == 596);
        assert(index.validDataRanges == 2 && index.recordedSizeMatches == 2);
        assert(index.entries[0].key == 0x1001 && index.entries[0].recordedSize == 12);
        assert(index.entries[0].payloadSize == 12 && index.entries[0].dataRangeValid);
        assert(index.entries[0].path == "Models/Leonardo.geo");
        assert(index.entries[1].path == "Models/Level01.gao");
        const fs::path path = dir / "synthetic-v42.bf";
        const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
        assert(fd >= 0);
        TmntBig42Reader reader;
        assert(reader.openFd(fd, UINT64_MAX, error));
        ::close(fd);
        TmntBig42Index reread;
        assert(reader.readIndex(reread, error));
        std::vector<uint8_t> prefix;
        assert(reader.readPayloadPrefix(reread.entries[0], 16, prefix, error));
        assert(prefix.size() == 12);
        assert(prefix.front() == 0xa0 && prefix.back() == 0xab);
        std::vector<uint8_t> payload;
        assert(reader.readPayload(reread.entries[0], payload, error));
        assert(payload.size() == 12 && payload.front() == 0xa0 && payload.back() == 0xab);
        TmntBig42Entry oversized = reread.entries[0];
        oversized.payloadSize = TmntBig42Reader::kMaxResourceBytes + 1;
        assert(!reader.readPayload(oversized, payload, error));
        assert(payload.empty());
        // The message has to carry both numbers. "exceeds the cap" cannot be acted on from a device log,
        // while `resource is 67108865 stored bytes, above the 67108864 byte materialization budget` says
        // whether the budget is wrong or the design (streaming) is. Pinning the digits is what stops the
        // text decaying back into a bare constant name, and it survives the constant being retuned: the
        // budget moved 16 MiB -> 64 MiB after real levels started failing here, and an assertion on the old
        // literal would have had to be edited to match rather than telling anyone what happened.
        assert(error.find(std::to_string(TmntBig42Reader::kMaxResourceBytes)) != std::string::npos);
        assert(error.find(std::to_string(TmntBig42Reader::kMaxResourceBytes + 1)) != std::string::npos);
        assert(error.find("streaming is required") != std::string::npos);
        assert(!reader.readPayloadPrefix(reread.entries[0], 1024 * 1024 + 1, prefix, error));
        assert(error.find("1 MiB") != std::string::npos);
    }
    {
        TmntBig42Index index;
        std::string error;
        assert(!read(makeFile(dir, "unknown-version.bf", 43), index, error));
        assert(error.find("unsupported BIG version") != std::string::npos);
    }
    {
        TmntBig42Index index;
        std::string error;
        assert(!read(makeFile(dir, "inconsistent.bf", 42, false), index, error));
        assert(error.find("invariants mismatch") != std::string::npos);
    }
    {
        TmntBig42Index index;
        std::string error;
        assert(read(makeFile(dir, "bad-data-range.bf", 42, true, 4, 0xfffffff0), index, error));
        assert(index.entries.size() == 2 && index.validDataRanges == 1);
        assert(!index.entries[0].dataRangeValid);
        assert(index.entries[0].diagnostic.find("outside archive") != std::string::npos);
    }
    {
        const fs::path path = makeFile(dir, "truncated-table.bf", 42, true, 1000);
        fs::resize_file(path, 4096);
        TmntBig42Index index;
        std::string error;
        assert(!read(path, index, error));
        assert(error.find("table is outside archive") != std::string::npos);
    }
    {
        TmntBig42Index index;
        std::string error;
        assert(read(makeFile(dir, "limited.bf"), index, error, 1));
        assert(!index.entriesComplete && index.entries.size() == 1);
        assert(index.warnings.front().find("limited") != std::string::npos);
    }
    fs::remove_all(dir);
    std::cout << "TMNT BIG v42 candidate index tests: 6/6 passed\n";
}
