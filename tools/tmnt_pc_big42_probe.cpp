#include "resources/tmnt_big42_reader.h"
#include "resources/tmnt_pc_world_reader.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fcntl.h>
#include <iomanip>
#include <iostream>
#include <map>
#include <string>
#include <unistd.h>
#include <vector>

namespace {
std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}
std::string extensionOf(const std::string& path) {
    const size_t slash = path.find_last_of('/');
    const size_t dot = path.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return "[no extension]";
    return lower(path.substr(dot));
}
std::string hexBytes(const std::vector<uint8_t>& bytes, size_t limit) {
    std::string result;
    for (size_t i = 0; i < std::min<size_t>(bytes.size(), limit); ++i) {
        if (i) result.push_back(' ');
        constexpr char digits[] = "0123456789abcdef";
        result.push_back(digits[bytes[i] >> 4]);
        result.push_back(digits[bytes[i] & 15]);
    }
    return result.empty() ? "[empty]" : result;
}
}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: tmnt_pc_big42_probe <turtles.bf>\n";
        return 2;
    }
    const int fd = ::open(argv[1], O_RDONLY | O_CLOEXEC);
    if (fd < 0) { std::cerr << "cannot open archive read-only\n"; return 2; }
    tmnt::resources::TmntBig42Reader reader;
    std::string error;
    if (!reader.openFd(fd, UINT64_MAX, error)) {
        ::close(fd); std::cerr << "open failed: " << error << '\n'; return 1;
    }
    ::close(fd);
    tmnt::resources::TmntBig42Index index;
    if (!reader.readIndex(index, error)) {
        std::cerr << "index failed: " << error << '\n'; return 1;
    }

    std::map<std::string, uint32_t> extensions;
    std::map<std::string, uint32_t> prefixes;
    uint32_t wowCandidates = 0, wowParsed = 0, wowMagicMismatch = 0;
    uint32_t readErrors = 0;
    uint64_t payloadBytes = 0, largestPayload = 0;
    struct Interesting { uint32_t index; uint32_t key; uint32_t size; std::string path; std::string prefix; std::string result; };
    std::vector<Interesting> interesting;

    for (const auto& entry : index.entries) {
        ++extensions[extensionOf(entry.path)];
        if (!entry.dataRangeValid) { ++readErrors; continue; }
        payloadBytes += entry.payloadSize;
        largestPayload = std::max<uint64_t>(largestPayload, entry.payloadSize);
        std::vector<uint8_t> prefix;
        if (!reader.readPayloadPrefix(entry, 16, prefix, error)) { ++readErrors; continue; }
        ++prefixes[hexBytes(prefix, 4)];

        const std::string ext = extensionOf(entry.path);
        const std::string loweredName = lower(entry.name);
        const bool candidate = ext == ".wow" || ext == ".geo" || ext == ".gao" ||
                               ext == ".obj" || ext == ".dds" || ext == ".mft" ||
                               ext == ".mgb" || loweredName.find("_wow") != std::string::npos;
        if (candidate && interesting.size() < 1000) {
            interesting.push_back({entry.index, entry.key, entry.payloadSize, entry.path,
                                   hexBytes(prefix, 16), "prefix-only"});
        }
        if (lower(entry.name).find("_wow") != std::string::npos) {
            ++wowCandidates;
            std::vector<uint8_t> wowPrefix;
            if (!reader.readPayloadPrefix(entry, tmnt::resources::TmntPcWorldReader::kHeaderBytes,
                                          wowPrefix, error)) {
                ++readErrors;
                continue;
            }
            tmnt::resources::TmntPcWowHeader world{};
            std::string worldError;
            if (tmnt::resources::TmntPcWorldReader::parseWowHeader(wowPrefix.data(), wowPrefix.size(),
                                                                   world, worldError)) {
                ++wowParsed;
                if (interesting.size() < 1000)
                    interesting.push_back({entry.index, entry.key, entry.payloadSize, entry.path,
                                           hexBytes(wowPrefix, 16), "WOW v3 header parsed"});
            } else {
                if (worldError == "WOW magic mismatch") ++wowMagicMismatch;
                if (interesting.size() < 1000)
                    interesting.push_back({entry.index, entry.key, entry.payloadSize, entry.path,
                                           hexBytes(wowPrefix, 16), worldError});
            }
        }
    }

    std::cout << "# Read-only PC BIG v42 archive probe\n\n"
              << "This report reads the index and four-byte payload prefixes only; it does not extract files, "
                 "decompress payloads, or execute game code.\n\n"
              << "## Index validation\n\n"
              << "- Archive bytes: " << index.fileSize << "\n"
              << "- Version: " << index.version << "\n"
              << "- Entries listed: " << index.entries.size() << " / " << index.fileCount << "\n"
              << "- Complete index: " << (index.entriesComplete ? "yes" : "no") << "\n"
              << "- Valid payload ranges: " << index.validDataRanges << "\n"
              << "- Recorded sizes matching block prefixes: " << index.recordedSizeMatches << "\n"
              << "- Sum of stored payload lengths (not archive footprint): " << payloadBytes << "\n"
              << "- Largest stored payload: " << largestPayload << " bytes\n"
              << "- Prefix/range read errors: " << readErrors << "\n\n"
              << "## File extension counts\n\n| Extension | Entries |\n|---|---:|\n";
    for (const auto& [ext, count] : extensions) std::cout << '|' << ext << '|' << count << "|\n";

    std::cout << "\n## First four payload-byte frequencies\n\n| Bytes | Count |\n|---|---:|\n";
    for (const auto& [magic, count] : prefixes) std::cout << '|' << magic << '|' << count << "|\n";
    std::cout << "\n## WOW candidate probe\n\n"
              << "- `_wow` names checked: " << wowCandidates << "\n"
              << "- Expected `.wow` v3 headers parsed: " << wowParsed << "\n"
              << "- WOW magic mismatches: " << wowMagicMismatch << "\n\n"
              << "## Named geometry, material, and world candidates (first 16 payload bytes only)\n\n"
              << "| Entry | Key | Bytes | Path | First 16 bytes | Probe |\n|---:|---:|---:|---|---|---|\n";
    for (const auto& item : interesting) {
        std::cout << '|' << item.index << "|0x" << std::hex << item.key << std::dec << '|'
                  << item.size << '|' << item.path << '|' << item.prefix << '|' << item.result << "|\n";
    }
    for (const auto& warning : index.warnings) std::cerr << "warning: " << warning << '\n';
    return index.entriesComplete && index.validDataRanges == index.entries.size() ? 0 : 3;
}
