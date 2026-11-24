// Measures how PC game objects (.gao records) name their action kits (ACT_ActionKit) on the real archive.
//
// Pass one decodes every resource and finds the accepted action kits: a record whose every non-null word names a
// record of the same resource that has the ACT_Action shape with resolved track-list references (the structural
// census of tmnt_pc_big42_action_probe), and which the PS2 ActionKit reader accepts. Pass two decodes the
// resources again and reads each .gao record: every 4-byte aligned word that names an accepted kit is counted,
// grouped by the object's resource name prefix (the character or enemy name). Only counts and names are written.
//
// Build: the CI build command for the action probe with this file as the main source.
// Run: probe <turtles.bf> [--out file.json] [--source-sha256 H] [--source-bytes N] | probe --self-test

#include "resources/ps2_animation_reader.h"
#include "resources/tmnt_big42_reader.h"
#include "resources/tmnt_pc_file_entry_reader.h"
#include "resources/tmnt_pc_geometry_reader.h"
#include "resources/tmnt_pc_resource_decoder.h"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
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

// The name before the first underscore: "Raphael_wow_ff0b9bc2.bin" -> "Raphael".
std::string prefixOf(const std::string& name) {
    const size_t cut = name.find('_');
    return cut == std::string::npos ? name : name.substr(0, cut);
}

// Ray1Map's Montreal ACT_Action: a 1-byte item count (1..32), a loop byte, then 50-byte items whose first eight u32
// words are track-list references. Returns, per record, whether the record has that shape and every reference
// resolves to a record of the same resource.
std::vector<char> resolvedActions(const uint8_t* decoded, size_t decodedBytes,
                                  const std::vector<TmntPcFileEntry>& records,
                                  const std::unordered_map<uint32_t, size_t>& indexByKey) {
    std::vector<char> resolved(records.size(), 0);
    for (size_t i = 0; i < records.size(); ++i) {
        const auto& record = records[i];
        if (record.payloadSize < 2 || uint64_t(record.payloadOffset) + record.payloadSize > decodedBytes) continue;
        const uint8_t* p = decoded + record.payloadOffset;
        const uint32_t count = p[0];
        if (count == 0 || count > 32 || record.payloadSize < 2 + 50 * size_t(count)) continue;
        uint64_t refs = 0, found = 0;
        for (uint32_t item = 0; item < count; ++item) {
            for (size_t slot = 0; slot < 8; ++slot) {
                const uint32_t word = le32(p + 2 + size_t(item) * 50 + slot * 4);
                if (word == 0 || word == 0xffffffffu) continue;
                ++refs;
                if (indexByKey.count(word)) ++found;
            }
        }
        resolved[i] = refs > 0 && refs == found;
    }
    return resolved;
}

