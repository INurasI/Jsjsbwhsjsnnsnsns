// Measures the skinning ponderation blocks of PC geometry records in a BIG v42 archive.
//
// Layout (Ray1Map, GEO_GeometricObject_Ponderation / VertexPonderation, at Jade a619c0d):
//   flags i16 at 40, list count u16 at 42; then per list: bone index i16, weight count u16, a 68-byte bind
//   matrix (a 72-byte list header in all), and one u32 per weight: vertex index in the low 16 bits, the upper 16 bits of a float32 in the high
//   16 bits (the low 16 mantissa bits are zero).
//
// The app's PC geometry reader reads the bind pose and skips these weights. This probe only counts them, so the
// next decision (keep the weights, or not) rests on the archive rather than on the sample of 1,702 resources.
// It writes nothing into the app and it never prints payload bytes: only counts, bone indices, and resource names
// that are already in docs/artifacts/pc_big42_entries.json.
//
// Build: the same command as the walk host in .github/workflows/ci.yml (pc_real_archive), with this file as the
// main source. Run: probe <turtles.bf> [--out file.json] [--source-sha256 H] [--source-bytes N] | probe --self-test

#include "resources/tmnt_big42_reader.h"
#include "resources/tmnt_pc_file_entry_reader.h"
#include "resources/tmnt_pc_geometry_reader.h"
#include "resources/tmnt_pc_resource_decoder.h"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace tmnt::resources;

