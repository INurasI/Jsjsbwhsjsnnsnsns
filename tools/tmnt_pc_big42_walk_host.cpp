// Run the app's real PC pipeline — its own sources, its own bounds, no JNI and no Android — over every
// resource of a BIG v42 archive, and report what happened as JSON.
//
// Why this exists. Every bound between "an entry exists in the archive" and "there is a floor to walk on"
// was carried into the app from a 1,702-resource sample: 16 MiB stored per resource, 128 KiB blocks,
// 450 000 expanded vertices, 250 000 ground triangles. Nothing joined those numbers to the archive the app
// actually opens, which is how two real levels got refused on a phone for a *block size* while the report
// said the format was unsupported. So this tool calls the production functions in the production order:
//
//   TmntBig42Reader::readPayload -> TmntPcResourceDecoder::decode
//     -> TmntPcSceneReader::decodeStaticGeometry -> assessPcUpAxis -> buildPcSceneGround
//
// and records, per `.bin` entry, which of those five steps refused and with what numbers. The aggregate is
// the answer to "what has to change for real levels to load", as a committed report rather than an inference
// from one device log.
//
// The archive is read read-only through pread; nothing is extracted, written beside it, or committed. Only
// the JSON leaves, and it names entries by file name, never by a machine path.
//
//   tmnt_pc_big42_walk_host --self-test
//   tmnt_pc_big42_walk_host <turtles.bf> --out report.json
//       [--source-sha256 hex] [--source-bytes n] [--only-biggest 40] [--examples 40]
//
// `--self-test` needs no game data: it writes a synthetic BIG v42 archive in a temporary directory holding
// one in-envelope resource, one whose block exceeds the envelope, one whose header is garbage and one
// non-`.bin` entry, then asserts the report says exactly that. `validate` runs it on every push, so the
// measurement path cannot rot in the interval between real-data runs.

#include "game/pc_scene_collision.h"
#include "resources/tmnt_big42_reader.h"
#include "resources/tmnt_pc_resource_decoder.h"
#include "resources/tmnt_pc_geometry_reader.h"
#include "resources/tmnt_pc_scene_reader.h"
#include "resources/tmnt_pc_cross_resource_linker.h"
#include "resources/tmnt_pc_cross_resource_linker.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

using namespace tmnt::resources;
namespace game = tmnt::game;

// The bounds the app applies, read from the app. `bounds` in the report is generated from these and from the
// class constants, so a retune in the app shows up in the next report without anyone editing prose.
constexpr size_t kAppMaxDecodedBytes = 64u * 1024u * 1024u;   // tmnt_jni.cpp kMaxPcPreviewDecodedBytes
constexpr size_t kAppGroundMaxTriangles = 250000;             // buildPcSceneGround's default
constexpr float kAppSpawnClearance = 1.0f;
// The numbers this run replaces, kept so the report can state what the relaxation bought:
// "the old bound rejected N resources" is the evidence that N is not a format limit.
constexpr uint64_t kOldStoredCap = 16ull * 1024ull * 1024ull;
constexpr uint64_t kOldDecodedCap = 32ull * 1024ull * 1024ull;

std::string jsonEscape(const std::string& text) {
    std::string out;
    for (const char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", unsigned(static_cast<unsigned char>(c)));
                    out += buf;
                } else {
                    out.push_back(c);
                }
        }
    }
    return out;
}