struct LinkStats {
    uint64_t resourcesDecoded = 0;
    uint64_t records = 0;
    uint64_t structuralKits = 0;
    uint64_t acceptedKits = 0;
    uint64_t acceptedKitClips = 0;
    uint64_t keysAmbiguous = 0;  // keys carried by more than one record of the archive
    uint64_t gaoRecords = 0;
    uint64_t gaoNamingKit = 0;
    uint64_t gaoKitWords = 0;
    uint64_t gaoKitSameResource = 0;
    uint64_t gaoKitOtherResource = 0;
    uint64_t actShapedGlobal = 0;
    uint64_t actRefsGlobal = 0;
    uint64_t actRefsGlobalResolved = 0;
    uint64_t actShapedAllGlobal = 0;
    // File-level keys: the FAT key of each archive entry, which Jade references resolve through (Ray1Map
    // Jade_Reference -> LOA_Loader.FileInfos). Measured separately from the inner-record keys above.
    uint64_t fatKeys = 0;
    uint64_t fatKeysUnique = 0;
    uint64_t fatKeysWithSuffix = 0;   // names ending in _<8 hex>.<ext>
    uint64_t fatKeySuffixMatches = 0; // ... whose hex equals the entry's FAT key
    uint64_t actRefsFatKey = 0;       // act track-list words that equal some FAT key
    uint64_t actShapedFatKeyAll = 0;  // act-shaped records whose every reference is a FAT key
    uint64_t gaoWordsFatKey = 0;      // .gao words that equal some FAT key
    // Joints: the gizmo ids an accepted kit animates against the bones its resource's skinned geometry weights.
    uint64_t skinGeometryRecords = 0;
    uint64_t skinResources = 0;
    uint64_t skinBonesTotal = 0;          // per resource, summed
    uint64_t kitResources = 0;
    uint64_t kitGizmosDistinctTotal = 0;  // per resource, summed
    uint64_t skinAndKitResources = 0;
    uint64_t skinBonesCoveredByResourceKit = 0;
    uint64_t skinResourcesFullyCovered = 0;
    uint64_t skinBonesGlobalDistinct = 0;
    uint64_t skinBonesCoveredGlobal = 0;
    uint64_t kitGizmoMax = 0;
    std::map<std::string, uint64_t> actRefTargets;  // target kind of the resolved global references
    std::map<std::string, uint64_t> gaoNamingKitByPrefix;
    std::map<std::string, uint64_t> gaoKitTargetsByType;  // other words of those records: target type and head
};