namespace {

uint32_t le32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
uint16_t le16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
int32_t le16s(const uint8_t* p) { return int32_t(int16_t(le16(p))); }

struct PonderationStats {
    uint64_t lists = 0;
    uint64_t weights = 0;
    uint64_t weightIndexOutOfRange = 0;
    uint64_t weightNonFinite = 0;
    uint64_t weightNegative = 0;
    uint64_t duplicateVertexInList = 0;
    uint64_t duplicateBoneInRecord = 0;
    uint64_t verticesTotal = 0;
    uint64_t verticesWithoutInfluence = 0;
    uint64_t sumWithinOnePercentOfOne = 0;
    uint64_t sumOutsideOnePercent = 0;
    double maxSumDeviation = 0.0;
    std::map<uint32_t, uint64_t> influencesPerVertex;  // capped at 8
    std::set<int32_t> bones;
    int32_t minBone = std::numeric_limits<int32_t>::max();
    int32_t maxBone = std::numeric_limits<int32_t>::min();
};

// Returns false with `why` set when the block does not walk to a consistent end. The caller counts it as refused.
bool parsePonderation(const uint8_t* payload, size_t size, uint32_t vertexCount, PonderationStats& s,
                      std::string& why) {
    if (size < 44) { why = "record shorter than the ponderation header"; return false; }
    const uint16_t lists = le16(payload + 42);
    size_t at = 44;
    std::vector<float> sum(vertexCount, 0.0f);
    std::vector<uint8_t> count(vertexCount, 0);
    std::set<int32_t> recordBones;
    for (uint16_t i = 0; i < lists; ++i) {
        if (at + 72 > size) { why = "truncated list header"; return false; }
        const int32_t bone = le16s(payload + at);
        const uint16_t weights = le16(payload + at + 2);
        at += 72;
        if (size_t(weights) * 4 > size - at) { why = "truncated weights"; return false; }
        if (!recordBones.insert(bone).second) ++s.duplicateBoneInRecord;
        s.bones.insert(bone);
        s.minBone = std::min(s.minBone, bone);
        s.maxBone = std::max(s.maxBone, bone);
        ++s.lists;
        std::set<uint32_t> seenVertices;
        for (uint16_t w = 0; w < weights; ++w) {
            const uint32_t raw = le32(payload + at + 4 * size_t(w));
            const uint32_t vertex = raw & 0xFFFFu;
            const uint32_t floatBits = raw & 0xFFFF0000u;
            float weight = 0.0f;
            std::memcpy(&weight, &floatBits, sizeof weight);
            ++s.weights;
            if (vertex >= vertexCount) { ++s.weightIndexOutOfRange; continue; }
            if (!std::isfinite(weight)) { ++s.weightNonFinite; continue; }
            if (weight < 0.0f) ++s.weightNegative;
            if (!seenVertices.insert(vertex).second) ++s.duplicateVertexInList;
            sum[vertex] += weight;
            if (count[vertex] < 255) ++count[vertex];
        }
        at += size_t(weights) * 4;
    }
    for (uint32_t v = 0; v < vertexCount; ++v) {
        ++s.verticesTotal;
        if (count[v] == 0) { ++s.verticesWithoutInfluence; continue; }
        ++s.influencesPerVertex[std::min<uint32_t>(count[v], 8)];
        const double deviation = std::fabs(double(sum[v]) - 1.0);
        s.maxSumDeviation = std::max(s.maxSumDeviation, deviation);
        if (deviation <= 0.01) ++s.sumWithinOnePercentOfOne; else ++s.sumOutsideOnePercent;
    }
    return true;
}

std::string histogramJson(const std::map<uint32_t, uint64_t>& h) {
    std::ostringstream out;
    out << "{";
    bool first = true;
    for (const auto& [key, value] : h) {
        out << (first ? "" : ",") << "\"" << key << "\":" << value;
        first = false;
    }
    out << "}";
    return out.str();
}

int runSelfTest() {
    // One record-sized buffer: flags, two lists, the weights, and the bind matrices (zeros are fine here).
    auto put32 = [](std::vector<uint8_t>& b, size_t at, uint32_t v) {
        for (int i = 0; i < 4; ++i) b[at + i] = uint8_t(v >> (8 * i));
    };
    auto putWeight = [&](std::vector<uint8_t>& b, size_t at, uint32_t vertex, float weight) {
        uint32_t bits = 0;
        std::memcpy(&bits, &weight, sizeof bits);
        put32(b, at, (bits & 0xFFFF0000u) | (vertex & 0xFFFFu));
    };
    auto build = [&](uint32_t extraVertex) {
        std::vector<uint8_t> b(44 + 72 + 2 * 4 + 72 + 1 * 4, 0);
        b[42] = 2;  // two lists
        size_t at = 44;
        b[at] = 3;  b[at + 2] = 2;  // bone 3, two weights
        at += 72;
        putWeight(b, at, 0, 0.25f);
        putWeight(b, at + 4, extraVertex, 0.75f);
        at += 8;
        b[at] = 5; b[at + 2] = 1;   // bone 5, one weight
        at += 72;
        putWeight(b, at, 1, 0.5f);
        return b;
    };
    int failures = 0;
    auto check = [&](bool ok, const char* what) {
        if (!ok) { ++failures; std::cerr << "self-test failed: " << what << "\n"; }
    };
    {
        PonderationStats s;
        std::string why;
        const auto b = build(1);
        check(parsePonderation(b.data(), b.size(), 2, s, why), "well-formed block parses");
        check(s.lists == 2 && s.weights == 3, "two lists and three weights are counted");
        check(s.weightIndexOutOfRange == 0, "no index is out of range");
        check(s.minBone == 3 && s.maxBone == 5, "bone indices are read from the list headers");
        check(s.verticesWithoutInfluence == 0, "both vertices have influences");
        // v0 = 0.25 and v1 = 0.75 + 0.5 = 1.25: both sums are outside one percent of one.
        check(s.sumOutsideOnePercent == 2 && s.sumWithinOnePercentOfOne == 0,
              "sums 0.25 and 1.25 are both outside one percent of one");
    }
    {
        PonderationStats s;
        std::string why;
        const auto b = build(7);  // vertex 7 is outside a two-vertex record
        check(parsePonderation(b.data(), b.size(), 2, s, why), "out-of-range index does not refuse the block");
        check(s.weightIndexOutOfRange == 1, "out-of-range index is counted");
    }
    {
        PonderationStats s;
        std::string why;
        auto b = build(1);
        b.resize(b.size() - 8);  // cut into the last weights
        check(!parsePonderation(b.data(), b.size(), 2, s, why), "a truncated block is refused");
    }
    if (failures == 0) std::cout << "self-test ok\n";
    return failures == 0 ? 0 : 1;
}

}  // namespace