std::string fileNameOf(const std::string& path) {
    const size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

bool endsWithBin(const std::string& name) {
    return name.size() >= 4 && std::strcmp(name.c_str() + name.size() - 4, ".bin") == 0;
}

bool hasWowInName(const std::string& name) {
    std::string lowered;
    for (const char c : name) lowered.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return lowered.find("_wow") != std::string::npos;
}

uint32_t le32At(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

// A histogram pair list as `"type:count,..."`. Kept in one place because both the report's detail rows and the
// level manifest emit it, and a manifest the analysis scripts cannot read is a manifest nobody checks.
std::string histogramJson(const std::vector<std::pair<uint32_t, uint32_t>>& pairs) {
    std::ostringstream o;
    o << "[";
    for (size_t i = 0; i < pairs.size(); ++i) {
        if (i) o << ", ";
        o << "[" << pairs[i].first << ", " << pairs[i].second << "]";
    }
    o << "]";
    return o.str();
}
// `null` rather than a made-up number: a non-finite fraction means the mesh had nothing to measure, and
// 0.0 would read as "measured zero", which is a different claim.
std::string numberOrNot(double value, int digits = 5) {
    if (!std::isfinite(value)) return "null";
    char buf[48];
    std::snprintf(buf, sizeof buf, "%.*g", digits, value);
    if (std::strstr(buf, "nan") || std::strstr(buf, "inf")) return "null";
    return buf;
}

std::string quoted(const std::string& value) {
    return "\"" + jsonEscape(value) + "\"";
}

// The refusal shape that cross-resource linking is aimed at: a GAO whose geometry key has no record in its
// own resource. It is named here once, because the link pass selects rows by it and a renamed label would
// otherwise make that pass quietly measure nothing.
constexpr const char* kGeometryKeyAbsentHere =
    "version-13 GAOs whose geometry key has no single geometry record here";

// A row is one `.bin` entry's outcome. `stage` is how far it got: read, decode, geometry, ground.
// The colour census flattened into one array per row: verdicts, tail-width buckets, then the stage counts
// of the seven candidate rows. The emitter names every slot, so a reordered array would be a visible change.
constexpr uint32_t kCensusSlots = 8 + 33 + 7 * 12;
void copyColorCensus(const TmntPcSceneDiagnostics& stats, uint64_t* out) {
    for (uint32_t i = 0; i < 8; ++i) out[i] = stats.colorSectionVerdicts[i];
    for (uint32_t i = 0; i < 33; ++i) out[8 + i] = stats.colorSectionTailWidths[i];
    for (uint32_t r = 0; r < 7; ++r)
        for (uint32_t i = 0; i < 12; ++i) out[41 + r * 12 + i] = stats.colorSectionStages[r][i];
}

// The refusal shape of the same records, flattened: records, fits per width, uv, vertex, group and normal buckets.
void copyColorShape(const TmntPcSceneDiagnostics& stats, uint64_t* out) {
    for (uint32_t i = 0; i < 213; ++i) out[i] = stats.colorRefusalShape[i];
}

struct ColourBlockClass {
    uint64_t argb = 0;
    uint64_t floats = 0;
    uint64_t mixed = 0;
};

enum class Ray1MapStage : uint32_t {
    Exact, Short, Ponderation, NormalFlag, Vertices, Normals, Colours, Uvs, ElementHeaders, Triangles, StripFlag,
    Strips, SpritesCount, Trailing, Count
};
const char* const kRay1MapStageNames[static_cast<size_t>(Ray1MapStage::Count)] = {
    "exact", "short", "ponderation", "normal_flag", "vertices", "normals", "colours", "uvs", "element_headers",
    "triangles", "strip_flag", "strips", "sprites_count", "trailing"};

// Header words of accepted records, keyed by the record's class (0 argb, 1 float, 2 mixed): the colour flag
// (word 6) and the metadata word (word 9). If a header word separates the classes, it is the choice the reader
// has to make; if it does not, the choice is per vertex or per resource and the header cannot make it.
struct ColourHeaderTally {
    std::map<std::pair<uint32_t, uint32_t>, uint64_t> flagAndMetadata[3];
};

struct Row {
    uint32_t index = 0;
    std::string name;
    uint64_t storedBytes = 0;
    uint64_t decodedBytes = 0;
    size_t chunkCount = 0;
    size_t oversizedBlocks = 0;
    size_t verbatimChunks = 0;
    size_t opaqueTailBytes = 0;
    bool explicitTerminator = false;
    uint64_t triangles = 0;
    size_t fileEntries = 0;
    size_t version13Objects = 0;
    size_t largestStoredBlockBytes = 0;
    size_t linkedObjects = 0;
    // The instance count that actually reached the combined mesh. The manifest carried this under the name
    // `linked_objects` until schema 8, which is why the archive report summed a field the refusal labels
    // contradicted: the labels were computed from `sceneStats.linkedObjects` (placement accepted) while the
    // row copied `sceneStats.renderedObjects` (expansion accepted). The 0-sum and "linked objects, no
    // triangle inside the bounds" were both true, about different things.
    size_t renderedObjects = 0;
    // Rejections at the geometry stage, decomposed by the reader's own header conditions (index =
    // TmntPcGeometryDiagnostics' kCause* order). In the actor capture the 0xF0CEFACE word sits exactly where
    // the reader reads groupCount and the word after it exactly where it reads metadata; whether that means
    // "the actor header carries one more word" or "these fields really are refused" is decided by which
    // cause bits dominate across the archive, and that census is what these counters carry.
    uint64_t geometryParseFailures = 0;
    uint64_t geometryRejectCauses[7] = {0, 0, 0, 0, 0, 0, 0};
    // The refused words bucketed by the scene reader (group: sentinel/zero/other; metadata: one/other;
    // colors: flag/other) — the census that tells "every shifted header" from "these records really refuse".
    uint64_t geometryRejectValues[7] = {0, 0, 0, 0, 0, 0, 0};
    // Records that refused for one cause and no other, and the full combination histogram (key = the kCause*
    // bitmask; key 0 = refused after the header, so not for any header reason at all). A per-cause count of
    // 1,344 says a check fires often; it does not say that removing that check would let 1,344 records
    // through, and the difference is the whole decision about what to implement next.
    uint64_t geometryRejectAlone[7] = {0, 0, 0, 0, 0, 0, 0};
    // The two halves of the `colors` requirement, per record, for the same reason the value buckets exist: the
    // count of a cause says a check fired, and only the words say whether a reader change could meet it.
    uint64_t geometryColorsReason[4] = {0, 0, 0, 0};
    // The colour-array probe, per record that refused for the colour requirement alone: probed, accepted,
    // ambiguous, refused, then the accepted readings by place and by width (see TmntPcSceneDiagnostics).
    uint64_t geometryColorSection[13] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    // the colour census, flattened (see copyColorCensus and kCensusSlots)
    uint64_t geometryColorCensus[kCensusSlots] = {};
    std::map<uint32_t, uint32_t> geometryRejectSignatures;
    // Probe of a resource the assembler never opens (a name not ending in `.bin`). These carry the same
    // census as the fields above but live on their own, so reading the actor resources cannot move one
    // level-stage number: `probeOutcome` says how far the probe got, and the tallies are the resource's
    // own record-type and GAO-version histograms.
    std::string probeOutcome;
    uint64_t probeDecodedBytes = 0;
    uint64_t probeRecords = 0;
    uint64_t probeGeometryRecords = 0;
    uint64_t probeGeometryNamed = 0;
    uint64_t probeGaoRecords = 0;
    uint64_t probeParseFailures = 0;
    uint64_t probeCauses[7] = {0, 0, 0, 0, 0, 0, 0};
    uint64_t probeValues[7] = {0, 0, 0, 0, 0, 0, 0};
    uint64_t probeAlone[7] = {0, 0, 0, 0, 0, 0, 0};
    uint64_t probeColorsReason[4] = {0, 0, 0, 0};
    uint64_t probeColorSection[13] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    uint64_t probeColorCensus[kCensusSlots] = {};
    uint64_t geometryColorShape[213] = {};   // the refusal shape and its sweep, see copyColorShape
    std::vector<std::vector<uint64_t>> geometryRefusedHeaders;   // each refused record's header words and size
    // Colour-at-normals measurement, over every geometry record in this resource: records the plain reader
    // accepts as they are, and records it accepts once 4 bytes per colour are cut out of the normals/UV gap.
    uint64_t colourNormalsRecords = 0;      // geometry records carrying a colour count
    uint64_t colourNormalsPlainAsIs = 0;    // accepted by the plain reader without any cut (no colour count)
    // The same cut at each other entry size: the faces read at the offset the cut length sets, so a wrong
    // length should be refused by the parser's index checks. Those counts are the negative controls.
    uint64_t colourNormalsStrideAccepted[4] = {0, 0, 0, 0};
    // The top byte of each colour in the 4-byte-accepted records, read as ARGB's alpha: a packed colour carries
    // one fixed value there, and a block that is not colour gives a spread. Counts colours, not records.
    std::array<uint64_t, 256> colourAlphaHist4{};  // top byte of each colour in 4-byte-accepted records
    std::array<uint64_t, 256> colourAlphaHist8{};  // the same byte read in 8-byte-accepted records: the control
    ColourBlockClass colourClass;                  // 4-byte-accepted records by what their blocks look like
    ColourHeaderTally colourHeaders;
    std::map<int64_t, uint64_t> colourMinusVertices;  // every record with a colour count: colours - vertices
    uint64_t colourCountEqualsVertices = 0;        // accepted records whose colour count is the vertex count
    uint64_t colourPlacementAccepted[3] = {0, 0, 0};  // 4-byte block removed before positions / between / before groups
    uint64_t colourAnyPlacementAccepted = 0;
    uint64_t ray1Stage[static_cast<size_t>(Ray1MapStage::Count)] = {};        // every geometry record
    uint64_t ray1StageColour[static_cast<size_t>(Ray1MapStage::Count)] = {};  // records with a colour count
    uint64_t ray1ExactWithColourFlag = 0;
    std::map<uint64_t, uint64_t> ray1TrailingLeftover;   // bytes after the sprites count, trailing records only
    std::map<std::string, uint64_t> ray1Tail;            // optimized-object fit after the sprites count, per variant
    std::map<uint32_t, uint64_t> ray1TailPointSize;      // point size of tails that fit
    std::map<uint32_t, uint64_t> ray1TailBufferType;     // vertex buffer type of tails that fit
    uint64_t ray1TailElementsMatch = 0;
    std::map<uint32_t, uint64_t> ray1TrailingSprites;    // sprites count word, trailing records only
    uint64_t skinnedRecords = 0;              // geometry records whose code word carries the 0xC0DE2002 bits
    uint64_t skinnedUnskinned = 0;            // of those, rebuilt into the plain layout
    uint64_t skinnedPlainAccepted = 0;        // rebuilt records the plain parser accepts
    uint64_t skinnedColourCut4Accepted = 0;   // rebuilt records with colours that the 4-byte cut accepts
    std::map<uint32_t, uint64_t> codeWords;   // code word of every record with a colour count
    std::vector<std::string> colourSamples;        // hex of the first accepted blocks, for reading by eye
    uint64_t probeColorShape[213] = {};
    std::map<uint32_t, uint32_t> probeSignatures;
    std::map<uint32_t, uint32_t> probeTypeTally;
    std::map<uint32_t, uint32_t> probeGaoTally;
    bool binNamed = false;
    size_t rejectedGeometry = 0;
    // The two shapes of "a GAO that links nothing": counted so the geometry-key bucket cannot absorb them.
    size_t gaoWithoutGeometryLink = 0;
    size_t gaoWithoutMaterialLink = 0;
    size_t gaoLinkBytesUnreadable = 0;
    size_t geometryKeyMissingHere = 0;
    // Type-1 records this resource holds, and how many of them a version-13 GAO names. These two settle the
    // question the cross-resource counters cannot: whether a refused level is missing geometry *bytes* or
    // only the *name* of the geometry sitting in its own stream.
    size_t geometryRecordsHere = 0;
    size_t geometryRecordsNamedHere = 0;
    size_t groundTriangles = 0;
    // Set only when the row was walked again with the archive-wide resolver: how many links the resolver
    // answered for it, and how many bytes that cost. `linkAttempted` distinguishes "asked and got nothing"
    // from "never asked", which is the difference between a refusal and a measurement gap.
    bool linkAttempted = false;
    size_t externalRecordsResolved = 0;
    size_t externalRecordsRefused = 0;
    uint64_t externalBytes = 0;
    // How far outside the observed 128 KiB envelope the resource actually reached. Reported, never judged:
    // the first walk of the real archive proved an absolute bound here is unfalsifiable guesswork, and two
    // of them (128 KiB, then 8 MiB) rejected real data before any measurement existed to argue with.
    size_t largestBlockBytes = 0;
    size_t largestBlockRatio = 0;
    bool wowNamed = false;
    std::string refusalShape;
    // What the refused resources actually contain, counted from the record stream rather than inferred from
    // the file name: the payload-type histogram of the whole resource, and the version word of every ".gao"
    // record in it regardless of whether the assembler would accept that version. This is what lets "the 479
    // refused _wow resources are not level geometry" be a statement about bytes instead of about naming.
    std::vector<std::pair<uint32_t, uint32_t>> recordTypes;
    std::vector<std::pair<uint32_t, uint32_t>> gaoVersions;
    // The bytes the app would upload as a palette, measured rather than assumed: which channel of the retained
    // indexed textures is constant, and what it is constant at. A candidate whose palette does not fill the
    // reader's fixed 1024-byte array is counted and skipped, because padding zeros would be read as an opaque
    // or transparent channel and turn a buffer shape into a "format fact".
    struct PaletteStats {
        uint32_t retained = 0;
        uint32_t populated = 0;
        uint64_t entries = 0;
        uint64_t zero[4] = {0, 0, 0, 0};
        uint64_t ff[4] = {0, 0, 0, 0};
        uint64_t sum[4] = {0, 0, 0, 0};
        uint32_t onlyConstantAt[4] = {0, 0, 0, 0};
    } palette;

    uint64_t recordTypeTotal = 0;
    uint64_t recordTypeGeometry = 0;
    uint64_t gaoRecordTotal = 0;
    uint64_t gaoRecordVersion13 = 0;
    // How many records share a (key, type) pair, and how many of those pairs are the geometry type the
    // assembler resolves links to. Widening link resolution from "unique key" to "unique key and type"
    // changed nothing on the real archive, which is only explainable if the refused levels carry two
    // records of the same key *and* the same type; that claim needs its own number rather than an
    // inference, so the tool counts the multiplicities it can see in the FileEntry stream.
    size_t duplicateTypedKeys = 0;
    size_t duplicateGeometryTypedKeys = 0;
    size_t skippedNonWalkable = 0;
    size_t skippedNonFinite = 0;
    size_t floorCells = 0;
    bool groundTruncated = false;
    bool hasSpawn = false;
    bool measuredAxis = false;
    bool ambiguous = false;
    bool usable = false;
    int axis = -1;  // 0 = Y-up passed through, 1 = source Z-up remapped
    double fractionY = 0.0;
    double fractionZ = 0.0;
    double spawn[3] = {0.0, 0.0, 0.0};
    double floorHeight = 0.0;
    std::string stage = "unreached";
    std::string error;

    bool byTriangles(const Row& other) const {
        return triangles != other.triangles ? triangles > other.triangles : index < other.index;
    }
    bool byStored(const Row& other) const {
        return storedBytes != other.storedBytes ? storedBytes > other.storedBytes : index < other.index;
    }
};

std::string rowJson(const Row& row) {
    std::ostringstream o;
    o << "{\"index\": " << row.index
      << ", \"name\": " << quoted(row.name)
      << ", \"stage\": " << quoted(row.stage)
      << ", \"stored_bytes\": " << row.storedBytes
      << ", \"decoded_bytes\": " << row.decodedBytes
      << ", \"chunks\": " << row.chunkCount
      << ", \"oversized_blocks\": " << row.oversizedBlocks
      << ", \"verbatim_chunks\": " << row.verbatimChunks
      << ", \"opaque_tail_bytes\": " << row.opaqueTailBytes
      << ", \"explicit_terminator\": " << (row.explicitTerminator ? "true" : "false")
      << ", \"file_entries\": " << row.fileEntries
      << ", \"linked_objects\": " << row.linkedObjects
      << ", \"rendered_objects\": " << row.renderedObjects
      << ", \"rejected_geometry_records\": " << row.rejectedGeometry
      << ", \"geometry_parse_failures\": " << row.geometryParseFailures
      << ", \"geometry_reject_causes\": [" << row.geometryRejectCauses[0] << ", " << row.geometryRejectCauses[1]
      << ", " << row.geometryRejectCauses[2] << ", " << row.geometryRejectCauses[3] << ", "
      << row.geometryRejectCauses[4] << ", " << row.geometryRejectCauses[5] << ", "
      << row.geometryRejectCauses[6] << "]"
      << ", \"geometry_reject_values\": [" << row.geometryRejectValues[0] << ", " << row.geometryRejectValues[1] << ", " << row.geometryRejectValues[2] << ", " << row.geometryRejectValues[3] << ", " << row.geometryRejectValues[4] << ", " << row.geometryRejectValues[5] << ", " << row.geometryRejectValues[6] << "]"
      << ", \"triangles\": " << row.triangles
      << ", \"ground_triangles\": " << row.groundTriangles
      << ", \"skipped_non_walkable\": " << row.skippedNonWalkable
      << ", \"skipped_non_finite\": " << row.skippedNonFinite
      << ", \"largest_block_bytes\": " << row.largestBlockBytes
      << ", \"largest_block_ratio\": " << row.largestBlockRatio
      << ", \"largest_stored_block_bytes\": " << row.largestStoredBlockBytes
      << ", \"duplicate_typed_keys\": " << row.duplicateTypedKeys
      << ", \"duplicate_geometry_keys\": " << row.duplicateGeometryTypedKeys
      << ", \"gao_without_geometry_link\": " << row.gaoWithoutGeometryLink
      << ", \"gao_without_material_link\": " << row.gaoWithoutMaterialLink
      << ", \"gao_link_bytes_unreadable\": " << row.gaoLinkBytesUnreadable
      << ", \"geometry_key_missing_here\": " << row.geometryKeyMissingHere
      << ", \"external_records_resolved\": " << row.externalRecordsResolved
      << ", \"external_bytes\": " << row.externalBytes
      << ", \"wow_named\": " << (row.wowNamed ? "true" : "false")
      << ", \"floor_cells\": " << row.floorCells
      << ", \"ground_truncated\": " << (row.groundTruncated ? "true" : "false")
      << ", \"has_spawn\": " << (row.hasSpawn ? "true" : "false")
      << ", \"axis\": " << (row.axis < 0 ? "null" : quoted(row.axis == 0 ? "y_up" : "z_up_to_y_up"))
      << ", \"axis_measured\": " << (row.measuredAxis ? "true" : "false")
      << ", \"axis_ambiguous\": " << (row.ambiguous ? "true" : "false")
      << ", \"axis_usable\": " << (row.usable ? "true" : "false")
      << ", \"area_fraction_y\": " << numberOrNot(row.fractionY)
      << ", \"area_fraction_z\": " << numberOrNot(row.fractionZ)
      << ", \"spawn\": [" << numberOrNot(row.spawn[0], 6) << ", " << numberOrNot(row.spawn[1], 6) << ", "
      << numberOrNot(row.spawn[2], 6) << "]"
      << ", \"floor_height\": " << numberOrNot(row.floorHeight, 6)
      << ", \"record_types\": " << histogramJson(row.recordTypes)
      << ", \"gao_versions\": " << histogramJson(row.gaoVersions)
      << ", \"gao_records\": " << row.gaoRecordTotal
      << ", \"gao_records_version13\": " << row.gaoRecordVersion13
      << ", \"geometry_records_here\": " << row.geometryRecordsHere
      << ", \"geometry_records_named_here\": " << row.geometryRecordsNamedHere;
    if (!row.error.empty()) o << ", \"error\": " << quoted(row.error);
    o << "}";
    return o.str();
}

uint32_t countMapValue(const std::map<std::string, uint32_t>& map, const std::string& key) {
    const auto found = map.find(key);
    return found == map.end() ? 0u : found->second;
}

// Measured on the bytes the app would upload, not on the format's intent: which palette channel is constant
// across a retained indexed texture, and how many candidates that leaves. Split out of `measureOne` so the
// self-test can hand it a mesh directly — a measurement whose first exercise is a 757 MB run is not verified,
// it is hoped for.
void measurePalette(const ObjMesh& mesh, Row::PaletteStats& out) {
    for (const auto& texture : mesh.indexedTextureCandidates) {
        ++out.retained;
        if (texture.paletteBytes[1023] == 0) continue;
        ++out.populated;
        uint32_t constants = 0;
        uint32_t onlyConstantAt = 4;
        for (uint32_t channel = 0; channel < 4; ++channel) {
            const uint8_t first = texture.paletteBytes[channel];
            bool constant = true;
            for (uint32_t entry = 0; entry < 256; ++entry) {
                const uint8_t value = texture.paletteBytes[size_t(entry) * 4 + channel];
                out.sum[channel] += value;
                if (value == 0) ++out.zero[channel];
                if (value == 0xFF) ++out.ff[channel];
                if (value != first) constant = false;
            }
            if (channel == 0) out.entries += 256;
            if (constant) { ++constants; onlyConstantAt = channel; }
        }
        if (constants == 1) ++out.onlyConstantAt[onlyConstantAt];
    }
}
/* How many parses one record recovers when exactly one of its first ten header words is deleted.
 *
 * The reading this exists to test came from the one actor capture ever dumped: its refused records carry
 * 0xF0CEFACE where the reader expects a group count and a 1 where it expects metadata, which looks like an
 * actor header carrying one word that a level header does not. The only honest test of a shift is to remove a
 * word and ask the real reader, and the answer on those bytes was "none of them, at any position" — so the
 * experiment lives here instead of in a scratch binary, with a positive control beside it (a word genuinely
 * inserted into a valid record *is* recovered), because a probe that always says no proves nothing. */
uint32_t recoveredByDeletingOneWord(const std::vector<uint8_t>& payload, const TmntPcGeometryReader& reader) {
    if (payload.size() < 48) return 0;  // one word shorter still has to hold a revision-13 header
    uint32_t recovered = 0;
    for (uint32_t word = 0; word < 10; ++word) {
        std::vector<uint8_t> shifted;
        shifted.reserve(payload.size());
        for (size_t i = 0; (i + 1) * 4 <= payload.size(); ++i) {
            if (i == word) continue;
            shifted.insert(shifted.end(), payload.begin() + long(i) * 4, payload.begin() + long(i + 1) * 4);
        }
        ObjMesh mesh;
        TmntPcGeometryDiagnostics diag;
        std::string error;
        if (reader.parse(shifted.data(), shifted.size(), mesh, diag, error)) ++recovered;
    }
    return recovered;
}

constexpr size_t kColourStrides[4] = {4, 8, 12, 16};

/* Ray1Map's Montreal header: after the code word (header word 9), a code with the 0xC0DE2002 bits set is followed
 * by the skinned object's ponderation (a 4-byte header, then per bone a 4-byte header, a 64-byte matrix, a 4-byte
 * type and 4 bytes per weight), and only then by the normal flag, which this reader reads at byte 40. This rebuilds
 * the record in the plain layout: word 9 zeroed, the normal flag moved to byte 40, everything else unchanged. The
 * bind-pose geometry is what the walk reads, so the weights are not needed and are not kept. Returns false when the
 * record is not skinned or the ponderation runs past its end. */
uint32_t colourFlagOf(const std::vector<uint8_t>& payload) { return payload.size() >= 28 ? le32At(payload.data() + 24) : 0; }

bool unskinnedRecord(const std::vector<uint8_t>& payload, std::vector<uint8_t>& out) {
    constexpr uint32_t kCode2002 = 0xC0DE2002u;
    if (payload.size() < 44) return false;
    const uint32_t code = le32At(payload.data() + 36);
    if ((code & kCode2002) != kCode2002) return false;
    size_t at = 40;
    if (at + 4 > payload.size()) return false;
    const uint16_t lists = uint16_t(payload[at + 2] | (payload[at + 3] << 8));
    at += 4;
    for (uint16_t i = 0; i < lists; ++i) {
        if (at + 4 + 68 > payload.size()) return false;
        const uint16_t weights = uint16_t(payload[at + 2] | (payload[at + 3] << 8));
        at += 4 + 68;
        if (at + size_t(weights) * 4 > payload.size()) return false;
        at += size_t(weights) * 4;
    }
    if (at + 4 > payload.size()) return false;
    out.clear();
    out.insert(out.end(), payload.begin(), payload.begin() + 36);
    out.insert(out.end(), {0, 0, 0, 0});
    out.insert(out.end(), payload.begin() + long(at), payload.begin() + long(at + 4));
    out.insert(out.end(), payload.begin() + long(at + 4), payload.end());
    return true;
}

/* Ray1Map's Montreal record layout, read end to end. The order is the one GEO_GeometricObject serializes, taken
 * from its source: header, code word and any ponderation, normal flag, vertices, normals if flagged, colours if the
 * colour flag is set, UVs, element headers, element triangles, strip flag, strips if bit 0 of the flag is set, and
 * the sprites count. A record is a measurement of this layout only when the walk ends exactly at its end, so the
 * stage a walk stops at is the answer, not a pass. The strip layout's vertex-count bits (31 low or high) are not
 * settled here; the strip cases are counted apart so they cannot pass for anything else. */
Ray1MapStage walkRay1MapLayout(const std::vector<uint8_t>& p, size_t* leftover = nullptr, uint32_t* sprites = nullptr) {
    if (p.size() < 40) return Ray1MapStage::Short;
    const size_t size = p.size();
    auto word = [&p](size_t off) { return le32At(p.data() + off); };
    const uint32_t vertices = word(16);
    const uint32_t colours = word(20);
    const uint32_t colourFlag = word(24);
    const uint32_t uvs = word(28);
    const uint32_t elements = word(32);
    const uint32_t code = word(36);
    size_t at = 40;
    if ((code & 0xC0DE2002u) == 0xC0DE2002u) {
        if (at + 4 > size) return Ray1MapStage::Ponderation;
        const uint16_t lists = uint16_t(p[at + 2] | (p[at + 3] << 8));
        at += 4;
        for (uint16_t i = 0; i < lists; ++i) {
            if (at + 4 + 68 > size) return Ray1MapStage::Ponderation;
            const uint16_t weights = uint16_t(p[at + 2] | (p[at + 3] << 8));
            at += 4 + 68;
            if (at + size_t(weights) * 4 > size) return Ray1MapStage::Ponderation;
            at += size_t(weights) * 4;
        }
    }
    if (at + 4 > size) return Ray1MapStage::NormalFlag;
    const uint32_t normalFlag = word(at);
    at += 4;
    if (uint64_t(vertices) * 12 > size - at) return Ray1MapStage::Vertices;
    at += size_t(vertices) * 12;
    if (normalFlag != 0) {
        if (uint64_t(vertices) * 12 > size - at) return Ray1MapStage::Normals;
        at += size_t(vertices) * 12;
    }
    if (colourFlag != 0) {
        if (uint64_t(colours) * 4 > size - at) return Ray1MapStage::Colours;
        at += size_t(colours) * 4;
    }
    if (uint64_t(uvs) * 8 > size - at) return Ray1MapStage::Uvs;
    at += size_t(uvs) * 8;
    if (uint64_t(elements) * 8 > size - at) return Ray1MapStage::ElementHeaders;
    std::vector<uint32_t> triangles(elements);
    for (uint32_t i = 0; i < elements; ++i) triangles[i] = word(at + size_t(i) * 8);
    at += size_t(elements) * 8;
    uint64_t triangleBytes = 0;
    for (uint32_t t : triangles) triangleBytes += uint64_t(t) * 16;
    if (triangleBytes > size - at) return Ray1MapStage::Triangles;
    at += size_t(triangleBytes);
    if (at + 4 > size) return Ray1MapStage::StripFlag;
    const uint32_t stripFlag = word(at);
    at += 4;
    if ((stripFlag & 1) != 0) {
        for (uint32_t i = 0; i < elements; ++i) {
            if (at + 8 > size) return Ray1MapStage::Strips;
            const uint32_t stripCount = word(at + 4);
            at += 8;
            for (uint32_t k = 0; k < stripCount; ++k) {
                if (at + 4 > size) return Ray1MapStage::Strips;
                const uint32_t vertexCount = word(at) & 0x7FFFFFFFu;
                at += 4;
                if (uint64_t(vertexCount) * 4 > size - at) return Ray1MapStage::Strips;
                at += size_t(vertexCount) * 4;
            }
        }
    }
    if (at + 4 > size) return Ray1MapStage::SpritesCount;
    if (sprites) *sprites = word(at);
    at += 4;
    if (leftover) *leftover = size - at;
    return at == size ? Ray1MapStage::Exact : Ray1MapStage::Trailing;
}

/* What Ray1Map reads after the sprites count: a 4-byte end code when the version is 2 or later, then (PC, when the
 * optimized flag is set) GEO_GeoObject_PC. In binary data that object is the element count and one 4-byte header
 * per element (PC has no triangle count), the vertex buffer size, the vertex buffer type, and, when the size is
 * non-zero, a point buffer (count, point size, count points of that size, which must add up to the size) and an
 * element buffer size followed by that many bytes. Both variants (with and without the end code) are measured
 * against the record's end; the object fits only when it ends exactly there. */
struct OptimizedTailFit {
    bool fits = false;
    size_t headerSize = 0;        // bytes per element header tried: 8 (material and triangle count) or 4
    bool withEndCode = false;
    bool elementsMatch = false;   // the object's element count equals the record's element count
    uint32_t bufferType = 0;
    uint32_t pointSize = 0;
    uint32_t pointCount = 0;
};

/* One variant of the object: element header size and whether the end code precedes it. */
bool fitOptimizedTail(const std::vector<uint8_t>& p, size_t tailAt, uint32_t elements, size_t headerSize, bool endCode,
                      OptimizedTailFit& out) {
    const size_t size = p.size();
    auto word = [&p](size_t off) { return le32At(p.data() + off); };
    size_t q = tailAt + (endCode ? 4 : 0);
    if (q + 4 > size) return false;
    const uint32_t elementCount = word(q);
    q += 4;
    if (uint64_t(elementCount) * headerSize > size - q) return false;
    q += size_t(elementCount) * headerSize;
    if (q + 4 > size) return false;
    const uint32_t bufferSize = word(q);
    q += 4;
    out.bufferType = 0;
    out.pointCount = 0;
    out.pointSize = 0;
    if (bufferSize != 0) {
        if (q + 4 > size) return false;
        out.bufferType = word(q);
        q += 4;
        const size_t bufferStart = q;
        if (q + 8 > size) return false;
        out.pointCount = word(q);
        out.pointSize = word(q + 4);
        q += 8;
        if (uint64_t(out.pointCount) * out.pointSize > size - q) return false;
        q += size_t(out.pointCount) * out.pointSize;
        if (q - bufferStart != bufferSize) return false;
        if (q + 4 > size) return false;
        const uint32_t elementBufferSize = word(q);
        q += 4;
        if (uint64_t(elementBufferSize) > size - q) return false;
        q += elementBufferSize;
    }
    if (q != size) return false;
    out.headerSize = headerSize;
    out.withEndCode = endCode;
    out.elementsMatch = elementCount == elements;
    out.fits = true;
    return true;
}

/* Ray1Map's tree puts TMNT under PoP_SoT, so its element header is material plus triangle count (8 bytes). The
 * 4-byte header and the no-end-code variants are measured beside it as controls, so a fit that only appears under
 * one variant is visible as such. The first variant that fits, in this order, is the answer. */
OptimizedTailFit optimizedTailFit(const std::vector<uint8_t>& p, size_t tailAt, uint32_t elements) {
    OptimizedTailFit best;
    const std::pair<size_t, bool> order[4] = {{8, true}, {8, false}, {4, true}, {4, false}};
    for (const auto& [headerSize, endCode] : order) {
        OptimizedTailFit t;
        if (fitOptimizedTail(p, tailAt, elements, headerSize, endCode, t)) return t;
        if (!best.headerSize) { best.headerSize = headerSize; best.withEndCode = endCode; }
    }
    return best;
}

/* Remove `cutBytes` bytes at `cutAt`, zero the colour count and colour flag, and ask the plain parser. The three
 * places a colour block can sit are measured with this one function, so they are compared on one code path. */
uint32_t plainAfterRemovingBlock(const std::vector<uint8_t>& payload, const TmntPcGeometryReader& reader,
                                 size_t cutAt, size_t cutBytes) {
    if (cutAt + cutBytes > payload.size()) return 0;
    std::vector<uint8_t> plain;
    plain.reserve(payload.size() - cutBytes);
    plain.insert(plain.end(), payload.begin(), payload.begin() + long(cutAt));
    plain.insert(plain.end(), payload.begin() + long(cutAt + cutBytes), payload.end());
    for (size_t word : {size_t(5), size_t(6)})
        for (int i = 0; i < 4; ++i) plain[word * 4 + size_t(i)] = 0;
    ObjMesh mesh;
    TmntPcGeometryDiagnostics diag;
    std::string error;
    return reader.parse(plain.data(), plain.size(), mesh, diag, error) ? 1u : 0u;
}

/* Classify the 4-byte blocks of one accepted record. A packed ARGB colour has the alpha byte in its top position
 * (index 3 of each little-endian word) and that byte is 0xFF for an opaque colour. A float32 in [-2, 2] has an
 * exponent byte of 0x3d..0x40 or 0xbd..0xc0 there. Each block is one of: every top byte is 0xFF ("argb"), every
 * word is a float32 in [-2, 2] ("float"), or neither ("mixed"). The counts say which reading the record supports;
 * the hex samples are the bytes themselves, so the classification can be checked by eye. */
ColourBlockClass classifyColourBlock(const std::vector<uint8_t>& record, size_t blockAt, uint32_t colours,
                                     std::vector<std::string>* samples) {
    ColourBlockClass out;
    bool allArgb = colours > 0, allFloat = colours > 0;
    for (uint32_t c = 0; c < colours; ++c) {
        const uint8_t* w = record.data() + blockAt + size_t(c) * 4;
        if (w[3] != 0xFF) allArgb = false;
        const uint32_t bits = le32At(w);
        float value;
        std::memcpy(&value, &bits, sizeof value);
        if (!std::isfinite(value) || value < -2.0f || value > 2.0f) allFloat = false;
    }
    if (allArgb) ++out.argb;
    else if (allFloat) ++out.floats;
    else ++out.mixed;
    if (samples && samples->size() < 4) {
        std::ostringstream hex;
        hex << std::hex << std::setfill('0');
        for (uint32_t c = 0; c < colours && c < 12; ++c) {
            for (int b = 0; b < 4; ++b) hex << std::setw(2) << int(record[blockAt + size_t(c) * 4 + size_t(b)]);
            hex << ' ';
        }
        samples->push_back(hex.str());
    }
    return out;
}

/* The colour slot the probe never tries. Ray1Map's Jade reader stores one packed 4-byte colour per entry of the
 * header's colour count, between the normals and the UVs; the probe tries the places before positions, before
 * groups, and at the tail, with 12- or 16-byte strides. This measures that one slot directly: cut
 * `colorCount * 4` bytes out of the gap just before the UV block, zero the colour count and colour flag header
 * words, and ask the real parser whether what remains is a plain geometry record. Returns 1 when the plain record
 * is accepted, 0 otherwise. The positive control in the self-test is what makes a 0 mean something. */
uint32_t plainAfterCuttingColourAtNormals(const std::vector<uint8_t>& payload, const TmntPcGeometryReader& reader,
                                          size_t bytesPerColour = 4) {
    if (payload.size() < 44) return 0;
    const uint32_t vertexCount = le32At(payload.data() + 16);
    const uint32_t colorCount = le32At(payload.data() + 20);
    const uint32_t uvCount = le32At(payload.data() + 28);
    if (vertexCount == 0 || vertexCount > 1u << 20 || colorCount == 0) return 0;
    const uint32_t normalFlag = le32At(payload.data() + 40);
    if (normalFlag > 1) return 0;
    const size_t positionsAt = 44;
    const size_t normalsAt = positionsAt + size_t(vertexCount) * 12;
    const size_t uvAt = normalsAt + (normalFlag ? size_t(vertexCount) * 12 : 0);
    const size_t cutBytes = size_t(colorCount) * bytesPerColour;
    const size_t cutAt = uvAt;
    if (cutAt + cutBytes + size_t(uvCount) * 8 > payload.size()) return 0;

    std::vector<uint8_t> plain;
    plain.reserve(payload.size() - cutBytes);
    plain.insert(plain.end(), payload.begin(), payload.begin() + long(cutAt));
    plain.insert(plain.end(), payload.begin() + long(cutAt + cutBytes), payload.end());
    for (size_t word : {size_t(5), size_t(6)})
        for (int i = 0; i < 4; ++i) plain[word * 4 + size_t(i)] = 0;
    ObjMesh mesh;
    TmntPcGeometryDiagnostics diag;
    std::string error;
    return reader.parse(plain.data(), plain.size(), mesh, diag, error) ? 1u : 0u;
}

/* Decode a resource the assembler skips and read its record stream, without touching the level-stage
 * numbers. The actor question arrived from exactly such a resource — the BlackGator capture is not a `_wow`
 * level and not a `.bin`, so the census over the archive's levels could neither confirm nor refute it — and
 * a question the measurement cannot see is only answered by widening the measurement. */
void probeNotBin(TmntBig42Reader& reader, const TmntBig42Entry& entry, Row& row) {
    row.probeOutcome = "read";
    std::vector<uint8_t> stored;
    std::string error;
    if (!reader.readPayload(entry, stored, error)) return;

    std::vector<uint8_t> decoded, opaqueTail;
    TmntPcDecodeStats decodeStats;
    TmntPcResourceDecoder decoder;
    row.probeOutcome = "decode";
    if (!decoder.decode(stored.data(), stored.size(), decoded, opaqueTail, decodeStats, error,
                        kAppMaxDecodedBytes))
        return;
    row.probeDecodedBytes = decodeStats.decodedBytes;

    row.probeOutcome = "container";
    std::vector<TmntPcFileEntry> entryRows;
    std::string entryError;
    if (!TmntPcFileEntryReader().read(decoded.data(), decoded.size(), entryRows, entryError)) return;
    row.probeOutcome = "parsed";
    row.probeRecords = entryRows.size();
    constexpr uint32_t kGaoRecordType = 0x6f61672eu;  // ".gao" in little-endian bytes
    for (const auto& e : entryRows) {
        ++row.probeTypeTally[e.type];
        if (e.type == TmntPcGeometryReader::kPayloadType) ++row.probeGeometryRecords;
        if (e.type != kGaoRecordType || e.payloadSize < 8 || e.payloadOffset + 8 > decoded.size()) continue;
        ++row.probeGaoRecords;
        ++row.probeGaoTally[le32At(decoded.data() + e.payloadOffset + 4)];
    }

    ObjMesh mesh;
    TmntPcSceneDiagnostics sceneStats;
    std::string sceneError;
    TmntPcSceneReader().decodeStaticGeometry(decoded.data(), decoded.size(), mesh, sceneStats, sceneError,
                                             nullptr);
    row.probeGeometryNamed = sceneStats.geometryRecordsNamedHere;
    row.probeParseFailures = sceneStats.geometryParseFailures;
    for (uint32_t i = 0; i < 7; ++i) row.probeCauses[i] = sceneStats.rejectedGeometryCauses[i];
    row.probeValues[0] = sceneStats.rejectGroupSentinel;
    row.probeValues[1] = sceneStats.rejectGroupZero;
    row.probeValues[2] = sceneStats.rejectGroupOther;
    row.probeValues[3] = sceneStats.rejectMetadataOne;
    row.probeValues[4] = sceneStats.rejectMetadataOther;
    row.probeValues[5] = sceneStats.rejectColorsFlagOne;
    row.probeValues[6] = sceneStats.rejectColorsOther;
    for (uint32_t i = 0; i < 7; ++i) row.probeAlone[i] = sceneStats.rejectedGeometryAlone[i];
    for (uint32_t i = 0; i < 4; ++i) row.probeColorsReason[i] = sceneStats.rejectColorsReason[i];
    row.probeColorSection[0] = sceneStats.colorSectionsProbed;
    row.probeColorSection[1] = sceneStats.colorSectionsAccepted;
    row.probeColorSection[2] = sceneStats.colorSectionsAmbiguous;
    row.probeColorSection[3] = sceneStats.colorSectionsRefused;
    for (uint32_t i = 0; i < 3; ++i) row.probeColorSection[4 + i] = sceneStats.colorSectionPlacements[i];
    for (uint32_t i = 0; i < 2; ++i) row.probeColorSection[7 + i] = sceneStats.colorSectionStrides[i];
    row.probeColorSection[9] = sceneStats.colorAwareRecoveries;
    row.probeColorSection[10] = sceneStats.colorAwareRecoveryShortfalls;
    row.probeColorSection[11] = sceneStats.colorAwareTriangles;
    row.probeColorSection[12] = sceneStats.colorAwareSourceVertices;
    copyColorCensus(sceneStats, row.probeColorCensus);
    copyColorShape(sceneStats, row.probeColorShape);
    for (uint32_t i = 0; i < TmntPcSceneDiagnostics::kCauseSignatureCount; ++i)
        if (sceneStats.rejectedGeometrySignatures[i])
            row.probeSignatures[i] = sceneStats.rejectedGeometrySignatures[i];
}

Row measureOne(TmntBig42Reader& reader, const TmntBig42Entry& entry,
               TmntPcExternalRecordSource* external = nullptr) {
    Row row;
    row.index = entry.index;
    row.name = fileNameOf(entry.name.empty() ? entry.path : entry.name);
    // `_wow` in the name is the only marker separating "a level this reader cannot assemble" from "not a
    // level at all", so the row carries it and the report can split every stage by it.
    row.wowNamed = hasWowInName(row.name);
    row.storedBytes = entry.payloadSize;
    row.binNamed = endsWithBin(row.name);
    if (!row.binNamed) {
        row.stage = "skipped-not-bin";
        // Measured, then returned: the stage stays "skipped-not-bin" because "the app assembles no such
        // resource" is a fact about the port that the report must keep telling, while what the bytes hold is
        // a separate question and the answer belongs in the probe fields.
        probeNotBin(reader, entry, row);
        return row;
    }

    std::vector<uint8_t> stored;
    std::string error;
    if (!reader.readPayload(entry, stored, error)) {
        row.stage = "read";
        row.error = error;
        return row;
    }

    std::vector<uint8_t> decoded;
    std::vector<uint8_t> opaqueTail;
    TmntPcDecodeStats decodeStats;
    TmntPcResourceDecoder decoder;
    if (!decoder.decode(stored.data(), stored.size(), decoded, opaqueTail, decodeStats, error,
                        kAppMaxDecodedBytes)) {
        row.stage = "decode";
        row.error = error;
        // `fail()` zeroes the stats, so a rejected resource contributes 0 to `decodedBytes` and no row here
        // can say how big it *would* have been. That is accepted rather than guessed at: the store-side
        // bound is still counted from `entry.payloadSize`, which the index reports independently of the
        // decode, and the JSON says in as many words that the decoded-side histogram is a floor.
        return row;
    }
    row.decodedBytes = decodeStats.decodedBytes;
    row.chunkCount = decodeStats.chunkCount;
    row.oversizedBlocks = decodeStats.oversizedBlockCount;
    row.largestBlockBytes = decodeStats.largestBlockBytes;
    row.largestBlockRatio = decodeStats.largestBlockRatio;
    row.largestStoredBlockBytes = decodeStats.largestStoredBlockBytes;
    row.verbatimChunks = decodeStats.verbatimChunkCount;
    row.opaqueTailBytes = opaqueTail.size();
    row.explicitTerminator = decodeStats.explicitTerminator;

    // Independent of the assembler: parse the entry stream the same way the reader does and tally the
    // (key, type) multiplicities. `TmntPcFileEntryReader` is bounded, so this cannot cost more than the
    // pass the scene reader already made.
    {
        std::vector<TmntPcFileEntry> entryRows;
        std::string entryError;
        if (TmntPcFileEntryReader().read(decoded.data(), decoded.size(), entryRows, entryError)) {
            std::map<std::pair<uint32_t, uint32_t>, uint32_t> perPair;
            for (const auto& e : entryRows) perPair[{e.key, e.type}] += 1;
            for (const auto& [pair, n] : perPair) {
                if (n < 2) continue;
                ++row.duplicateTypedKeys;
                if (pair.second == TmntPcGeometryReader::kPayloadType) ++row.duplicateGeometryTypedKeys;
            }
            // The tool's own copy of the ".gao" record type. It is deliberately not shared with the scene
            // reader (which keeps its constant file-local), and the self-test asserts the two agree, so a
            // rename on either side fails a test instead of quietly emptying this histogram.
            constexpr uint32_t kGaoRecordType = 0x6f61672eu;  // ".gao" in little-endian bytes
            // Colour-at-normals: every geometry record in this resource, read with the plain parser as-is and
            // again after the 4-byte-per-colour gap is cut. Only records that carry a colour count are counted
            // in the first column, so the cut is never tried on a record that never claimed colours.
            for (const auto& e : entryRows) {
                if (e.type != TmntPcGeometryReader::kPayloadType || e.payloadSize < 44 ||
                    e.payloadOffset + e.payloadSize > decoded.size())
                    continue;
                const std::vector<uint8_t> record(decoded.begin() + long(e.payloadOffset),
                                                  decoded.begin() + long(e.payloadOffset + e.payloadSize));
                const TmntPcGeometryReader plainReader;
                ObjMesh plainMesh;
                TmntPcGeometryDiagnostics plainDiag;
                std::string plainError;
                const bool asIs = plainReader.parse(record.data(), record.size(), plainMesh, plainDiag, plainError);
                const uint32_t colourCount = le32At(record.data() + 20);
                if (colourCount > 0) {
                    ++row.colourNormalsRecords;
                    for (size_t k = 0; k < 4; ++k)
                        if (plainAfterCuttingColourAtNormals(record, plainReader, kColourStrides[k]))
                            ++row.colourNormalsStrideAccepted[k];
                    for (size_t k = 0; k < 2; ++k) {
                        const size_t stride = k == 0 ? 4 : 8;
                        if (!plainAfterCuttingColourAtNormals(record, plainReader, stride)) continue;
                        const uint32_t vertexCountHere = le32At(record.data() + 16);
                        const uint32_t normalFlagHere = le32At(record.data() + 40);
                        const size_t uvAtHere = 44 + size_t(vertexCountHere) * 12 * (1 + size_t(normalFlagHere));
                        auto& hist = k == 0 ? row.colourAlphaHist4 : row.colourAlphaHist8;
                        for (uint32_t c = 0; c < colourCount; ++c)
                            ++hist[record[uvAtHere + size_t(c) * stride + 3]];
                    }
                }
                if (asIs) ++row.colourNormalsPlainAsIs;
                {
                    size_t leftoverHere = 0;
                    uint32_t spritesHere = 0;
                    const Ray1MapStage stage = walkRay1MapLayout(record, &leftoverHere, &spritesHere);
                    if (stage == Ray1MapStage::Trailing) {
                        ++row.ray1TrailingLeftover[uint64_t(leftoverHere)];
                        ++row.ray1TrailingSprites[spritesHere];
                    }
                    if (stage == Ray1MapStage::Trailing || stage == Ray1MapStage::Exact) {
                        const OptimizedTailFit fit = optimizedTailFit(record, record.size() - leftoverHere, le32At(record.data() + 32));
                        ++row.ray1Tail[fit.fits ? "fit_header" + std::to_string(fit.headerSize) + (fit.withEndCode ? "_endcode4" : "_endcode0") : std::string("no_fit")];
                        if (fit.fits) {
                            ++row.ray1TailPointSize[fit.pointSize];
                            ++row.ray1TailBufferType[fit.bufferType];
                            if (fit.elementsMatch) ++row.ray1TailElementsMatch;
                        }
                    }
                    ++row.ray1Stage[static_cast<size_t>(stage)];
                    if (colourCount > 0) ++row.ray1StageColour[static_cast<size_t>(stage)];
                    if (stage == Ray1MapStage::Exact && colourFlagOf(record) != 0) ++row.ray1ExactWithColourFlag;
                }
                if (colourCount > 0) ++row.codeWords[le32At(record.data() + 36)];
                if ((le32At(record.data() + 36) & 0xC0DE2002u) == 0xC0DE2002u) {
                    ++row.skinnedRecords;
                    std::vector<uint8_t> plainSkin;
                    if (unskinnedRecord(record, plainSkin)) {
                        ++row.skinnedUnskinned;
                        if (plainReader.parse(plainSkin.data(), plainSkin.size(), plainMesh, plainDiag, plainError))
                            ++row.skinnedPlainAccepted;
                        if (colourCount > 0 && plainAfterCuttingColourAtNormals(plainSkin, plainReader, 4))
                            ++row.skinnedColourCut4Accepted;
                    }
                }
                if (colourCount > 0) {
                    // The three places a 4-byte-per-vertex block can sit: before the positions (after the normal
                    // flag), between the normals and the UVs, and before the groups (after the UVs).
                    const uint32_t vertexHere = le32At(record.data() + 16);
                    const uint32_t uvHere = le32At(record.data() + 28);
                    const uint32_t normalHere = le32At(record.data() + 40);
                    const size_t blockBytes = size_t(colourCount) * 4;
                    const size_t positionsEnd = 44 + size_t(vertexHere) * 12;
                    const size_t normalsEnd = positionsEnd + (normalHere ? size_t(vertexHere) * 12 : 0);
                    const size_t placements[3] = {44, normalsEnd, normalsEnd + size_t(uvHere) * 8};
                    bool any = false;
                    for (size_t k = 0; k < 3; ++k) {
                        if (plainAfterRemovingBlock(record, plainReader, placements[k], blockBytes)) {
                            ++row.colourPlacementAccepted[k];
                            any = true;
                        }
                    }
                    if (any) ++row.colourAnyPlacementAccepted;
                }
                if (colourCount > 0) {
                    const int64_t difference = int64_t(colourCount) - int64_t(le32At(record.data() + 16));
                    ++row.colourMinusVertices[difference];
                }
                if (colourCount > 0 && plainAfterCuttingColourAtNormals(record, plainReader, 4)) {
                    const uint32_t vertexHere = le32At(record.data() + 16);
                    const uint32_t normalHere = le32At(record.data() + 40);
                    const size_t blockAt = 44 + size_t(vertexHere) * 12 * (1 + size_t(normalHere));
                    const ColourBlockClass k4 = classifyColourBlock(record, blockAt, colourCount, &row.colourSamples);
                    row.colourClass.argb += k4.argb;
                    row.colourClass.floats += k4.floats;
                    row.colourClass.mixed += k4.mixed;
                    const size_t cls = k4.argb ? 0 : (k4.floats ? 1 : 2);
                    ++row.colourHeaders.flagAndMetadata[cls][{le32At(record.data() + 24), le32At(record.data() + 36)}];
                    if (colourCount == vertexHere) ++row.colourCountEqualsVertices;
                }
            }
            std::map<uint32_t, uint32_t> typeTally;
            std::map<uint32_t, uint32_t> gaoVersionTally;
            for (const auto& e : entryRows) {
                ++typeTally[e.type];
                if (e.type != kGaoRecordType || e.payloadSize < 8 ||
                    e.payloadOffset + 8 > decoded.size())
                    continue;
                ++gaoVersionTally[le32At(decoded.data() + e.payloadOffset + 4)];
            }
            auto topEight = [](const std::map<uint32_t, uint32_t>& tally) {
                std::vector<std::pair<uint32_t, uint32_t>> out(tally.begin(), tally.end());
                std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
                    return a.second != b.second ? a.second > b.second : a.first < b.first;
                });
                if (out.size() > 8) out.resize(8);
                std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                return out;
            };
            row.recordTypes = topEight(typeTally);
            row.gaoVersions = topEight(gaoVersionTally);
            for (const auto& [type, count] : typeTally) {
                row.recordTypeTotal += count;
                if (type == TmntPcGeometryReader::kPayloadType) row.recordTypeGeometry = count;
            }
            for (const auto& [version, count] : gaoVersionTally) {
                row.gaoRecordTotal += count;
                if (version == 13) row.gaoRecordVersion13 += count;
            }
        }
    }

    ObjMesh mesh;
    TmntPcSceneDiagnostics sceneStats;
    const bool geometryOk =
        TmntPcSceneReader().decodeStaticGeometry(decoded.data(), decoded.size(), mesh, sceneStats, error,
                                                external);
    row.linkAttempted = external != nullptr;
    row.externalRecordsResolved = sceneStats.externalRecordsResolved;
    row.externalRecordsRefused = sceneStats.externalRecordsRefused;
    row.externalBytes = sceneStats.externalBytes;
    row.fileEntries = sceneStats.fileEntries;
    row.version13Objects = sceneStats.version13Objects;
    // The refusal shape is only knowable here, from the diagnostics the assembler filled in before it
    // decided there was nothing to draw.
    if (!geometryOk) {
        row.refusalShape = sceneStats.fileEntries == 0     ? "no FileEntry chain in the decoded stream"
                          : sceneStats.version13Objects == 0 ? "FileEntry chain without a version-13 GAO"
                          : sceneStats.linkedObjects == 0
                            ? (sceneStats.geometryKeyMissingHere > 0
                                   ? kGeometryKeyAbsentHere
                                   : sceneStats.gaoWithoutGeometryLink +
                                                 sceneStats.gaoWithoutMaterialLink ==
                                             sceneStats.version13Objects
                                       ? "version-13 GAOs whose links name no resource at all"
                                       : "version-13 GAOs whose records are too short to name a link")
                          :                                    "linked objects, no triangle inside the bounds";
    }
    row.linkedObjects = sceneStats.linkedObjects;
    row.renderedObjects = sceneStats.renderedObjects;
    row.gaoWithoutGeometryLink = sceneStats.gaoWithoutGeometryLink;
    row.gaoWithoutMaterialLink = sceneStats.gaoWithoutMaterialLink;
    row.gaoLinkBytesUnreadable = sceneStats.gaoLinkBytesUnreadable;
    row.geometryKeyMissingHere = sceneStats.geometryKeyMissingHere;
    row.geometryRecordsHere = sceneStats.geometryRecordsHere;
    row.geometryRecordsNamedHere = sceneStats.geometryRecordsNamedHere;
    row.rejectedGeometry = sceneStats.rejectedGeometry;
    row.geometryParseFailures = sceneStats.geometryParseFailures;
    for (uint32_t i = 0; i < 7; ++i) row.geometryRejectCauses[i] = sceneStats.rejectedGeometryCauses[i];
    row.geometryRejectValues[0] = sceneStats.rejectGroupSentinel;
    row.geometryRejectValues[1] = sceneStats.rejectGroupZero;
    row.geometryRejectValues[2] = sceneStats.rejectGroupOther;
    row.geometryRejectValues[3] = sceneStats.rejectMetadataOne;
    row.geometryRejectValues[4] = sceneStats.rejectMetadataOther;
    row.geometryRejectValues[5] = sceneStats.rejectColorsFlagOne;
    row.geometryRejectValues[6] = sceneStats.rejectColorsOther;
    for (uint32_t i = 0; i < 7; ++i) row.geometryRejectAlone[i] = sceneStats.rejectedGeometryAlone[i];
    for (uint32_t i = 0; i < 4; ++i) row.geometryColorsReason[i] = sceneStats.rejectColorsReason[i];
    row.geometryColorSection[0] = sceneStats.colorSectionsProbed;
    row.geometryColorSection[1] = sceneStats.colorSectionsAccepted;
    row.geometryColorSection[2] = sceneStats.colorSectionsAmbiguous;
    row.geometryColorSection[3] = sceneStats.colorSectionsRefused;
    for (uint32_t i = 0; i < 3; ++i)
        row.geometryColorSection[4 + i] = sceneStats.colorSectionPlacements[i];
    for (uint32_t i = 0; i < 2; ++i)
        row.geometryColorSection[7 + i] = sceneStats.colorSectionStrides[i];
    row.geometryColorSection[9] = sceneStats.colorAwareRecoveries;
    row.geometryColorSection[10] = sceneStats.colorAwareRecoveryShortfalls;
    row.geometryColorSection[11] = sceneStats.colorAwareTriangles;
    row.geometryColorSection[12] = sceneStats.colorAwareSourceVertices;
    copyColorCensus(sceneStats, row.geometryColorCensus);
    copyColorShape(sceneStats, row.geometryColorShape);
    row.geometryRefusedHeaders.clear();
    for (const auto& h : sceneStats.colorRefusalHeaders) row.geometryRefusedHeaders.emplace_back(h.begin(), h.end());
    for (uint32_t i = 0; i < TmntPcSceneDiagnostics::kCauseSignatureCount; ++i)
        if (sceneStats.rejectedGeometrySignatures[i])
            row.geometryRejectSignatures[i] = sceneStats.rejectedGeometrySignatures[i];
    measurePalette(mesh, row.palette);
    row.triangles = sceneStats.triangles;
    if (!geometryOk) {
        row.stage = "geometry";
        row.error = error;
        return row;
    }

    const game::PcUpAxisAssessment axis = game::assessPcUpAxis(mesh);
    row.measuredAxis = true;
    row.ambiguous = axis.ambiguous;
    row.usable = axis.usable;
    row.axis = axis.chosen == game::PcUpAxis::NativeYUp ? 0 : 1;
    row.fractionY = axis.upwardAreaFraction[0];
    row.fractionZ = axis.upwardAreaFraction[1];

    const game::PcGroundBuildResult ground =
        game::buildPcSceneGround(mesh, axis.chosen, kAppGroundMaxTriangles, kAppSpawnClearance);
    row.stage = "ground";
    row.groundTriangles = ground.groundTriangles.size();
    row.skippedNonWalkable = ground.skippedNonWalkable;
    row.skippedNonFinite = ground.skippedNonFinite;
    row.groundTruncated = ground.truncated;
    row.hasSpawn = ground.hasSpawn;
    row.floorCells = ground.floorCellsConsidered;
    row.floorHeight = ground.spawnFloorHeight;
    for (size_t i = 0; i < 3; ++i) row.spawn[i] = ground.spawn[i];
    return row;
}

