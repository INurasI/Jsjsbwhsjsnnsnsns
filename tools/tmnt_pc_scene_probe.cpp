#include "resources/tmnt_big42_reader.h"
#include "resources/tmnt_pc_file_entry_reader.h"
#include "resources/tmnt_pc_resource_decoder.h"
#include "resources/tmnt_pc_scene_reader.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <fcntl.h>
#include <iostream>
#include <string>
#include <unistd.h>
#include <vector>

namespace {
struct Counts {
    size_t candidates = 0;
    size_t decoded = 0;
    size_t fileEntryPass = 0;
    size_t scenePass = 0;
    size_t decodeFailures = 0;
    size_t fileEntryFailures = 0;
    size_t sceneFailures = 0;
    size_t oversize = 0;
    uint64_t instances = 0;
    uint64_t triangles = 0;
    uint64_t unresolvedMaterials = 0;
    uint64_t candidateMaterialGroups = 0;
    uint64_t candidateIndexedTextureGroups = 0;
    uint64_t indexedTextureAttempts = 0;
    uint64_t maxIndexedTextureAttemptsPerResource = 0;
    uint64_t indexedTexturesRetained = 0;
    uint64_t retainedTextureIndexBytes = 0;
    uint64_t unsupportedGeometry = 0;
};

bool isBin(const std::string& name) {
    if (name.size() < 4) return false;
    std::string ext = name.substr(name.size() - 4);
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext == ".bin";
}

bool inspect(tmnt::resources::TmntBig42Reader& archive,
             const tmnt::resources::TmntBig42Entry& entry,
             Counts& counts, bool verbose) {
    ++counts.candidates;
    if (!entry.dataRangeValid || entry.payloadSize > tmnt::resources::TmntBig42Reader::kMaxResourceBytes) {
        ++counts.oversize;
        if (verbose) std::cout << "entry=" << entry.index << " skipped=invalid-or-over-limit\n";
        return false;
    }
    std::string error;
    std::vector<uint8_t> stored, decoded, opaqueTail;
    if (!archive.readPayload(entry, stored, error)) {
        ++counts.decodeFailures;
        if (verbose) std::cout << "entry=" << entry.index << " read_error=" << error << "\n";
        return false;
    }
    tmnt::resources::TmntPcDecodeStats decodeStats;
    tmnt::resources::TmntPcResourceDecoder decoder;
    if (!decoder.decode(stored.data(), stored.size(), decoded, opaqueTail, decodeStats, error)) {
        ++counts.decodeFailures;
        if (verbose) std::cout << "entry=" << entry.index << " decode_error=" << error << "\n";
        return false;
    }
    ++counts.decoded;

    std::vector<tmnt::resources::TmntPcFileEntry> records;
    tmnt::resources::TmntPcFileEntryReader fileEntryReader;
    if (!fileEntryReader.read(decoded.data(), decoded.size(), records, error)) {
        ++counts.fileEntryFailures;
        if (verbose) std::cout << "entry=" << entry.index << " fileentry_error=" << error << "\n";
        return false;
    }
    ++counts.fileEntryPass;

    tmnt::resources::ObjMesh mesh;
    tmnt::resources::TmntPcSceneDiagnostics sceneStats;
    tmnt::resources::TmntPcSceneReader sceneReader;
    if (!sceneReader.decodeStaticGeometry(decoded.data(), decoded.size(), mesh, sceneStats, error)) {
        ++counts.sceneFailures;
        if (verbose) std::cout << "entry=" << entry.index << " fileentries=" << records.size()
                               << " static_geometry=none-or-unsupported\n";
        return false;
    }
    ++counts.scenePass;
    counts.instances += sceneStats.renderedObjects;
    counts.triangles += sceneStats.triangles;
    counts.unresolvedMaterials += sceneStats.materialReferencesUnresolvedLocally;
    counts.candidateMaterialGroups += sceneStats.groupMaterialKeysCandidateResolved;
    counts.candidateIndexedTextureGroups += sceneStats.groupIndexedTextureCandidates;
    counts.indexedTextureAttempts += sceneStats.indexedTextureCandidateAttempts;
    counts.maxIndexedTextureAttemptsPerResource = std::max<uint64_t>(
        counts.maxIndexedTextureAttemptsPerResource, sceneStats.indexedTextureCandidateAttempts);
    counts.indexedTexturesRetained += sceneStats.indexedTexturesRetained;
    counts.retainedTextureIndexBytes += sceneStats.retainedTextureIndexBytes;
    counts.unsupportedGeometry += sceneStats.rejectedGeometry;
    if (verbose) {
        std::cout << "entry=" << entry.index << " path=" << entry.path
                  << " decoded_bytes=" << decoded.size() << " fileentries=" << records.size()
                  << " v13_objects=" << sceneStats.version13Objects
                  << " linked_candidates=" << sceneStats.linkedObjects
                  << " material_refs_not_unique_locally=" << sceneStats.materialReferencesUnresolvedLocally
                  << " group_material_key_candidates=" << sceneStats.groupMaterialKeysCandidateResolved
                  << " group_indexed_texture_candidates=" << sceneStats.groupIndexedTextureCandidates
                  << " indexed_texture_candidate_attempts=" << sceneStats.indexedTextureCandidateAttempts
                  << " indexed_textures_retained=" << sceneStats.indexedTexturesRetained
                  << " retained_index_bytes=" << sceneStats.retainedTextureIndexBytes
                  << " rendered_static_objects=" << sceneStats.renderedObjects
                  << " triangles=" << sceneStats.triangles
                  << " linked_geometry_outside_subset=" << sceneStats.rejectedGeometry
                  << " opaque_geometry_tail_bytes=" << sceneStats.geometryOpaqueTailBytes << "\n";
    }
    return true;
}
}