// Walks the record layout the reader uses (header, ponderation, normals, colours, UVs, elements, triangles, strip flag,
// sprites count). The colour block is read as colourCount * 4 bytes when `withColours`, and not at all otherwise.
// `at` is where the walk stops, or -1 when the layout overruns the record.
struct LayoutEnd {
    int64_t at = -1;
    uint64_t vertices = 0, normalFlag = 0, uvs = 0, elements = 0, triangles = 0, positionsAt = 0;
    uint64_t colours = 0, colourFlag = 0, coloursAt = 0;
};

LayoutEnd walkLayout(const uint8_t* p, uint64_t size, bool withColours) {
    LayoutEnd out;
    if (size < 40) return out;
    const uint64_t vertices = le32(p + 16), colours = le32(p + 20), colourFlag = le32(p + 24);
    const uint64_t uvs = le32(p + 28), elements = le32(p + 32), code = le32(p + 36);
    uint64_t at = 40;
    if ((code & 0xC0DE2002u) == 0xC0DE2002u) {
        if (at + 4 > size) return out;
        const uint64_t lists = le16(p + at + 2);
        at += 4;
        for (uint64_t i = 0; i < lists; ++i) {
            if (at + 72 > size) return out;
            const uint64_t weights = le16(p + at + 2);
            at += 72;
            if (weights * 4 > size - at) return out;
            at += weights * 4;
        }
    }
    if (at + 4 > size) return out;
    const uint32_t normalFlag = le32(p + at);
    at += 4;
    const uint64_t positionsAt = at;
    if (vertices * 12 > size - at) return out;
    at += vertices * 12;
    if (normalFlag != 0) {
        if (vertices * 12 > size - at) return out;
        at += vertices * 12;
    }
    if (colourFlag != 0 && withColours) {
        if (colours * 4 > size - at) return out;
        out.coloursAt = at;
        at += colours * 4;
    }
    if (uvs * 8 > size - at) return out;
    at += uvs * 8;
    if (elements * 8 > size - at) return out;
    uint64_t triangles = 0;
    for (uint64_t i = 0; i < elements; ++i) triangles += le32(p + at + i * 8);
    at += elements * 8;
    if (triangles * 16 > size - at) return out;
    at += triangles * 16;
    if (at + 8 > size) return out;
    at += 8;  // strip flag and sprites count
    out.at = int64_t(at);
    out.vertices = vertices;
    out.normalFlag = normalFlag;
    out.uvs = uvs;
    out.elements = elements;
    out.triangles = triangles;
    out.positionsAt = positionsAt;
    out.colours = colours;
    out.colourFlag = colourFlag;
    return out;
}

int64_t layoutRemainder(const uint8_t* p, uint64_t size, bool withColours) {
    const LayoutEnd end = walkLayout(p, size, withColours);
    return end.at < 0 ? -1 : int64_t(size) - end.at;
}