struct Report {
    std::string sourceSha256;
    uint64_t sourceBytes = 0;
    uint32_t entriesListed = 0;
    uint32_t entriesValid = 0;
    uint32_t binEntries = 0;
    uint32_t wowEntries = 0;
    std::map<std::string, uint32_t> stages;
    std::map<std::string, uint32_t> errorKinds;
    std::vector<Row> rows;  // every .bin row, in archive order
    // Filled by the link pass, in archive order, so a reader can follow a recovery back to its row.
    std::vector<Row> linkRows;
    uint64_t totalStored = 0;
    uint64_t totalDecoded = 0;
    uint64_t totalTriangles = 0;
    uint64_t totalGround = 0;
    uint64_t totalOversized = 0;
    uint64_t maxPayload = 0;
    uint64_t maxTriangles = 0;
    uint64_t maxDecoded = 0;
    uint64_t maxGround = 0;
    uint64_t maxBlockBytes = 0;
    uint64_t maxStoredBlockBytes = 0;
    std::map<std::string, uint32_t> refusalShapes;
    // Refused `_wow` levels, and how many of them hold type-1 records no GAO names. The second number is the
    // one that decides whether the remaining gap is a naming problem the archive can answer locally or a
    // cross-resource one, so it is a count of rows and not an inference from the link pass.
    // What the refused `_wow` levels hold, per refusal shape, counted from record types rather than names: how
    // many records of each payload type, and how many ".gao" records of each version. A bucket whose members
    // carry no geometry-typed record and no accepted GAO version is not a level the reader failed, and saying
    // so from the stream is the only version of that claim worth committing.
    std::map<std::string, std::map<uint32_t, uint64_t>> refusedRecordTypes;
    std::map<std::string, std::map<uint32_t, uint64_t>> refusedGaoVersions;
    std::map<std::string, uint32_t> refusedLevelsByShape;
    std::map<std::string, uint64_t> refusedGaoRecords;
    std::map<std::string, uint64_t> refusedGaoRecordsVersion13;
    // The grounded population's histograms, kept beside the refused ones so "no level hides its geometry
    // under another record type" is a comparison and not an assertion.
    std::map<uint32_t, uint64_t> groundedRecordTypes;
    std::map<uint32_t, uint64_t> groundedGaoVersions;
    uint64_t groundedGaoRecords = 0;
    uint64_t groundedLevels = 0;
    Row::PaletteStats paletteTotals;
    uint64_t causeTotals[7] = {0, 0, 0, 0, 0, 0, 0};
    uint64_t causeParseFailures = 0;
    uint64_t causeRejectedTotal = 0;
    uint64_t linkCauseTotals[7] = {0, 0, 0, 0, 0, 0, 0};
    uint64_t linkCauseParseFailures = 0;
    uint64_t valueTotals[7] = {0, 0, 0, 0, 0, 0, 0};
    uint64_t linkValueTotals[7] = {0, 0, 0, 0, 0, 0, 0};
    // The census over the resources the assembler does not open, summed over the probe rows. Named for what
    // it is: `not_bin_*`, because the population is defined by the file-name gate, not by a claim that these
    // are actors.
    uint64_t notBinProbed = 0, notBinParsed = 0, notBinRecords = 0, notBinGeometryRecords = 0;
    uint64_t notBinGeometryNamed = 0, notBinGaoRecords = 0, notBinParseFailures = 0;
    uint64_t notBinDecodedBytes = 0;
    uint64_t notBinCauses[7] = {0, 0, 0, 0, 0, 0, 0};
    uint64_t notBinValues[7] = {0, 0, 0, 0, 0, 0, 0};
    uint64_t aloneTotals[7] = {0, 0, 0, 0, 0, 0, 0};
    uint64_t linkAloneTotals[7] = {0, 0, 0, 0, 0, 0, 0};
    uint64_t notBinAlone[7] = {0, 0, 0, 0, 0, 0, 0};
    uint64_t colorsReasonTotals[4] = {0, 0, 0, 0};
    uint64_t colorSectionTotals[13] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    uint64_t linkColorSection[13] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    uint64_t notBinColorSection[13] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    uint64_t colorCensusTotals[kCensusSlots] = {};
    uint64_t linkColorCensus[kCensusSlots] = {};
    uint64_t notBinColorCensus[kCensusSlots] = {};
    uint64_t colorShapeTotals[213] = {};
    // The header words of every refused geometry record, one row each, for the checker's recount of the sweep.
    std::vector<std::vector<uint64_t>> refusedHeaders;
    uint64_t colourNormalsRecords = 0;
    uint64_t colourNormalsPlainAsIs = 0;
    std::array<uint64_t, 256> colourAlphaHist4Total{};
    std::array<uint64_t, 256> colourAlphaHist8Total{};
    ColourBlockClass colourClassTotal;
    ColourHeaderTally colourHeadersTotal;
    std::map<int64_t, uint64_t> colourMinusVerticesTotal;
    uint64_t colourPlacementAcceptedTotal[3] = {0, 0, 0};
    uint64_t colourAnyPlacementAcceptedTotal = 0;
    uint64_t ray1StageTotal[static_cast<size_t>(Ray1MapStage::Count)] = {};
    uint64_t ray1StageColourTotal[static_cast<size_t>(Ray1MapStage::Count)] = {};
    uint64_t ray1ExactWithColourFlagTotal = 0;
    std::map<uint64_t, uint64_t> ray1TrailingLeftoverTotal;
    std::map<std::string, uint64_t> ray1TailTotal;
    std::map<uint32_t, uint64_t> ray1TailPointSizeTotal;
    std::map<uint32_t, uint64_t> ray1TailBufferTypeTotal;
    uint64_t ray1TailElementsMatchTotal = 0;
    std::map<uint32_t, uint64_t> ray1TrailingSpritesTotal;
    uint64_t skinnedRecordsTotal = 0;
    uint64_t skinnedUnskinnedTotal = 0;
    uint64_t skinnedPlainAcceptedTotal = 0;
    uint64_t skinnedColourCut4AcceptedTotal = 0;
    std::map<uint32_t, uint64_t> codeWordsTotal;
    uint64_t colourCountEqualsVerticesTotal = 0;
    std::vector<std::string> colourSamplesTotal;
    uint64_t colourNormalsStrideAccepted[4] = {0, 0, 0, 0};
    uint64_t notBinColorShape[213] = {};
    uint64_t linkColorsReason[4] = {0, 0, 0, 0};
    uint64_t notBinColorsReason[4] = {0, 0, 0, 0};
    std::map<uint32_t, uint32_t> signatureTotals, linkSignatureTotals, notBinSignatures;
    std::map<std::string, uint32_t> notBinOutcomes;
    std::map<uint32_t, uint32_t> notBinTypeTally, notBinGaoTally;
    uint32_t refusedLevelRows = 0;
    uint32_t levelsWithUnnamedGeometry = 0;
    uint64_t refusedLevelGeometryRecordsHere = 0;
    uint64_t refusedLevelGeometryRecordsNamed = 0;
    uint64_t maxBlockRatio = 0;
    uint64_t maxBlocks = 0;
    uint32_t overVertexCap = 0;
    uint32_t overInstanceCap = 0;
    std::map<std::string, uint32_t> stageWow;
    std::map<std::string, uint32_t> stageOther;
    std::vector<Row> decodeFailures;  // every row that never produced bytes, in archive order
    uint32_t oldStoredCapBlocked = 0;
    uint32_t oldDecodedCapBlocked = 0;
    uint32_t neededOversizedBlocks = 0;
    // Rows that died in the reader or the decoder: for these the decoded size is unknown, so the
    // decoded-byte comparison below is a floor rather than a census.
    uint32_t neverDecoded = 0;
    uint32_t groundTruncated = 0;
    // What the archive-wide resolver did with the levels the reader refused for want of a geometry record.
    // Measured by re-running those rows through the production assembler with the linker attached, so the
    // numbers are the app's behaviour, not the tool's opinion of it.
    uint32_t linkLevelsAttempted = 0;
    uint32_t linkLevelsAssembled = 0;
    uint32_t linkLevelsGrounded = 0;
    uint64_t linkRecordsResolved = 0;
    uint64_t linkRecordsRefused = 0;
    uint64_t linkBytes = 0;
    uint64_t linkResourcesRead = 0;
    uint64_t linkKeysAbsent = 0;
    uint64_t linkKeysAmbiguous = 0;
    // A level every one of whose distinct refusals is "the one resource holding this key has the asked record
    // type under another key" is what a file-naming link rule would recover. Counted here, per level, because
    // the per-ask numbers cannot say whether a level's links would ALL resolve — and a level with one link left
    // unresolvable is not walkable.
    uint64_t linkLevelsRecoverableByFileLink = 0;
    uint64_t linkRefusalsFromCache = 0;  // repeats of a refusal the archive already answered
    uint64_t linkEmptyRecords = 0;       // a record of the right key and type with no bytes behind it
    uint64_t linkHolderLacksType = 0;      // the key names one resource that has no such record type
    uint64_t linkTypeUnderAnotherKey = 0;
    uint64_t linkTypeUniqueInHolder = 0;  // …and that holder has exactly one of them, so there is a determinate
                                          // record to take rather than a choice to invent  // ...and that resource does have that type under another key
    uint64_t linkResourcesUnusable = 0;
    uint64_t linkCapRefusals = 0;  // a level refused by its own budget: this must stay 0, or a cap decides coverage
    uint64_t linkMapKeys = 0;
    uint64_t linkMapAmbiguousKeys = 0;
    uint32_t linkMapRefusedResources = 0;
    // File-key census (see runFileKeyCensus): the geometry keys the refused levels name, looked up as the
    // archive's own FILE keys rather than as keys inside the resources.
    uint64_t gaoScanObjects = 0;            // version-13 named GAO objects scanned
    uint64_t gaoScanWithMatch = 0;          // objects with at least one 4-byte value naming exactly one listed file
    uint64_t gaoScanExistingListed = 0;     // objects whose scene-reader link (name + 122, + 24 if flagged) names a listed file
    std::map<std::pair<int64_t, bool>, uint64_t> gaoScanHistogram;  // (offset - name length, extended flag) -> matches
    std::map<std::string, uint64_t> gaoLinkKeyTypes;  // the current link's key: geometry count against any-type count
    uint64_t fileKeyLevels = 0;
    uint64_t fileKeyNamed = 0;
    uint64_t fileKeyIndexKeys = 0;
    uint64_t fileKeyIndexKeysDuplicated = 0;
    uint64_t fileKeyNotFileKey = 0;
    uint64_t fileKeyAmbiguous = 0;
    uint64_t fileKeyUnique = 0;
    uint64_t fileKeyHolderNone = 0;
    uint64_t fileKeyHolderOne = 0;
    uint64_t fileKeyHolderMany = 0;
    uint64_t fileKeyHolderUnreadable = 0;
    uint32_t rowsWithDuplicateTypedKeys = 0;
    uint32_t rowsWithDuplicateGeometryKeys = 0;
    uint32_t refusedLevelRowsWithDuplicateGeometryKeys = 0;
    uint64_t maxDuplicateTypedKeys = 0;
    uint32_t withSpawn = 0;
    uint32_t floorless = 0;
    uint32_t ambiguousAxis = 0;
    uint32_t unusableAxis = 0;
    std::map<std::string, uint32_t> axisTally;

    // One retried level's outcome, folded into the link counters. The linker's own stats say why a level was
    // not recovered, which is the fact the next decision turns on: an absent key means the key space is not
    // the archive, an ambiguous one means the archive does not choose, an unusable resource means the read is
    // what failed.
    void addLinkSample(const Row& row, const TmntPcCrossResourceLinker::Stats& stats) {
        for (uint32_t i = 0; i < 7; ++i) linkCauseTotals[i] += row.geometryRejectCauses[i];
        linkCauseParseFailures += row.geometryParseFailures;
        for (uint32_t i = 0; i < 7; ++i) linkValueTotals[i] += row.geometryRejectValues[i];
        for (uint32_t i = 0; i < 7; ++i) linkAloneTotals[i] += row.geometryRejectAlone[i];
        for (const auto& [mask, n] : row.geometryRejectSignatures) linkSignatureTotals[mask] += n;
        for (uint32_t i = 0; i < 4; ++i) linkColorsReason[i] += row.geometryColorsReason[i];
        for (uint32_t i = 0; i < 13; ++i) linkColorSection[i] += row.geometryColorSection[i];
        for (uint32_t i = 0; i < kCensusSlots; ++i) linkColorCensus[i] += row.geometryColorCensus[i];
        ++linkLevelsAttempted;
        linkRecordsResolved += row.externalRecordsResolved;
        linkRecordsRefused += row.externalRecordsRefused;
        linkBytes += row.externalBytes;
        linkResourcesRead += stats.resourcesRead;
        linkKeysAbsent += stats.missingIndexKey;
        linkKeysAmbiguous += stats.ambiguousIndexKey + stats.ambiguousRecord;
        linkHolderLacksType += stats.holderLacksAskedType;
        linkRefusalsFromCache += stats.refusalsFromCache;
        if (row.stage == "geometry" && stats.holderLacksAskedType > 0 &&
            stats.holderLacksAskedType == stats.askedTypeUnderAnotherKey && stats.ambiguousIndexKey == 0 &&
            stats.ambiguousRecord == 0 && stats.missingIndexKey == 0 && stats.unreadable == 0) {
            ++linkLevelsRecoverableByFileLink;
        }
        linkEmptyRecords += stats.emptyRecord;
        linkTypeUnderAnotherKey += stats.askedTypeUnderAnotherKey;
        linkTypeUniqueInHolder += stats.askedTypeUniqueInHolder;
        linkResourcesUnusable += stats.unreadable;
        linkCapRefusals += stats.capRefusals;
        if (row.stage != "geometry") ++linkLevelsAssembled;
        if (row.stage == "ground") ++linkLevelsGrounded;
    }

