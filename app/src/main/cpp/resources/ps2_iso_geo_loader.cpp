#include "ps2_iso_geo_loader.h"

#include "ps2_big_reader.h"
#include "ps2_iso_reader.h"
#include "ps2_resource_decoder.h"

#include <algorithm>
#include <new>
#include <utility>

namespace tmnt::resources {

bool Ps2IsoGeoLoader::load(int isoFd, uint64_t isoBytes, uint32_t resourceIndex,
                           uint32_t geoKey, ObjMesh& mesh,
                           Ps2IsoGeoLoadReport& report, std::string& error) const {
    report = {};
    mesh = {};
    Ps2IsoReader isoReader;
    Ps2IsoReport iso;
    if (!isoReader.inspectFd(isoFd, isoBytes, iso, error)) return false;
    const auto archive = std::find_if(iso.recognized.begin(), iso.recognized.end(),
        [](const Ps2IsoFile& file) { return file.path.find("TURTLES.BF") != std::string::npos; });
    if (archive == iso.recognized.end()) { error = "TURTLES.BF was not found in the selected ISO."; return false; }

    const uint64_t archiveBase = uint64_t(archive->extentLba) * Ps2IsoReader::kExpectedBlockBytes;
    Ps2BigReader bigReader;
    Ps2BigReport big;
    if (!bigReader.inspectFdRange(isoFd, archiveBase, archive->sizeBytes, big, error)) return false;
    if (resourceIndex >= big.entries.size()) { error = "Selected resource index is outside TURTLES.BF."; return false; }
    const uint32_t storedBytes = big.entries[resourceIndex].size;
    if (storedBytes == 0 || storedBytes > kMaxStoredResourceBytes) {
        error = "Selected resource is empty or exceeds the 16 MiB stored-resource limit."; return false;
    }

    Ps2ResourceDecoder decoder;
    std::vector<uint8_t> raw;
    if (!bigReader.readEntryFdRange(isoFd, archiveBase, archive->sizeBytes, resourceIndex, raw, error)) return false;
    PopLzoStats stats;
    std::vector<uint8_t> decoded;
    if (!decoder.decodePopLzo(raw.data(), raw.size(), decoded, stats, error, kMaxDecodedResourceBytes)) return false;
    raw.clear(); raw.shrink_to_fit();

    std::vector<uint8_t> payload;
    if (!decoder.extractFileEntryPayloadByKey(decoded.data(), decoded.size(), geoKey, payload, error)) return false;
    decoded.clear(); decoded.shrink_to_fit();

    ObjMesh candidate;
    Ps2GeoMeshReader geoReader;
    if (!geoReader.decode(payload.data(), payload.size(), candidate, error)) return false;
    report.resourceIndex = resourceIndex;
    report.geoKey = geoKey;
    report.storedResourceBytes = storedBytes;
    report.decodedResourceBytes = stats.decodedBytes;
    report.geoPayloadBytes = payload.size();
    mesh = std::move(candidate);
    error.clear();
    return true;
}

} // namespace tmnt::resources