// The optimized object at the layout's end, field by field, for the records the reader does not read through: element
// headers, a vertex buffer (type, point count, point size) and an index buffer. Each field is reported, not checked.
std::string tailShape(const uint8_t* p, uint64_t size) {
    const LayoutEnd end = walkLayout(p, size, true);
    if (end.at < 0) return "layout=overrun";
    const char* yes = "1";
    const char* no = "0";
    size_t q = size_t(end.at);
    if (q + 4 > size) return "tail=short";
    const uint32_t elementCount = le32(p + q);
    q += 4;
    if (uint64_t(elementCount) * 8 > size - q) return "tail=elements_overrun";
    const bool elementsMatch = elementCount == end.elements;
    q += size_t(elementCount) * 8;
    std::string shape = std::string("elements_match=") + (elementsMatch ? yes : no);
    if (q + 4 > size) return shape + "|tail=short";
    const uint32_t bufferSize = le32(p + q);
    q += 4;
    if (bufferSize == 0) {
        shape += "|buffer=0";
    } else {
        if (q + 4 > size) return shape + "|tail=short";
        const uint32_t bufferType = le32(p + q);
        q += 4;
        const size_t bufferStart = q;
        if (q + 8 > size) return shape + "|tail=short";
        const uint32_t pointCount = le32(p + q);
        const uint32_t pointSize = le32(p + q + 4);
        q += 8;
        shape += "|buffer=1|buffer_type=" + std::to_string(bufferType) + "|point_size=" + std::to_string(pointSize);
        shape += std::string("|points_eq_vertices=") + (pointCount == end.vertices ? yes : no);
        if (uint64_t(pointCount) * pointSize > size - q) return shape + "|tail=points_overrun";
        q += size_t(pointCount) * pointSize;
        shape += std::string("|buffer_size_match=") + (q - bufferStart == bufferSize ? yes : no);
        if (q + 4 > size) return shape + "|tail=short";
        const uint32_t indexBytes = le32(p + q);
        q += 4;
        if (uint64_t(indexBytes) > size - q) return shape + "|tail=index_overrun";
        q += indexBytes;
        const uint64_t corners = end.triangles * 3;
        if (corners != 0 && uint64_t(indexBytes) == corners * 2) shape += "|index=u16";
        else if (corners != 0 && uint64_t(indexBytes) == corners * 4) shape += "|index=u32";
        else shape += "|index=other";
    }
    shape += std::string("|tail_ends=") + (q == size ? yes : no);
    return shape;
}

std::string remainderBucket(int64_t r) {
    if (r < 0) return "overrun";
    if (r == 0) return "exact";
    return "tail:" + std::to_string(r);
}

