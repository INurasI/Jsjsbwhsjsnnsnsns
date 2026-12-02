#include "resources/tmnt_big42_reader.h"
#include "resources/tmnt_pc_file_entry_reader.h"
#include "resources/tmnt_pc_material_reader.h"
#include "resources/tmnt_pc_indexed_texture_reader.h"
#include "resources/tmnt_pc_geometry_reader.h"
#include "resources/tmnt_pc_resource_decoder.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <fcntl.h>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {
constexpr uint32_t kGaoType = 0x6f61672e;
constexpr uint32_t kExtendedLinkFlag = 0x00080000;
constexpr size_t kMaxIndexedPrefixBytes = 71;
constexpr size_t kMaxIndexedRecords = 500000;
constexpr size_t kMaxMaterialKeyReferences = 1000000;

struct IndexedRecord {
    uint32_t key = 0;
    uint32_t type = 0;
    uint32_t payloadBytes = 0;
    uint32_t resourceIndex = 0;
    std::array<uint8_t, kMaxIndexedPrefixBytes> prefix{};
};
struct MaterialUse {
    uint32_t key = 0;
    uint32_t resourceIndex = 0;
};
struct GroupSlotTraceCounts {
    size_t materialRecords = 0;
    size_t definitionCandidates = 0;
    size_t terminalCandidates = 0;
    size_t ambiguousMaterialKeys = 0;
    size_t ambiguousDefinitionKeys = 0;
    size_t ambiguousTerminalKeys = 0;
    std::set<uint32_t> distinctMaterialKeys;
    std::set<uint32_t> distinctDefinitionKeys;
    std::set<uint32_t> distinctTerminalKeys;
    std::set<std::pair<uint32_t, uint32_t>> definitionRecordsByResource;
    std::set<std::pair<uint32_t, uint32_t>> terminalRecordsByResource;
};
struct Counts {
    size_t resourcesDecoded = 0;
    size_t fileEntryStreams = 0;
    size_t version13Gaos = 0;
    size_t localUniqueMaterialKeys = 0;
    size_t supportedMaterialPacks = 0;
    size_t packKeyReferences = 0;
    size_t materialRecordsResolved = 0;
    size_t materialRecordsLocal = 0;
    size_t definitionCandidatesResolved = 0;
    size_t definitionCandidatesLocal = 0;
    size_t terminalCandidatesResolved = 0;
    size_t terminalCandidatesLocal = 0;
    size_t indexedTextureAttempts = 0;
    size_t indexedTexturesParsed = 0;
    uint64_t indexedTextureBytes = 0;
    size_t uniqueGeometryPackLinks = 0;
    size_t geometryParseAccepts = 0;
    size_t groupSlotsObserved = 0;
    size_t groupSlotsWithinPack = 0;
    size_t groupSlotsOutsidePack = 0;
    size_t ambiguousMaterialKeys = 0;
    size_t ambiguousDefinitionKeys = 0;
    size_t ambiguousTerminalKeys = 0;
};

uint32_t readU32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8U) |
           (static_cast<uint32_t>(p[2]) << 16U) |
           (static_cast<uint32_t>(p[3]) << 24U);
}
bool isBin(const std::string& name) {
    if (name.size() < 4) return false;
    std::string suffix = name.substr(name.size() - 4);
    std::transform(suffix.begin(), suffix.end(), suffix.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return suffix == ".bin";
}
bool validGaoName(const uint8_t* name, size_t bytes) {
    if (bytes < 5 || name[bytes - 1] != 0 ||
        std::string(reinterpret_cast<const char*>(name + bytes - 5), 4) != ".gao") return false;
    for (size_t i = 0; i + 1 < bytes; ++i)
        if (name[i] < 0x20 || name[i] > 0x7e) return false;
    return true;
}
} // namespace

