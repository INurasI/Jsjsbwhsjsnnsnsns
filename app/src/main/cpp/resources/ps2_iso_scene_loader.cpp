#include "resources/ps2_iso_scene_loader.h"

#include "resources/ps2_big_reader.h"
#include "resources/ps2_iso_reader.h"
#include "resources/ps2_resource_decoder.h"

#include <algorithm>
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
    if (!sceneReader.decodeResource(decoded.data(), decoded.size(), scene, error)) return false;
    report.resourceIndex = resourceIndex;
    report.storedResourceBytes = storedBytes;
    report.decodedResourceBytes = lzoStats.decodedBytes;
    report.geoCandidates = scene.geoCandidateCount;
    report.geoDecoded = scene.geoDecodedCount;
    report.gameObjects = scene.gameObjectCount;
    report.sceneInstances = scene.instances.size();
    report.instancesWithoutMesh = scene.instancesWithoutMesh;
    report.hasStartPoint = scene.hasStartPoint;
    error.clear();
    return true;
}

} // namespace tmnt::resources
