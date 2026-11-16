#include "resources/ps2_iso_scene_loader.h"

#include "resources/ps2_big_reader.h"
#include "resources/ps2_iso_reader.h"
#include "resources/ps2_resource_decoder.h"
#include "resources/ps2_geo_mesh_reader.h"

#include <algorithm>
#include <unordered_set>
#include <utility>
#include <vector>

namespace tmnt::resources {

bool Ps2IsoSceneLoader::load(int isoFd, uint64_t isoBytes, uint32_t resourceIndex,
                             Ps2JadeScene& scene, Ps2IsoSceneLoadReport& report,
                             std::string& error) const {
    scene = {};
    report = {};
    Ps2IsoReader isoReader;
    Ps2IsoReport iso;
    if (!isoReader.inspectFd(isoFd, isoBytes, iso, error)) return false;
    const auto archive = std::find_if(iso.recognized.begin(), iso.recognized.end(),
        [](const Ps2IsoFile& file) { return file.path.find("TURTLES.BF") != std::string::npos; });
    if (archive == iso.recognized.end()) {
        error = "TURTLES.BF was not found in the selected ISO.";
        return false;
    }

    const uint64_t archiveBase = uint64_t(archive->extentLba) * Ps2IsoReader::kExpectedBlockBytes;
    Ps2BigReader bigReader;
    Ps2BigReport big;
    if (!bigReader.inspectFdRange(isoFd, archiveBase, archive->sizeBytes, big, error)) return false;
    if (resourceIndex >= big.entries.size()) {
        error = "Selected level resource index is outside TURTLES.BF.";
        return false;
    }
    const uint32_t storedBytes = big.entries[resourceIndex].size;
    if (storedBytes == 0 || storedBytes > kMaxStoredResourceBytes) {
        error = "Selected level resource is empty or exceeds the 16 MiB safety limit.";
        return false;
    }

    std::vector<uint8_t> raw;
    if (!bigReader.readEntryFdRange(isoFd, archiveBase, archive->sizeBytes,
                                    resourceIndex, raw, error)) return false;
    Ps2ResourceDecoder decoder;
    PopLzoStats lzoStats;
    std::vector<uint8_t> decoded;
    if (!decoder.decodePopLzo(raw.data(), raw.size(), decoded, lzoStats, error,
                              kMaxDecodedResourceBytes)) return false;
    raw.clear();
    raw.shrink_to_fit();

    Ps2JadeSceneReader sceneReader;
    std::string localError;
    const bool localDecoded = sceneReader.decodeResource(decoded.data(), decoded.size(), scene, localError);
    JadeFileEntryReport levelEntries;
    Ps2ResourceDecoder entryReader;
    const bool entriesParsed = entryReader.inspectFileEntries(decoded.data(), decoded.size(),
                                                               levelEntries, error);
    std::unordered_set<uint32_t> localGeometryKeys;
    for (const auto& mesh : scene.meshes) localGeometryKeys.insert(mesh.geometryKey);
    std::unordered_set<uint32_t> wantedGeometryKeys;
    if (entriesParsed) {
        for (const auto& object : levelEntries.gameObjects) {
            if (object.hasReferencePair && object.referenceA != 0 &&
                localGeometryKeys.find(object.referenceA) == localGeometryKeys.end())
                wantedGeometryKeys.insert(object.referenceA);
        }
    }

    std::vector<Ps2JadeSceneMesh> externalMeshes;
    std::unordered_set<uint32_t> resolvedGeometryKeys;
    size_t externalResourcesScanned = 0;
    if (wantedGeometryKeys.size() > Ps2JadeSceneReader::kMaxSceneMeshes) {
        error = "Scene resource references more GEO keys than the bounded 2048-mesh loader supports.";
        return false;
    }
    if (!wantedGeometryKeys.empty()) {
        Ps2GeoMeshReader geoReader;
        for (uint32_t scanIndex = 0; scanIndex < big.entries.size() &&
             resolvedGeometryKeys.size() < wantedGeometryKeys.size(); ++scanIndex) {
            if (scanIndex == resourceIndex) continue;
            const uint32_t scanBytes = big.entries[scanIndex].size;
            if (scanBytes == 0 || scanBytes > kMaxStoredResourceBytes) continue;
            std::vector<uint8_t> scanRaw;
            std::string scanError;
            if (!bigReader.readEntryFdRange(isoFd, archiveBase, archive->sizeBytes,
                                            scanIndex, scanRaw, scanError)) continue;
            ++externalResourcesScanned;
            std::vector<uint8_t> scanDecoded;
            PopLzoStats scanStats;
            if (!decoder.decodePopLzo(scanRaw.data(), scanRaw.size(), scanDecoded,
                                      scanStats, scanError, kMaxDecodedResourceBytes)) continue;
            scanRaw.clear();
            scanRaw.shrink_to_fit();
            JadeFileEntryReport scanEntries;
            if (!entryReader.inspectFileEntries(scanDecoded.data(), scanDecoded.size(),
                                                scanEntries, scanError)) continue;
            for (const auto& record : scanEntries.records) {
                if (wantedGeometryKeys.find(record.key) == wantedGeometryKeys.end() ||
                    resolvedGeometryKeys.find(record.key) != resolvedGeometryKeys.end() ||
                    record.payloadOffset > scanDecoded.size() ||
                    record.payloadBytes > scanDecoded.size() - record.payloadOffset) continue;
                ObjMesh candidate;
                if (!geoReader.decode(scanDecoded.data() + record.payloadOffset,
                                      record.payloadBytes, candidate, scanError)) continue;
                resolvedGeometryKeys.insert(record.key);
                externalMeshes.push_back({record.key, std::move(candidate)});
            }
            scanDecoded.clear();
            scanDecoded.shrink_to_fit();
        }
    }

    if (!localDecoded || !externalMeshes.empty()) {
        if (!sceneReader.decodeResource(decoded.data(), decoded.size(), scene,
                                        localError, &externalMeshes)) {
            if (entriesParsed && !wantedGeometryKeys.empty()) {
                error = "Scene resource " + std::to_string(resourceIndex) + " has " +
                    std::to_string(levelEntries.gameObjects.size()) + " GAO records; resolved " +
                    std::to_string(resolvedGeometryKeys.size()) + "/" +
                    std::to_string(wantedGeometryKeys.size()) +
                    " referenced external GEO keys across " +
                    std::to_string(externalResourcesScanned) +
                    " archive resources, but no renderable instances were accepted. Parser: " + localError;
            } else {
                error = localError;
            }
            return false;
        }
    }

    report.resourceIndex = resourceIndex;
    report.storedResourceBytes = storedBytes;
    report.decodedResourceBytes = lzoStats.decodedBytes;
    report.geoCandidates = scene.geoCandidateCount;
    report.geoDecoded = scene.geoDecodedCount;
    report.gameObjects = entriesParsed ? levelEntries.gameObjects.size() : scene.gameObjectCount;
    report.sceneInstances = scene.instances.size();
    report.instancesWithoutMesh = scene.instancesWithoutMesh;
    report.externalGeometryRefsResolved = resolvedGeometryKeys.size();
    report.externalResourcesScanned = externalResourcesScanned;
    report.hasStartPoint = scene.hasStartPoint;
    error.clear();
    return true;
}

} // namespace tmnt::resources
