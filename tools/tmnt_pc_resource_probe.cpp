#include "resources/tmnt_big42_reader.h"
#include "resources/tmnt_pc_file_entry_reader.h"
#include "resources/tmnt_pc_resource_decoder.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fcntl.h>
#include <iostream>
#include <map>
#include <string>
#include <unistd.h>
#include <vector>

namespace {
constexpr uint64_t kMaxAggregateStoredBytes = 1024ull * 1024 * 1024;

std::string extensionOf(const std::string& path) {
    const size_t dot = path.find_last_of('.');
    if (dot == std::string::npos) return {};
    std::string extension = path.substr(dot);
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return extension;
}

std::string typeName(uint32_t type) {
    std::string result(4, '.');
    for (size_t i = 0; i < result.size(); ++i) {
        const uint8_t c = static_cast<uint8_t>(type >> (i * 8));
        if (c >= 0x20 && c <= 0x7e) result[i] = static_cast<char>(c);
    }
    return result;
}
}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: tmnt_pc_resource_probe <turtles.bf>\n";
        return 2;
    }
    const int fd = ::open(argv[1], O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        std::cerr << "cannot open PC BIG archive read-only\n";
        return 2;
    }

    tmnt::resources::TmntBig42Reader archive;
    std::string error;
    if (!archive.openFd(fd, UINT64_MAX, error)) {
        ::close(fd);
        std::cerr << "archive open failed: " << error << '\n';
        return 1;
    }
    ::close(fd);

    tmnt::resources::TmntBig42Index index;
    if (!archive.readIndex(index, error)) {
        std::cerr << "BIG v42 index failed: " << error << '\n';
        return 1;
    }

    tmnt::resources::TmntPcResourceDecoder decoder;
    tmnt::resources::TmntPcFileEntryReader fileEntries;
    uint64_t storedBytesRead = 0;
    size_t binCount = 0, decodedCount = 0, decodeFailures = 0;
    size_t fileEntryPasses = 0, fileEntryFailures = 0;
    size_t chunkCount = 0, decodedBytes = 0, opaqueTailBytes = 0, recordCount = 0;
    std::map<std::string, size_t> recognizedTypes;

    for (const auto& entry : index.entries) {
        if (extensionOf(entry.path) != ".bin") continue;
        ++binCount;
        if (entry.payloadSize > kMaxAggregateStoredBytes - storedBytesRead) {
            std::cerr << "aggregate stored-byte limit reached before all .bin entries were read\n";
            return 1;
        }

        std::vector<uint8_t> stored, decoded, opaqueTail;
        if (!archive.readPayload(entry, stored, error)) {
            ++decodeFailures;
            continue;
        }
        storedBytesRead += stored.size();
        tmnt::resources::TmntPcDecodeStats stats;
        if (!decoder.decode(stored.data(), stored.size(), decoded, opaqueTail, stats, error)) {
            ++decodeFailures;
            continue;
        }
        ++decodedCount;
        chunkCount += stats.chunkCount;
        decodedBytes += stats.decodedBytes;
        opaqueTailBytes += stats.opaqueTailBytes;

        std::vector<tmnt::resources::TmntPcFileEntry> records;
        if (!fileEntries.read(decoded.data(), decoded.size(), records, error)) {
            ++fileEntryFailures;
            continue;
        }
        ++fileEntryPasses;
        recordCount += records.size();
        for (const auto& record : records) {
            if (record.payloadSize >= 4) ++recognizedTypes[typeName(record.type)];
        }
    }

    std::cout << "PC BIG v42 entries=" << index.entries.size()
              << " .bin=" << binCount
              << " decoded=" << decodedCount
              << " decode_failures=" << decodeFailures << '\n'
              << "FileEntry_streams=" << fileEntryPasses
              << " FileEntry_failures=" << fileEntryFailures
              << " records=" << recordCount
              << " blocks=" << chunkCount << '\n'
              << "stored_bytes_read=" << storedBytesRead
              << " decoded_bytes=" << decodedBytes
              << " opaque_tail_bytes=" << opaqueTailBytes << '\n';
    for (const char* type : {".wow", ".gao", ".geo", ".mgb", ".mft"}) {
        const auto found = recognizedTypes.find(type);
        if (found != recognizedTypes.end()) {
            std::cout << "FileEntry type " << type << " count=" << found->second << '\n';
        }
    }
    return 0;
}