int main(int argc, char** argv) {
    if (argc < 3 || argc > 4) {
        std::cerr << "Usage: tmnt_pc_scene_probe <turtles.bf> --entry <index>\n"
                     "   or: tmnt_pc_scene_probe <turtles.bf> --scan-wow\n"
                     "Reports bounded static-geometry metadata only; writes no game files.\n";
        return 2;
    }
    const std::string archivePath = argv[1];
    const std::string mode = argv[2];
    int selectedIndex = -1;
    if (mode == "--entry" && argc == 4) {
        char* end = nullptr;
        const long parsed = std::strtol(argv[3], &end, 10);
        if (!end || *end != '\0' || parsed < 0 || parsed > 4095) return 2;
        selectedIndex = static_cast<int>(parsed);
    } else if (mode != "--scan-wow" || argc != 3) {
        return 2;
    }

    const int fd = open(archivePath.c_str(), O_RDONLY);
    if (fd < 0) { std::cerr << "Could not open archive\n"; return 1; }
    tmnt::resources::TmntBig42Reader archive;
    std::string error;
    const bool opened = archive.openFd(fd, UINT64_MAX, error);
    close(fd);
    if (!opened) { std::cerr << error << "\n"; return 1; }
    tmnt::resources::TmntBig42Index index;
    if (!archive.readIndex(index, error) || index.version != 42) {
        std::cerr << (error.empty() ? "unsupported BIG version" : error) << "\n";
        return 1;
    }

    Counts counts;
    if (mode == "--entry") {
        if (static_cast<size_t>(selectedIndex) >= index.entries.size()) return 2;
        const auto& entry = index.entries[static_cast<size_t>(selectedIndex)];
        if (!isBin(entry.name)) { std::cerr << "selected entry is not named .bin\n"; return 2; }
        if (!inspect(archive, entry, counts, true)) return 1;
        return 0;
    }

    for (const auto& entry : index.entries)
        if (isBin(entry.name) && entry.name.find("_wow") != std::string::npos)
            inspect(archive, entry, counts, false);
    std::cout << "wow_bin_candidates=" << counts.candidates
              << " decoded=" << counts.decoded
              << " fileentry_pass=" << counts.fileEntryPass
              << " scene_with_static_geometry=" << counts.scenePass
              << " oversized_or_invalid=" << counts.oversize
              << " decode_failures=" << counts.decodeFailures
              << " fileentry_failures=" << counts.fileEntryFailures
              << " no_supported_geometry=" << counts.sceneFailures
              << " object_placements=" << counts.instances
              << " material_refs_not_unique_locally=" << counts.unresolvedMaterials
              << " group_material_key_candidates=" << counts.candidateMaterialGroups
              << " group_indexed_texture_candidates=" << counts.candidateIndexedTextureGroups
              << " indexed_texture_candidate_attempts=" << counts.indexedTextureAttempts
              << " max_indexed_texture_attempts_per_resource=" << counts.maxIndexedTextureAttemptsPerResource
              << " indexed_textures_retained=" << counts.indexedTexturesRetained
              << " retained_index_bytes=" << counts.retainedTextureIndexBytes
              << " triangles=" << counts.triangles
              << " linked_geometry_outside_subset=" << counts.unsupportedGeometry << "\n";
    return counts.decodeFailures || counts.fileEntryFailures ? 1 : 0;
}