    void add(Row&& row) {
        ++stages[row.stage];
        // The kind split covers every stage, including the entries that were never candidates: a reader who
        // checks that the two partitions agree must not have to know which stages this tool bothers to walk.
        (row.wowNamed ? stageWow : stageOther)[row.stage] += 1;
        if (row.stage == "skipped-not-bin") {
            if (!row.probeOutcome.empty()) {
                ++notBinProbed;
                notBinOutcomes[row.probeOutcome] += 1;
                if (row.probeOutcome == "parsed") {
                    ++notBinParsed;
                    notBinDecodedBytes += row.probeDecodedBytes;
                    notBinRecords += row.probeRecords;
                    notBinGeometryRecords += row.probeGeometryRecords;
                    notBinGeometryNamed += row.probeGeometryNamed;
                    notBinGaoRecords += row.probeGaoRecords;
                    notBinParseFailures += row.probeParseFailures;
                    for (uint32_t i = 0; i < 7; ++i) notBinCauses[i] += row.probeCauses[i];
                    for (uint32_t i = 0; i < 7; ++i) notBinValues[i] += row.probeValues[i];
                    for (uint32_t i = 0; i < 7; ++i) notBinAlone[i] += row.probeAlone[i];
                    for (const auto& [mask, n] : row.probeSignatures) notBinSignatures[mask] += n;
                    for (uint32_t i = 0; i < 4; ++i) notBinColorsReason[i] += row.probeColorsReason[i];
                    for (uint32_t i = 0; i < 13; ++i) notBinColorSection[i] += row.probeColorSection[i];
                    for (uint32_t i = 0; i < kCensusSlots; ++i) notBinColorCensus[i] += row.probeColorCensus[i];
                    for (uint32_t i = 0; i < 213; ++i) notBinColorShape[i] += row.probeColorShape[i];
                    for (const auto& [type, count] : row.probeTypeTally) notBinTypeTally[type] += count;
                    for (const auto& [v, count] : row.probeGaoTally) notBinGaoTally[v] += count;
                }
            }
            rows.push_back(std::move(row));
            return;
        }
        totalStored += row.storedBytes;
        totalDecoded += row.decodedBytes;
        totalTriangles += row.triangles;
        totalGround += row.groundTriangles;
        totalOversized += row.oversizedBlocks;
        maxPayload = std::max<uint64_t>(maxPayload, row.storedBytes);
        maxTriangles = std::max<uint64_t>(maxTriangles, row.triangles);
        maxDecoded = std::max<uint64_t>(maxDecoded, row.decodedBytes);
        maxGround = std::max<uint64_t>(maxGround, row.groundTriangles);
        maxBlockBytes = std::max<uint64_t>(maxBlockBytes, row.largestBlockBytes);
        maxStoredBlockBytes = std::max<uint64_t>(maxStoredBlockBytes, row.largestStoredBlockBytes);
        for (uint32_t i = 0; i < 7; ++i) causeTotals[i] += row.geometryRejectCauses[i];
        causeParseFailures += row.geometryParseFailures;
        causeRejectedTotal += row.rejectedGeometry;
        for (uint32_t i = 0; i < 7; ++i) valueTotals[i] += row.geometryRejectValues[i];
        for (uint32_t i = 0; i < 7; ++i) aloneTotals[i] += row.geometryRejectAlone[i];
        for (const auto& [mask, n] : row.geometryRejectSignatures) signatureTotals[mask] += n;
        for (uint32_t i = 0; i < 4; ++i) colorsReasonTotals[i] += row.geometryColorsReason[i];
        for (uint32_t i = 0; i < 13; ++i) colorSectionTotals[i] += row.geometryColorSection[i];
        for (uint32_t i = 0; i < kCensusSlots; ++i) colorCensusTotals[i] += row.geometryColorCensus[i];
        for (uint32_t i = 0; i < 213; ++i) colorShapeTotals[i] += row.geometryColorShape[i];
        refusedHeaders.insert(refusedHeaders.end(), row.geometryRefusedHeaders.begin(),
                              row.geometryRefusedHeaders.end());
        colourNormalsRecords += row.colourNormalsRecords;
        colourNormalsPlainAsIs += row.colourNormalsPlainAsIs;
        for (size_t k = 0; k < 4; ++k) colourNormalsStrideAccepted[k] += row.colourNormalsStrideAccepted[k];
        for (size_t b = 0; b < 256; ++b) {
            colourAlphaHist4Total[b] += row.colourAlphaHist4[b];
            colourAlphaHist8Total[b] += row.colourAlphaHist8[b];
        }
        colourClassTotal.argb += row.colourClass.argb;
        colourClassTotal.floats += row.colourClass.floats;
        colourClassTotal.mixed += row.colourClass.mixed;
        for (size_t cls = 0; cls < 3; ++cls)
            for (const auto& [key, n] : row.colourHeaders.flagAndMetadata[cls])
                colourHeadersTotal.flagAndMetadata[cls][key] += n;
        colourCountEqualsVerticesTotal += row.colourCountEqualsVertices;
        for (const auto& [difference, n] : row.colourMinusVertices) colourMinusVerticesTotal[difference] += n;
        for (size_t k = 0; k < 3; ++k) colourPlacementAcceptedTotal[k] += row.colourPlacementAccepted[k];
        colourAnyPlacementAcceptedTotal += row.colourAnyPlacementAccepted;
        for (size_t k = 0; k < static_cast<size_t>(Ray1MapStage::Count); ++k) {
            ray1StageTotal[k] += row.ray1Stage[k];
            ray1StageColourTotal[k] += row.ray1StageColour[k];
        }
        ray1ExactWithColourFlagTotal += row.ray1ExactWithColourFlag;
        for (const auto& [n, c] : row.ray1TrailingLeftover) ray1TrailingLeftoverTotal[n] += c;
        for (const auto& [n, c] : row.ray1Tail) ray1TailTotal[n] += c;
        for (const auto& [n, c] : row.ray1TailPointSize) ray1TailPointSizeTotal[n] += c;
        for (const auto& [n, c] : row.ray1TailBufferType) ray1TailBufferTypeTotal[n] += c;
        ray1TailElementsMatchTotal += row.ray1TailElementsMatch;
        for (const auto& [n, c] : row.ray1TrailingSprites) ray1TrailingSpritesTotal[n] += c;
        skinnedRecordsTotal += row.skinnedRecords;
        skinnedUnskinnedTotal += row.skinnedUnskinned;
        skinnedPlainAcceptedTotal += row.skinnedPlainAccepted;
        skinnedColourCut4AcceptedTotal += row.skinnedColourCut4Accepted;
        for (const auto& [word, n] : row.codeWords) codeWordsTotal[word] += n;
        for (const auto& sample : row.colourSamples)
            if (colourSamplesTotal.size() < 8) colourSamplesTotal.push_back(sample);
        if (row.duplicateTypedKeys > 0) ++rowsWithDuplicateTypedKeys;
        if (row.duplicateGeometryTypedKeys > 0) ++rowsWithDuplicateGeometryKeys;
        if (row.duplicateGeometryTypedKeys > maxDuplicateTypedKeys) {
            maxDuplicateTypedKeys = static_cast<uint64_t>(row.duplicateGeometryTypedKeys);
        }
        if (row.stage == "geometry" && row.version13Objects > 0 && row.linkedObjects == 0 &&
            row.duplicateGeometryTypedKeys > 0) {
            ++refusedLevelRowsWithDuplicateGeometryKeys;
        }
        if (!row.refusalShape.empty()) {
            // `_wow`-named refusals are the port's remaining work; the others are resources that were never
            // levels. Averaging them together is how "the reader refuses most of the archive" gets said
            // about a corpus that is mostly not levels.
            ++refusalShapes[(row.wowNamed ? "level: " : "not a level: ") + row.refusalShape];
        }
        if (row.stage == "ground") {
            ++groundedLevels;
            for (const auto& [type, count] : row.recordTypes) groundedRecordTypes[type] += count;
            for (const auto& [version, count] : row.gaoVersions) groundedGaoVersions[version] += count;
            groundedGaoRecords += row.gaoRecordTotal;
            const auto& q = row.palette;
            paletteTotals.retained += q.retained;
            paletteTotals.populated += q.populated;
            paletteTotals.entries += q.entries;
            for (uint32_t i = 0; i < 4; ++i) {
                paletteTotals.zero[i] += q.zero[i];
                paletteTotals.ff[i] += q.ff[i];
                paletteTotals.sum[i] += q.sum[i];
                paletteTotals.onlyConstantAt[i] += q.onlyConstantAt[i];
            }
        }
        if (row.stage == "geometry" && row.wowNamed && !row.refusalShape.empty()) {
            ++refusedLevelsByShape[row.refusalShape];
            refusedGaoRecords[row.refusalShape] += row.gaoRecordTotal;
            refusedGaoRecordsVersion13[row.refusalShape] += row.gaoRecordVersion13;
            for (const auto& [type, count] : row.recordTypes) refusedRecordTypes[row.refusalShape][type] += count;
            for (const auto& [version, count] : row.gaoVersions)
                refusedGaoVersions[row.refusalShape][version] += count;
        }        if (row.stage == "geometry" && row.wowNamed) {
            ++refusedLevelRows;
            refusedLevelGeometryRecordsHere += row.geometryRecordsHere;
            refusedLevelGeometryRecordsNamed += row.geometryRecordsNamedHere;
            if (row.geometryRecordsHere > row.geometryRecordsNamedHere) ++levelsWithUnnamedGeometry;
        }
        maxBlockRatio = std::max<uint64_t>(maxBlockRatio, row.largestBlockRatio);
        maxBlocks = std::max<uint64_t>(maxBlocks, row.chunkCount);
        // 3 expanded vertices per triangle is what TmntPcSceneReader reserves for, so this counts the levels
        // the vertex cap would refuse *at their measured size* — the number that has to be zero for the cap
        // to be describable as covering the archive rather than as a guess.
        if (row.triangles * 3ull > static_cast<uint64_t>(TmntPcSceneReader::kMaxExpandedVertices)) {
            ++overVertexCap;
        }
        if (row.renderedObjects > static_cast<size_t>(TmntPcSceneReader::kMaxInstances)) ++overInstanceCap;
        if (row.stage == "read" || row.stage == "decode") {
            if (decodeFailures.size() < 400) decodeFailures.push_back(row);
        }
        if (row.storedBytes > kOldStoredCap) ++oldStoredCapBlocked;
        if (row.decodedBytes > kOldDecodedCap) ++oldDecodedCapBlocked;
        if (row.oversizedBlocks > 0) ++neededOversizedBlocks;
        if (row.stage == "read" || row.stage == "decode") ++neverDecoded;
        if (row.measuredAxis) {
            ++axisTally[row.axis == 0 ? "y_up" : "z_up_to_y_up"];
            if (row.ambiguous) ++ambiguousAxis;
            if (!row.usable) ++unusableAxis;
        }
        if (row.stage == "ground") {
            if (row.groundTruncated) ++groundTruncated;
            if (row.hasSpawn) ++withSpawn;
            if (row.groundTriangles == 0) ++floorless;
        }
        if (!row.error.empty()) {
            // Cut at the first digit: the clause before it names which bound fired, which is the only
            // grouping that answers "is the format the problem or are the numbers the problem".
            std::string kind = row.error;
            const size_t cut = kind.find_first_of("0123456789");
            if (cut != std::string::npos && cut > 8) kind.resize(cut);
            if (kind.size() > 88) kind.resize(88);
            ++errorKinds[row.stage + ": " + kind];
        }
        rows.push_back(std::move(row));
    }

