#include "resources/tmnt_big42_reader.h"

#include <cassert>
#include <cstdint>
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

static fs::path makeFile(const fs::path& dir, const std::string& name,
                         uint32_t version = 42, bool consistent = true,
                         uint32_t tableSize = 0x31020) {
    const size_t fixtureSize = tableSize <= 0x31020 ? 68 + tableSize : 68;
    std::vector<uint8_t> b(fixtureSize, 0);
    b[0] = 'B'; b[1] = 'I'; b[2] = 'G';
    put32(b, 4, version);
    put32(b, 8, 1855);
    put32(b, 12, 5);
    put32(b, 32, tableSize);
    put32(b, 36, 1);
    put32(b, 40, 0xcc00008e);
    put32(b, 44, consistent ? 1855 : 1854);
    put32(b, 48, 5);
    put32(b, 52, 68);
    put32(b, 56, 0xffffffff);
    const fs::path path = dir / name;
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
    return path;
}

static bool read(const fs::path& path, TmntBig42HeaderProbe& result, std::string& error) {
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    assert(fd >= 0);
    TmntBig42Reader reader;
    const bool opened = reader.openFd(fd, UINT64_MAX, error);
    ::close(fd);
    return opened && reader.probeHeader(result, error);
}

int main() {
    const fs::path dir = fs::temp_directory_path() / "tmnt_big42_reader_tests";
    fs::create_directories(dir);
    {
        TmntBig42HeaderProbe index;
        std::string error;
        assert(read(makeFile(dir, "observed.bf"), index, error));
        assert(index.version == 42 && index.fileCount == 1855 && index.directoryCount == 5);
        assert(index.headerConsistent && index.entries.empty());
        assert(!index.entriesComplete);
        assert(!index.warnings.empty()); // deliberately no guessed index schema
    }
    {
        TmntBig42HeaderProbe index;
        std::string error;
        assert(!read(makeFile(dir, "unknown-version.bf", 43), index, error));
        assert(error.find("unsupported BIG version") != std::string::npos);
    }
    {
        TmntBig42HeaderProbe index;
        std::string error;
        assert(read(makeFile(dir, "inconsistent.bf", 42, false), index, error));
        assert(!index.headerConsistent && index.entries.empty());
    }
    {
        TmntBig42HeaderProbe index;
        std::string error;
        assert(read(makeFile(dir, "oversized-table.bf", 42, true, 0xffffffff), index, error));
        assert(index.headerConsistent && index.entries.empty());
        assert(index.warnings.back().find("invalid") != std::string::npos);
    }
    fs::remove_all(dir);
    std::cout << "TMNT BIG v42 candidate header tests: 4/4 passed\n";
}
