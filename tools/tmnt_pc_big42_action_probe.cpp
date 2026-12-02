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
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace tmnt::resources;

namespace {

uint32_t le32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

struct ActionStats {
    uint64_t resources = 0;
    // Structural census of Ray1Map's Montreal ACT_Action: byte 0 is the item count (1..32), byte 1 the loop item,
    // then 50-byte items whose first eight u32 words are EVE list references. Null references are allowed.
    uint64_t records = 0;
    uint64_t actShaped = 0;
    uint64_t actShapedExact = 0;
    uint64_t actShapedLonger = 0;
    uint64_t actRefs = 0;
    uint64_t actRefsResolved = 0;
    uint64_t actResolved = 0;
    uint64_t actKits = 0;
    uint64_t actKitAccepted = 0;
    uint64_t actKitRejected = 0;
    std::map<std::string, uint64_t> actKitRejectReasons;
    std::map<uint32_t, uint64_t> actItemCounts;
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
        // Structural pass: which records have the ACT_Action shape, and whose track-list references all resolve.
        std::unordered_map<uint32_t, size_t> indexByKey;
        for (size_t i = 0; i < records.size(); ++i) indexByKey.emplace(records[i].key, i);
        std::vector<char> actResolved(records.size(), 0);
        for (size_t i = 0; i < records.size(); ++i) {
            const auto& record = records[i];
            ++stats.records;
            if (record.payloadSize < 2 || uint64_t(record.payloadOffset) + record.payloadSize > decoded.size()) continue;
            const uint8_t* p = decoded.data() + record.payloadOffset;
            const uint32_t count = p[0];
            if (count == 0 || count > 32 || record.payloadSize < 2 + 50 * size_t(count)) continue;
            ++stats.actShaped;
            ++stats.actItemCounts[count];
            if (record.payloadSize == 2 + 50 * size_t(count)) ++stats.actShapedExact;
            else ++stats.actShapedLonger;
            uint64_t refs = 0, resolved = 0;
            for (uint32_t item = 0; item < count; ++item) {
                for (size_t slot = 0; slot < 8; ++slot) {
                    const uint32_t word = le32(p + 2 + size_t(item) * 50 + slot * 4);
                    if (word == 0 || word == 0xffffffffu) continue;
                    ++refs;
                    if (indexByKey.count(word)) ++resolved;
                }
            }
            stats.actRefs += refs;
            stats.actRefsResolved += resolved;
            if (refs > 0 && refs == resolved) {
                actResolved[i] = 1;
                ++stats.actResolved;
            }
        }
        for (const auto& record : records) {
            if (record.payloadSize == 0 || uint64_t(record.payloadOffset) + record.payloadSize > decoded.size()) continue;
            const uint8_t* payload = decoded.data() + record.payloadOffset;
            if (!looksLikeActionKit(payload, record.payloadSize, keys)) continue;
            ++stats.candidates;
            // A kit of actions: every non-null word names a record that has the ACT_Action shape with resolved references.
            bool kitOfActs = true;
            uint64_t kitWords = 0;
            for (size_t at = 0; at + 4 <= record.payloadSize; at += 4) {
                const uint32_t word = le32(payload + at);
                if (word == 0 || word == 0xffffffffu) continue;
                ++kitWords;
                const auto it = indexByKey.find(word);
                if (it == indexByKey.end() || !actResolved[it->second]) { kitOfActs = false; break; }
            }
            const bool structuralKit = kitOfActs && kitWords > 0;
            if (structuralKit) ++stats.actKits;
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
                if (structuralKit) ++stats.actKitAccepted;
            } else {
                ++stats.rejected;
                ++stats.rejectReasons[why];
                if (structuralKit) {
                    ++stats.actKitRejected;
                    ++stats.actKitRejectReasons[why];
                }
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
        << ",\n  \"records\": " << stats.records
        << ",\n  \"act_shaped\": " << stats.actShaped
        << ",\n  \"act_shaped_exact\": " << stats.actShapedExact
        << ",\n  \"act_shaped_longer\": " << stats.actShapedLonger
        << ",\n  \"act_refs\": " << stats.actRefs
        << ",\n  \"act_refs_resolved\": " << stats.actRefsResolved
        << ",\n  \"act_resolved\": " << stats.actResolved
        << ",\n  \"act_kits\": " << stats.actKits
        << ",\n  \"act_kit_accepted\": " << stats.actKitAccepted
        << ",\n  \"act_kit_rejected\": " << stats.actKitRejected
        << ",\n  \"act_item_counts\": {";
    bool firstCount = true;
    for (const auto& [count, n] : stats.actItemCounts) {
        out << (firstCount ? "" : ",") << "\n    \"" << count << "\": " << n;
        firstCount = false;
    }
    out << "\n  },\n  \"act_kit_reject_reasons\": {";
    bool firstKitReason = true;
    for (const auto& [why, count] : stats.actKitRejectReasons) {
        out << (firstKitReason ? "" : ",") << "\n    \"" << why << "\": " << count;
        firstKitReason = false;
    }
    out << "\n  },\n  \"reject_reasons\": {";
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