    std::string toJson(size_t detailRows, size_t exampleRows) const {
        std::vector<Row> levels;
        levels.reserve(rows.size());
        for (const auto& row : rows) {
            if (row.stage == "ground") levels.push_back(row);
        }
        std::sort(levels.begin(), levels.end(), [](const Row& a, const Row& b) { return a.byTriangles(b); });

        std::vector<Row> blocked;
        blocked.reserve(rows.size());
        for (const auto& row : rows) {
            if (row.stage == "ground" || row.stage == "skipped-not-bin") continue;
            blocked.push_back(row);
        }
        std::sort(blocked.begin(), blocked.end(), [](const Row& a, const Row& b) { return a.byStored(b); });

        std::ostringstream o;
        o << "{\n";
        o << "  \"tool\": \"pc_big42_walk_host\",\n";
        o << "  \"source\": \"tools/tmnt_pc_big42_walk_host.cpp\",\n";
        o << "  \"source_sha256\": " << (sourceSha256.empty() ? "null" : quoted(sourceSha256)) << ",\n";
        o << "  \"source_bytes\": " << sourceBytes << ",\n";
        o << "  \"bounds\": {\n";
        o << "    \"reader_max_resource_bytes\": " << TmntBig42Reader::kMaxResourceBytes << ",\n";
        o << "    \"decoder_max_stored_bytes\": " << TmntPcResourceDecoder::kMaxStoredBytes << ",\n";
        o << "    \"decoder_chunk_bytes\": " << TmntPcResourceDecoder::kChunkBytes << ",\n";
        o << "    \"decoder_max_stored_bytes\": " << TmntPcResourceDecoder::kMaxStoredBytes << ",\n";
        o << "    \"decoder_default_max_decoded_bytes\": "
          << TmntPcResourceDecoder::kDefaultMaxDecodedBytes << ",\n";
        o << "    \"decoder_max_chunks\": " << TmntPcResourceDecoder::kMaxChunks << ",\n";
        // Deliberately recorded as absent: there is no absolute per-block bound in the decoder any more, and
        // emitting a number here would invite someone to re-invent one. `totals.largest_block_bytes` is the
        // measurement any future bound would have to be derived from.
        o << "    \"decoder_has_block_size_ceiling\": false,\n";
        o << "    \"decoder_max_chunks\": " << TmntPcResourceDecoder::kMaxChunks << ",\n";
        o << "    \"app_max_decoded_bytes\": " << kAppMaxDecodedBytes << ",\n";
        o << "    \"scene_max_expanded_vertices\": " << TmntPcSceneReader::kMaxExpandedVertices << ",\n";
        o << "    \"scene_max_instances\": " << TmntPcSceneReader::kMaxInstances << ",\n";
        o << "    \"cross_resource_max_resources_per_level\": "
          << TmntPcCrossResourceLinker::kMaxResourcesPerLevel << ",\n";
        o << "    \"cross_resource_max_decoded_bytes_per_level\": "
          << TmntPcCrossResourceLinker::kMaxDecodedBytesPerLevel << ",\n";
        o << "    \"ground_max_triangles\": " << kAppGroundMaxTriangles << ",\n";
        o << "    \"spawn_clearance\": " << numberOrNot(kAppSpawnClearance, 4) << "\n";
        o << "  },\n";
        // Bumped whenever the report's shape changes, so a checker can require the invariants of the version
        // it is reading without failing the artifact a previous run committed. Schema 2 added `stage_kinds`
        // covering every stage (1 left the skipped rows out) and `refusal_shapes`. Schema 3 marks the fix in
        // `TmntPcSceneReader` that stopped zeroing its diagnostics on refusal: in a schema-2 report every
        // count on a refused row, and therefore every `refusal_shapes` bucket, is an artifact of that reset
        // rather than a measurement, and must not be quoted as one.
        // Schema 4 counted the two shapes of cross-resource refusal separately, 5 added the recovery
        // candidate and the determinacy test that refuted it, and 6 added `geometry_naming` plus the
        // per-row record counts, which is the evidence the naming question still lacked.
        o << "  \"schema\": 17,\n";
        o << "  \"entries_listed\": " << entriesListed << ",\n";
        o << "  \"entries_with_valid_ranges\": " << entriesValid << ",\n";
        o << "  \"bin_entries\": " << binEntries << ",\n";
        o << "  \"wow_named_entries\": " << wowEntries << ",\n";
        o << "  \"stages\": {";
        bool first = true;
        for (const auto& [stage, count] : stages) {
            o << (first ? " " : ", ") << quoted(stage) << ": " << count;
            first = false;
        }
        o << (first ? "},\n" : "},\n");
        o << "  \"rejections\": {";
        first = true;
        for (const auto& [kind, count] : errorKinds) {
            o << (first ? " " : ", ") << quoted(kind) << ": " << count;
            first = false;
        }
        o << (first ? "},\n" : "},\n");
        o << "  \"totals\": {\n";
        o << "    \"stored_bytes\": " << totalStored << ",\n";
        o << "    \"decoded_bytes\": " << totalDecoded << ",\n";
        o << "    \"triangles\": " << totalTriangles << ",\n";
        o << "    \"ground_triangles\": " << totalGround << ",\n";
        o << "    \"oversized_blocks\": " << totalOversized << ",\n";
        o << "    \"largest_payload_bytes\": " << maxPayload << ",\n";
        o << "    \"largest_decoded_bytes\": " << maxDecoded << ",\n";
        o << "    \"largest_level_triangles\": " << maxTriangles << ",\n";
        o << "    \"largest_ground_triangles\": " << maxGround << ",\n";
        o << "    \"largest_block_bytes\": " << maxBlockBytes << ",\n";
        o << "    \"largest_stored_block_bytes\": " << maxStoredBlockBytes << ",\n";
        o << "    \"largest_block_ratio\": " << maxBlockRatio << ",\n";
        o << "    \"largest_block_count\": " << maxBlocks << ",\n";
        o << "    \"levels_over_vertex_cap\": " << overVertexCap << ",\n";
        o << "    \"levels_over_instance_cap\": " << overInstanceCap << "\n";
        o << "  },\n";
        o << "  \"cross_resource\": {\n";
        o << "    \"levels_attempted\": " << linkLevelsAttempted << ",\n";
        o << "    \"levels_assembled\": " << linkLevelsAssembled << ",\n";
        o << "    \"levels_grounded\": " << linkLevelsGrounded << ",\n";
        o << "    \"records_resolved\": " << linkRecordsResolved << ",\n";
        o << "    \"records_refused\": " << linkRecordsRefused << ",\n";
        o << "    \"external_decoded_bytes\": " << linkBytes << ",\n";
        o << "    \"external_resources_read\": " << linkResourcesRead << ",\n";
        o << "    \"keys_absent_from_archive\": " << linkKeysAbsent << ",\n";
        o << "    \"keys_ambiguous\": " << linkKeysAmbiguous << ",\n";
        o << "    \"refusals_from_cache\": " << linkRefusalsFromCache << ",\n";
        o << "    \"empty_records\": " << linkEmptyRecords << ",\n";
        o << "    \"levels_recoverable_by_file_link_rule\": " << linkLevelsRecoverableByFileLink << ",\n";
        o << "    \"unique_holder_without_that_record_type\": " << linkHolderLacksType << ",\n";
        o << "    \"that_type_held_under_another_key\": " << linkTypeUnderAnotherKey << ",\n";
        o << "    \"that_type_unique_in_its_holder\": " << linkTypeUniqueInHolder << ",\n";
        o << "    \"resources_unusable\": " << linkResourcesUnusable << ",\n";
        o << "    \"cap_refusals\": " << linkCapRefusals << ",\n";
        o << "    \"key_map_keys\": " << linkMapKeys << ",\n";
        o << "    \"key_map_ambiguous_keys\": " << linkMapAmbiguousKeys << ",\n";
        o << "    \"key_map_refused_resources\": " << linkMapRefusedResources << ",\n";
        o << "    \"levels\": {";
        {
            bool linkFirst = true;
            for (const Row& row : linkRows) {
                const std::string outcome = std::string(row.stage) + " (resolved " +
                    std::to_string(row.externalRecordsResolved) + ", refused " +
                    std::to_string(row.externalRecordsRefused) + ", bytes " +
                    std::to_string(row.externalBytes) + ", triangles " + std::to_string(row.triangles) + ")";
                o << (linkFirst ? " " : ", ") << quoted(row.name) << ": " << quoted(outcome);
                linkFirst = false;
            }
            o << (linkFirst ? "}\n" : "}\n");
        }
        o << "  },\n";
        {
            std::vector<std::pair<uint64_t, std::pair<int64_t, bool>>> order;
            for (const auto& [k, n] : gaoScanHistogram) order.push_back({n, k});
            std::sort(order.rbegin(), order.rend());
            o << "  \"gao_key_scan\": {\"objects\": " << gaoScanObjects
              << ", \"with_match\": " << gaoScanWithMatch
              << ", \"existing_link_names_geometry\": " << gaoScanExistingListed
              << ", \"top_offsets\": [";
            for (size_t i = 0; i < order.size() && i < 12; ++i)
                o << (i ? ", " : "") << "[" << order[i].second.first << ", " << (order[i].second.second ? 1 : 0)
                  << ", " << order[i].first << "]";
            o << "]},\n";
            o << "  \"gao_link_key_types\": {";
            bool firstKind = true;
            for (const auto& [kind, n] : gaoLinkKeyTypes) {
                o << (firstKind ? "" : ", ") << "\"" << kind << "\": " << n;
                firstKind = false;
            }
            o << "},\n";
        }
        o << "  \"cross_resource_by_file_key\": {\"levels_attempted\": " << fileKeyLevels
          << ", \"geometry_keys_named\": " << fileKeyNamed
          << ", \"named_keys_not_file_keys\": " << fileKeyNotFileKey
          << ", \"named_keys_ambiguous_file_keys\": " << fileKeyAmbiguous
          << ", \"named_keys_unique_file_keys\": " << fileKeyUnique
          << ", \"unique_file_holder_geometry\": {\"none\": " << fileKeyHolderNone
          << ", \"one\": " << fileKeyHolderOne << ", \"many\": " << fileKeyHolderMany
          << ", \"unreadable\": " << fileKeyHolderUnreadable << "}"
          << ", \"index_keys\": " << fileKeyIndexKeys
          << ", \"index_keys_duplicated\": " << fileKeyIndexKeysDuplicated << "},\n";
        o << "  \"key_multiplicity\": {\"rows_with_duplicate_typed_keys\": "
          << rowsWithDuplicateTypedKeys << ", \"rows_with_duplicate_geometry_keys\": "
          << rowsWithDuplicateGeometryKeys << ", \"refused_levels_with_duplicate_geometry_keys\": "
          << refusedLevelRowsWithDuplicateGeometryKeys << ", \"max_duplicate_geometry_keys_in_one_resource\": "
          << maxDuplicateTypedKeys << "},\n";
        {
            static const char* const causeNames[7] = {"header_too_short", "type_or_revision", "vertex_count",
                                                      "colors", "uv_count", "group_count", "metadata"};
            o << "  \"geometry_reject_causes\": { \"parse_failures\": " << causeParseFailures
              << ", \"rejected_geometry_records_total\": " << causeRejectedTotal << ", \"causes\": { ";
            for (uint32_t i = 0; i < 7; ++i)
                o << (i ? ", " : "") << '"' << causeNames[i] << "\": " << causeTotals[i];
            o << " } },\n";
            o << "  \"link_pass_reject_causes\": { \"parse_failures\": " << linkCauseParseFailures
              << ", \"causes\": { ";
            for (uint32_t i = 0; i < 7; ++i)
                o << (i ? ", " : "") << '"' << causeNames[i] << "\": " << linkCauseTotals[i];
            o << " } },\n";
            const auto values = [&](const char* label, const uint64_t* v) {
                o << "  \"" << label << "\": { \"group\": { \"sentinel\": " << v[0] << ", \"zero\": " << v[1]
                  << ", \"other\": " << v[2] << " }, \"metadata\": { \"one\": " << v[3] << ", \"other\": " << v[4]
                  << " }, \"colors\": { \"flag_one\": " << v[5] << ", \"other\": " << v[6] << " } },\n";
            };
            const auto alone = [&](const char* label, const uint64_t* v) {
                o << "  \"" << label << "\": { ";
                for (uint32_t i = 0; i < 7; ++i)
                    o << (i ? ", " : "") << '"' << causeNames[i] << "\": " << v[i];
                o << " },\n";
            };
            const auto signatures = [&](const char* label, const std::map<uint32_t, uint32_t>& m) {
                o << "  \"" << label << "\": {";
                bool firstSig = true;
                for (const auto& [mask, n] : m) {
                    o << (firstSig ? " \"" : ", \"") << mask << "\": " << n;
                    firstSig = false;
                }
                o << (firstSig ? "},\n" : " },\n");
            };
            o << "  \"cause_bit_map\": { \"1\": \"header_too_short\", \"2\": \"type_or_revision\", "
              << "\"4\": \"vertex_count\", \"8\": \"colors\", \"16\": \"uv_count\", \"32\": "
              << "\"group_count\", \"64\": \"metadata\", \"0\": \"not a header refusal\" },\n";
            const auto reasons = [&](const char* label, const uint64_t* v) {
                static const char* const reasonNames[4] = {"flag_with_no_count", "flag_one_colour_per_vertex",
                                                           "flag_other_count", "count_invalid_without_flag"};
                o << "  \"" << label << "\": { ";
                for (uint32_t i = 0; i < 4; ++i)
                    o << (i ? ", " : "") << '"' << reasonNames[i] << "\": " << v[i];
                o << " },\n";
            };
            // The colour-array probe's own block, per population, because a layout learned from level
            // geometry is not automatically a layout the other two populations agree with: the archive answers
            // that, and the `probed`/`accepted`/`ambiguous`/`refused` split is what keeps an enthusiastic
            // reader from reading a tie as a finding. `accepted_places` and `accepted_widths` are only the
            // unambiguous records; a record where two placements both fit is counted, not chosen.
            const auto colorSections = [&](const char* label, const uint64_t* v) {
                static const char* const placeNames[3] = {"before_positions", "before_groups", "tail"};
                static const char* const widthNames[2] = {"rgb_float3", "rgba_float4"};
                o << "  \"" << label << "\": { \"probed\": " << v[0] << ", \"accepted\": " << v[1]
                  << ", \"ambiguous\": " << v[2] << ", \"refused\": " << v[3]
                  << ", \"accepted_places\": { ";
                for (uint32_t i = 0; i < 3; ++i)
                    o << (i ? ", " : "") << '"' << placeNames[i] << "\": " << v[4 + i];
                o << " }, \"accepted_widths\": { ";
                for (uint32_t i = 0; i < 2; ++i)
                    o << (i ? ", " : "") << '"' << widthNames[i] << "\": " << v[7 + i];
                o << " }, \"would_parse\": " << v[9] << ", \"recovery_shortfalls\": " << v[10]
                  << ", \"would_parse_triangles\": " << v[11]
                  << ", \"would_parse_source_vertices\": " << v[12] << " },\n";
            };
            // The census behind the blocks above, counted rather than decided. `verdicts` is per probe
            // candidate (six per refused record, so the total is six times `probed`), and `tail_widths` is
            // one bucket per record: the bytes left after its face table, per declared vertex. Those buckets
            // partition the records, so they sum to `probed` exactly; a width that no record shows is absent.
            const auto colorCensus = [&](const char* label, const uint64_t* v) {
                static const char* const verdictNames[8] = {
                    "accepted", "not_probeable", "body_out_of_bounds", "group_table_invalid",
                    "trailing_bytes", "coordinates_not_finite", "colors_out_of_range",
                    "face_indices_out_of_range"};
                o << "  \"" << label << "\": { \"verdicts\": { ";
                for (uint32_t i = 0; i < 8; ++i)
                    o << (i ? ", " : "") << '"' << verdictNames[i] << "\": " << v[i];
                o << " }, \"tail_widths\": { ";
                bool first = true;
                for (uint32_t i = 0; i < 33; ++i) {
                    if (!v[8 + i]) continue;
                    const std::string key = i == 31   ? "not_whole_or_over_30"
                                            : i == 32 ? "not_reached"
                                                      : std::to_string(i);
                    o << (first ? "" : ", ") << '"' << key << "\": " << v[8 + i];
                    first = false;
                }
                o << " }, \"stages\": { ";
                static const char* const rowNames[7] = {
                    "before_positions_12", "before_positions_16", "before_groups_12", "before_groups_16",
                    "tail_12", "tail_16", "no_colour_array"};
                static const char* const stageNames[12] = {
                    "flag", "colour_before_positions", "positions", "normals", "uvs", "colour_before_groups",
                    "group_table", "group_values", "faces", "components", "indices", "accepted"};
                for (uint32_t r = 0; r < 7; ++r) {
                    o << (r ? ", " : "") << '"' << rowNames[r] << "\": { ";
                    bool firstStage = true;
                    for (uint32_t i = 0; i < 12; ++i) {
                        const uint64_t n = v[41 + r * 12 + i];
                        if (!n) continue;
                        o << (firstStage ? "" : ", ") << '"' << stageNames[i] << "\": " << n;
                        firstStage = false;
                    }
                    o << " }";
                }
                o << " } },\n";
            };
            colorCensus("color_census", colorCensusTotals);
            colorCensus("link_pass_color_census", linkColorCensus);
            colorCensus("not_bin_color_census", notBinColorCensus);
            // The refusal shape: for each candidate width, how many colour-refused records have a whole number of
            // 16-byte faces left once that width is taken off every vertex. A width that is really there fits every
            // record that carries it; the others fit about one record in sixteen. Nothing here reads a group table.
            const auto shapeBlock = [&](const char* label, const uint64_t* v) {
                static const char* const widthNames[7] = {"0", "4", "8", "12", "16", "20", "24"};
                o << "  \"" << label << "\": { \"records\": " << v[0] << ", \"fits_by_width\": { ";
                for (uint32_t i = 0; i < 7; ++i) o << (i ? ", " : "") << '"' << widthNames[i] << "\": " << v[1 + i];
                o << " }, \"uv_buckets\": { \"none\": " << v[8] << ", \"per_vertex\": " << v[9]
                  << ", \"other\": " << v[10] << " }, \"vertex_log2\": { ";
                for (uint32_t i = 0; i < 17; ++i) o << (i ? ", " : "") << '"' << i << "\": " << v[11 + i];
                o << " }, \"group_buckets\": { \"0\": " << v[28] << ", \"1\": " << v[29]
                  << ", \"2\": " << v[30] << ", \"3_4\": " << v[31] << ", \"5_16\": " << v[32]
                  << ", \"17_256\": " << v[33] << ", \"more\": " << v[34] << " }, \"normal_flag\": { \"0\": "
                  << v[35] << ", \"1\": " << v[36] << ", \"other\": " << v[37] << " } },\n";
            };
            shapeBlock("color_refusal_shape", colorShapeTotals);
            shapeBlock("not_bin_color_refusal_shape", notBinColorShape);
            // The sweep over group and UV entry sizes, for the geometry population: how many records fit each width once
            // the group table and the UV array are taken at each entry size. The pair that fits nearly every record of
            // a width is the layout; a pair that fits about one record in sixteen is not.
            {
                static const uint32_t sweepBytes[5] = {0, 4, 8, 12, 16};
                static const char* const widthNames[7] = {"0", "4", "8", "12", "16", "20", "24"};
                o << "  \"color_refusal_sweep\": {\n";
                for (uint32_t g = 0; g < 5; ++g) {
                    o << "    \"group_bytes_" << sweepBytes[g] << "\": {";
                    for (uint32_t u = 0; u < 5; ++u) {
                        o << (u ? ", " : " ") << "\"uv_bytes_" << sweepBytes[u] << "\": {";
                        for (uint32_t i = 0; i < 7; ++i) {
                            o << (i ? ", " : " ") << "\"" << widthNames[i] << "\": "
                              << colorShapeTotals[38 + (g * 5 + u) * 7 + i];
                        }
                        o << " }";
                    }
                    o << " }" << (g + 1 < 5 ? "," : "") << "\n";
                }
                o << "  },\n";
                o << "  \"colour_at_normals\": { \"geometry_records_with_colour_count\": " << colourNormalsRecords
                  << ", \"accepted_plain_as_is\": " << colourNormalsPlainAsIs
                  << ", \"accepted_after_cutting_4_bytes_per_colour\": " << colourNormalsStrideAccepted[0]
                  << ", \"accepted_by_bytes_per_colour\": { \"4\": " << colourNormalsStrideAccepted[0]
                  << ", \"8\": " << colourNormalsStrideAccepted[1] << ", \"12\": " << colourNormalsStrideAccepted[2]
                  << ", \"16\": " << colourNormalsStrideAccepted[3] << " } },\n";
                auto topJson = [](const std::array<uint64_t, 256>& h) {
                    std::vector<std::pair<uint64_t, size_t>> order;
                    uint64_t total = 0;
                    for (size_t b = 0; b < 256; ++b) {
                        total += h[b];
                        if (h[b]) order.emplace_back(h[b], b);
                    }
                    std::sort(order.rbegin(), order.rend());
                    std::ostringstream t;
                    t << "{ \"colours\": " << total << ", \"values\": [";
                    for (size_t i = 0; i < order.size() && i < 6; ++i)
                        t << (i ? ", " : "") << "[\"" << std::hex << order[i].second << std::dec << "\", " << order[i].first << "]";
                    t << "] }";
                    return t.str();
                };
                o << "  \"colour_block_classes\": { \"argb\": " << colourClassTotal.argb
                  << ", \"float\": " << colourClassTotal.floats << ", \"mixed\": " << colourClassTotal.mixed
                  << ", \"colour_count_equals_vertex_count\": " << colourCountEqualsVerticesTotal << ", \"samples_hex\": [";
                for (size_t i = 0; i < colourSamplesTotal.size(); ++i)
                    o << (i ? ", " : "") << '"' << colourSamplesTotal[i] << '"';
                o << "], \"header_flag_and_metadata_by_class\": {";
                {
                    const char* const classNames[3] = {"argb", "float", "mixed"};
                    for (size_t cls = 0; cls < 3; ++cls) {
                        o << (cls ? ", " : " ") << '"' << classNames[cls] << "\": [";
                        bool first = true;
                        for (const auto& [key, n] : colourHeadersTotal.flagAndMetadata[cls]) {
                            o << (first ? "" : ", ") << "[" << key.first << ", " << key.second << ", " << n << "]";
                            first = false;
                        }
                        o << "]";
                    }
                }
                o << " } },\n";
                {
                    std::vector<std::pair<uint64_t, int64_t>> order;
                    for (const auto& [difference, n] : colourMinusVerticesTotal) order.emplace_back(n, difference);
                    std::sort(order.rbegin(), order.rend());
                    o << "  \"colour_minus_vertices\": { \"records\": [";
                    for (size_t i = 0; i < order.size() && i < 8; ++i)
                        o << (i ? ", " : "") << "[" << order[i].second << ", " << order[i].first << "]";
                    o << "] },\n";
                }
                {
                    std::vector<std::pair<uint64_t, uint32_t>> order;
                    for (const auto& [word, n] : codeWordsTotal) order.emplace_back(n, word);
                    std::sort(order.rbegin(), order.rend());
                    o << "  \"skinned\": { \"records\": " << skinnedRecordsTotal
                      << ", \"unskinned\": " << skinnedUnskinnedTotal
                      << ", \"plain_accepted_after_unskinning\": " << skinnedPlainAcceptedTotal
                      << ", \"colour_cut_4_accepted_after_unskinning\": " << skinnedColourCut4AcceptedTotal << " },\n";
                    o << "  \"colour_record_code_words\": [";
                    for (size_t i = 0; i < order.size() && i < 6; ++i)
                        o << (i ? ", " : "") << "[\"" << std::hex << order[i].second << std::dec << "\", " << order[i].first << "]";
                    o << "],\n";
                }
                {
                    const auto stageJson = [](const uint64_t* counts) {
                        std::ostringstream t;
                        t << "{";
                        for (size_t k = 0; k < static_cast<size_t>(Ray1MapStage::Count); ++k)
                            t << (k ? ", " : " ") << "\"" << kRay1MapStageNames[k] << "\": " << counts[k];
                        t << " }";
                        return t.str();
                    };
                    const auto topPairs = [](const auto& m) {
                        std::vector<std::pair<uint64_t, uint64_t>> order;
                        for (const auto& [k, n] : m) order.emplace_back(n, uint64_t(k));
                        std::sort(order.rbegin(), order.rend());
                        std::ostringstream t;
                        t << "[";
                        for (size_t i = 0; i < order.size() && i < 8; ++i)
                            t << (i ? ", " : "") << "[" << order[i].second << ", " << order[i].first << "]";
                        t << "]";
                        return t.str();
                    };
                    {
                        o << "  \"ray1map_tail\": { \"variants\": {";
                        bool firstVariant = true;
                        for (const auto& [k, n] : ray1TailTotal) {
                            o << (firstVariant ? "" : ", ") << "\"" << k << "\": " << n;
                            firstVariant = false;
                        }
                        o << "}, \"fit_elements_match\": " << ray1TailElementsMatchTotal
                          << ", \"fit_point_size\": " << topPairs(ray1TailPointSizeTotal)
                          << ", \"fit_buffer_type\": " << topPairs(ray1TailBufferTypeTotal) << " },\n";
                    }
                    o << "  \"ray1map_trailing\": { \"leftover_bytes\": " << topPairs(ray1TrailingLeftoverTotal)
                      << ", \"sprites_count\": " << topPairs(ray1TrailingSpritesTotal) << " },\n";
                    o << "  \"ray1map_layout\": { \"all_geometry_records\": " << stageJson(ray1StageTotal)
                      << ", \"colour_records\": " << stageJson(ray1StageColourTotal)
                      << ", \"exact_with_colour_flag\": " << ray1ExactWithColourFlagTotal << " },\n";
                }
                o << "  \"colour_placements\": { \"before_positions\": " << colourPlacementAcceptedTotal[0]
                  << ", \"between_normals_and_uvs\": " << colourPlacementAcceptedTotal[1]
                  << ", \"before_groups\": " << colourPlacementAcceptedTotal[2]
                  << ", \"any\": " << colourAnyPlacementAcceptedTotal << " },\n"
                  << "  \"colour_alpha_top\": { \"stride_4\": " << topJson(colourAlphaHist4Total)
                  << ", \"stride_8_control\": " << topJson(colourAlphaHist8Total) << " },\n";
                o << "  \"color_refusal_headers\": [";
                for (size_t r = 0; r < refusedHeaders.size(); ++r) {
                    o << (r ? "," : "") << "\n    [";
                    for (size_t j = 0; j < 12; ++j) o << (j ? ", " : "") << refusedHeaders[r][j];
                    o << "]";
                }
                o << "\n  ],\n";
            }
            colorSections("color_sections", colorSectionTotals);
            colorSections("link_pass_color_sections", linkColorSection);
            colorSections("not_bin_color_sections", notBinColorSection);
            reasons("colors_reject_reasons", colorsReasonTotals);
            reasons("link_pass_colors_reasons", linkColorsReason);
            reasons("not_bin_colors_reasons", notBinColorsReason);
            alone("geometry_reject_alone", aloneTotals);
            signatures("geometry_reject_signatures", signatureTotals);
            values("geometry_reject_values", valueTotals);
            alone("link_pass_reject_alone", linkAloneTotals);
            signatures("link_pass_reject_signatures", linkSignatureTotals);
            values("link_pass_reject_values", linkValueTotals);
            const auto hist = [](const std::map<uint32_t, uint32_t>& tally) {
                std::ostringstream h;
                bool firstTally = true;
                for (const auto& [key, count] : tally) {
                    h << (firstTally ? " \"" : ", \"") << key << "\": " << count;
                    firstTally = false;
                }
                // the braces belong here, not at the call site: an empty tally has to print `{}`, and a
                // non-empty one has to print the same shape with members inside it.
                return firstTally ? "{}" : "{ " + h.str() + " }";
            };
            o << "  \"not_bin_census\": { \"probed\": " << notBinProbed << ", \"parsed\": " << notBinParsed
              << ", \"records\": " << notBinRecords << ", \"geometry_records\": " << notBinGeometryRecords
              << ", \"geometry_records_named\": " << notBinGeometryNamed << ", \"gao_records\": "
              << notBinGaoRecords << ", \"decoded_bytes\": " << notBinDecodedBytes << ", \"outcomes\": { ";
            bool firstOutcome = true;
            for (const auto& [outcome, count] : notBinOutcomes) {
                o << (firstOutcome ? " \"" : ", \"") << jsonEscape(outcome) << "\": " << count;
                firstOutcome = false;
            }
            o << (firstOutcome ? "}, " : "}, ") << "\"gao_versions\": " << hist(notBinGaoTally)
              << ", \"record_types\": " << hist(notBinTypeTally) << " },\n";
            o << "  \"not_bin_reject_causes\": { \"parse_failures\": " << notBinParseFailures
              << ", \"causes\": { ";
            for (uint32_t i = 0; i < 7; ++i)
                o << (i ? ", " : "") << '"' << causeNames[i] << "\": " << notBinCauses[i];
            o << " } },\n";
            alone("not_bin_reject_alone", notBinAlone);
            signatures("not_bin_reject_signatures", notBinSignatures);
            values("not_bin_reject_values", notBinValues);
        }
        o << "  \"grounded_record_types\": { \"record_types_are_top_eight_samples\": true, "
                   "\"levels\": " << groundedLevels << ", \"gao_records\": " << groundedGaoRecords
          << ", \"record_types\": { ";
        {
            bool first = true;
            for (const auto& [type, count] : groundedRecordTypes) {
                o << (first ? "" : ", ") << '"' << type << "\": " << count;
                first = false;
            }
            o << (first ? "" : " ") << "}, \"gao_versions\": { ";
            first = true;
            for (const auto& [version, count] : groundedGaoVersions) {
                o << (first ? "" : ", ") << '"' << version << "\": " << count;
                first = false;
            }
            o << (first ? "" : " ") << "} },\n";
        }
        o << "  \"palette_channels\": { \"candidates_retained\": " << paletteTotals.retained
          << ", \"candidates_fully_populated\": " << paletteTotals.populated
          << ", \"entries\": " << paletteTotals.entries << ", \"zero\": [";
        for (uint32_t i = 0; i < 4; ++i) o << (i ? ", " : "") << paletteTotals.zero[i];
        o << "], \"ff\": [";
        for (uint32_t i = 0; i < 4; ++i) o << (i ? ", " : "") << paletteTotals.ff[i];
        o << "], \"only_constant_channel_at\": [";
        for (uint32_t i = 0; i < 4; ++i) o << (i ? ", " : "") << paletteTotals.onlyConstantAt[i];
        o << "], \"mean\": [";
        for (uint32_t i = 0; i < 4; ++i) {
            const double mean = paletteTotals.entries
                                    ? double(paletteTotals.sum[i]) / double(paletteTotals.entries)
                                    : std::nan("");
            o << (i ? ", " : "") << numberOrNot(mean, 3);
        }
        o << "] },\n";
        // One shape per line, built through a local stream so every brace is closed where it is opened. The
        // writer's own JSON reader validates the result in --self-test, which is what makes this style safe.
        {
            const auto u64 = [](const std::map<std::string, uint64_t>& m, const std::string& k) {
                const auto it = m.find(k);
                return it == m.end() ? uint64_t{0} : it->second;
            };
            const auto inner = [](const std::map<uint32_t, uint64_t>& tally) {
                std::ostringstream t;
                bool first = true;
                for (const auto& [key, count] : tally) {
                    t << (first ? "{ " : ", ") << '"' << key << "\": " << count;
                    first = false;
                }
                t << (first ? "{}" : " }");
                return t.str();
            };
            std::ostringstream shapes;
            bool firstShape = true;
            // Iterated over the level counts, not the histograms: a bucket whose members hold no records at
            // all is the finding, and a shape that is simply missing from the output could be read either way.
            const std::map<uint32_t, uint64_t> noTally;
            for (const auto& [shape, levelCount] : refusedLevelsByShape) {
                const auto rt = refusedRecordTypes.find(shape);
                const auto& tally = rt == refusedRecordTypes.end() ? noTally : rt->second;
                std::ostringstream one;
                const auto gv = refusedGaoVersions.find(shape);
                one << "{ \"levels\": " << levelCount
                    << ", \"gao_records\": " << u64(refusedGaoRecords, shape)
                    << ", \"gao_records_version13\": " << u64(refusedGaoRecordsVersion13, shape)
                    << ", \"record_types\": " << inner(tally)
                    << ", \"gao_versions\": "
                    << (gv == refusedGaoVersions.end() ? "{}" : inner(gv->second)) << " }";
                shapes << (firstShape ? "\n      " : ",\n      ") << quoted(shape) << ": " << one.str();
                firstShape = false;
            }
            // The per-row histograms are the eight commonest types of that resource, not a census: a shape's
            // `record_types` sums what those samples carried, and saying so is what keeps a truncated
            // histogram from being read as "these resources contain only these records".
            o << "  \"refused_record_types\": { \"record_types_are_top_eight_samples\": true, \"shapes\": "
              << (firstShape ? "{}" : "{" + shapes.str() + "\n    }") << " },\n";
        }
        o << "  \"geometry_naming\": {\"levels_refused\": " << refusedLevelRows
          << ", \"levels_with_unnamed_geometry_records\": " << levelsWithUnnamedGeometry
          << ", \"refused_levels_geometry_records_here\": " << refusedLevelGeometryRecordsHere
          << ", \"refused_levels_geometry_records_named\": " << refusedLevelGeometryRecordsNamed << "},\n";
        o << "  \"refusal_shapes\": {";
        first = true;
        for (const auto& [shape, count] : refusalShapes) {
            o << (first ? " " : ", ") << quoted(shape) << ": " << count;
            first = false;
        }
        o << (first ? "},\n" : "},\n");
        o << "  \"stage_kinds\": {";
        first = true;
        for (const auto& [stage, count] : stages) {
            o << (first ? " " : ", ") << quoted(stage) << ": {\"wow\": "
              << countMapValue(stageWow, stage) << ", \"other\": "
              << countMapValue(stageOther, stage) << "}";
            first = false;
        }
        o << (first ? "},\n" : "},\n");
        o << "  \"previous_bounds_would_have_rejected\": {\n";
        o << "    \"stored_over_16_mib\": " << oldStoredCapBlocked << ",\n";
        o << "    \"decoded_over_32_mib\": " << oldDecodedCapBlocked << ",\n";
        o << "    \"needed_blocks_above_128_kib\": " << neededOversizedBlocks << ",\n";
        o << "    \"rows_rejected_before_a_decode\": " << neverDecoded
          << ", \"decoded_side_is_a_floor\": " << (neverDecoded ? "true" : "false") << "\n";
        o << "  },\n";
        o << "  \"axis_choices\": {";
        first = true;
        for (const auto& [name, count] : axisTally) {
            o << (first ? " " : ", ") << quoted(name) << ": " << count;
            first = false;
        }
        o << (first ? "},\n" : "},\n");
        o << "  \"axis\": {\"ambiguous_levels\": " << ambiguousAxis << ", \"unmeasurable_levels\": " << unusableAxis
          << "},\n";
        o << "  \"ground\": {\"budget_truncated_levels\": " << groundTruncated << ", \"levels_with_spawn\": "
          << withSpawn << ", \"levels_with_no_floor\": " << floorless << "},\n";
        o << "  \"decode_failures\": [";
        for (size_t i = 0; i < decodeFailures.size(); ++i) {
            o << (i == 0 ? "\n    " : ",\n    ") << rowJson(decodeFailures[i]);
        }
        o << (decodeFailures.empty() ? "],\n" : "\n  ],\n");
        o << "  \"levels\": [";
        size_t emitted = 0;
        for (const auto& row : levels) {
            if (emitted++ >= detailRows) break;
            o << (emitted == 1 ? "\n    " : ",\n    ") << rowJson(row);
        }
        o << (emitted ? "\n  ],\n" : "],\n");
        o << "  \"levels_total\": " << levels.size() << ",\n";
        o << "  \"blocked_examples\": [";
        emitted = 0;
        for (const auto& row : blocked) {
            if (emitted++ >= exampleRows) break;
            o << (emitted == 1 ? "\n    " : ",\n    ") << rowJson(row);
        }
        o << (emitted ? "\n  ]\n" : "]\n");
        o << "}\n";
        return o.str();
    }

    // The manifest the app can ship: every level this archive's reader assembles, with the entry index it
    // loads by, plus every `_wow` level it refuses and the shape of that refusal. Two consumers, one writer,
    // so the picker cannot advertise a level the walk did not ground and the docs cannot quote a bucket the
    // manifest did not count. Written in archive order and with no sampling: a list someone has to cap is a
    // list someone has to trust.
    /* Every entry in the order the archive lists them, with the two name-derived flags the walk keys its
     * stages off. The device diagnostics quote a resource by its index in this list, and nothing committed
     * before now mapped that index to a name, so "entry 13" was a claim nobody could check. It maps the
     * walk's own row indices; the app's picker numbers the list it built for itself, which is not this. */
    std::string toEntriesJson() const {
        std::ostringstream o;
        o << "{\n  \"schema\": 1,\n  \"entries\": [\n";
        for (size_t i = 0; i < rows.size(); ++i) {
            const Row& row = rows[i];
            o << "    {\"index\": " << row.index << ", \"name\": \"" << jsonEscape(row.name)
              << "\", \"wow\": " << (row.wowNamed ? "true" : "false")
              << ", \"bin\": " << (row.binNamed ? "true" : "false") << ", \"stage\": \""
              << jsonEscape(row.stage) << "\"}";
            o << (i + 1 < rows.size() ? "," : "") << "\n";
        }
        o << "  ]\n}\n";
        return o.str();
    }

