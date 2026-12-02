#include "resources/ps2_iso_scene_loader.h"

#include "resources/ps2_big_reader.h"
#include "resources/ps2_iso_reader.h"
#include "resources/ps2_resource_decoder.h"
#include "resources/ps2_geo_mesh_reader.h"

#include <algorithm>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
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
    std::unordered_set<uint32_t> foundGeometryKeys;
    std::map<uint32_t, size_t> matchingEntryTypes;
    std::map<std::string, size_t> geoParseFailures;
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
                foundGeometryKeys.insert(record.key);
                ++matchingEntryTypes[record.type];
                ObjMesh candidate;
                if (!geoReader.decode(scanDecoded.data() + record.payloadOffset,
                                      record.payloadBytes, candidate, scanError)) {
                    ++geoParseFailures[scanError];
                    continue;
                }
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
                std::ostringstream diagnostic;
                diagnostic << "Scene resource " << resourceIndex << " has "
                           << levelEntries.gameObjects.size() << " GAO records; archive FileEntry matches "
                           << foundGeometryKeys.size() << "/" << wantedGeometryKeys.size()
                           << " referenced GEO keys, but the GEO parser accepted only "
                           << resolvedGeometryKeys.size() << ". Scanned "
                           << externalResourcesScanned << " resources. Matched FileEntry types:";
                if (matchingEntryTypes.empty()) diagnostic << " none";
                for (const auto& typeCount : matchingEntryTypes)
                    diagnostic << " 0x" << std::hex << typeCount.first << std::dec
                               << "=" << typeCount.second;
                if (!geoParseFailures.empty()) {
                    std::vector<std::pair<std::string, size_t>> orderedFailures(
                        geoParseFailures.begin(), geoParseFailures.end());
                    std::sort(orderedFailures.begin(), orderedFailures.end(),
                        [](const auto& left, const auto& right) {
                            if (left.second != right.second) return left.second > right.second;
                            return left.first < right.first;
                        });
                    const size_t showFailures = std::min<size_t>(8, orderedFailures.size());
                    diagnostic << ". GEO parser rejections (top " << showFailures << "/"
                               << orderedFailures.size() << " reasons):";
                    for (size_t i = 0; i < showFailures; ++i)
                        diagnostic << " [" << orderedFailures[i].second << "x "
                                   << orderedFailures[i].first << "]";
                    if (orderedFailures.size() > showFailures)
                        diagnostic << " (plus " << orderedFailures.size() - showFailures
                                   << " less-common reasons)";
                }
                std::vector<uint32_t> unresolved;
                for (uint32_t key : wantedGeometryKeys)
                    if (resolvedGeometryKeys.find(key) == resolvedGeometryKeys.end())
                        unresolved.push_back(key);
                std::sort(unresolved.begin(), unresolved.end());
                diagnostic << ". Unresolved GEO keys:";
                const size_t keyLimit = std::min<size_t>(unresolved.size(), 12);
                for (size_t i = 0; i < keyLimit; ++i)
                    diagnostic << " 0x" << std::hex << unresolved[i] << std::dec;
                if (unresolved.size() > keyLimit)
                    diagnostic << " (and " << unresolved.size() - keyLimit << " more)";
                diagnostic << ". No renderable instances were accepted. Parser: " << localError;
                error = diagnostic.str();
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
    report.geoRejected = scene.geoRejectedCount;
    report.commonGeoRejection = scene.commonGeoRejection;
    report.hierarchyFlags = scene.hierarchyFlags;
    report.hierarchyLocalsResolved = scene.hierarchyLocalsResolved;
    report.hierarchyParentsResolved = scene.hierarchyParentsResolved;
    report.hierarchyCycles = scene.hierarchyCycles;
    report.drawVertexCount = scene.drawVertexCount;
    report.drawTriangleCount = scene.drawTriangleCount;
    report.hasWorldBounds = scene.hasWorldBounds;
    report.worldBoundsMin = scene.worldBoundsMin;
    report.worldBoundsMax = scene.worldBoundsMax;
    report.gameObjects = entriesParsed ? levelEntries.gameObjects.size() : scene.gameObjectCount;
    report.sceneInstances = scene.instances.size();
    report.instancesWithoutMesh = scene.instancesWithoutMesh;
    report.referencedGeometryKeys = wantedGeometryKeys.size();
    report.externalGeometryKeysFound = foundGeometryKeys.size();
    report.unresolvedGeometryKeys = wantedGeometryKeys.size() -
                                    std::min(wantedGeometryKeys.size(), resolvedGeometryKeys.size());
    if (!geoParseFailures.empty()) {
        const auto common = std::max_element(geoParseFailures.begin(), geoParseFailures.end(),
            [](const auto& left, const auto& right) {
                if (left.second != right.second) return left.second < right.second;
                return left.first > right.first;
            });
        report.commonExternalGeoRejection = common->first;
    }
    report.externalGeometryRefsResolved = resolvedGeometryKeys.size();
    report.externalResourcesScanned = externalResourcesScanned;
    report.hasStartPoint = scene.hasStartPoint;
    error.clear();
    return true;
}

} // namespace tmnt::resources