// The 8 hex digits before the extension of names such as "Weapons_wow_ff0417cd.bin".
bool hexSuffixKey(const std::string& name, uint32_t& out) {
    const size_t dot = name.rfind('.');
    if (dot == std::string::npos || dot < 9 || name[dot - 9] != '_') return false;
    uint32_t value = 0;
    for (size_t i = dot - 8; i < dot; ++i) {
        const char c = name[i];
        uint32_t digit;
        if (c >= '0' && c <= '9') digit = uint32_t(c - '0');
        else if (c >= 'a' && c <= 'f') digit = uint32_t(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') digit = uint32_t(c - 'A' + 10);
        else return false;
        value = value * 16 + digit;
    }
    out = value;
    return true;
}

int runSelfTest() {
    int failures = 0;
    if (prefixOf("Raphael_wow_ff0b9bc2.bin") != "Raphael") { ++failures; std::cerr << "prefix\n"; }
    if (prefixOf("plain.bin") != "plain.bin") { ++failures; std::cerr << "prefix without underscore\n"; }
    uint32_t suffix = 0;
    if (!hexSuffixKey("Weapons_wow_ff0417cd.bin", suffix) || suffix != 0xff0417cdu) { ++failures; std::cerr << "suffix\n"; }
    if (hexSuffixKey("plain.bin", suffix)) { ++failures; std::cerr << "suffix without hex\n"; }
    // One record of two items that names an existing record; a second record names nothing.
    std::vector<uint8_t> decoded(2 + 50 + 4 + 2 + 50, 0);
    decoded[0] = 1;  // a single item at offset 0
    const uint32_t target = 0x1001u;
    std::memcpy(decoded.data() + 2, &target, 4);  // first track-list reference
    std::vector<TmntPcFileEntry> records(2);
    records[0].key = 0x2001u;
    records[0].payloadOffset = 0;
    records[0].payloadSize = 52;
    records[1].key = target;
    records[1].payloadOffset = 52;
    records[1].payloadSize = 2;
    std::unordered_map<uint32_t, size_t> index{{0x2001u, 0}, {target, 1}};
    const auto resolved = resolvedActions(decoded.data(), decoded.size(), records, index);
    if (resolved.size() != 2 || !resolved[0]) { ++failures; std::cerr << "resolved action not recognised\n"; }
    if (resolved[1]) { ++failures; std::cerr << "short record recognised\n"; }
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

    LinkStats stats;
    Ps2AnimationReader animation;
    // Track-list reference words of every act-shaped record, kept for a second look against the whole archive:
    // Jade references are global keys, so a reference need not name a record of its own resource.
    std::vector<std::vector<uint32_t>> actReferenceWords;

    // Pass one: archive-wide key counts and the first target of each key, then the accepted kits.
    std::unordered_map<uint32_t, uint32_t> keyCount;
    std::unordered_map<uint32_t, std::pair<uint32_t, uint32_t>> keyTarget;  // key -> (type, first payload word)
    std::unordered_map<uint32_t, std::string> acceptedKitKeys;              // kit key -> resource name
    std::map<std::string, std::set<uint32_t>> kitGizmosByResource;          // resource -> gizmos of its accepted kits
    std::map<std::string, std::set<uint32_t>> skinBonesByResource;          // resource -> bones its skin weights
    for (const auto& entry : index.entries) {
        if (!entry.dataRangeValid) continue;
        std::vector<uint8_t> stored, decoded, opaqueTail;
        TmntPcDecodeStats decodeStats;
        std::vector<TmntPcFileEntry> records;
        if (!reader.readPayload(entry, stored, error)) continue;
        if (!TmntPcResourceDecoder().decode(stored.data(), stored.size(), decoded, opaqueTail, decodeStats, error)) continue;
        if (!TmntPcFileEntryReader().read(decoded.data(), decoded.size(), records, error)) continue;
        ++stats.resourcesDecoded;
        stats.records += records.size();
        const std::string name = entry.name.empty() ? entry.path : entry.name;
        std::unordered_map<uint32_t, size_t> indexByKey;
        for (size_t i = 0; i < records.size(); ++i) {
            ++keyCount[records[i].key];
            indexByKey.emplace(records[i].key, i);
            if (records[i].payloadSize >= 4 && uint64_t(records[i].payloadOffset) + 4 <= decoded.size())
                keyTarget.emplace(records[i].key,
                                  std::make_pair(records[i].type, le32(decoded.data() + records[i].payloadOffset)));
        }
        const auto resolved = resolvedActions(decoded.data(), decoded.size(), records, indexByKey);
        for (const auto& record : records) {
            if (record.payloadSize >= 2 && uint64_t(record.payloadOffset) + record.payloadSize <= decoded.size()) {
                const uint8_t* p = decoded.data() + record.payloadOffset;
                const uint32_t count = p[0];
                if (count >= 1 && count <= 32 && record.payloadSize >= 2 + 50 * size_t(count)) {
                    std::vector<uint32_t> words;
                    for (uint32_t item = 0; item < count; ++item)
                        for (size_t slot = 0; slot < 8; ++slot) {
                            const uint32_t word = le32(p + 2 + size_t(item) * 50 + slot * 4);
                            if (word != 0 && word != 0xffffffffu) words.push_back(word);
                        }
                    actReferenceWords.push_back(std::move(words));
                }
            }
            if (record.payloadSize == 0 || uint64_t(record.payloadOffset) + record.payloadSize > decoded.size()) continue;
            const uint8_t* payload = decoded.data() + record.payloadOffset;
            bool kitOfActions = true;
            uint64_t kitWords = 0;
            for (size_t at = 0; at + 4 <= record.payloadSize; at += 4) {
                const uint32_t word = le32(payload + at);
                if (word == 0 || word == 0xffffffffu) continue;
                ++kitWords;
                const auto it = indexByKey.find(word);
                if (it == indexByKey.end() || !resolved[it->second]) { kitOfActions = false; break; }
            }
            if (!kitOfActions || kitWords == 0) continue;
            ++stats.structuralKits;
            Ps2AnimationLoadReport report;
            ObjMesh mesh;
            std::string why;
            if (animation.decodeActionKit(decoded.data(), decoded.size(), record.key, mesh, report, why)) {
                ++stats.acceptedKits;
                stats.acceptedKitClips += report.clips;
                acceptedKitKeys[record.key] = name;
                for (const auto& clip : mesh.animations)
                    for (const auto& track : clip.tracks)
                        if (track.gizmo != 0xffff) {
                            kitGizmosByResource[name].insert(track.gizmo);
                            stats.kitGizmoMax = std::max<uint64_t>(stats.kitGizmoMax, track.gizmo);
                        }
            }
        }
        // The bones the skinned geometry of this resource weights (vertices with a positive weight only).
        for (const auto& record : records) {
            if (record.type != TmntPcGeometryReader::kPayloadType || record.payloadSize == 0 ||
                uint64_t(record.payloadOffset) + record.payloadSize > decoded.size()) continue;
            const TmntPcGeometryReader geometryReader;
            ObjMesh skin;
            TmntPcGeometryDiagnostics skinDiag;
            std::string skinError;
            if (!geometryReader.parse(decoded.data() + record.payloadOffset, record.payloadSize, skin, skinDiag, skinError))
                continue;
            ++stats.skinGeometryRecords;
            for (size_t v = 0; v < skin.boneIndices.size() && v < skin.boneWeights.size(); ++v)
                for (size_t k = 0; k < 4; ++k)
                    if (skin.boneWeights[v][k] > 0.0f) skinBonesByResource[name].insert(skin.boneIndices[v][k]);
        }
    }
    // Per resource: does the kit's gizmo set cover the bones the skin weights? Global: over all bones and kits.
    std::set<uint32_t> allKitGizmos, allSkinBones;
    for (const auto& [resource, gizmos] : kitGizmosByResource) {
        ++stats.kitResources;
        stats.kitGizmosDistinctTotal += gizmos.size();
        allKitGizmos.insert(gizmos.begin(), gizmos.end());
    }
    for (const auto& [resource, bones] : skinBonesByResource) {
        ++stats.skinResources;
        stats.skinBonesTotal += bones.size();
        allSkinBones.insert(bones.begin(), bones.end());
        const auto kit = kitGizmosByResource.find(resource);
        if (kit == kitGizmosByResource.end()) continue;
        ++stats.skinAndKitResources;
        size_t covered = 0;
        for (uint32_t bone : bones) if (kit->second.count(bone)) ++covered;
        stats.skinBonesCoveredByResourceKit += covered;
        if (covered == bones.size()) ++stats.skinResourcesFullyCovered;
    }
    stats.skinBonesGlobalDistinct = allSkinBones.size();
    for (uint32_t bone : allSkinBones) if (allKitGizmos.count(bone)) ++stats.skinBonesCoveredGlobal;
    std::vector<std::pair<uint32_t, uint32_t>> repeatedKeys;  // (records carrying the key, key)
    for (const auto& [key, count] : keyCount) {
        if (count <= 1) continue;
        ++stats.keysAmbiguous;
        repeatedKeys.push_back({count, key});
    }
    std::sort(repeatedKeys.rbegin(), repeatedKeys.rend());
    std::unordered_set<uint32_t> fatKeys;
    for (const auto& entry : index.entries) {
        ++stats.fatKeys;
        fatKeys.insert(entry.key);
        uint32_t suffix = 0;
        if (hexSuffixKey(entry.name, suffix)) {
            ++stats.fatKeysWithSuffix;
            if (suffix == entry.key) ++stats.fatKeySuffixMatches;
        }
    }
    stats.fatKeysUnique = fatKeys.size();
    for (const auto& words : actReferenceWords) {
        ++stats.actShapedGlobal;
        bool all = true;
        bool allFat = !words.empty();
        for (uint32_t word : words) {
            if (fatKeys.count(word)) ++stats.actRefsFatKey;
            else allFat = false;
            ++stats.actRefsGlobal;
            if (keyCount.count(word)) {
                ++stats.actRefsGlobalResolved;
                const auto target = keyTarget.find(word);
                if (target != keyTarget.end())
                    ++stats.actRefTargets["type=" + std::to_string(target->second.first) + " head=" +
                                          std::to_string(target->second.second)];
            } else {
                all = false;
            }
        }
        if (all && !words.empty()) ++stats.actShapedAllGlobal;
        if (allFat) ++stats.actShapedFatKeyAll;
    }

    // Pass two: every .gao record, and the accepted kit keys it names.
    std::map<std::string, uint64_t> targetCounts;
    for (const auto& entry : index.entries) {
        if (!entry.dataRangeValid) continue;
        std::vector<uint8_t> stored, decoded, opaqueTail;
        TmntPcDecodeStats decodeStats;
        std::vector<TmntPcFileEntry> records;
        if (!reader.readPayload(entry, stored, error)) continue;
        if (!TmntPcResourceDecoder().decode(stored.data(), stored.size(), decoded, opaqueTail, decodeStats, error)) continue;
        if (!TmntPcFileEntryReader().read(decoded.data(), decoded.size(), records, error)) continue;
        const std::string name = entry.name.empty() ? entry.path : entry.name;
        for (const auto& record : records) {
            if (record.payloadSize < 8 || uint64_t(record.payloadOffset) + record.payloadSize > decoded.size()) continue;
            const uint8_t* payload = decoded.data() + record.payloadOffset;
            if (le32(payload) != 0x6f61672eu) continue;  // the .gao tag
            ++stats.gaoRecords;
            uint64_t kitWords = 0;
            std::set<uint32_t> kitsNamed;
            for (size_t at = 4; at + 4 <= record.payloadSize; at += 4) {
                const uint32_t word = le32(payload + at);
                if (word == 0 || word == 0xffffffffu) continue;
                if (fatKeys.count(word)) ++stats.gaoWordsFatKey;
                const auto kit = acceptedKitKeys.find(word);
                if (kit != acceptedKitKeys.end()) {
                    ++kitWords;
                    kitsNamed.insert(word);
                    if (kit->second == name) ++stats.gaoKitSameResource;
                    else ++stats.gaoKitOtherResource;
                }
            }
            if (kitWords == 0) continue;
            ++stats.gaoNamingKit;
            stats.gaoKitWords += kitWords;
            ++stats.gaoNamingKitByPrefix[prefixOf(name)];
            // What else the record names, by the type and first word of the target: the other object links.
            std::set<std::string> targets;
            for (size_t at = 4; at + 4 <= record.payloadSize; at += 4) {
                const uint32_t word = le32(payload + at);
                const auto it = keyTarget.find(word);
                if (word == 0 || it == keyTarget.end() || acceptedKitKeys.count(word)) continue;
                targets.insert("type=" + std::to_string(it->second.first) + " head=" + std::to_string(it->second.second));
            }
            for (const auto& t : targets) ++targetCounts[t];
        }
    }
    for (const auto& [kind, count] : targetCounts) stats.gaoKitTargetsByType[kind] = count;

    std::vector<std::pair<uint64_t, std::string>> prefixRows;
    for (const auto& [prefix, count] : stats.gaoNamingKitByPrefix) prefixRows.push_back({count, prefix});
    std::sort(prefixRows.rbegin(), prefixRows.rend());
    std::vector<std::pair<uint64_t, std::string>> targetRows;
    for (const auto& [kind, count] : stats.gaoKitTargetsByType) targetRows.push_back({count, kind});
    std::sort(targetRows.rbegin(), targetRows.rend());

    std::ostringstream out;
    out << "{\n  \"schema\": 1,\n  \"source_sha256\": \"" << sourceSha << "\",\n  \"source_bytes\": " << sourceBytes
        << ",\n  \"entries_listed\": " << index.entries.size()
        << ",\n  \"resources_decoded\": " << stats.resourcesDecoded
        << ",\n  \"records\": " << stats.records
        << ",\n  \"keys_ambiguous\": " << stats.keysAmbiguous
        << ",\n  \"structural_kits\": " << stats.structuralKits
        << ",\n  \"accepted_kits\": " << stats.acceptedKits
        << ",\n  \"accepted_kit_clips\": " << stats.acceptedKitClips
        << ",\n  \"gao_records\": " << stats.gaoRecords
        << ",\n  \"gao_naming_kit\": " << stats.gaoNamingKit
        << ",\n  \"gao_kit_words\": " << stats.gaoKitWords
        << ",\n  \"gao_kit_same_resource\": " << stats.gaoKitSameResource
        << ",\n  \"gao_kit_other_resource\": " << stats.gaoKitOtherResource
        << ",\n  \"act_shaped\": " << stats.actShapedGlobal
        << ",\n  \"act_refs\": " << stats.actRefsGlobal
        << ",\n  \"act_refs_global_resolved\": " << stats.actRefsGlobalResolved
        << ",\n  \"act_shaped_all_global\": " << stats.actShapedAllGlobal
        << ",\n  \"fat_keys\": " << stats.fatKeys
        << ",\n  \"fat_keys_unique\": " << stats.fatKeysUnique
        << ",\n  \"fat_keys_with_suffix\": " << stats.fatKeysWithSuffix
        << ",\n  \"fat_key_suffix_matches\": " << stats.fatKeySuffixMatches
        << ",\n  \"act_refs_fat_key\": " << stats.actRefsFatKey
        << ",\n  \"act_shaped_fat_key_all\": " << stats.actShapedFatKeyAll
        << ",\n  \"gao_words_fat_key\": " << stats.gaoWordsFatKey
        << ",\n  \"skin_geometry_records\": " << stats.skinGeometryRecords
        << ",\n  \"skin_resources\": " << stats.skinResources
        << ",\n  \"skin_bones_total\": " << stats.skinBonesTotal
        << ",\n  \"kit_resources\": " << stats.kitResources
        << ",\n  \"kit_gizmos_distinct_total\": " << stats.kitGizmosDistinctTotal
        << ",\n  \"kit_gizmo_max\": " << stats.kitGizmoMax
        << ",\n  \"skin_and_kit_resources\": " << stats.skinAndKitResources
        << ",\n  \"skin_bones_covered_by_resource_kit\": " << stats.skinBonesCoveredByResourceKit
        << ",\n  \"skin_resources_fully_covered\": " << stats.skinResourcesFullyCovered
        << ",\n  \"skin_bones_global_distinct\": " << stats.skinBonesGlobalDistinct
        << ",\n  \"skin_bones_covered_global\": " << stats.skinBonesCoveredGlobal
        << ",\n  \"act_ref_targets\": [";
    {
        std::vector<std::pair<uint64_t, std::string>> rows;
        for (const auto& [kind, count] : stats.actRefTargets) rows.push_back({count, kind});
        std::sort(rows.rbegin(), rows.rend());
        for (size_t i = 0; i < rows.size() && i < 30; ++i)
            out << (i ? "," : "") << "\n    {\"target\": \"" << rows[i].second << "\", \"refs\": " << rows[i].first << "}";
    }
    out << "\n  ],\n  \"repeated_keys_top\": [";
    for (size_t i = 0; i < repeatedKeys.size() && i < 10; ++i) {
        char hex[16];
        std::snprintf(hex, sizeof hex, "0x%08x", repeatedKeys[i].second);
        out << (i ? "," : "") << "\n    {\"key\": \"" << hex << "\", \"records\": " << repeatedKeys[i].first << "}";
    }
    out << "\n  ],\n  \"gao_naming_kit_by_prefix\": [";
    for (size_t i = 0; i < prefixRows.size() && i < 60; ++i)
        out << (i ? "," : "") << "\n    {\"prefix\": \"" << prefixRows[i].second << "\", \"gao\": " << prefixRows[i].first << "}";
    out << "\n  ],\n  \"gao_kit_companion_targets\": [";
    for (size_t i = 0; i < targetRows.size() && i < 40; ++i)
        out << (i ? "," : "") << "\n    {\"target\": \"" << targetRows[i].second << "\", \"gao\": " << targetRows[i].first << "}";
    out << "\n  ]\n}\n";

    std::cout << out.str();
    if (!outPath.empty()) {
        std::ofstream file(outPath);
        file << out.str();
    }
    return 0;
}