    std::string toLevelsJson() const {
        std::ostringstream o;
        o << "{\n";
        o << "  \"tool\": \"pc_big42_levels\",\n";
        o << "  \"source\": \"tools/tmnt_pc_big42_walk_host.cpp\",\n";
        o << "  \"schema\": 1,\n";
        o << "  \"source_sha256\": " << (sourceSha256.empty() ? "null" : quoted(sourceSha256)) << ",\n";
        o << "  \"archive_bytes\": " << sourceBytes << ",\n";
        size_t groundedWow = 0, refusedWow = 0;
        for (const Row& row : rows) {
            if (!row.wowNamed) continue;
            if (row.stage == "ground") ++groundedWow; else ++refusedWow;
        }
        o << "  \"levels_grounded\": " << groundedWow << ",\n";
        o << "  \"levels_refused\": " << refusedWow << ",\n";
        o << "  \"levels\": [";
        size_t emitted = 0;
        for (const Row& row : rows) {
            if (!row.wowNamed || row.stage != "ground") continue;
            o << (emitted++ == 0 ? "\n    {" : ",\n    {")
              << "\"index\": " << row.index
              << ", \"name\": " << quoted(row.name)
              << ", \"triangles\": " << row.triangles
              << ", \"ground_triangles\": " << row.groundTriangles
              << ", \"linked_objects\": " << row.linkedObjects
      << ", \"rendered_objects\": " << row.renderedObjects
              << ", \"floor_cells\": " << row.floorCells
              << ", \"has_spawn\": " << (row.hasSpawn ? "true" : "false")
              << ", \"axis\": " << (row.axis < 0 ? "null" : (row.axis == 0 ? "\"y_up\"" : "\"z_up_to_y_up\""))
              << ", \"axis_usable\": " << (row.usable ? "true" : "false")
              << ", \"stored_bytes\": " << row.storedBytes
              << ", \"decoded_bytes\": " << row.decodedBytes
              << ", \"opaque_tail_bytes\": " << row.opaqueTailBytes
              << "}";
        }
        o << (emitted ? "\n  ],\n" : "],\n");
        o << "  \"refused\": [";
        emitted = 0;
        for (const Row& row : rows) {
            if (!row.wowNamed || row.stage == "ground" || row.stage == "skipped-not-bin") continue;
            o << (emitted++ == 0 ? "\n    {" : ",\n    {")
              << "\"index\": " << row.index
              << ", \"name\": " << quoted(row.name)
              << ", \"stage\": " << quoted(row.stage)
              << ", \"shape\": " << (row.refusalShape.empty() ? "null" : quoted(row.refusalShape))
              << ", \"file_entries\": " << row.fileEntries
              << ", \"version13_objects\": " << row.version13Objects
              << ", \"gao_records\": " << row.gaoRecordTotal
              << ", \"gao_records_version13\": " << row.gaoRecordVersion13
              << ", \"record_total\": " << row.recordTypeTotal
              << ", \"record_types\": " << histogramJson(row.recordTypes)
              << ", \"gao_versions\": " << histogramJson(row.gaoVersions)
              << ", \"geometry_records_here\": " << row.geometryRecordsHere
              << ", \"geometry_records_named_here\": " << row.geometryRecordsNamedHere
              << ", \"gao_without_geometry_link\": " << row.gaoWithoutGeometryLink
              << ", \"gao_link_bytes_unreadable\": " << row.gaoLinkBytesUnreadable
              << ", \"geometry_key_missing_here\": " << row.geometryKeyMissingHere
              // The two counts that say how far a refused level got *after* a link resolved: a level with
              // named records and no linked object lost them at placement, and one with linked objects and no
              // triangle lost them in the geometry subset. Without them the next bucket split has to wait for
              // another run.
              << ", \"linked_objects\": " << row.linkedObjects
      << ", \"rendered_objects\": " << row.renderedObjects
              << ", \"rejected_geometry_records\": " << row.rejectedGeometry
              << ", \"geometry_parse_failures\": " << row.geometryParseFailures
              << ", \"geometry_reject_causes\": [" << row.geometryRejectCauses[0] << ", " << row.geometryRejectCauses[1]
              << ", " << row.geometryRejectCauses[2] << ", " << row.geometryRejectCauses[3] << ", "
              << row.geometryRejectCauses[4] << ", " << row.geometryRejectCauses[5] << ", "
              << row.geometryRejectCauses[6] << "]"
              << ", \"geometry_reject_values\": [" << row.geometryRejectValues[0] << ", " << row.geometryRejectValues[1] << ", " << row.geometryRejectValues[2] << ", " << row.geometryRejectValues[3] << ", " << row.geometryRejectValues[4] << ", " << row.geometryRejectValues[5] << ", " << row.geometryRejectValues[6] << "]"
              << ", \"stored_bytes\": " << row.storedBytes
              << "}";
        }
        o << (emitted ? "\n  ]\n" : "]\n");
        o << "}\n";
        return o.str();
    }
};

// Records the geometry keys a level asks for, and forwards each ask to the linker unchanged.
class LinkKeyRecorder final : public TmntPcExternalRecordSource {
public:
    explicit LinkKeyRecorder(TmntPcExternalRecordSource& inner) : inner_(inner) {}
    bool findRecord(uint32_t key, uint32_t type, std::vector<uint8_t>& payload, std::string& error) override {
        if (type == TmntPcGeometryReader::kPayloadType) asked.push_back(key);
        return inner_.findRecord(key, type, payload, error);
    }
    std::vector<uint32_t> asked;

private:
    TmntPcExternalRecordSource& inner_;
};

// The archive's FILE keys (the key each resource is listed under in the BIG directory) against the geometry
// keys the refused levels name. The record-key pass above only ever asked whether a key sits INSIDE some
// resource; the Jade loader that Ray1Map uses resolves a reference by the file key instead. This census asks
// that question directly, and it reports the answer as counts so the next decision reads a number: how many
// named keys are file keys at all, how many of those name exactly one file, and whether that file carries
// any geometry record. It changes no other counter.
void runFileKeyCensus(TmntBig42Reader& reader, const TmntBig42Index& index, Report& report) {
    std::map<uint32_t, std::vector<size_t>> holders;
    for (size_t i = 0; i < index.entries.size(); ++i) {
        if (index.entries[i].key != 0) holders[index.entries[i].key].push_back(i);
    }
    report.fileKeyIndexKeys = holders.size();
    for (const auto& [key, listed] : holders) {
        if (listed.size() > 1) ++report.fileKeyIndexKeysDuplicated;
    }

    TmntBig42ResourceFetcher fetcher(reader, index, nullptr);
    TmntPcCrossResourceLinker linker(fetcher);
    for (const Row& row : report.rows) {
        if (row.stage != "geometry" || !row.wowNamed) continue;
        if (row.refusalShape != kGeometryKeyAbsentHere) continue;
        const TmntBig42Entry* entry = nullptr;
        for (const auto& candidate : index.entries) {
            if (candidate.index == row.index) {
                entry = &candidate;
                break;
            }
        }
        if (entry == nullptr) continue;
        LinkKeyRecorder recorder(linker);
        linker.beginLevel();
        measureOne(reader, *entry, &recorder);
        ++report.fileKeyLevels;
        for (const uint32_t key : recorder.asked) {
            ++report.fileKeyNamed;
            const auto found = holders.find(key);
            if (found == holders.end()) {
                ++report.fileKeyNotFileKey;
                continue;
            }
            if (found->second.size() > 1) {
                ++report.fileKeyAmbiguous;
                continue;
            }
            ++report.fileKeyUnique;
            const TmntBig42Entry& holder = index.entries[found->second.front()];
            std::vector<uint8_t> stored;
            std::vector<uint8_t> decoded;
            std::vector<uint8_t> opaqueTail;
            std::vector<TmntPcFileEntry> records;
            TmntPcDecodeStats decodeStats;
            std::string stageError;
            if (!holder.dataRangeValid || !reader.readPayload(holder, stored, stageError) ||
                !TmntPcResourceDecoder().decode(stored.data(), stored.size(), decoded, opaqueTail, decodeStats,
                                                stageError) ||
                !TmntPcFileEntryReader().read(decoded.data(), decoded.size(), records, stageError)) {
                ++report.fileKeyHolderUnreadable;
                continue;
            }
            size_t geometry = 0;
            for (const auto& record : records) {
                if (record.type == TmntPcGeometryReader::kPayloadType) ++geometry;
            }
            if (geometry == 0) ++report.fileKeyHolderNone;
            else if (geometry == 1) ++report.fileKeyHolderOne;
            else ++report.fileKeyHolderMany;
        }
    }
}

// The second pass, over the levels the assembler refused for want of a geometry record. It reads the archive
// the way the app would: one scan for the record keys, then one linker per level, so what this counts is the
// production resolver's answer rather than the tool's guess about it.
/* Where a GAO's geometry link sits, measured instead of assumed. The scene reader reads the link at the name's length
 * plus 122 (plus 24 when the extended flag is set); that offset was worked out by hand. Geometry is not stored as a
 * file of its own: a resource holds a stream of records, and each record carries its own key. So the link is tested
 * against the keys of geometry records, counted over the whole archive, and a position counts only when its value
 * names exactly one geometry record. The positions are tallied relative to the name's length and split by the
 * extended flag. A real link lands on one offset across many objects; a wrong guess scatters. */
void gaoKeyScan(TmntBig42Reader& reader, const TmntBig42Index& index, Report& report) {
    constexpr uint32_t kGaoTag = 0x6f61672eu;  // ".gao" in little-endian bytes
    auto decodeRecords = [&](const TmntBig42Entry& entry, std::vector<uint8_t>& decoded,
                             std::vector<TmntPcFileEntry>& records) {
        std::vector<uint8_t> stored;
        std::vector<uint8_t> opaqueTail;
        TmntPcDecodeStats decodeStats;
        std::string error;
        return entry.dataRangeValid && reader.readPayload(entry, stored, error) &&
               TmntPcResourceDecoder().decode(stored.data(), stored.size(), decoded, opaqueTail, decodeStats, error) &&
               TmntPcFileEntryReader().read(decoded.data(), decoded.size(), records, error);
    };
    // Pass 1: how many geometry records carry each key, over the whole archive.
    std::map<uint32_t, uint32_t> geometryKeyCount;
    std::map<uint32_t, std::vector<size_t>> geometryHolders;  // key -> resources holding a geometry record with it
    std::map<uint32_t, uint32_t> anyKeyCount;  // every record of any type with the key, for the comparison below
    for (const auto& entry : index.entries) {
        std::vector<uint8_t> decoded;
        std::vector<TmntPcFileEntry> records;
        if (!decodeRecords(entry, decoded, records)) continue;
        for (const auto& record : records) {
            if (record.key == 0) continue;
            ++anyKeyCount[record.key];
            if (record.type == TmntPcGeometryReader::kPayloadType) {
                ++geometryKeyCount[record.key];
                auto& holders = geometryHolders[record.key];
                if (holders.empty() || holders.back() != entry.index) holders.push_back(entry.index);
            }
        }
    }
    // Pass 2: every version-13 named GAO, every 4-byte position.
    for (const auto& entry : index.entries) {
        std::vector<uint8_t> decoded;
        std::vector<TmntPcFileEntry> records;
        if (!decodeRecords(entry, decoded, records)) continue;
        std::set<uint32_t> ownGeometryKeys;  // geometry keys of this resource, for the local-first question
        for (const auto& record : records) {
            if (record.type == TmntPcGeometryReader::kPayloadType) ownGeometryKeys.insert(record.key);
        }
        for (const auto& record : records) {
            if (record.type != kGaoTag || record.payloadSize < 20 ||
                uint64_t(record.payloadOffset) + record.payloadSize > decoded.size())
                continue;
            const uint8_t* object = decoded.data() + record.payloadOffset;
            const size_t size = record.payloadSize;
            if (le32At(object + 4) != 13) continue;
            const uint32_t flags = le32At(object + 12);
            const uint32_t nameBytes = le32At(object + 16);
            if (nameBytes == 0 || 20ull + nameBytes > size) continue;
            const bool extended = (flags & 0x00080000u) != 0;
            ++report.gaoScanObjects;
            const size_t existing = size_t(nameBytes) + 122 + (extended ? 24 : 0);
            if (existing + 4 <= size) {
                const uint32_t linkKey = le32At(object + existing);
                const auto hit = geometryKeyCount.find(linkKey);
                if (hit != geometryKeyCount.end() && hit->second == 1) ++report.gaoScanExistingListed;
                if (linkKey != 0xffffffffu) {
                    const auto any = anyKeyCount.find(linkKey);
                    const uint32_t geo = hit == geometryKeyCount.end() ? 0 : hit->second;
                    const uint32_t all = any == anyKeyCount.end() ? 0 : any->second;
                    std::string kind;
                    const bool own = ownGeometryKeys.count(linkKey) != 0;
                    if (all == 0) kind = "absent_from_archive";
                    else if (geo == 0) kind = std::string("no_geometry_record_any_type_") + (all == 1 ? "1" : "many");
                    else if (geo == 1) kind = std::string("geometry_1_") + (own ? "in_own_resource" : "elsewhere");
                    else kind = std::string("geometry_many_") + (own ? "own_resource_has_it" : "own_resource_lacks_it");
                    ++report.gaoLinkKeyTypes[kind];
                }
            }
            bool matched = false;
            for (size_t o = 0; o + 4 <= size; o += 4) {
                const auto hit = geometryKeyCount.find(le32At(object + o));
                if (hit == geometryKeyCount.end() || hit->second != 1) continue;
                matched = true;
                ++report.gaoScanHistogram[{int64_t(o) - int64_t(nameBytes), extended}];
            }
            if (matched) ++report.gaoScanWithMatch;
        }
    }
}

void runLinkPass(TmntBig42Reader& reader, const TmntBig42Index& index, Report& report) {
    TmntPcRecordKeyMap recordKeys;
    std::string scanError;
    report.linkMapRefusedResources =
        static_cast<uint32_t>(recordKeys.buildFromRecords(reader, index, static_cast<size_t>(-1), scanError));
    report.linkMapKeys = static_cast<uint32_t>(recordKeys.keyCount());
    report.linkMapAmbiguousKeys = static_cast<uint32_t>(recordKeys.ambiguousKeyCount());

    TmntBig42ResourceFetcher fetcher(reader, index, &recordKeys);
    TmntPcCrossResourceLinker linker(fetcher);
    for (const Row& row : report.rows) {
        if (row.stage != "geometry" || !row.wowNamed) continue;
        if (row.refusalShape != kGeometryKeyAbsentHere) continue;
        const TmntBig42Entry* entry = nullptr;
        for (const auto& candidate : index.entries) {
            if (candidate.index == row.index) {
                entry = &candidate;
                break;
            }
        }
        if (entry == nullptr) continue;  // an entry the index no longer lists is a gap, reported as such below
        linker.beginLevel();
        Row retried = measureOne(reader, *entry, &linker);
        report.addLinkSample(retried, linker.stats());
        if (report.linkRows.size() < 400) report.linkRows.push_back(std::move(retried));
    }
    runFileKeyCensus(reader, index, report);
    gaoKeyScan(reader, index, report);
}

// ------------------------------------------------------------------ synthetic archive, for --self-test
void put32(std::vector<uint8_t>& b, size_t at, uint32_t value) {
    b.at(at) = static_cast<uint8_t>(value);
    b.at(at + 1) = static_cast<uint8_t>(value >> 8);
    b.at(at + 2) = static_cast<uint8_t>(value >> 16);
    b.at(at + 3) = static_cast<uint8_t>(value >> 24);
}

void putName(std::vector<uint8_t>& b, size_t at, const std::string& value) {
    assert(value.size() < 64);
    std::memcpy(b.data() + at, value.data(), value.size());
}

// One `.bin` resource stream: a block header pair followed by the stored bytes, which is what the decoder
// consumes. `verbatim` writes stored == decoded so the bytes are the data, no LZO involved.
std::vector<uint8_t> makeResource(uint32_t decodedBytes, bool terminatorPair) {
    std::vector<uint8_t> out;
    out.resize(8 + decodedBytes, 0);
    put32(out, 0, decodedBytes);
    put32(out, 4, decodedBytes);
    for (uint32_t i = 0; i < decodedBytes; ++i) out[8 + i] = static_cast<uint8_t>(i * 37u);
    if (terminatorPair) {
        const size_t at = out.size();
        out.resize(at + 8, 0);
        put32(out, at, 0);
        put32(out, at + 4, 0);
    }
    return out;
}

// Walk the generated text as a JSON reader would: balanced containers, no bare control byte outside a
// string, no unterminated string, nothing after the top-level value. The report is written by hand-built
// `<<` calls rather than by a serializer, so this is the only thing between "the writer looked right" and
// "the artifact a checker reads is parseable" — and a report that cannot be parsed cannot be checked.
// A JSON reader for the one thing this file needs to know: that the text it just generated is parseable by
// something else. The report is built by hand with `<<`, so the alternative to a real grammar here is a
// check that waves through `{"a": tru}`, a trailing comma, or `2: "geometry"` — the exact defect this
// function was written for, which character-level brace counting accepted. Recursive descent over the JSON
// grammar, no exceptions, and a `why` that names a line.
class JsonReader {
  public:
    explicit JsonReader(const std::string& text) : text_(text) {}

    bool parseValue(std::string& why) {
        skipSpace();
        if (pos_ >= text_.size()) return note(why, "value expected but the text ended");
        const char c = text_[pos_];
        if (c == '{') return parseObject(why);
        if (c == '[') return parseArray(why);
        if (c == '"') return parseString(why);
        if (c == 't') return parseLiteral("true", why);
        if (c == 'f') return parseLiteral("false", why);
        if (c == 'n') return parseLiteral("null", why);
        if (c == '-' || (c >= '0' && c <= '9')) return parseNumber(why);
        return note(why, "value expected at offset " + std::to_string(pos_));
    }

    bool parseDocument(std::string& why) {
        if (!parseValue(why)) return false;
        skipSpace();
        if (pos_ != text_.size()) return note(why, "trailing text after the top-level value");
        return true;
    }

  private:
    static bool note(std::string& why, const std::string& message) {
        why = message;
        return false;
    }

    void skipSpace() {
        while (pos_ < text_.size() && std::isspace(static_cast<unsigned char>(text_[pos_]))) ++pos_;
    }

    bool consume(char c) {
        skipSpace();
        if (pos_ < text_.size() && text_[pos_] == c) { ++pos_; return true; }
        return false;
    }

    bool parseObject(std::string& why) {
        ++pos_;  // '{'
        skipSpace();
        if (consume('}')) return true;
        for (;;) {
            skipSpace();
            if (pos_ >= text_.size() || text_[pos_] != '"') return note(why, "object key must be a quoted string");
            if (!parseString(why)) return false;
            skipSpace();
            if (!consume(':')) return note(why, "object key is not followed by a colon");
            if (!parseValue(why)) return false;
            skipSpace();
            if (consume(',')) continue;
            if (consume('}')) return true;
            return note(why, "object member list is not closed by , or }");
        }
    }

    bool parseArray(std::string& why) {
        ++pos_;  // '['
        skipSpace();
        if (consume(']')) return true;
        for (;;) {
            if (!parseValue(why)) return false;
            skipSpace();
            if (consume(',')) continue;
            if (consume(']')) return true;
            return note(why, "array is not closed by , or ]");
        }
    }

    bool parseString(std::string& why) {
        ++pos_;  // opening quote
        for (;;) {
            if (pos_ >= text_.size()) return note(why, "unterminated string");
            const char c = text_[pos_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return note(why, "raw control byte inside a string");
            if (c != '\\') continue;
            if (pos_ >= text_.size()) return note(why, "string ends on an escape");
            const char e = text_[pos_++];
            if (std::strchr("\"\\/bfnrt", e) != nullptr) continue;
            if (e != 'u') return note(why, "invalid escape in a string");
            for (int i = 0; i < 4; ++i) {
                if (pos_ >= text_.size() || std::isxdigit(static_cast<unsigned char>(text_[pos_])) == 0) {
                    return note(why, "\\u escape needs four hex digits");
                }
                ++pos_;
            }
        }
    }

    bool parseNumber(std::string& why) {
        const size_t begin = pos_;
        consume('-');
        const size_t firstDigit = pos_;
        while (pos_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[pos_]))) ++pos_;
        if (pos_ == firstDigit) return note(why, "number with no digits");
        // `01` is not a JSON number. Worth rejecting because a hand-built writer that prints an unsigned
        // value with a leading zero in some edge case would otherwise produce a report nothing parses.
        if (text_.compare(firstDigit, 1, "0") == 0 && pos_ - firstDigit > 1) {
            return note(why, "number with a leading zero at offset " + std::to_string(firstDigit));
        }
        (void)begin;
        if (pos_ < text_.size() && text_[pos_] == '.') {
            ++pos_;
            const size_t digits = pos_;
            while (pos_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[pos_]))) ++pos_;
            if (pos_ == digits) return note(why, "decimal point with no fraction digits");
        }
        if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-')) ++pos_;
            const size_t digits = pos_;
            while (pos_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[pos_]))) ++pos_;
            if (pos_ == digits) return note(why, "exponent with no digits");
        }
        return true;
    }

    bool parseLiteral(const char* word, std::string& why) {
        const size_t length = std::strlen(word);
        if (text_.compare(pos_, length, word) != 0) return note(why, std::string("expected ") + word);
        pos_ += length;
        return true;
    }

    const std::string& text_;
    size_t pos_ = 0;
};

bool jsonWellFormed(const std::string& text, std::string& why) {
    JsonReader reader(text);
    return reader.parseDocument(why);
}

// A BIG v42 header, file-index list, N file records, one folder record and N payload blocks, in the same
// layout tests/test_tmnt_big42_reader.cpp builds. Names decide the extension filter, sizes must match the
// stored-size prefix in front of each payload or the reader calls the range invalid.
std::filesystem::path writeSyntheticArchive(const std::filesystem::path& directory,
                                            const std::vector<std::pair<std::string, std::vector<uint8_t>>>& entries) {
    constexpr uint32_t listOffset = 68, recordSize = 0x7c;
    const uint32_t files = static_cast<uint32_t>(entries.size());
    const uint32_t skipCount = files + 2;
    const uint64_t fileTable = uint64_t(listOffset) + uint64_t(skipCount) * 8;
    const uint64_t dirTable = fileTable + uint64_t(files) * recordSize;
    uint64_t total = dirTable + recordSize + 32;
    std::vector<uint64_t> dataOffsets;
    for (const auto& [name, payload] : entries) {
        // Each payload sits at its entry's dataOffset, prefixed by its own stored size; the slack after it
        // is what a real archive leaves between resources, and the reader's range validation is what proves
        // the fixture is shaped like the container rather than like my memory of it.
        dataOffsets.push_back(total);
        total += 4 + payload.size() + 12;
    }
    std::vector<uint8_t> b(static_cast<size_t>(total), 0);
    b[0] = 'B'; b[1] = 'I'; b[2] = 'G';
    put32(b, 4, 42);
    put32(b, 8, files);
    put32(b, 12, 1);
    put32(b, 32, skipCount);
    put32(b, 36, 1);
    put32(b, 40, 0xcc00008e);
    put32(b, 44, files);   // the repeated count the reader cross-checks
    put32(b, 48, 1);
    put32(b, 52, listOffset);
    put32(b, 56, 0xffffffff);
    for (uint32_t i = 0; i < files; ++i) {
        put32(b, listOffset + i * 8, static_cast<uint32_t>(dataOffsets[i]));
        put32(b, listOffset + i * 8 + 4, 0x1000u + i);
        const uint64_t record = fileTable + uint64_t(i) * recordSize;
        put32(b, record, static_cast<uint32_t>(entries[i].second.size()));
        put32(b, record + 12, 0);
        putName(b, record + 20, entries[i].first);
        const size_t at = static_cast<size_t>(dataOffsets[i]);
        put32(b, at, static_cast<uint32_t>(entries[i].second.size()));
        std::memcpy(b.data() + at + 4, entries[i].second.data(), entries[i].second.size());
    }
    put32(b, dirTable + 16, 0xffffffff);
    putName(b, dirTable + 20, "Levels");
    const std::filesystem::path path = directory / "synthetic.bf";
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
    assert(f.good());
    return path;
}