// Measures the point records of the optimized vertex buffer at the end of a record (52 bytes each in every flagged
// record measured). Each point's first three floats are compared with the record's own positions; every 4-byte slot is
// tested as a float (finite, inside [0, 1]) and every three consecutive slots as a vector (unit length).
void measurePoints(const uint8_t* p, uint64_t size, const char* verdict, std::map<std::string, uint64_t>& stats,
                   std::vector<std::string>& sampleHex) {
    const LayoutEnd end = walkLayout(p, size, true);
    if (end.at < 0) return;
    size_t q = size_t(end.at);
    if (q + 4 > size) return;
    const uint32_t elementCount = le32(p + q);
    q += 4;
    if (uint64_t(elementCount) * 8 > size - q) return;
    q += size_t(elementCount) * 8;
    if (q + 4 > size) return;
    const uint32_t bufferSize = le32(p + q);
    q += 4;
    if (bufferSize == 0 || q + 12 > size) return;
    q += 4;  // vertex buffer type
    const uint32_t pointCount = le32(p + q);
    const uint32_t pointSize = le32(p + q + 4);
    q += 8;
    if (pointSize % 4 != 0 || uint64_t(pointCount) * pointSize > size - q) return;
    std::map<std::array<uint32_t, 3>, std::vector<uint32_t>> positions;
    for (uint32_t v = 0; v < end.vertices; ++v) {
        const uint8_t* a = p + end.positionsAt + size_t(v) * 12;
        positions[{le32(a), le32(a + 4), le32(a + 8)}].push_back(v);
    }
    const bool haveColours = end.colourFlag != 0 && end.colours >= end.vertices;
    const std::string v = verdict;
    stats[v + ".records"]++;
    if (sampleHex.size() < 6) {
        for (uint32_t i = 0; i < pointCount && i < 6; ++i) {
            std::string line = v + " point " + std::to_string(i) + ":";
            const uint8_t* pt = p + q + size_t(i) * pointSize;
            for (uint32_t b = 0; b < pointSize; ++b) {
                static const char* hex = "0123456789abcdef";
                if (b % 4 == 0) line += ' ';
                line += hex[pt[b] >> 4];
                line += hex[pt[b] & 15];
            }
            sampleHex.push_back(line);
        }
    }
    auto asFloat = [](uint32_t bits) {
        float f;
        std::memcpy(&f, &bits, sizeof(f));
        return f;
    };
    for (uint32_t i = 0; i < pointCount; ++i) {
        const uint8_t* pt = p + q + size_t(i) * pointSize;
        stats[v + ".points"]++;
        const auto matched = positions.find({le32(pt), le32(pt + 4), le32(pt + 8)});
        if (matched != positions.end()) {
            stats[v + ".position_matched"]++;
            if (haveColours) {
                // Slot 32 against the colours of the vertices at this position (RGBA bytes, red lowest).
                stats[v + ".colour_checked"]++;
                for (uint32_t vertex : matched->second) {
                    if (le32(pt + 32) == le32(p + end.coloursAt + size_t(vertex) * 4)) {
                        stats[v + ".colour_match_any_vertex"]++;
                        break;
                    }
                }
            }
        }
        bool boneBytes = true;
        for (uint32_t b = 0; b < 4; ++b) boneBytes = boneBytes && pt[32 + b] <= 40;
        if (boneBytes) stats[v + ".slot32_bytes_le40"]++;
        const float weightSum = asFloat(le32(pt + 36)) + asFloat(le32(pt + 40)) + asFloat(le32(pt + 44)) +
                                asFloat(le32(pt + 48));
        if (std::isfinite(weightSum) && std::fabs(weightSum - 1.0f) < 1e-3f) stats[v + ".weights36_sum_unit"]++;
        for (uint32_t k = 0; k + 4 <= pointSize; k += 4) {
            const float f = asFloat(le32(pt + k));
            const std::string slot = v + ".u" + std::to_string(k);
            if (le32(pt + k) == 0) stats[slot + "_zero"]++;
            if (f == 1.0f) stats[slot + "_one"]++;
            if (std::isfinite(f)) stats[slot + "_finite"]++;
            if (std::isfinite(f) && f >= 0.0f && f <= 1.0f) stats[slot + "_in01"]++;
        }
        for (uint32_t k = 0; k + 12 <= pointSize; k += 4) {
            const float a = asFloat(le32(pt + k)), b = asFloat(le32(pt + k + 4)), c = asFloat(le32(pt + k + 8));
            if (std::isfinite(a) && std::isfinite(b) && std::isfinite(c) &&
                std::fabs(std::sqrt(a * a + b * b + c * c) - 1.0f) < 1e-3f)
                stats[v + ".u" + std::to_string(k) + "_unit3"]++;
        }
    }
}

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

    PonderationStats stats;
    uint64_t geometryRecords = 0, flaggedRecords = 0, flaggedParsed = 0, flaggedRefused = 0;
    uint64_t flaggedReaderAccepted = 0, flaggedReaderRefused = 0, flaggedEntries = 0;
    std::map<std::string, uint64_t> refusals;
    std::map<std::string, uint64_t> flaggedByName;
    // Why the geometry reader refuses a flagged record, by its own message, and in which resources.
    std::map<std::string, uint64_t> readerRefusals, readerRefusedByName;
    // Where each flagged record's layout ends, with its colour block read or skipped, split by the reader's verdict.
    std::map<std::string, uint64_t> layoutFit;
    // The optimized object that ends each flagged record, field by field, split by the reader's verdict.
    std::map<std::string, uint64_t> tailFit;
    std::map<std::string, uint64_t> pointStats;
    std::vector<std::string> pointSamples;
    // Header words of the refused records: name, vertex count (16), colour count (20), colour flag (24).
    struct RefusedHeader { std::string name; uint32_t vertices, colours, colourFlag; };
    std::vector<RefusedHeader> refusedHeaders;
    // Every record of the archive by its FileEntry type and by the first payload word, to find where the
    // animation data lives: the names carry no animation resource, so the records have to be counted.
    std::map<std::string, uint64_t> recordKinds;
    std::map<uint32_t, uint64_t> recordTypes;
    // The first record seen for each key: what a 4-byte reference to that key points at.
    std::map<uint32_t, std::pair<uint32_t, uint32_t>> keyTarget;
    // Pass two: every .gao record, each 4-byte aligned word that names a key of the archive, grouped by the
    // target's type and first payload word. Random words match a key only by chance, so the mass decides.
    std::map<std::string, uint64_t> gaoReferenceTargets;  // target kind -> number of .gao records naming it
    uint64_t gaoRecords = 0;
    for (const auto& entry : index.entries) {
        if (!entry.dataRangeValid) continue;
        std::vector<uint8_t> stored, decoded, opaqueTail;
        TmntPcDecodeStats decodeStats;
        std::vector<TmntPcFileEntry> records;
        if (!reader.readPayload(entry, stored, error)) continue;
        if (!TmntPcResourceDecoder().decode(stored.data(), stored.size(), decoded, opaqueTail, decodeStats, error))
            continue;
        if (!TmntPcFileEntryReader().read(decoded.data(), decoded.size(), records, error)) continue;
        bool entryFlagged = false;
        for (const auto& record : records) {
            ++recordTypes[record.type];
            if (record.key != 0 && !keyTarget.count(record.key) && record.payloadSize >= 4 &&
                uint64_t(record.payloadOffset) + 4 <= decoded.size()) {
                keyTarget[record.key] = {record.type, le32(decoded.data() + record.payloadOffset)};
            }
            if (record.payloadSize >= 4 && uint64_t(record.payloadOffset) + 4 <= decoded.size()) {
                ++recordKinds["type=" + std::to_string(record.type) + " head=" +
                              std::to_string(le32(decoded.data() + record.payloadOffset))];
            }
            if (record.type != TmntPcGeometryReader::kPayloadType) continue;
            ++geometryRecords;
            if (record.payloadSize < 44 || uint64_t(record.payloadOffset) + record.payloadSize > decoded.size()) continue;
            const uint8_t* payload = decoded.data() + record.payloadOffset;
            const uint32_t code = le32(payload + 36);
            if ((code & 0xC0DE2002u) != 0xC0DE2002u) continue;
            ++flaggedRecords;
            entryFlagged = true;
            ++flaggedByName[entry.name.empty() ? entry.path : entry.name];
            const uint32_t vertexCount = le32(payload + 16);
            std::string why;
            if (parsePonderation(payload, record.payloadSize, vertexCount, stats, why)) ++flaggedParsed;
            else { ++flaggedRefused; ++refusals[why]; }
            ObjMesh mesh;
            TmntPcGeometryDiagnostics diagnostics;
            std::string readerError;
            const bool readerAccepted = TmntPcGeometryReader().parse(payload, record.payloadSize, mesh, diagnostics, readerError);
            layoutFit[std::string(readerAccepted ? "accepted" : "refused") +
                      "|with_colours_" + remainderBucket(layoutRemainder(payload, record.payloadSize, true)) +
                      "|without_colours_" + remainderBucket(layoutRemainder(payload, record.payloadSize, false))]++;
                    measurePoints(payload, record.payloadSize, readerAccepted ? "accepted" : "refused", pointStats, pointSamples);
            tailFit[std::string(readerAccepted ? "accepted" : "refused") +
                    "|colour_flag=" + std::to_string(le32(payload + 24)) +
                    "|colours_zero=" + (le32(payload + 20) == 0 ? "1" : "0") + "|" + tailShape(payload, record.payloadSize)]++;
    if (readerAccepted) {
                ++flaggedReaderAccepted;
            } else {
                ++flaggedReaderRefused;
                ++readerRefusals[readerError];
                if (refusedHeaders.size() < 16)
                    refusedHeaders.push_back({entry.name.empty() ? entry.path : entry.name, le32(payload + 16),
                                              le32(payload + 20), le32(payload + 24)});
                ++readerRefusedByName[entry.name.empty() ? entry.path : entry.name];
            }
        }
        if (entryFlagged) ++flaggedEntries;
    }

    for (const auto& entry : index.entries) {
        if (!entry.dataRangeValid) continue;
        std::vector<uint8_t> stored, decoded, opaqueTail;
        TmntPcDecodeStats decodeStats;
        std::vector<TmntPcFileEntry> records;
        if (!reader.readPayload(entry, stored, error)) continue;
        if (!TmntPcResourceDecoder().decode(stored.data(), stored.size(), decoded, opaqueTail, decodeStats, error))
            continue;
        if (!TmntPcFileEntryReader().read(decoded.data(), decoded.size(), records, error)) continue;
        for (const auto& record : records) {
            if (record.payloadSize < 8 || uint64_t(record.payloadOffset) + record.payloadSize > decoded.size()) continue;
            const uint8_t* payload = decoded.data() + record.payloadOffset;
            if (le32(payload) != 0x6f61672eu) continue;  // the .gao tag
            ++gaoRecords;
            std::set<std::string> targets;
            for (size_t at = 4; at + 4 <= record.payloadSize; at += 4) {
                const uint32_t word = le32(payload + at);
                const auto it = keyTarget.find(word);
                if (word == 0 || it == keyTarget.end()) continue;
                targets.insert("type=" + std::to_string(it->second.first) + " head=" +
                               std::to_string(it->second.second));
            }
            for (const auto& t : targets) ++gaoReferenceTargets[t];
        }
    }

    std::vector<std::pair<uint64_t, std::string>> top;
    for (const auto& [name, count] : flaggedByName) top.push_back({count, name});
    std::sort(top.rbegin(), top.rend());

    std::ostringstream out;
    out << "{\n  \"schema\": 1,\n  \"source_sha256\": \"" << sourceSha << "\",\n  \"source_bytes\": " << sourceBytes
        << ",\n  \"entries_listed\": " << index.entries.size()
        << ",\n  \"geometry_records\": " << geometryRecords
        << ",\n  \"flagged_records\": " << flaggedRecords
        << ",\n  \"flagged_resources\": " << flaggedEntries
        << ",\n  \"flagged_parsed\": " << flaggedParsed
        << ",\n  \"flagged_refused\": " << flaggedRefused
        << ",\n  \"flagged_reader_accepted\": " << flaggedReaderAccepted
        << ",\n  \"flagged_reader_refused\": " << flaggedReaderRefused
        << ",\n  \"lists\": " << stats.lists
        << ",\n  \"weights\": " << stats.weights
        << ",\n  \"weight_index_out_of_range\": " << stats.weightIndexOutOfRange
        << ",\n  \"weight_non_finite\": " << stats.weightNonFinite
        << ",\n  \"weight_negative\": " << stats.weightNegative
        << ",\n  \"duplicate_vertex_in_list\": " << stats.duplicateVertexInList
        << ",\n  \"duplicate_bone_in_record\": " << stats.duplicateBoneInRecord
        << ",\n  \"vertices\": " << stats.verticesTotal
        << ",\n  \"vertices_without_influence\": " << stats.verticesWithoutInfluence
        << ",\n  \"sum_within_1pct_of_1\": " << stats.sumWithinOnePercentOfOne
        << ",\n  \"sum_outside_1pct\": " << stats.sumOutsideOnePercent
        << ",\n  \"max_sum_deviation\": " << stats.maxSumDeviation
        << ",\n  \"influences_per_vertex\": " << histogramJson(stats.influencesPerVertex)
        << ",\n  \"distinct_bones\": " << stats.bones.size()
        << ",\n  \"bone_min\": " << (stats.lists ? stats.minBone : 0)
        << ",\n  \"bone_max\": " << (stats.lists ? stats.maxBone : 0)
        << ",\n  \"refusals\": {";
    bool first = true;
    for (const auto& [why, count] : refusals) {
        out << (first ? "" : ",") << "\n    \"" << why << "\": " << count;
        first = false;
    }
    out << "\n  },\n  \"layout_fit\": {";
    bool firstFit = true;
    for (const auto& [key, count] : layoutFit) {
        out << (firstFit ? "" : ",") << "\n    \"" << key << "\": " << count;
        firstFit = false;
    }
    out << "\n  },\n  \"tail_fit\": {";
    bool firstTail = true;
    for (const auto& [key, count] : tailFit) {
        out << (firstTail ? "" : ",") << "\n    \"" << key << "\": " << count;
        firstTail = false;
    }
    out << "\n  },\n  \"point_stats\": {";
    bool firstPoint = true;
    for (const auto& [key, count] : pointStats) {
        out << (firstPoint ? "" : ",") << "\n    \"" << key << "\": " << count;
        firstPoint = false;
    }
    out << "\n  },\n  \"point_samples\": [";
    for (size_t i = 0; i < pointSamples.size(); ++i) out << (i ? "," : "") << "\n    \"" << pointSamples[i] << "\"";
    out << "\n  ],\n  \"reader_refusals\": {";
    first = true;
    for (const auto& [why, count] : readerRefusals) {
        out << (first ? "" : ",") << "\n    \"" << why << "\": " << count;
        first = false;
    }
    out << "\n  },\n  \"reader_refused_resources\": [";
    {
        std::vector<std::pair<uint64_t, std::string>> rows;
        for (const auto& [name, count] : readerRefusedByName) rows.push_back({count, name});
        std::sort(rows.rbegin(), rows.rend());
        for (size_t i = 0; i < rows.size() && i < 10; ++i)
            out << (i ? "," : "") << "\n    {\"name\": \"" << rows[i].second << "\", \"records\": " << rows[i].first << "}";
    }
    out << "\n  ],\n  \"reader_refused_headers\": [";
    for (size_t i = 0; i < refusedHeaders.size(); ++i) {
        const auto& h = refusedHeaders[i];
        out << (i ? "," : "") << "\n    {\"name\": \"" << h.name << "\", \"vertices\": " << h.vertices
            << ", \"colours\": " << h.colours << ", \"colour_flag\": " << h.colourFlag << "}";
    }
    out << "\n  ],\n  \"top_resources\": [";
    for (size_t i = 0; i < top.size() && i < 40; ++i)
        out << (i ? "," : "") << "\n    {\"name\": \"" << top[i].second << "\", \"records\": " << top[i].first << "}";
    out << "\n  ],\n  \"record_types\": {";
    first = true;
    for (const auto& [type, count] : recordTypes) {
        out << (first ? "" : ",") << "\n    \"" << type << "\": " << count;
        first = false;
    }
    out << "\n  },\n  \"gao_records\": " << gaoRecords << ",\n  \"gao_reference_targets\": {";
    first = true;
    std::vector<std::pair<uint64_t, std::string>> targetRows;
    for (const auto& [kind, count] : gaoReferenceTargets) targetRows.push_back({count, kind});
    std::sort(targetRows.rbegin(), targetRows.rend());
    for (size_t i = 0; i < targetRows.size() && i < 60; ++i) {
        out << (first ? "" : ",") << "\n    \"" << targetRows[i].second << "\": " << targetRows[i].first;
        first = false;
    }
    out << "\n  },\n  \"record_kinds\": {";
    first = true;
    std::vector<std::pair<uint64_t, std::string>> kinds;
    for (const auto& [kind, count] : recordKinds) kinds.push_back({count, kind});
    std::sort(kinds.rbegin(), kinds.rend());
    for (size_t i = 0; i < kinds.size() && i < 80; ++i) {
        out << (first ? "" : ",") << "\n    \"" << kinds[i].second << "\": " << kinds[i].first;
        first = false;
    }
    out << "\n  }\n}\n";

    std::cout << out.str();
    if (!outPath.empty()) {
        std::ofstream file(outPath);
        file << out.str();
    }
    return 0;
}