int main(int argc, char** argv) {
    const auto printUsage = [] {
        std::cout << "Usage: tmnt_pc_material_probe <turtles.bf> --scan-material-chain\n"
                     "Scans bounded reference candidates; reports counts only and writes no assets.\n";
    };
    if (argc == 2 && std::string(argv[1]) == "--help") {
        printUsage();
        return 0;
    }
    if (argc != 3 || std::string(argv[2]) != "--scan-material-chain") {
        printUsage();
        return 2;
    }
    const int fd = open(argv[1], O_RDONLY);
    if (fd < 0) { std::cerr << "Could not open archive\n"; return 1; }
    tmnt::resources::TmntBig42Reader archive;
    std::string error;
    const bool opened = archive.openFd(fd, UINT64_MAX, error);
    close(fd);
    if (!opened) { std::cerr << error << '\n'; return 1; }
    tmnt::resources::TmntBig42Index index;
    if (!archive.readIndex(index, error) || index.version != 42) {
        std::cerr << (error.empty() ? "unsupported BIG version" : error) << '\n';
        return 1;
    }

    Counts counts;
    std::map<uint32_t, std::vector<IndexedRecord>> recordsByKey;
    std::map<uint32_t, std::vector<IndexedRecord>> selfKeyRecords;
    std::vector<MaterialUse> materialUses;
    std::vector<MaterialUse> zeroBasedGroupSlotUses;
    std::vector<MaterialUse> oneBasedGroupSlotUses;
    std::set<uint32_t> indexedTextureKeys;
    std::map<uint32_t, uint32_t> indexedTexturePaletteKeys;
    std::set<std::pair<uint32_t, uint32_t>> indexedTextureRecordsByResource;
    std::set<std::pair<uint32_t, uint32_t>> indexedPaletteRecordsByResource;
    size_t indexedRecordCount = 0;
    tmnt::resources::TmntPcMaterialReader materialReader;
    tmnt::resources::TmntPcGeometryReader geometryReader;
    tmnt::resources::TmntPcIndexedTextureReader indexedTextureReader;
    tmnt::resources::TmntPcResourceDecoder decoder;
    tmnt::resources::TmntPcFileEntryReader fileEntryReader;

    for (const auto& archiveEntry : index.entries) {
        if (!isBin(archiveEntry.name)) continue;
        if (!archiveEntry.dataRangeValid ||
            archiveEntry.payloadSize > tmnt::resources::TmntBig42Reader::kMaxResourceBytes) continue;
        std::vector<uint8_t> stored, decoded, opaqueTail;
        tmnt::resources::TmntPcDecodeStats decodeStats;
        if (!archive.readPayload(archiveEntry, stored, error) ||
            !decoder.decode(stored.data(), stored.size(), decoded, opaqueTail, decodeStats, error)) continue;
        ++counts.resourcesDecoded;
        std::vector<tmnt::resources::TmntPcFileEntry> entries;
        if (!fileEntryReader.read(decoded.data(), decoded.size(), entries, error)) continue;
        ++counts.fileEntryStreams;
        if (entries.size() > kMaxIndexedRecords - indexedRecordCount) {
            std::cerr << "aggregate FileEntry count exceeds material-probe limit\n";
            return 1;
        }
        indexedRecordCount += entries.size();

        std::map<uint32_t, std::vector<const tmnt::resources::TmntPcFileEntry*>> localByKey;
        for (const auto& entry : entries) {
            localByKey[entry.key].push_back(&entry);
            IndexedRecord record;
            record.key = entry.key;
            record.type = entry.type;
            record.payloadBytes = entry.payloadSize;
            record.resourceIndex = archiveEntry.index;
            const size_t copied = std::min<size_t>(entry.payloadSize, record.prefix.size());
            std::copy_n(decoded.data() + entry.payloadOffset, copied, record.prefix.data());
            recordsByKey[entry.key].push_back(record);
            if (entry.type == entry.key && entry.payloadSize <= 8192)
                selfKeyRecords[entry.key].push_back(record);
        }
        const auto localUnique = [&](uint32_t key) -> const tmnt::resources::TmntPcFileEntry* {
            const auto found = localByKey.find(key);
            return found != localByKey.end() && found->second.size() == 1
                ? found->second.front() : nullptr;
        };

        std::set<uint32_t> packedMaterialKeys;
        for (const auto& objectEntry : entries) {
            if (objectEntry.type != kGaoType || objectEntry.payloadSize < 20) continue;
            const uint8_t* object = decoded.data() + objectEntry.payloadOffset;
            if (readU32(object + 4) != 13) continue;
            const uint32_t flags = readU32(object + 12);
            const uint32_t nameBytes = readU32(object + 16);
            if (nameBytes == 0 || nameBytes > objectEntry.payloadSize - 20 ||
                !validGaoName(object + 20, nameBytes)) continue;
            const uint64_t linkOffset = static_cast<uint64_t>(nameBytes) + 122 +
                ((flags & kExtendedLinkFlag) != 0 ? 24 : 0);
            if (linkOffset + 8 > objectEntry.payloadSize) continue;
            const uint32_t geometryKey = readU32(object + linkOffset);
            const uint32_t materialKey = readU32(object + linkOffset + 4);
            if (materialKey == 0 || materialKey == 0xffffffffu) continue;
            ++counts.version13Gaos;
            const auto* geometryEntry = localUnique(geometryKey);
            const auto* packEntry = localUnique(materialKey);
            if (!packEntry) continue;
            ++counts.localUniqueMaterialKeys;
            if (packEntry->type != tmnt::resources::TmntPcMaterialReader::kMaterialPackType) continue;
            std::vector<uint32_t> keys;
            std::string packError;
            if (!materialReader.parseMaterialPack(decoded.data() + packEntry->payloadOffset,
                                                  packEntry->payloadSize, keys, packError)) continue;
            ++counts.supportedMaterialPacks;
            if (geometryEntry && geometryEntry->type == tmnt::resources::TmntPcGeometryReader::kPayloadType) {
                ++counts.uniqueGeometryPackLinks;
                tmnt::resources::ObjMesh geometryMesh;
                tmnt::resources::TmntPcGeometryDiagnostics geometryDiagnostics;
                std::string geometryError;
                if (geometryReader.parse(decoded.data() + geometryEntry->payloadOffset,
                                         geometryEntry->payloadSize, geometryMesh,
                                         geometryDiagnostics, geometryError)) {
                    ++counts.geometryParseAccepts;
                    // Compare both index conventions; only the zero-based candidate
                    // is later attached to the scene mesh, and neither is visual proof.
                    for (const auto& group : geometryMesh.geometryGroups) {
                        ++counts.groupSlotsObserved;
                        const uint32_t sourceSlot = static_cast<uint32_t>(group.sourceMaterialSlot);
                        if (sourceSlot < keys.size()) {
                            ++counts.groupSlotsWithinPack;
                            if (zeroBasedGroupSlotUses.size() >= kMaxMaterialKeyReferences) {
                                std::cerr << "aggregate zero-based group-slot count exceeds probe limit\n";
                                return 1;
                            }
                            zeroBasedGroupSlotUses.push_back({keys[sourceSlot], archiveEntry.index});
                        } else {
                            ++counts.groupSlotsOutsidePack;
                        }
                        if (sourceSlot > 0 && sourceSlot <= keys.size()) {
                            if (oneBasedGroupSlotUses.size() >= kMaxMaterialKeyReferences) {
                                std::cerr << "aggregate one-based group-slot count exceeds probe limit\n";
                                return 1;
                            }
                            oneBasedGroupSlotUses.push_back({keys[sourceSlot - 1], archiveEntry.index});
                        }
                    }
                }
            }
            if (keys.size() > kMaxMaterialKeyReferences - materialUses.size()) {
                std::cerr << "aggregate material-key count exceeds probe limit\n";
                return 1;
            }
            counts.packKeyReferences += keys.size();
            for (const uint32_t key : keys) {
                materialUses.push_back({key, archiveEntry.index});
                packedMaterialKeys.insert(key);
            }
        }

        std::set<uint32_t> localTextureCandidates;
        for (const uint32_t materialKey : packedMaterialKeys) {
            const auto* entry = localUnique(materialKey);
            if (!entry || entry->type != tmnt::resources::TmntPcMaterialReader::kMaterialRecordType ||
                entry->payloadSize != tmnt::resources::TmntPcMaterialReader::kMaterialRecordBytes) continue;
            tmnt::resources::TmntPcMaterialRecord record;
            std::string parseError;
            if (!materialReader.parseMaterialRecord(decoded.data() + entry->payloadOffset,
                                                    entry->payloadSize, record, parseError)) continue;
            const auto candidates = localByKey.find(record.observedReferenceKey);
            if (candidates == localByKey.end()) continue;
            const bool hasDescriptor = std::any_of(candidates->second.begin(), candidates->second.end(),
                [&](const tmnt::resources::TmntPcFileEntry* candidate) {
                    return candidate->type == record.observedReferenceKey && candidate->payloadSize ==
                        tmnt::resources::TmntPcIndexedTextureReader::kDescriptorBytes &&
                        readU32(decoded.data() + candidate->payloadOffset) == record.observedReferenceKey;
                });
            if (hasDescriptor) localTextureCandidates.insert(record.observedReferenceKey);
        }
        for (const uint32_t textureKey : localTextureCandidates) {
            ++counts.indexedTextureAttempts;
            tmnt::resources::TmntPcIndexedTexture texture;
            std::string textureError;
            if (!indexedTextureReader.parse(decoded.data(), decoded.size(), textureKey,
                                            texture, textureError)) continue;
            ++counts.indexedTexturesParsed;
            counts.indexedTextureBytes += texture.indices.size();
            indexedTextureKeys.insert(textureKey);
            indexedTexturePaletteKeys[textureKey] = texture.paletteKey;
            indexedTextureRecordsByResource.insert({archiveEntry.index, textureKey});
            indexedPaletteRecordsByResource.insert({archiveEntry.index, texture.paletteKey});
        }
    }

    const auto resolveInResourceThenUnique = [](
        const std::map<uint32_t, std::vector<IndexedRecord>>& indexByKey,
        uint32_t key, uint32_t resourceIndex, bool& ambiguous) -> const IndexedRecord* {
        ambiguous = false;
        const auto found = indexByKey.find(key);
        if (found == indexByKey.end()) return nullptr;
        const IndexedRecord* local = nullptr;
        size_t localMatches = 0;
        for (const auto& record : found->second) {
            if (record.resourceIndex == resourceIndex) {
                local = &record;
                ++localMatches;
            }
        }
        if (localMatches == 1) return local;
        if (localMatches > 1) { ambiguous = true; return nullptr; }
        if (found->second.size() == 1) return &found->second.front();
        ambiguous = true;
        return nullptr;
    };

    const auto traceGroupSlotUses = [&](const std::vector<MaterialUse>& uses,
                                        GroupSlotTraceCounts& trace) {
        for (const auto& use : uses) {
            bool ambiguous = false;
            const IndexedRecord* material =
                resolveInResourceThenUnique(recordsByKey, use.key, use.resourceIndex, ambiguous);
            if (!material) {
                if (ambiguous) ++trace.ambiguousMaterialKeys;
                continue;
            }
            if (material->type != tmnt::resources::TmntPcMaterialReader::kMaterialRecordType ||
                material->payloadBytes != tmnt::resources::TmntPcMaterialReader::kMaterialRecordBytes)
                continue;
            tmnt::resources::TmntPcMaterialRecord parsedMaterial;
            std::string parseError;
            if (!materialReader.parseMaterialRecord(material->prefix.data(), material->payloadBytes,
                                                    parsedMaterial, parseError)) continue;
            ++trace.materialRecords;
            trace.distinctMaterialKeys.insert(use.key);

            const IndexedRecord* definition = resolveInResourceThenUnique(
                selfKeyRecords, parsedMaterial.observedReferenceKey, material->resourceIndex, ambiguous);
            if (!definition) {
                if (ambiguous) ++trace.ambiguousDefinitionKeys;
                continue;
            }
            if (definition->type != definition->key || definition->payloadBytes !=
                tmnt::resources::TmntPcMaterialReader::kLinked60ByteCandidateBytes) continue;
            tmnt::resources::TmntPcLinked60ByteCandidate parsedDefinition;
            if (!materialReader.parseLinked60ByteCandidate(definition->prefix.data(),
                    definition->payloadBytes, parsedMaterial.observedReferenceKey,
                    parsedDefinition, parseError)) continue;
            ++trace.definitionCandidates;
            trace.distinctDefinitionKeys.insert(parsedDefinition.key);
            trace.definitionRecordsByResource.insert({definition->resourceIndex, parsedDefinition.key});

            const IndexedRecord* terminal = resolveInResourceThenUnique(
                selfKeyRecords, parsedDefinition.trailingReferenceKey, definition->resourceIndex, ambiguous);
            if (!terminal) {
                if (ambiguous) ++trace.ambiguousTerminalKeys;
                continue;
            }
            if (terminal->type != terminal->key || terminal->payloadBytes != 1028 ||
                readU32(terminal->prefix.data()) != terminal->key) continue;
            ++trace.terminalCandidates;
            trace.distinctTerminalKeys.insert(terminal->key);
            trace.terminalRecordsByResource.insert({terminal->resourceIndex, terminal->key});
        }
    };
    GroupSlotTraceCounts zeroBasedTrace, oneBasedTrace;
    traceGroupSlotUses(zeroBasedGroupSlotUses, zeroBasedTrace);
    traceGroupSlotUses(oneBasedGroupSlotUses, oneBasedTrace);

    std::set<uint32_t> uniqueMaterialKeys, uniqueDefinitionKeys, uniqueTerminalKeys;
    for (const auto& use : materialUses) {
        bool ambiguous = false;
        const IndexedRecord* resolvedMaterial =
            resolveInResourceThenUnique(recordsByKey, use.key, use.resourceIndex, ambiguous);
        if (!resolvedMaterial) {
            if (ambiguous) ++counts.ambiguousMaterialKeys;
            continue;
        }
        const IndexedRecord& materialRecord = *resolvedMaterial;
        if (materialRecord.type != tmnt::resources::TmntPcMaterialReader::kMaterialRecordType ||
            materialRecord.payloadBytes != tmnt::resources::TmntPcMaterialReader::kMaterialRecordBytes) continue;
        tmnt::resources::TmntPcMaterialRecord parsedMaterial;
        std::string parseError;
        if (!materialReader.parseMaterialRecord(materialRecord.prefix.data(), materialRecord.payloadBytes,
                                                parsedMaterial, parseError)) continue;
        ++counts.materialRecordsResolved;
        uniqueMaterialKeys.insert(use.key);
        if (materialRecord.resourceIndex == use.resourceIndex) ++counts.materialRecordsLocal;

        const IndexedRecord* resolvedDefinition = resolveInResourceThenUnique(
            selfKeyRecords, parsedMaterial.observedReferenceKey, materialRecord.resourceIndex, ambiguous);
        if (!resolvedDefinition) {
            if (ambiguous) ++counts.ambiguousDefinitionKeys;
            continue;
        }
        const IndexedRecord& definitionRecord = *resolvedDefinition;
        if (definitionRecord.type != definitionRecord.key || definitionRecord.payloadBytes !=
            tmnt::resources::TmntPcMaterialReader::kLinked60ByteCandidateBytes) continue;
        tmnt::resources::TmntPcLinked60ByteCandidate parsedDefinition;
        if (!materialReader.parseLinked60ByteCandidate(definitionRecord.prefix.data(),
                                                   definitionRecord.payloadBytes,
                                                   parsedMaterial.observedReferenceKey,
                                                   parsedDefinition, parseError)) continue;
        ++counts.definitionCandidatesResolved;
        uniqueDefinitionKeys.insert(parsedDefinition.key);
        if (definitionRecord.resourceIndex == materialRecord.resourceIndex)
            ++counts.definitionCandidatesLocal;

        const IndexedRecord* resolvedTerminal = resolveInResourceThenUnique(
            selfKeyRecords, parsedDefinition.trailingReferenceKey, definitionRecord.resourceIndex, ambiguous);
        if (!resolvedTerminal) {
            if (ambiguous) ++counts.ambiguousTerminalKeys;
            continue;
        }
        const IndexedRecord& terminalRecord = *resolvedTerminal;
        if (terminalRecord.type != terminalRecord.key || terminalRecord.payloadBytes != 1028 ||
            readU32(terminalRecord.prefix.data()) != terminalRecord.key) continue;
        ++counts.terminalCandidatesResolved;
        uniqueTerminalKeys.insert(terminalRecord.key);
        if (terminalRecord.resourceIndex == definitionRecord.resourceIndex)
            ++counts.terminalCandidatesLocal;
    }

    const auto matchingKeys = [](const std::set<uint32_t>& candidates,
                                 const std::set<uint32_t>& known) {
        size_t matches = 0;
        for (const uint32_t key : candidates) if (known.count(key)) ++matches;
        return matches;
    };
    const auto matchingRecords = [](const std::set<std::pair<uint32_t, uint32_t>>& candidates,
                                    const std::set<std::pair<uint32_t, uint32_t>>& known) {
        size_t matches = 0;
        for (const auto& record : candidates) if (known.count(record)) ++matches;
        return matches;
    };
    std::set<uint32_t> indexedPaletteKeys;
    for (const auto& item : indexedTexturePaletteKeys) indexedPaletteKeys.insert(item.second);
    const size_t zeroBasedTextureKeyMatches =
        matchingKeys(zeroBasedTrace.distinctDefinitionKeys, indexedTextureKeys);
    const size_t oneBasedTextureKeyMatches =
        matchingKeys(oneBasedTrace.distinctDefinitionKeys, indexedTextureKeys);
    const size_t zeroBasedPaletteKeyMatches =
        matchingKeys(zeroBasedTrace.distinctTerminalKeys, indexedPaletteKeys);
    const size_t oneBasedPaletteKeyMatches =
        matchingKeys(oneBasedTrace.distinctTerminalKeys, indexedPaletteKeys);
    const size_t zeroBasedTextureRecordMatches =
        matchingRecords(zeroBasedTrace.definitionRecordsByResource, indexedTextureRecordsByResource);
    const size_t oneBasedTextureRecordMatches =
        matchingRecords(oneBasedTrace.definitionRecordsByResource, indexedTextureRecordsByResource);
    const size_t zeroBasedPaletteRecordMatches =
        matchingRecords(zeroBasedTrace.terminalRecordsByResource, indexedPaletteRecordsByResource);
    const size_t oneBasedPaletteRecordMatches =
        matchingRecords(oneBasedTrace.terminalRecordsByResource, indexedPaletteRecordsByResource);

    std::cout << "decoded_bin_resources=" << counts.resourcesDecoded
              << " fileentry_pass=" << counts.fileEntryStreams
              << " version13_gaos_with_material_key=" << counts.version13Gaos
              << " local_unique_gao_material_keys=" << counts.localUniqueMaterialKeys
              << " supported_type4_packs=" << counts.supportedMaterialPacks
              << " unique_geometry_pack_links=" << counts.uniqueGeometryPackLinks
              << " linked_geometry_parse_accepts=" << counts.geometryParseAccepts
              << " geometry_group_slots_observed=" << counts.groupSlotsObserved
              << " group_slot_values_in_zero_based_numeric_range=" << counts.groupSlotsWithinPack
              << " group_slot_values_outside_zero_based_numeric_range=" << counts.groupSlotsOutsidePack
              << " zero_based_group_slot_uses=" << zeroBasedGroupSlotUses.size()
              << " zero_based_group_slot_type5_records=" << zeroBasedTrace.materialRecords
              << " zero_based_group_slot_60_byte_links=" << zeroBasedTrace.definitionCandidates
              << " zero_based_group_slot_1028_byte_links=" << zeroBasedTrace.terminalCandidates
              << " one_based_group_slot_uses=" << oneBasedGroupSlotUses.size()
              << " one_based_group_slot_type5_records=" << oneBasedTrace.materialRecords
              << " one_based_group_slot_60_byte_links=" << oneBasedTrace.definitionCandidates
              << " one_based_group_slot_1028_byte_links=" << oneBasedTrace.terminalCandidates
              << " zero_based_group_slot_keys_matching_parsed_indexed_textures=" << zeroBasedTextureKeyMatches
              << " one_based_group_slot_keys_matching_parsed_indexed_textures=" << oneBasedTextureKeyMatches
              << " zero_based_group_slot_palettes_matching_parsed_indexed_textures=" << zeroBasedPaletteKeyMatches
              << " one_based_group_slot_palettes_matching_parsed_indexed_textures=" << oneBasedPaletteKeyMatches
              << " zero_based_group_slot_exact_resource_texture_matches=" << zeroBasedTextureRecordMatches
              << " one_based_group_slot_exact_resource_texture_matches=" << oneBasedTextureRecordMatches
              << " zero_based_group_slot_exact_resource_palette_matches=" << zeroBasedPaletteRecordMatches
              << " one_based_group_slot_exact_resource_palette_matches=" << oneBasedPaletteRecordMatches
              << " pack_key_references=" << counts.packKeyReferences
              << " type5_records_resolved=" << counts.materialRecordsResolved
              << " distinct_type5_keys=" << uniqueMaterialKeys.size()
              << " type5_same_resource=" << counts.materialRecordsLocal
              << " type5_external_unique=" << counts.materialRecordsResolved - counts.materialRecordsLocal
              << " resolved_60_byte_links=" << counts.definitionCandidatesResolved
              << " distinct_60_byte_keys=" << uniqueDefinitionKeys.size()
              << " 60_byte_same_resource=" << counts.definitionCandidatesLocal
              << " 60_byte_external_unique=" << counts.definitionCandidatesResolved - counts.definitionCandidatesLocal
              << " resolved_1028_byte_links=" << counts.terminalCandidatesResolved
              << " distinct_1028_byte_keys=" << uniqueTerminalKeys.size()
              << " terminal_same_resource=" << counts.terminalCandidatesLocal
              << " terminal_external_unique=" << counts.terminalCandidatesResolved - counts.terminalCandidatesLocal
              << " indexed_texture_attempts=" << counts.indexedTextureAttempts
              << " indexed_texture_records_parsed=" << counts.indexedTexturesParsed
              << " indexed_texture_distinct_keys=" << indexedTextureKeys.size()
              << " indexed_texture_index_bytes=" << counts.indexedTextureBytes
              << " ambiguous_material_keys=" << counts.ambiguousMaterialKeys
              << " ambiguous_60_byte_keys=" << counts.ambiguousDefinitionKeys
              << " ambiguous_terminal_keys=" << counts.ambiguousTerminalKeys << '\n';
    return counts.resourcesDecoded != counts.fileEntryStreams ? 1 : 0;
}