// Copied from the scene reader's own test, because the fixture has to hand the real readers bytes they
// genuinely parse: a self-test that recovers a level from a payload no reader would accept proves nothing.
// `colorCount` words of `colorBytesPerVertex` each are appended after the face table, which is the one
// place a colour array can sit in a record this size without moving the group table off the group table —
// the opaque tail is what gives way to it, because the tail candidate is only believed when the array is
// the whole remainder. Zero (the default) leaves the record and its opaque tail exactly as they were.
std::vector<uint8_t> selfTestGeometryPayload(uint32_t metadata = 0, uint32_t groupCount = 1,
                                             uint32_t hasColors = 0, uint32_t colorCount = 0,
                                             uint32_t colorBytesPerVertex = 0) {
    std::vector<uint8_t> out;
    auto put = [&out](uint32_t value) {
        for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>(value >> (8 * i)));
    };
    auto put16 = [&out](uint16_t value) {
        out.push_back(static_cast<uint8_t>(value));
        out.push_back(static_cast<uint8_t>(value >> 8));
    };
    auto putFloat = [&out, &put](float value) {
        uint32_t bits;
        std::memcpy(&bits, &value, sizeof bits);
        put(bits);
    };
    // `groupCount` is word 8 and `metadata` word 9 — the two the reader refuses a skinned actor header on.
    const uint32_t header[10] = {1, 13, 3, 6, 3, colorCount, hasColors, 3, groupCount, metadata};
    for (uint32_t value : header) put(value);
    put(0);  // no serialized normals
    const float positions[] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
    for (float value : positions) putFloat(value);
    const float uvs[] = {0, 0, 1, 0, 0, 1};
    for (float value : uvs) putFloat(value);
    put(1);  // one triangle in the group
    put(0);  // material slot
    const uint16_t face[8] = {0, 1, 2, 0, 1, 2, 0, 0};
    for (uint16_t value : face) put16(value);
    if (colorBytesPerVertex == 0) {
        out.insert(out.end(), {'O', 'P', 'A', 'Q'});  // deliberately opaque tail
        return out;
    }
    for (uint32_t i = 0; i < colorCount * colorBytesPerVertex / 4u; ++i) putFloat(0.5f);
    return out;
}

std::vector<uint8_t> selfTestGaoPayload(uint32_t geometryKey, uint32_t materialKey) {
    const std::string name = "Triangle.gao";
    const uint32_t nameBytes = static_cast<uint32_t>(name.size() + 1);
    const size_t linkOffset = nameBytes + 122;
    std::vector<uint8_t> out(linkOffset + 8, 0);
    std::memcpy(out.data(), ".gao", 4);
    auto set = [&out](size_t at, uint32_t value) {
        for (int i = 0; i < 4; ++i) out.at(at + i) = static_cast<uint8_t>(value >> (8 * i));
    };
    set(4, 13);
    set(8, 8);
    set(12, 0x17100);
    set(16, nameBytes);
    std::memcpy(out.data() + 20, name.data(), name.size());
    out[20 + name.size()] = 0;
    const size_t matrixOffset = nameBytes + 30;
    const float matrix[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 10, 20, 30, 0};
    for (size_t i = 0; i < 16; ++i) {
        uint32_t bits;
        std::memcpy(&bits, &matrix[i], sizeof bits);
        set(matrixOffset + i * 4, bits);
    }
    set(linkOffset, geometryKey);
    set(linkOffset + 4, materialKey);
    return out;
}

// `assert` disappears under -DNDEBUG, and a check that silently stops existing is the failure this repo has
// already been bitten by twice, so the self-test carries its own fatal macro.
#define REQUIRE(condition)                                        \
    do {                                                          \
        if (!(condition)) {                                       \
            std::cerr << "self-test failed at line " << __LINE__   \
                      << ": " #condition "\n";                     \
            return 1;                                             \
        }                                                         \
    } while (0)

