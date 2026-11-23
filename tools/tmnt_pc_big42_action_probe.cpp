// Asks whether the PS2 ActionKit reader (Ps2AnimationReader::decodeActionKit) understands PC action kits.
//
// Jade's FileEntry stream carries the same 0xEEFFC099 marker on PS2 and PC. A PC ACT_ActionKit record is a
// bounded array of u32 action keys that all name records of the same resource. The probe takes every record
// whose payload is a whole number of u32 words where most of the words name a record of the same resource, and
// hands it to the existing PS2 reader. The reader either returns clips, tracks and keys, or says why not. Only
// counts are written; no payload bytes are printed.
//
// Build: the CI build command with this file as the main source plus the PS2 animation and resource decoder
// sources. Run: probe <turtles.bf> [--out file.json] [--source-sha256 H] [--source-bytes N] | probe --self-test

#include "resources/ps2_animation_reader.h"
#include "resources/tmnt_big42_reader.h"
#include "resources/tmnt_pc_file_entry_reader.h"
#include "resources/tmnt_pc_resource_decoder.h"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

using namespace tmnt::resources;

namespace {

uint32_t le32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

struct ActionStats {
    uint64_t resources = 0;
    uint64_t candidates = 0;
    uint64_t accepted = 0;
    uint64_t rejected = 0;
    uint64_t clips = 0;
    uint64_t tracks = 0;
    uint64_t keys = 0;
    uint64_t unresolvedActions = 0;
    std::map<std::string, uint64_t> rejectReasons;
    std::map<std::string, uint64_t> acceptedByName;
};

// A candidate is a record of whole u32 words, at least two of them non-null, and at least 80% of the non-null
// words naming a record key in the same resource. Random payloads do not name keys, so this filter is loose
// on purpose and the reader decides.
bool looksLikeActionKit(const uint8_t* payload, size_t size, const std::unordered_set<uint32_t>& keys) {
    if (size < 8 || size % 4 != 0 || size / 4 > 4096) return false;
    size_t nonNull = 0, resolved = 0;
    for (size_t at = 0; at < size; at += 4) {
        const uint32_t word = le32(payload + at);
        if (word == 0 || word == 0xffffffffu) continue;
        ++nonNull;
        if (keys.count(word)) ++resolved;
    }
    return nonNull >= 2 && resolved * 10 >= nonNull * 8;
}

int runSelfTest() {
    // A decoded-looking stream of two records: a three-word kit naming two action records, then the actions.
    auto put32 = [](std::vector<uint8_t>& b, size_t at, uint32_t v) {
        for (int i = 0; i < 4; ++i) b[at + i] = uint8_t(v >> (8 * i));
    };
    std::unordered_set<uint32_t> keys{0x1001u, 0x1002u};
    std::vector<uint8_t> kit(12, 0);
    put32(kit, 0, 0x1001u);
    put32(kit, 4, 0x1002u);
    put32(kit, 8, 0xffffffffu);
    int failures = 0;
    if (!looksLikeActionKit(kit.data(), kit.size(), keys)) { ++failures; std::cerr << "kit not recognised\n"; }
    std::vector<uint8_t> noise(12, 0x5a);
    if (looksLikeActionKit(noise.data(), noise.size(), keys)) { ++failures; std::cerr << "noise recognised\n"; }
    std::vector<uint8_t> odd(10, 0);
    if (looksLikeActionKit(odd.data(), odd.size(), keys)) { ++failures; std::cerr << "odd size recognised\n"; }
    if (failures == 0) std::cout << "self-test ok\n";
    return failures == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    bool selfTest = false;
    std::string archive, outPath, sourceSha = "not supplied", sourceBytes = "0";
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--self-test") selfTest = true;
        else if (a == "--out" && i + 1 < argc) outPath = argv[++i];
        else if (a == "--source-sha256" && i + 1 < argc) sourceSha = argv[++i];
        else if (a == "--source-bytes" && i + 1 < argc) sourceBytes = argv[++i];
        else if (archive.empty()) archive = a;
    }
    if (selfTest) return runSelfTest();
    if (archive.empty()) { std::cerr << "usage: probe <turtles.bf> [--out f] | --self-test\n"; return 2; }

