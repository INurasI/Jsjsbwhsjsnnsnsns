#include "resources/ps2_iso_bulk_scanner.h"

#include "resources/ps2_big_reader.h"
#include "resources/ps2_geo_mesh_reader.h"
#include "resources/ps2_iso_reader.h"
#include "resources/ps2_resource_decoder.h"

#include <algorithm>
#include <iomanip>
#include <map>
#include <new>
#include <sstream>
#include <unordered_map>
#include <utility>
#include <vector>

namespace tmnt::resources {
namespace {

void appendBounded(std::string& output, const std::string& line, size_t limit,
                   uint64_t& omitted) {
    if (line.size() <= limit - std::min(limit, output.size())) output += line;
    else ++omitted;
}

std::string hex32(uint32_t value) {
    std::ostringstream out;
    out << "0x" << std::hex << std::setw(8) << std::setfill('0') << value;
    return out.str();
}

std::string safeField(std::string value) {
    for (char& ch : value) {
        const unsigned char byte = static_cast<unsigned char>(ch);
        if (byte < 0x20 || byte == 0x7f) ch = ' ';
    }
    return value;
}

std::string errorField(const std::string& error) {
    std::string value = safeField(error);
    if (value.size() > 240) value.resize(240);
    return value;
}

const Ps2IsoFile* findTurtlesBf(const Ps2IsoReport& report) {
    const auto found = std::find_if(report.recognized.begin(), report.recognized.end(),
        [](const Ps2IsoFile& file) { return !file.directory && file.path.find("TURTLES.BF") != std::string::npos; });
    return found == report.recognized.end() ? nullptr : &*found;
}

} // namespace

bool Ps2IsoBulkScanner::scanFd(int isoFd, uint64_t isoBytes, std::string& reportText,
                               Ps2IsoBulkScanSummary& summary, std::string& error) const {
    reportText.clear();
    summary = {};
    Ps2IsoReader isoReader;
    Ps2IsoReport isoReport;
    if (!isoReader.inspectFd(isoFd, isoBytes, isoReport, error)) return false;
    const Ps2IsoFile* archive = findTurtlesBf(isoReport);
    if (!archive) {
        error = "В выбранном ISO не найден DATA/TURTLES.BF.";
        return false;
    }

    const uint64_t archiveBase = uint64_t(archive->extentLba) * Ps2IsoReader::kExpectedBlockBytes;
    Ps2BigReader bigReader;
    Ps2BigReport bigReport;
    if (!bigReader.inspectFdRange(isoFd, archiveBase, archive->sizeBytes, bigReport, error)) return false;
    summary.indexedResources = bigReport.entryCount;

    constexpr size_t kResourceListingLimit = 1536 * 1024;
    constexpr size_t kGeoListingLimit = 2560 * 1024;
    constexpr size_t kEntryListingLimit = 19 * 1024 * 1024;
    std::string resourceRows, geoRows, entryRows;
    resourceRows.reserve(std::min(kResourceListingLimit, size_t(bigReport.entryCount) * 160));
    geoRows.reserve(16 * 1024);
    entryRows.reserve(64 * 1024);
    uint64_t omittedResourceRows = 0, omittedGeoRows = 0, omittedEntryRows = 0;
    std::map<uint32_t, uint64_t> aggregateTypes;
    Ps2ResourceDecoder decoder;
    Ps2GeoMeshReader geoReader;

    for (uint32_t resourceIndex = 0; resourceIndex < bigReport.entryCount; ++resourceIndex) {
        const Ps2BigEntry& indexed = bigReport.entries[resourceIndex];
        summary.storedBytesIndexed += indexed.size;
        if (indexed.size == 0 || indexed.size > kMaxStoredResourceBytes) {
            ++summary.resourcesSkippedByLimits;
            std::ostringstream row;
            row << "RESOURCE\t" << resourceIndex << '\t' << safeField(indexed.storedName)
                << '\t' << indexed.size << "\tSKIPPED_LIMIT\tstored-size-out-of-range\n";
            appendBounded(resourceRows, row.str(), kResourceListingLimit, omittedResourceRows);
            continue;
        }

        std::vector<uint8_t> raw;
        std::string resourceError;
        if (!bigReader.readRangeFdRange(isoFd, archiveBase, archive->sizeBytes,
                                        indexed.offset, indexed.size, raw, resourceError)) {
            ++summary.resourcesWithErrors;
            std::ostringstream row;
            row << "RESOURCE\t" << resourceIndex << '\t' << safeField(indexed.storedName)
                << '\t' << indexed.size << "\tREAD_ERROR\t" << errorField(resourceError) << '\n';
            appendBounded(resourceRows, row.str(), kResourceListingLimit, omittedResourceRows);
            continue;
        }
        ++summary.resourcesRead;
        PopLzoStats lzoStats;
        std::vector<uint8_t> decoded;
        if (!decoder.decodePopLzo(raw.data(), raw.size(), decoded, lzoStats, resourceError,
                                  kMaxDecodedResourceBytes)) {
            ++summary.resourcesWithErrors;
            std::ostringstream row;
            row << "RESOURCE\t" << resourceIndex << '\t' << safeField(indexed.storedName)
                << '\t' << indexed.size << "\tLZO_ERROR\t" << errorField(resourceError) << '\n';
            appendBounded(resourceRows, row.str(), kResourceListingLimit, omittedResourceRows);
            continue;
        }
        ++summary.resourcesDecoded;
        summary.decodedBytesScanned += decoded.size();
        std::vector<uint8_t>().swap(raw);

        JadeFileEntryReport entries;
        if (!decoder.inspectFileEntries(decoded.data(), decoded.size(), entries, resourceError)) {
            ++summary.resourcesWithErrors;
            std::ostringstream row;
            row << "RESOURCE\t" << resourceIndex << '\t' << safeField(indexed.storedName)
                << '\t' << indexed.size << "\tFILEENTRY_ERROR\t" << decoded.size()
                << '\t' << errorField(resourceError) << '\n';
            appendBounded(resourceRows, row.str(), kResourceListingLimit, omittedResourceRows);
            continue;
        }
        ++summary.fileEntryStreamsParsed;
        summary.fileEntryCount += entries.entryCount;
        summary.namedGameObjectCount += entries.gameObjects.size();
        std::unordered_map<size_t, const JadeGameObjectEntry*> gameObjectsByIndex;
        gameObjectsByIndex.reserve(entries.gameObjects.size());
        for (const JadeGameObjectEntry& object : entries.gameObjects)
            gameObjectsByIndex.emplace(object.fileEntryIndex, &object);

        size_t geoCandidatesInResource = 0, geoDecodedInResource = 0;
        std::ostringstream typeCounts;
        for (size_t i = 0; i < entries.types.size(); ++i) {
            const auto& type = entries.types[i];
            aggregateTypes[type.type] += type.count;
            if (i) typeCounts << ',';
            typeCounts << hex32(type.type) << ':' << type.count;
        }

        for (const JadeFileEntryRecord& record : entries.records) {
            const auto objectFound = gameObjectsByIndex.find(record.fileEntryIndex);
            const JadeGameObjectEntry* object = objectFound == gameObjectsByIndex.end()
                ? nullptr : objectFound->second;
            std::ostringstream row;
            row << "ENTRY\t" << resourceIndex << '\t' << record.fileEntryIndex << '\t'
                << hex32(record.key) << '\t' << hex32(record.type) << '\t' << record.payloadBytes;
            if (object) {
                row << "\tGAO\t" << safeField(object->name);
                if (object->hasReferencePair)
                    row << '\t' << hex32(object->referenceA) << '\t' << hex32(object->referenceB);
            }
            if (record.type == 1) {
                ++geoCandidatesInResource;
                ++summary.geoCandidates;
                ObjMesh mesh;
                std::string geoError;
                const bool valid = record.payloadOffset <= decoded.size() &&
                    record.payloadBytes <= decoded.size() - record.payloadOffset &&
                    geoReader.decode(decoded.data() + record.payloadOffset, record.payloadBytes, mesh, geoError);
                std::ostringstream geoRow;
                geoRow << "GEO\t" << resourceIndex << '\t' << record.fileEntryIndex << '\t'
                       << hex32(record.key) << '\t' << (valid ? "OK" : "DECODE_ERROR");
                if (valid) {
                    ++geoDecodedInResource;
                    ++summary.geoDecoded;
                    summary.geoVertices += mesh.sourceVertexCount;
                    summary.geoTriangles += mesh.triangleCount / 2;
                    geoRow << "\tvertices=" << mesh.sourceVertexCount
                           << "\tstrip_triangles=" << mesh.triangleCount / 2
                           << "\tskinned=" << (!mesh.boneIndices.empty() ? "yes" : "no");
                    row << "\tGEO_OK\t" << mesh.sourceVertexCount << '\t' << mesh.triangleCount / 2;
                } else {
                    const std::string why = geoError.empty() ? "payload-range-invalid" : errorField(geoError);
                    geoRow << '\t' << why;
                    row << "\tGEO_ERROR\t" << why;
                }
                geoRow << '\n';
                appendBounded(geoRows, geoRow.str(), kGeoListingLimit, omittedGeoRows);
            }
            row << '\n';
            appendBounded(entryRows, row.str(), kEntryListingLimit, omittedEntryRows);
        }

        std::ostringstream resourceRow;
        resourceRow << "RESOURCE\t" << resourceIndex << '\t' << safeField(indexed.storedName)
                    << '\t' << indexed.size << "\tOK\tdecoded=" << decoded.size()
                    << "\tentries=" << entries.entryCount << "\tgaos=" << entries.gameObjects.size()
                    << "\tgeo=" << geoDecodedInResource << '/' << geoCandidatesInResource
                    << "\ttypes=" << typeCounts.str() << '\n';
        appendBounded(resourceRows, resourceRow.str(), kResourceListingLimit, omittedResourceRows);
    }

    summary.omittedReportLines = omittedResourceRows + omittedGeoRows + omittedEntryRows;
    std::ostringstream header;
    header << "TMNT PS2 full ISO / TURTLES.BF inventory v2\n"
           << "Read-only scan: no ISO extraction or modification; one bounded resource decoded at a time.\n"
           << "ISO bytes=" << isoReport.imageBytes << " volume=" << safeField(isoReport.volumeId)
           << " archive=" << safeField(archive->path) << " archive_bytes=" << archive->sizeBytes << '\n'
           << "SUMMARY resources=" << summary.indexedResources
           << " read=" << summary.resourcesRead << " lzo_decoded=" << summary.resourcesDecoded
           << " fileentry_streams=" << summary.fileEntryStreamsParsed
           << " stored_bytes_indexed=" << summary.storedBytesIndexed
           << " decoded_bytes=" << summary.decodedBytesScanned
           << " fileentries=" << summary.fileEntryCount << " named_gaos=" << summary.namedGameObjectCount
           << " geo_candidates=" << summary.geoCandidates << " geo_decoded=" << summary.geoDecoded
           << " geo_vertices_sum=" << summary.geoVertices << " geo_strip_triangles_sum=" << summary.geoTriangles
           << " skipped_by_limit=" << summary.resourcesSkippedByLimits
           << " resource_errors=" << summary.resourcesWithErrors
           << " omitted_report_lines=" << summary.omittedReportLines << '\n'
           << "AGGREGATE_FILEENTRY_TYPES (hex-type:record-count)\n";
    for (const auto& pair : aggregateTypes)
        header << hex32(pair.first) << '\t' << pair.second << '\n';
    header << "\nRESOURCE rows: index, stored-name, stored-bytes, status, decoded-size, entry count, GAO count, GEO result, type counts.\n"
           << "GEO rows: every type-1 candidate and its parser result. ENTRY rows: every parsed FileEntry key/type/size and, when recognized, GAO name/references.\n\n";

    reportText.reserve(std::min(kMaxReportBytes,
        header.str().size() + resourceRows.size() + geoRows.size() + entryRows.size() + 256));
    reportText = header.str();
    reportText += resourceRows;
    reportText += "\nALL TYPE-1 GEO CANDIDATES\n";
    reportText += geoRows;
    reportText += "\nALL FILEENTRY RECORDS\n";
    reportText += entryRows;
    if (summary.omittedReportLines != 0) {
        reportText += "\nREPORT_LISTING_LIMIT reached; omitted rows=" +
            std::to_string(summary.omittedReportLines) +
            ". All-resource totals and type aggregates above still cover the full scan.\n";
    }
    error.clear();
    return true;
}

} // namespace tmnt::resources