int runSelfTest() {
    const std::filesystem::path directory =
        std::filesystem::temp_directory_path() / "tmnt_pc_big42_walk_host_selftest";
    std::filesystem::create_directories(directory);

    // Four entries, chosen so each of the four exits this tool can report is hit exactly once.
    const uint32_t oversized = static_cast<uint32_t>(TmntPcResourceDecoder::kChunkBytes) * 8u;  // 1 MiB
    std::vector<std::pair<std::string, std::vector<uint8_t>>> entries;
    entries.emplace_back("level_in_envelope.bin", makeResource(4, true));
    entries.emplace_back("level_over_envelope_wow.bin", makeResource(oversized, false));
    // A block larger than every absolute per-block figure the decoder has ever carried. It has to decode, be
    // counted and be sized: this is the shape the two device resources had, and the case a "safety ceiling"
    // would silently start refusing again.
    const uint32_t nineMebibytes = 9u * 1024u * 1024u;
    entries.emplace_back("level_nine_mebiblock_wow.bin", makeResource(nineMebibytes, false));
    std::vector<uint8_t> garbage(12, 0);
    put32(garbage, 0, 1u << 30);        // a declared 1 GiB block: past the ceiling, and the message must say so
    put32(garbage, 4, 4);
    garbage[8] = 1; garbage[9] = 2; garbage[10] = 3; garbage[11] = 4;
    entries.emplace_back("level_garbage.bin", garbage);
    // A FileEntry stream, hand-built: one unique geometry record under its key, and a second key carrying
    // two records of the geometry type. The entry reader accepts it, the assembler still refuses to guess,
    // and the tool can now say how many candidates it would have had to choose between — the difference
    // between "the link rule is wrong" and "the levels really are ambiguous", and the archive answered
    // neither: 507 resources repeat a typed key and not one of them repeats a geometry record, so the
    // refused links name a key their own resource does not carry.
    std::vector<uint8_t> sharedKeyChain;
    {
        auto put = [&sharedKeyChain](uint32_t v) {
            for (int i = 0; i < 4; ++i) sharedKeyChain.push_back(static_cast<uint8_t>(v >> (8 * i)));
        };
        auto appendEntry = [&sharedKeyChain, &put](uint32_t key, const std::vector<uint8_t>& payload) {
            put(static_cast<uint32_t>(payload.size()));
            put(0xeeffc099u);  // the marker this container's entry records carry
            put(key);
            sharedKeyChain.insert(sharedKeyChain.end(), payload.begin(), payload.end());
        };
        // A material key with no record behind it is the shape the real levels have: the link is present and
        // unresolvable, which is what lets it reach the resolver at all — a GAO whose material link is zero is
        // skipped before any lookup, and the self-test found that by failing.
        appendEntry(0x1000u, selfTestGaoPayload(0x1003u, 0x2000u));
        // A second GAO in the same resource, asking for a geometry that exists elsewhere in the archive
        // under a key whose record the reader refuses at the header stage for exactly one cause bit
        // (metadata). Without this the cause census would be a data path no --self-test walks.
        appendEntry(0x1009u, selfTestGaoPayload(0x1005u, 0x2000u));
        std::vector<uint8_t> geometryRecord(16, 0);
        geometryRecord[0] = 1;  // TmntPcGeometryReader::kPayloadType
        appendEntry(0x1001u, geometryRecord);
        appendEntry(0x1002u, geometryRecord);
        appendEntry(0x1002u, geometryRecord);
    }
    auto wrapResource = [](const std::vector<uint8_t>& payload) {
        std::vector<uint8_t> out;
        auto put = [&out](uint32_t v) {
            for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>(v >> (8 * i)));
        };
        put(static_cast<uint32_t>(payload.size()));
        put(static_cast<uint32_t>(payload.size()));  // one verbatim block, no compression to get wrong
        out.insert(out.end(), payload.begin(), payload.end());
        put(0);
        put(0);  // explicit terminator, so nothing is left as an opaque tail
        return out;
    };
    entries.emplace_back("level_shared_geometry_key_wow.bin", wrapResource(sharedKeyChain));
    // The geometry the level above links but does not carry. It is not a level by name, and it is never read
    // as one: it exists so the link pass has something outside the level's own resource to find.
    std::vector<uint8_t> linkTargetChain;
    {
        auto put = [&linkTargetChain](uint32_t v) {
            for (int i = 0; i < 4; ++i) linkTargetChain.push_back(static_cast<uint8_t>(v >> (8 * i)));
        };
        const std::vector<uint8_t> payload = selfTestGeometryPayload();
        put(static_cast<uint32_t>(payload.size()));
        put(0xeeffc099u);
        put(0x1003u);
        linkTargetChain.insert(linkTargetChain.end(), payload.begin(), payload.end());
        // The same resource, keyed differently and of another type: the shape a GAO has when its link names
        // this file and the geometry inside it lives under a record key of its own.
        std::vector<uint8_t> otherTypeRecord(16, 0);
        otherTypeRecord[0] = 9;
        put(static_cast<uint32_t>(otherTypeRecord.size()));
        put(0xeeffc099u);
        put(0x1004u);
        linkTargetChain.insert(linkTargetChain.end(), otherTypeRecord.begin(), otherTypeRecord.end());

    }
    entries.emplace_back("link_target.bin", wrapResource(linkTargetChain));
    // The key the second GAO asks for: a real geometry record whose metadata word is not zero, so the retried
    // level resolves it, reaches the reader's parse and is refused for exactly one named cause. It lives in
    // its own file so `link_target.bin` keeps the "exactly one geometry record per holder" property the
    // candidate-rule counts below pin.
    std::vector<uint8_t> refusedTargetChain;
    {
        auto put = [&refusedTargetChain](uint32_t v) {
            for (int i = 0; i < 4; ++i) refusedTargetChain.push_back(static_cast<uint8_t>(v >> (8 * i)));
        };
        const std::vector<uint8_t> refusedPayload = selfTestGeometryPayload(7);
        put(static_cast<uint32_t>(refusedPayload.size()));
        put(0xeeffc099u);
        put(0x1005u);
        refusedTargetChain.insert(refusedTargetChain.end(), refusedPayload.begin(), refusedPayload.end());
    }
    entries.emplace_back("refused_target.bin", wrapResource(refusedTargetChain));
    // A second refused level, asking for 0x1004. Its own stream has the GAO and nothing else, so the only
    // answer the archive gives is "one resource holds that key, and it keeps its geometry under another key".
    std::vector<uint8_t> fileLinkChain;
    {
        auto put = [&fileLinkChain](uint32_t v) {
            for (int i = 0; i < 4; ++i) fileLinkChain.push_back(static_cast<uint8_t>(v >> (8 * i)));
        };
        const std::vector<uint8_t> payload = selfTestGaoPayload(0x1004u, 0x2000u);
        put(static_cast<uint32_t>(payload.size()));
        put(0xeeffc099u);
        put(0x1010u);
        fileLinkChain.insert(fileLinkChain.end(), payload.begin(), payload.end());
    }
    entries.emplace_back("level_file_link_wow.bin", wrapResource(fileLinkChain));
    // The actor shape, in the archive's own terms: a resource the name gate keeps the assembler away from,
    // holding one geometry record whose group-count word is the element-data marker and whose metadata word is
    // 1 — what the BlackGator capture reported, in miniature. It exists so that "no sentinel anywhere in the
    // archive" is a measurement rather than a broken instrument: the bucket below has to be able to fire.
    std::vector<uint8_t> actorChain;
    {
        auto put = [&actorChain](uint32_t v) {
            for (int i = 0; i < 4; ++i) actorChain.push_back(static_cast<uint8_t>(v >> (8 * i)));
        };
        auto appendRecord = [&](uint32_t key, const std::vector<uint8_t>& payload) {
            put(static_cast<uint32_t>(payload.size()));
            put(0xeeffc099u);
            put(key);
            actorChain.insert(actorChain.end(), payload.begin(), payload.end());
        };
        // The refused geometry, and the GAO that names it: the actor is assembled by its own records, exactly
        // as the capture was, and without this the scene reader never reaches the geometry behind a `.gao` name
        // and the sentinel bucket stays untested.
        appendRecord(0x1006u, selfTestGeometryPayload(1u, 0xF0CEFACEu));
        // A second record in the same resource, refusing for one cause only. The census has to be able to tell
        // "a header that trips three checks" from "a header that trips one", because only the second is a
        // population a single reader change could open.
        appendRecord(0x1008u, selfTestGeometryPayload(0u, 1u, 1u, 3u, 12u));
        appendRecord(0x1009u, selfTestGaoPayload(0x1008u, 0x2000u));
        appendRecord(0x1007u, selfTestGaoPayload(0x1006u, 0x2000u));
    }
    entries.emplace_back("ACT_Sample_BlackGator.gao", wrapResource(actorChain));
    entries.emplace_back("model.geo", makeResource(4, true));
    const std::filesystem::path archive = writeSyntheticArchive(directory, entries);

    Report report;
    report.sourceBytes = static_cast<uint64_t>(std::filesystem::file_size(archive));
    report.sourceSha256 = std::string("self-test, not a real archive");
    const int fd = ::open(archive.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) { std::cerr << "self-test could not open its own fixture\n"; return 1; }
    REQUIRE(fd >= 0);
    TmntBig42Reader reader;
    std::string error;
    bool ok = reader.openFd(fd, UINT64_MAX, error);
    ::close(fd);
    REQUIRE(ok && error.empty());
    TmntBig42Index index;
    REQUIRE(reader.readIndex(index, error));
    report.entriesListed = static_cast<uint32_t>(index.entries.size());
    report.entriesValid = index.validDataRanges;
    for (const auto& entry : index.entries) {
        const std::string name = fileNameOf(entry.name.empty() ? entry.path : entry.name);
        if (endsWithBin(name)) ++report.binEntries;
        if (hasWowInName(name)) ++report.wowEntries;
        report.add(measureOne(reader, entry));
    }
    runLinkPass(reader, index, report);

    // What the fixture guarantees, in the order a reader would ask: the archive was parsed at all, the
    // extension filter dropped exactly the one non-.bin entry, and each survivor landed where its bytes
    // said it should.
    REQUIRE(report.entriesListed == 10);
    REQUIRE(report.entriesValid == 10);
    REQUIRE(report.binEntries == 8);
    REQUIRE(report.stages["skipped-not-bin"] == 2);
    REQUIRE(report.stages["geometry"] == 7);
    REQUIRE(report.stages["decode"] == 1);
    // `_wow` naming is what separates a level the reader cannot assemble from a resource that was never a
    // level, so the per-stage split has to be measured here rather than inferred by whoever reads the report
    REQUIRE(report.stageWow["geometry"] == 4);
    REQUIRE(report.stageOther["geometry"] == 3);
    // the multiplicity tally is the point of the new entry: two records under one key and the geometry type
    REQUIRE(report.rowsWithDuplicateGeometryKeys == 1);
    REQUIRE(report.maxDuplicateTypedKeys == 1);
    REQUIRE(report.stageOther["decode"] == 1);
    REQUIRE(report.stageOther["skipped-not-bin"] == 2);
    REQUIRE(report.stageWow["skipped-not-bin"] == 0);
    REQUIRE(report.overVertexCap == 0 && report.overInstanceCap == 0);
    REQUIRE(report.refusalShapes.size() == 4);
    // The shared-key level no longer refuses for want of a GAO: it has one now, and what it lacks is the
    // geometry record the GAO names, which is the 284-row bucket's shape.
    REQUIRE(report.refusalShapes["level: version-13 GAOs whose geometry key has no single geometry record here"] == 2);
    REQUIRE(report.refusalShapes["not a level: FileEntry chain without a version-13 GAO"] == 2);
    REQUIRE(report.refusalShapes["level: no FileEntry chain in the decoded stream"] == 2);
    REQUIRE(report.refusalShapes["not a level: no FileEntry chain in the decoded stream"] == 1);
    // The pass itself: the refused level is walked again against the whole archive, its link resolves out of
    // `link_target.bin`, and it comes back assembled and grounded. Four resources refuse the scan because
    // their bytes are not a FileEntry stream at all, which is reported rather than hidden.
    REQUIRE(report.linkLevelsAttempted == 2);
    REQUIRE(report.linkLevelsAssembled == 1);
    REQUIRE(report.linkLevelsGrounded == 1);
    REQUIRE(report.linkRecordsResolved == 2);
    REQUIRE(report.linkRecordsRefused == 1);
    REQUIRE(report.linkBytes == 2ull * selfTestGeometryPayload().size());
    REQUIRE(report.linkHolderLacksType == 1);
    REQUIRE(report.linkTypeUnderAnotherKey == 1);
    // the fixture's holder keeps exactly one geometry record, which is the case a rule could take without
    // choosing; a real archive where this is smaller than the count above would need a selection rule first
    REQUIRE(report.linkTypeUniqueInHolder == 1);
    REQUIRE(report.linkResourcesRead == 3);
    REQUIRE(report.linkKeysAbsent == 0);
    REQUIRE(report.linkKeysAmbiguous == 0);
    // neither of the resolver's two per-level caps bound anything on the fixture, which is the property the
    // real-archive run has to keep: a cap that binds turns into a refused level with a budget excuse
    REQUIRE(report.linkCapRefusals == 0);
    // the refused-link total and the classified refusals have to be the same number, or the pass is refusing
    // links it cannot explain
    REQUIRE(report.linkRecordsRefused == report.linkKeysAmbiguous + report.linkHolderLacksType +
                                             report.linkRefusalsFromCache + report.linkEmptyRecords);
    // the file-link candidate, measured per level: the first level recovers on the spot, the second is the
    // shape a rule that follows a link to a file rather than to a record would take
    REQUIRE(report.linkLevelsRecoverableByFileLink == 1);
    REQUIRE(report.linkMapKeys == 8); // 0x1009: the second GAO's own key joins the map too
    REQUIRE(report.linkMapAmbiguousKeys == 0);
    REQUIRE(report.linkMapRefusedResources == 4);
    REQUIRE(report.linkRows.size() == 2);
    REQUIRE(report.linkRows[0].name == "level_shared_geometry_key_wow.bin");
    REQUIRE(report.linkRows[0].triangles == 1);
    // …and the rejected row stops there. A rejected resource has no decoded bytes to hand on, so it must
    // not appear in a later stage's counts; this line is what catches a missing `return row;` in that branch.
    REQUIRE(report.neverDecoded == 1);
    // the two accepted blocks and nothing else: a rejected row contributes no decoded bytes, and the
    // expected total is read off the fixture's own sizes rather than typed out
    REQUIRE(report.totalDecoded == static_cast<uint64_t>(nineMebibytes) + oversized + 4u +
                                       sharedKeyChain.size() + linkTargetChain.size() +
                                       fileLinkChain.size() + refusedTargetChain.size());
    REQUIRE(report.refusalShapes["level: no FileEntry chain in the decoded stream"] == 2);
    REQUIRE(report.totalOversized == 2);
    REQUIRE(report.neededOversizedBlocks == 2);
    // max, not sum: the biggest single resource decode is the 9 MiB one (the sum is asserted below)
    REQUIRE(report.maxDecoded == nineMebibytes);
    // 4 bytes in envelope, then the 1 MiB one. Both decode; neither is a scene, which is the honest
    // outcome for a synthetic stream and the reason `geometry` is a stage rather than an error.
    // The expected byte counts are summed from the fixture rather than written out: the first draft of this
    // line hand-computed the payload lengths, forgot the 8-byte terminator pair one of them carries, and
    // the self-test failed on its own arithmetic — which is the argument for deriving it.
    uint64_t expectedStored = 0;
    for (const auto& [name, payload] : entries) {
        if (endsWithBin(name)) expectedStored += payload.size();
    }
    // the decoded sum is asserted above, next to `maxDecoded`; the stored sum is derived from the fixture
    REQUIRE(report.totalStored == expectedStored);
    REQUIRE(report.binEntries == 8 && report.wowEntries == 4);
    REQUIRE(report.oldStoredCapBlocked == 0);
    const Row* over = nullptr;
    const Row* nine = nullptr;
    const Row* bad = nullptr;
    for (const auto& row : report.rows) {
        if (row.name == "level_over_envelope_wow.bin") over = &row;
        if (row.name == "level_nine_mebiblock_wow.bin") nine = &row;
        if (row.name == "level_garbage.bin") bad = &row;
    }
    REQUIRE(over != nullptr && nine != nullptr && bad != nullptr);
    REQUIRE(over->oversizedBlocks == 1 && over->chunkCount == 1 && over->triangles == 0);
    // the 9 MiB block decodes, and the report says how big it was
    REQUIRE(nine->stage == "geometry" && nine->oversizedBlocks == 1);
    REQUIRE(nine->largestBlockBytes == nineMebibytes && nine->largestBlockRatio == 1u);
    REQUIRE(report.maxBlockBytes == nineMebibytes);
    REQUIRE(report.decodeFailures.size() == 1 && report.decodeFailures[0].index == bad->index);
    // the garbage entry is refused by the caller's output budget, which quotes the claim; no wording of an
    // absolute per-block bound may appear, because that is the regression this file exists to catch
    REQUIRE(bad->stage == "decode");
    REQUIRE(bad->error.find("output budget") != std::string::npos);
    REQUIRE(bad->error.find(std::to_string(1u << 30)) != std::string::npos);
    REQUIRE(bad->error.find("block 0") != std::string::npos);
    REQUIRE(bad->error.find("ceiling") == std::string::npos);
    REQUIRE(bad->error.find("envelope") == std::string::npos);

    const std::string json = report.toJson(40, 40);
    // A committed report must be diffable on another machine, so no build path may appear in it; and the
    // JSON has to stay parseable if an entry name ever contains a quote or a control byte.
    REQUIRE(json.find("/tmp") == std::string::npos && json.find("/home") == std::string::npos);
    REQUIRE(json.find("\"tool\": \"pc_big42_walk_host\"") != std::string::npos);
    REQUIRE(json.find("\"schema\": 17") != std::string::npos);
    // The fixture's one colour-refused record is 164 bytes with 3 vertices, 3 UVs, 1 group and no normals:
    // 112 bytes of header, positions, UVs and group, then 36 bytes that are 12 per vertex. Only the 12-byte
    // width leaves a whole number of faces, so that is the only width that fits.
    REQUIRE(json.find("\"not_bin_color_refusal_shape\": { \"records\": 1, \"fits_by_width\": { "
                       "\"0\": 0, \"4\": 0, \"8\": 0, \"12\": 1, \"16\": 0, \"20\": 0, \"24\": 0 }, "
                       "\"uv_buckets\": { \"none\": 0, \"per_vertex\": 1, \"other\": 0 }") != std::string::npos);
    // The fixture carries one record that declares exactly one colour per vertex and nothing else wrong with
    // it, so the probe has to find it — in the tail, at float3, and uniquely. Had this been counted as an
    // acceptance on faith (a placement taken from the candidate list rather than from the record), the numbers
    // below would be the wrong shape: `refused` rather than `accepted`, or `ambiguous` for a record whose
    // group table two readings could share.
    REQUIRE(json.find("\"not_bin_color_sections\": { \"probed\": 1, \"accepted\": 1, \"ambiguous\": 0, "
                       "\"refused\": 0, \"accepted_places\": { \"before_positions\": 0, "
                       "\"before_groups\": 0, \"tail\": 1 }, \"accepted_widths\": { \"rgb_float3\": 1, "
                       "\"rgba_float4\": 0 }, \"would_parse\": 1, \"recovery_shortfalls\": 0, "
                       "\"would_parse_triangles\": 1, \"would_parse_source_vertices\": 3 }") != std::string::npos);
    // The census behind that block, emitted from the same record, and the step each probe reached. Of the six
    // colour candidates, the tail at 12 bytes is accepted; the in-body candidates get past their bounds checks
    // and end at the face table, because the tint bytes read as a group table with a huge triangle count (the
    // tint floats' bit patterns are positive counts), and the tail at 16 leaves trailing bytes. The control with
    // no array also stops at the face table with 36 bytes left, which is the 12 per vertex in the width bucket.
    REQUIRE(json.find("\"not_bin_color_census\": { \"verdicts\": { \"accepted\": 1, \"not_probeable\": 0, "
                       "\"body_out_of_bounds\": 4, \"group_table_invalid\": 0, \"trailing_bytes\": 1, "
                       "\"coordinates_not_finite\": 0, \"colors_out_of_range\": 0, "
                       "\"face_indices_out_of_range\": 0 }, \"tail_widths\": { \"12\": 1 }, \"stages\": { "
                       "\"before_positions_12\": { \"faces\": 1 }, \"before_positions_16\": { \"faces\": 1 }, "
                       "\"before_groups_12\": { \"faces\": 1 }, \"before_groups_16\": { \"faces\": 1 }, "
                       "\"tail_12\": { \"accepted\": 1 }, \"tail_16\": { \"faces\": 1 }, "
                       "\"no_colour_array\": { \"faces\": 1 } } }") != std::string::npos);
    // The fixture's colours-only record declares hasColors=1 with a colour count of one per vertex, so it
    // belongs to that reason and to none of the others: the split is measured at the reader's own words, not
    // re-derived downstream from a flag nobody else can see. Together with the block above this is the pair
    // that says the census is not a formality — the record is in the per-vertex bucket AND it is the bucket
    // the probe goes looking in, and a report that counted the record in one and probed the other would show
    // `probed: 0` beside `flag_one_colour_per_vertex: 1`, which is precisely how a silent wiring loss looks.
    REQUIRE(json.find("\"colors_reject_reasons\": { \"flag_with_no_count\": 0, "
                       "\"flag_one_colour_per_vertex\": 0, \"flag_other_count\": 0, "
                       "\"count_invalid_without_flag\": 0 },") != std::string::npos);
    REQUIRE(json.find("\"not_bin_colors_reasons\": { \"flag_with_no_count\": 0, "
                       "\"flag_one_colour_per_vertex\": 1, \"flag_other_count\": 0, "
                       "\"count_invalid_without_flag\": 0 },") != std::string::npos);
    // The cause census: nothing refuses at parse in the main pass, and the link pass refuses exactly one
    // record for exactly one cause — metadata — which is the BlackGator shape minus the extra word.
    REQUIRE(json.find("\"geometry_reject_causes\": { \"parse_failures\": 0, \"rejected_geometry_records_total\": 0")
            != std::string::npos);
    REQUIRE(json.find("\"geometry_reject_causes\": { \"parse_failures\": 0, \"rejected_geometry_records_total\": 0, "
                       "\"causes\": { \"header_too_short\": 0, \"type_or_revision\": 0, \"vertex_count\": 0, "
                       "\"colors\": 0, \"uv_count\": 0, \"group_count\": 0, \"metadata\": 0 } }")
            != std::string::npos);
    // The link pass is where the corrupt external record is refused: one parse failure, one named cause,
    // and — the point of the value census — the refused metadata word is 7, which is `other`, not `one`:
    // a shift story would put every refusal in the one/sentinel buckets, and this fixture says the census
    // can tell the difference.
    REQUIRE(json.find("\"link_pass_reject_values\": { \"group\": { \"sentinel\": 0, \"zero\": 0, \"other\": 0 }, "
                       "\"metadata\": { \"one\": 0, \"other\": 1 }, \"colors\": { \"flag_one\": 0, \"other\": 0 } }")
            != std::string::npos);
    REQUIRE(json.find("\"link_pass_reject_causes\": { \"parse_failures\": 1, "
                       "\"causes\": { \"header_too_short\": 0, \"type_or_revision\": 0, \"vertex_count\": 0, "
                       "\"colors\": 0, \"uv_count\": 0, \"group_count\": 0, \"metadata\": 1 } }")
            != std::string::npos);
    // Both counters present as distinct JSON fields, because conflating them in one field is the whole
    // reason schema 8 exists.
    REQUIRE(json.find("\"linked_objects\": ") != std::string::npos);
    REQUIRE(json.find("\"rendered_objects\": ") != std::string::npos);
    // The histograms are keyed off the tool's own copy of the ".gao" record type, so they have to be proved
    // against the fixture the assembler itself reads: two GAO records, both version 13, three geometry
    // records, and one bucket whose members hold nothing at all — present rather than absent.
    REQUIRE(json.find("\"refused_record_types\"") != std::string::npos);
    REQUIRE(json.find("\"levels\": 2, \"gao_records\": 3, \"gao_records_version13\": 3") != std::string::npos);
    REQUIRE(json.find("\"levels\": 2, \"gao_records\": 0, \"gao_records_version13\": 0, \"record_types\": {}")
            != std::string::npos);
    REQUIRE(report.refusedLevelsByShape["no FileEntry chain in the decoded stream"] == 2);
    // The palette measurement, on a mesh built here: one fully populated candidate with a constant channel at
    // position 3, and one padded candidate that must not be counted as data at all.
    {
        ObjMesh textures;
        ObjMesh::IndexedTextureCandidate full;
        for (uint32_t i = 0; i < 256; ++i) {
            full.paletteBytes[size_t(i) * 4 + 0] = static_cast<uint8_t>(i);
            full.paletteBytes[size_t(i) * 4 + 1] = static_cast<uint8_t>(255 - i);
            full.paletteBytes[size_t(i) * 4 + 2] = static_cast<uint8_t>(i * 3 + 1);
            full.paletteBytes[size_t(i) * 4 + 3] = 0xff;
        }
        textures.indexedTextureCandidates.push_back(full);
        ObjMesh::IndexedTextureCandidate padded;
        for (uint32_t i = 0; i < 64; ++i) padded.paletteBytes[i] = 0x10;
        textures.indexedTextureCandidates.push_back(padded);
        Row::PaletteStats stats;
        measurePalette(textures, stats);
        REQUIRE(stats.retained == 2 && stats.populated == 1);
        REQUIRE(stats.entries == 256);
        REQUIRE(stats.ff[3] == 256 && stats.zero[3] == 0);
        REQUIRE(stats.onlyConstantAt[3] == 1 && stats.onlyConstantAt[0] == 0);
        REQUIRE(stats.sum[3] == 256ull * 255ull);
    }
    REQUIRE(report.paletteTotals.entries == 0);  // no fixture level retains a texture, so the totals stay empty
    // The actor census, verbatim. The archive's own reading of this block is all zeros, and a zero is only
    // evidence if the bucket is known to fire on the shape it was built for: the fixture's sentinel-headed
    // record behind its own GAO is that shape, and it must classify as one group_count and one metadata
    // cause, one `sentinel` group word and one `one` metadata word.
    REQUIRE(json.find("\"not_bin_reject_causes\": { \"parse_failures\": 2, \"causes\": { \"header_too_short\": 0, "
                       "\"type_or_revision\": 0, \"vertex_count\": 0, \"colors\": 1, \"uv_count\": 0, "
                       "\"group_count\": 1, \"metadata\": 1 } },") != std::string::npos);
    REQUIRE(json.find("\"not_bin_reject_alone\": { \"header_too_short\": 0, \"type_or_revision\": 0, "
                       "\"vertex_count\": 0, \"colors\": 1, \"uv_count\": 0, \"group_count\": 0, "
                       "\"metadata\": 0 },") != std::string::npos);
    // one record tripped three checks at once, one tripped a single check, and the counts of the two add up to
    // the two parse failures — the arithmetic the decision is taken on
    REQUIRE(json.find("\"not_bin_reject_signatures\": { \"8\": 1, \"96\": 1 },") != std::string::npos);
    REQUIRE(json.find("\"not_bin_reject_values\": { \"group\": { \"sentinel\": 1, \"zero\": 0, \"other\": 0 }, "
                       "\"metadata\": { \"one\": 1, \"other\": 0 }, \"colors\": { \"flag_one\": 1, "
                       "\"other\": 0 } },") != std::string::npos);
    REQUIRE(json.find("\"not_bin_census\": { \"probed\": 2, \"parsed\": 1, \"records\": 4, "
                       "\"geometry_records\": 2, \"geometry_records_named\": 2, \"gao_records\": 2") !=
            std::string::npos);
    {
        // The shift hypothesis, measured: the actor-shaped refusal recovers nothing at any deletion position,
        // while the same probe on a record with a word genuinely inserted recovers exactly that position. So
        // the marker in those two slots is a header that means something else, not a level header one word
        // off — which is what the fixture's not-.bin census is read as in the document.
        const TmntPcGeometryReader geometryReader;
        REQUIRE(recoveredByDeletingOneWord(selfTestGeometryPayload(1u, 0xF0CEFACEu), geometryReader) == 0);
        std::vector<uint8_t> inserted = selfTestGeometryPayload();
        const uint8_t zeroWord[4] = {0, 0, 0, 0};
        inserted.insert(inserted.begin() + 32, zeroWord, zeroWord + 4);
        ObjMesh beforeShift;
        TmntPcGeometryDiagnostics beforeDiag;
        std::string beforeError;
        REQUIRE(!geometryReader.parse(inserted.data(), inserted.size(), beforeShift, beforeDiag, beforeError));
        REQUIRE(recoveredByDeletingOneWord(inserted, geometryReader) == 1);
        // Positive control for the colour-at-normals cut: a plain record with 4 colour bytes per vertex put where
        // the cut expects them (between normals and UVs, with the colour count and flag set) is accepted by the cut
        // and refused as-is. Without this, a cut that always returned 0 would look like a measurement.
        std::vector<uint8_t> coloured = selfTestGeometryPayload();
        const size_t uvStart = 44 + 3 * 3 * 4;  // header, normal flag, 3 positions of 3 floats
        const uint8_t colourBytes[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
        coloured.insert(coloured.begin() + long(uvStart), colourBytes, colourBytes + 12);
        const uint32_t three = 3, one = 1;
        for (int i = 0; i < 4; ++i) {
            coloured[20 + size_t(i)] = uint8_t(three >> (8 * i));
            coloured[24 + size_t(i)] = uint8_t(one >> (8 * i));
        }
        {
            // Ray1Map's skinned layout: a code word with the 0xC0DE2002 bits, then the ponderation, then the normal flag.
            // Unskinning must return the plain record exactly, the plain parser must accept that, and it must refuse
            // the skinned bytes as they stand, or the rebuild would be measuring nothing.
            const std::vector<uint8_t> plain = selfTestGeometryPayload();
            std::vector<uint8_t> skinned(plain.begin(), plain.begin() + 36);
            auto put32 = [&skinned](uint32_t v) { for (int i = 0; i < 4; ++i) skinned.push_back(uint8_t(v >> (8 * i))); };
            auto put16 = [&skinned](uint16_t v) { skinned.push_back(uint8_t(v)); skinned.push_back(uint8_t(v >> 8)); };
            put32(0xC0DE2002u);
            put16(0);
            put16(1);
            put16(0);
            put16(1);
            for (int i = 0; i < 17; ++i) put32(0);  // Jade_Matrix: 16 floats and the type flags
            put32(0);                               // one weight
            skinned.insert(skinned.end(), plain.begin() + 40, plain.end());
            std::vector<uint8_t> unskinned;
            REQUIRE(unskinnedRecord(skinned, unskinned));
            REQUIRE(unskinned == plain);
            ObjMesh rebuilt;
            TmntPcGeometryDiagnostics rebuiltDiag;
            std::string rebuiltError;
            REQUIRE(geometryReader.parse(unskinned.data(), unskinned.size(), rebuilt, rebuiltDiag, rebuiltError));
            ObjMesh asSkinned;
            TmntPcGeometryDiagnostics asSkinnedDiag;
            std::string asSkinnedError;
            REQUIRE(!geometryReader.parse(skinned.data(), skinned.size(), asSkinned, asSkinnedDiag, asSkinnedError));
        }
        {
            // Ray1Map's layout, built field by field: 3 vertices, normals absent, 3 colours, 3 UVs, one element of one
            // triangle, no strips, the sprites count. It must end exactly at its end; one byte more must be trailing.
            std::vector<uint8_t> layout;
            auto lput32 = [&layout](uint32_t v) { for (int i = 0; i < 4; ++i) layout.push_back(uint8_t(v >> (8 * i))); };
            auto lputF = [&lput32](float f) { uint32_t b; std::memcpy(&b, &f, 4); lput32(b); };
            for (uint32_t w : {0u, 0u, 0u, 0u, 3u, 3u, 1u, 3u, 1u, 0u, 0u}) lput32(w);
            for (int i = 0; i < 9; ++i) lputF(float(i % 3));
            for (int i = 0; i < 3; ++i) lput32(0xFF102030u);
            for (int i = 0; i < 6; ++i) lputF(0.5f);
            lput32(1u);
            lput32(0u);
            for (uint16_t v : {0, 1, 2, 0, 1, 2}) { layout.push_back(uint8_t(v)); layout.push_back(0); }
            lput32(0u);  // SmoothingGroup, the 16th byte of the triangle
            lput32(0u);  // StripFlag
            lput32(0u);  // SpritesElementsCount
            REQUIRE(walkRay1MapLayout(layout) == Ray1MapStage::Exact);
            {
                // Positive control for the optimized tail: one element header, one point of size 12 (count 1,
                // size 12 + 8 = buffer size 20), element buffer size 0, with and without the 4-byte end code.
                std::vector<uint8_t> tail;
                auto t32 = [&tail](uint32_t v) { for (int i = 0; i < 4; ++i) tail.push_back(uint8_t(v >> (8 * i))); };
                t32(0xC0DE2002u);            // end code
                t32(1);                      // element count
                t32(0);                      // element header: material id
                t32(3);                      // element header: triangle count (TMNT is under PoP_SoT)
                t32(20);                     // vertex buffer size
                t32(0);                      // vertex buffer type
                t32(1);                      // point count
                t32(12);                     // point size
                for (int i = 0; i < 12; ++i) tail.push_back(0);
                t32(0);                      // element buffer size
                std::vector<uint8_t> withEnd = layout;
                withEnd.insert(withEnd.end(), tail.begin(), tail.end());
                const OptimizedTailFit fitWith = optimizedTailFit(withEnd, layout.size(), 1);
                REQUIRE(fitWith.fits && fitWith.withEndCode && fitWith.elementsMatch && fitWith.pointSize == 12);
                std::vector<uint8_t> noEnd = layout;
                noEnd.insert(noEnd.end(), tail.begin() + 4, tail.end());
                const OptimizedTailFit fitWithout = optimizedTailFit(noEnd, layout.size(), 1);
                REQUIRE(fitWithout.fits && !fitWithout.withEndCode);
                std::vector<uint8_t> extra = noEnd;
                extra.push_back(0);
                REQUIRE(!optimizedTailFit(extra, layout.size(), 1).fits);
            }
            layout.push_back(0);
            REQUIRE(walkRay1MapLayout(layout) == Ray1MapStage::Trailing);
        }
        REQUIRE(plainAfterCuttingColourAtNormals(coloured, geometryReader) == 1);
        REQUIRE(plainAfterCuttingColourAtNormals(coloured, geometryReader, 8) == 0);
        ObjMesh asIs;
        TmntPcGeometryDiagnostics asIsDiag;
        std::string asIsError;
        REQUIRE(!geometryReader.parse(coloured.data(), coloured.size(), asIs, asIsDiag, asIsError));
    }
    {
        // The entry index is the map from a device's "Entry N" to a name, so it has to be parseable and it has
        // to say the gate's answer for the two resources the walk treats differently.
        const std::string entriesJson = report.toEntriesJson();
        std::string whyEntries;
        REQUIRE(jsonWellFormed(entriesJson, whyEntries));
        REQUIRE(entriesJson.find("\"name\": \"ACT_Sample_BlackGator.gao\", \"wow\": false, \"bin\": false, "
                                 "\"stage\": \"skipped-not-bin\"}") != std::string::npos);
        REQUIRE(entriesJson.find("\"name\": \"link_target.bin\", \"wow\": false, \"bin\": true") !=
                std::string::npos);
    }
    REQUIRE(json.find("\"cross_resource\"") != std::string::npos);
    REQUIRE(report.stageOther["skipped-not-bin"] == 2);
    REQUIRE(json.find("\"levels\": []") != std::string::npos);
    REQUIRE(json.find("blocked_examples") != std::string::npos);
    size_t opens = 0, closes = 0;
    for (const char c : json) {
        if (c == '{') ++opens;
        if (c == '}') ++closes;
    }
    REQUIRE(opens == closes);
    // The validator is checked too, in both directions: accepting the report is worthless unless the two
    // shapes the hand-built writer can actually produce are rejected by it.
    std::string why;
    {
        // The validator is tested in both directions, and the rejects are the shapes this file's own
        // writer can produce: a value where a key belongs, a member with no colon, a trailing comma, a
        // second top-level value. A checker that only ever says "yes" is the thing being guarded against.
        const char* valid[] = {"{}", "[]", "{\"a\": 1}", "{\"a\": -1.5e3}", "{\"levels\": []}",
                               "{\"a\": [1, 2]}", "{\"a\": {\"b\": {\"c\": true}}}",
                               "{\"l\": [{\"n\": 1}, {\"n\": 2}]}", "{\"a\": 0.5, \"b\": [null, false]}"};
        const char* invalid[] = {"{\"a\" 1}", "{2: \"g\"}", "{\"a\": 1,", "{\"a\": 1}}", "{\"a\": [1, 2}",
                                 "{\"a\": {\"b\" 1}}", "{\"a\": 1 \"b\": 2}", "{\"a\": tru}",
                                 "{\"a\": 1, }", "{\"a\": \"unterminated}", "{\"a\": [1] [2]}",
                                 "{\"a\": 01}", "{\"a\": .5}", "{\"a\": 1e}", ""};
        std::string ignored;
        for (const char* sample : valid) REQUIRE(jsonWellFormed(sample, ignored));
        for (const char* sample : invalid) REQUIRE(!jsonWellFormed(sample, ignored));
    }
    if (!jsonWellFormed(json, why)) {
        std::cerr << "self-test: the generated report is not valid JSON: " << why << "\n";
        return 1;
    }
    std::cerr << "pc_big42_walk_host self-test: " << report.rows.size() << " rows, "
              << "stages geometry=" << report.stages["geometry"] << " decode=" << report.stages["decode"]
              << " skipped=" << report.stages["skipped-not-bin"] << ", oversized blocks "
              << report.totalOversized << ", JSON validated by the writer's own reader\n";
    // The manifest the app ships is written from these same rows, so the two have to tie without anyone
    // reading both files: one entry per grounded `_wow` row, one per refused one, and the naming aggregate
    // equal to the manifest rows it says it counted. A second writer with its own opinion is how a picker
    // ends up advertising a level the decoder refuses.
    const std::string manifest = report.toLevelsJson();
    size_t manifestGrounded = 0, manifestRefused = 0, manifestUnnamed = 0;
    for (const Row& row : report.rows) {
        if (!row.wowNamed) continue;
        if (row.stage == "ground") { ++manifestGrounded; continue; }
        if (row.stage == "skipped-not-bin") continue;
        ++manifestRefused;
        if (row.geometryRecordsHere > row.geometryRecordsNamedHere) ++manifestUnnamed;
    }
    REQUIRE(manifestGrounded == 0 && manifestRefused == 4);
    REQUIRE(manifestUnnamed == report.levelsWithUnnamedGeometry);
    REQUIRE(report.refusedLevelRows == 4 && report.levelsWithUnnamedGeometry == 1);
    REQUIRE(report.refusedLevelGeometryRecordsHere == 3);
    REQUIRE(report.refusedLevelGeometryRecordsNamed == 0);
    REQUIRE(json.find("\"geometry_naming\": {\"levels_refused\": 4, \"levels_with_unnamed_geometry_records\": 1")
            != std::string::npos);
    size_t manifestEntries = 0;
    for (size_t at = manifest.find("\"index\": "); at != std::string::npos; at = manifest.find("\"index\": ", at + 1))
        ++manifestEntries;
    REQUIRE(manifestEntries == manifestGrounded + manifestRefused);
    REQUIRE(manifest.find("\"levels_grounded\": 0") != std::string::npos);
    REQUIRE(manifest.find("\"levels_refused\": 4") != std::string::npos);
    REQUIRE(manifest.find("/tmp") == std::string::npos && manifest.find("/home") == std::string::npos);
    // The archive's manifest will have grounded rows, and the fixture's has none, so a second Report with one
    // hand-built grounded row is what exercises that branch of the writer here. Without it, the first real run
    // would be the first time anyone saw whether a grounded entry serialises at all.
    {
        Report grounded;
        Row r;
        r.index = 7;
        r.name = "0999_test_wow.bin";
        r.wowNamed = true;
        r.stage = "ground";
        r.triangles = 3;
        r.groundTriangles = 2;
        r.linkedObjects = 1;
        r.renderedObjects = 1;
        r.floorCells = 4;
        r.hasSpawn = true;
        r.measuredAxis = true;
        r.axis = 1;
        r.usable = true;
        r.storedBytes = 1024;
        r.decodedBytes = 2048;
        grounded.add(std::move(r));
        const std::string one = grounded.toLevelsJson();
        std::string oneWhy;
        if (!jsonWellFormed(one, oneWhy)) {
            std::cerr << "self-test: a manifest with one grounded level is not valid JSON: " << oneWhy << "\n";
            return 1;
        }
        REQUIRE(one.find("\"levels_grounded\": 1") != std::string::npos);
        REQUIRE(one.find("\"levels_refused\": 0") != std::string::npos);
        REQUIRE(one.find("\"0999_test_wow.bin\"") != std::string::npos);
        REQUIRE(one.find("z_up_to_y_up") != std::string::npos);
        REQUIRE(one.find("\"refused\": []") != std::string::npos);
    }
    std::string manifestWhy;
    if (!jsonWellFormed(manifest, manifestWhy)) {
        std::cerr << "self-test: the level manifest is not valid JSON: " << manifestWhy << "\n";
        return 1;
    }
    std::cout << json;
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    std::string archivePath, outPath = "-", levelsOut, entriesOut, sourceSha, sourceBytesText;
    size_t detailRows = 40, exampleRows = 40;
    bool selfTest = false;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--self-test") selfTest = true;
        else if (argument == "--out" && i + 1 < argc) outPath = argv[++i];
        else if (argument == "--source-sha256" && i + 1 < argc) sourceSha = argv[++i];
        else if (argument == "--source-bytes" && i + 1 < argc) sourceBytesText = argv[++i];
        else if (argument == "--only-biggest" && i + 1 < argc) detailRows = std::stoul(argv[++i]);
        else if (argument == "--examples" && i + 1 < argc) exampleRows = std::stoul(argv[++i]);
        else if (argument == "--levels-out" && i + 1 < argc) levelsOut = argv[++i];
        else if (argument == "--entries-out" && i + 1 < argc) entriesOut = argv[++i];
        else if (argument == "-h" || argument == "--help") {
            std::cout << "usage: tmnt_pc_big42_walk_host <turtles.bf> [--out report.json] [--source-sha256 h]\n"
                         "       [--source-bytes n] [--only-biggest 40] [--examples 40]\n"
                         "       [--levels-out manifest.json] [--entries-out entries.json]\n"                         "       tmnt_pc_big42_walk_host --self-test   (no game data needed)\n";
            return 0;
        } else if (!argument.empty() && argument[0] == '-') {
            std::cerr << "unknown argument: " << argument << "\n";
            return 2;
        } else {
            archivePath = argument;
        }
    }
    if (selfTest) return runSelfTest();
    if (archivePath.empty()) {
        std::cerr << "give an archive to measure, or --self-test, or --help\n";
        return 2;
    }

    const int fd = ::open(archivePath.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        std::cerr << "cannot open the archive read-only\n";
        return 2;
    }
    TmntBig42Reader reader;
    std::string error;
    if (!reader.openFd(fd, UINT64_MAX, error)) {
        ::close(fd);
        std::cerr << "open failed: " << error << "\n";
        return 1;
    }
    ::close(fd);
    TmntBig42Index index;
    if (!reader.readIndex(index, error)) {
        std::cerr << "index failed: " << error << "\n";
        return 1;
    }

    Report report;
    report.sourceSha256 = sourceSha;
    if (!sourceBytesText.empty()) report.sourceBytes = std::stoull(sourceBytesText);
    report.entriesListed = static_cast<uint32_t>(index.entries.size());
    report.entriesValid = index.validDataRanges;
    for (const auto& entry : index.entries) {
        const std::string name = fileNameOf(entry.name.empty() ? entry.path : entry.name);
        if (endsWithBin(name)) ++report.binEntries;
        if (hasWowInName(name)) ++report.wowEntries;
        Row row = measureOne(reader, entry);
        report.add(std::move(row));
    }
    // The refused levels are walked a second time against the archive's own key map. This pass reads the
    // archive again, so it is the slow half of the run, and it is here because the only answer that matters is
    // what the resolver recovers on real data — no local machine has the archive to ask.
    runLinkPass(reader, index, report);
    const std::string json = report.toJson(detailRows, exampleRows);
    if (outPath == "-") {
        std::cout << json;
    } else {
        std::ofstream out(outPath, std::ios::binary);
        out << json;
        if (!out.good()) {
            std::cerr << "cannot write " << outPath << "\n";
            return 1;
        }
        std::cerr << "wrote " << json.size() << " bytes of report\n";
    }
    if (!levelsOut.empty()) {
        const std::string manifest = report.toLevelsJson();
        std::ofstream out(levelsOut, std::ios::binary);
        out << manifest;
        if (!out.good()) {
            std::cerr << "cannot write " << levelsOut << "\n";
            return 1;
        }
        std::cerr << "wrote " << manifest.size() << " bytes of level manifest\n";
    }
    if (!entriesOut.empty()) {
        const std::string entries = report.toEntriesJson();
        std::ofstream out(entriesOut, std::ios::binary);
        out << entries;
        if (!out.good()) {
            std::cerr << "cannot write " << entriesOut << "\n";
            return 1;
        }
        std::cerr << "wrote " << entries.size() << " bytes of entry index\n";
    }
    // Exit code is a statement about the *archive*, not about the pipeline: 0 when every listed entry has a
    // validated data range, 3 otherwise, which is the same contract tmnt_pc_big42_probe keeps.
    return index.entriesComplete && index.validDataRanges == index.entries.size() ? 0 : 3;
}