    const int fd = ::open(archive.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) { std::cerr << "cannot open archive\n"; return 2; }
    TmntBig42Reader reader;
    std::string error;
    const bool opened = reader.openFd(fd, UINT64_MAX, error);
    ::close(fd);
    if (!opened) { std::cerr << "archive rejected: " << error << "\n"; return 2; }
    TmntBig42Index index;
    if (!reader.readIndex(index, error)) { std::cerr << "index rejected: " << error << "\n"; return 2; }

    ActionStats stats;
    Ps2AnimationReader animation;
    for (const auto& entry : index.entries) {
        if (!entry.dataRangeValid) continue;
        std::vector<uint8_t> stored, decoded, opaqueTail;
        TmntPcDecodeStats decodeStats;
        std::vector<TmntPcFileEntry> records;
        if (!reader.readPayload(entry, stored, error)) continue;
        if (!TmntPcResourceDecoder().decode(stored.data(), stored.size(), decoded, opaqueTail, decodeStats, error))
            continue;
        if (!TmntPcFileEntryReader().read(decoded.data(), decoded.size(), records, error)) continue;
        ++stats.resources;
        std::unordered_set<uint32_t> keys;
        for (const auto& record : records) keys.insert(record.key);
        const std::string name = entry.name.empty() ? entry.path : entry.name;
        for (const auto& record : records) {
            if (record.payloadSize == 0 || uint64_t(record.payloadOffset) + record.payloadSize > decoded.size()) continue;
            const uint8_t* payload = decoded.data() + record.payloadOffset;
            if (!looksLikeActionKit(payload, record.payloadSize, keys)) continue;
            ++stats.candidates;
            Ps2AnimationLoadReport report;
            ObjMesh mesh;
            std::string why;
            if (animation.decodeActionKit(decoded.data(), decoded.size(), record.key, mesh, report, why)) {
                ++stats.accepted;
                stats.clips += report.clips;
                stats.tracks += report.tracks;
                stats.keys += report.keys;
                stats.unresolvedActions += report.unresolvedActions;
                ++stats.acceptedByName[name];
            } else {
                ++stats.rejected;
                ++stats.rejectReasons[why];
            }
        }
    }

    std::vector<std::pair<uint64_t, std::string>> top;
    for (const auto& [n, count] : stats.acceptedByName) top.push_back({count, n});
    std::sort(top.rbegin(), top.rend());

    std::ostringstream out;
    out << "{\n  \"schema\": 1,\n  \"source_sha256\": \"" << sourceSha << "\",\n  \"source_bytes\": " << sourceBytes
        << ",\n  \"entries_listed\": " << index.entries.size()
        << ",\n  \"resources_decoded\": " << stats.resources
        << ",\n  \"candidates\": " << stats.candidates
        << ",\n  \"accepted\": " << stats.accepted
        << ",\n  \"rejected\": " << stats.rejected
        << ",\n  \"accepted_resources\": " << stats.acceptedByName.size()
        << ",\n  \"clips\": " << stats.clips
        << ",\n  \"tracks\": " << stats.tracks
        << ",\n  \"keys\": " << stats.keys
        << ",\n  \"unresolved_actions\": " << stats.unresolvedActions
        << ",\n  \"reject_reasons\": {";
    bool first = true;
    for (const auto& [why, count] : stats.rejectReasons) {
        out << (first ? "" : ",") << "\n    \"" << why << "\": " << count;
        first = false;
    }
    out << "\n  },\n  \"top_accepted_resources\": [";
    for (size_t i = 0; i < top.size() && i < 40; ++i)
        out << (i ? "," : "") << "\n    {\"name\": \"" << top[i].second << "\", \"kits\": " << top[i].first << "}";
    out << "\n  ]\n}\n";

    std::cout << out.str();
    if (!outPath.empty()) {
        std::ofstream file(outPath);
        file << out.str();
    }
    return 0;
}
