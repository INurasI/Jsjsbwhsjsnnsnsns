#include "resources/tmnt_pc_geometry_color_section.h"
#include "resources/tmnt_pc_geometry_reader.h"
#include "resources/tmnt_pc_indexed_texture_reader.h"
#include "resources/tmnt_pc_material_reader.h"
#include "resources/tmnt_pc_scene_reader.h"

#include <cassert>
#include <cmath>
#include <map>
#include <tuple>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

using namespace tmnt::resources;

static void put32(std::vector<uint8_t>& out, uint32_t value) {
    out.push_back(static_cast<uint8_t>(value));
    out.push_back(static_cast<uint8_t>(value >> 8));
    out.push_back(static_cast<uint8_t>(value >> 16));
    out.push_back(static_cast<uint8_t>(value >> 24));
}
static void put16(std::vector<uint8_t>& out, uint16_t value) {
    out.push_back(static_cast<uint8_t>(value));
    out.push_back(static_cast<uint8_t>(value >> 8));
}
static void putFloat(std::vector<uint8_t>& out, float value) {
    uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    put32(out, bits);
}
static void set32(std::vector<uint8_t>& out, size_t at, uint32_t value) {
    assert(at + 4 <= out.size());
    for (unsigned i = 0; i < 4; ++i) out[at + i] = static_cast<uint8_t>(value >> (i * 8));
}

// The record builder follows Ray1Map's GEO_GeometricObject order (Jade PC, TMNT): the 40-byte header (words 0..9),
// a ponderation block when the code word has the 0xC0DE2002 bits, the normal flag, positions, normals when
// flagged, colours when the colour flag is set, UVs, element headers (triangle count, material), 16-byte
// triangles, the strip flag, the sprites count and an optional optimized PC object. Words 2 and 3 are not read.
struct RecordSpec {
    uint32_t type = 1;
    uint32_t revision = 13;
    std::vector<float> positions{0, 0, 0, 1, 0, 0, 0, 1, 0};
    bool normalFlag = false;
    std::vector<float> normals;
    bool hasColours = false;
    uint32_t colourCount = 0;
    std::vector<uint32_t> colours;
    std::vector<float> uvs{0, 0, 1, 0, 0, 1};
    uint32_t code = 0;
    std::vector<uint8_t> ponderation;
    std::vector<std::pair<uint32_t, uint32_t>> elements{{1, 0}};  // (triangle count, material)
    std::vector<uint16_t> triangles{0, 1, 2, 0, 1, 2};            // six indices per triangle
    uint32_t stripFlag = 0;
    uint32_t sprites = 0;
    std::vector<uint8_t> tail;
};

static std::vector<uint8_t> buildRecord(const RecordSpec& r) {
    std::vector<uint8_t> out;
    put32(out, r.type);
    put32(out, r.revision);
    put32(out, 3u);
    put32(out, 6u);
    put32(out, uint32_t(r.positions.size() / 3));  // vertex count
    put32(out, r.colourCount);
    put32(out, r.hasColours ? 1u : 0u);
    put32(out, uint32_t(r.uvs.size() / 2));
    put32(out, uint32_t(r.elements.size()));
    put32(out, r.code);
    out.insert(out.end(), r.ponderation.begin(), r.ponderation.end());
    put32(out, r.normalFlag ? 1u : 0u);
    for (float v : r.positions) putFloat(out, v);
    if (r.normalFlag)
        for (float v : r.normals) putFloat(out, v);
    if (r.hasColours)
        for (uint32_t c : r.colours) put32(out, c);
    for (float v : r.uvs) putFloat(out, v);
    for (const auto& e : r.elements) {
        put32(out, e.first);
        put32(out, e.second);
    }
    for (size_t i = 0; i + 6 <= r.triangles.size(); i += 6) {
        for (size_t k = 0; k < 6; ++k) put16(out, r.triangles[i + k]);
        put32(out, 0u);  // smoothing group
    }
    put32(out, r.stripFlag);
    put32(out, r.sprites);
    out.insert(out.end(), r.tail.begin(), r.tail.end());
    return out;
}

static std::vector<uint8_t> geometryPayload() { return buildRecord(RecordSpec{}); }

// Ray1Map's optimized PC object: element headers (material, triangle count), a vertex buffer whose size counts
// from its type word onward, and an element buffer. `elementCount` is written as the object's own count.
static std::vector<uint8_t> optimizedTail(uint32_t elementCount, uint32_t bufferSizeOverride = 0) {
    std::vector<uint8_t> t;
    put32(t, elementCount);
    for (uint32_t e = 0; e < elementCount; ++e) {
        put32(t, 0u);  // material
        put32(t, 1u);  // triangle count
    }
    const uint32_t points = 1, pointSize = 20;  // one vertex with its UV, the common archive shape
    put32(t, bufferSizeOverride != 0 ? bufferSizeOverride : 8u + points * pointSize);
    put32(t, 0u);  // vertex buffer type
    put32(t, points);
    put32(t, pointSize);
    for (uint32_t i = 0; i < points * pointSize; ++i) t.push_back(0);
    put32(t, 0u);  // element buffer size
    return t;
}

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK failed: " #cond "\n"; \
            std::abort();                                                        \
        }                                                                        \
    } while (0)

static bool nearly(float a, float b) { return std::fabs(a - b) < 1e-5f; }

// Parses and insists on success; returns the mesh.
static ObjMesh parseOk(const std::vector<uint8_t>& bytes, TmntPcGeometryDiagnostics& diagnostics) {
    TmntPcGeometryReader reader;
    ObjMesh mesh;
    std::string error;
    const bool ok = reader.parse(bytes.data(), bytes.size(), mesh, diagnostics, error);
    if (!ok) std::cerr << "unexpected refusal: " << error << "\n";
    CHECK(ok);
    return mesh;
}

// Parses and insists on refusal, with the header mask the test expects (0 for a refusal after the header stage).
static void expectRefused(const std::vector<uint8_t>& bytes, uint32_t causes) {
    TmntPcGeometryReader reader;
    ObjMesh mesh;
    TmntPcGeometryDiagnostics diagnostics;
    std::string error;
    const bool ok = reader.parse(bytes.data(), bytes.size(), mesh, diagnostics, error);
    CHECK(!ok);
    CHECK(diagnostics.headerRejectCauses == causes);
    CHECK(mesh.vertices.empty());
    CHECK(!error.empty());
}

static void testPlainRecord() {
    const auto bytes = geometryPayload();
    CHECK(bytes.size() == 136);  // header 40, normal flag 4, positions 36, UVs 24, element 8, triangle 16, strip 4, sprites 4
    TmntPcGeometryDiagnostics diagnostics;
    const ObjMesh mesh = parseOk(bytes, diagnostics);
    CHECK(mesh.triangleCount == 1 && mesh.sourceVertexCount == 3);
    CHECK(mesh.vertices.size() == 18);
    CHECK(mesh.textureCoordinates.size() == 3);
    CHECK(nearly(mesh.textureCoordinates[1][0], 1.0f) && nearly(mesh.textureCoordinates[2][1], 1.0f));
    CHECK(mesh.geometryGroups.size() == 1);
    CHECK(mesh.geometryGroups[0].firstTriangle == 0 && mesh.geometryGroups[0].triangleCount == 1);
    CHECK(mesh.geometryGroups[0].sourceMaterialSlot == 0);
    CHECK(!mesh.hasVertexColors && mesh.colors.empty());
    CHECK(diagnostics.opaqueTailBytes == 0);
    CHECK(diagnostics.headerRejectCauses == 0);
    CHECK(mesh.boundsMin[0] == 0 && mesh.boundsMax[0] == 1);
    CHECK(mesh.boundsMin[1] == 0 && mesh.boundsMax[1] == 1);
    // the face normal of the triangle in the XY plane is +Z, computed from the positions
    CHECK(nearly(mesh.vertices[5], 1.0f));
}

static void testNormalSectionSkipped() {
    RecordSpec spec;
    spec.normalFlag = true;
    spec.normals = {9, 9, 9, 9, 9, 9, 9, 9, 9};  // values that must not reach the face normal
    TmntPcGeometryDiagnostics diagnostics;
    const ObjMesh mesh = parseOk(buildRecord(spec), diagnostics);
    CHECK(mesh.vertices.size() == 18);
    CHECK(nearly(mesh.vertices[3], 0.0f) && nearly(mesh.vertices[4], 0.0f) && nearly(mesh.vertices[5], 1.0f));
    CHECK(nearly(mesh.vertices[6], 1.0f));  // the second corner, 6 floats per corner, keeps its position
}

static void testColoursRead() {
    RecordSpec spec;
    spec.hasColours = true;
    spec.colourCount = 3;
    spec.colours = {0x44332211u, 0x88776655u, 0xFFEEDDCCu};  // red in the low byte
    TmntPcGeometryDiagnostics diagnostics;
    const ObjMesh mesh = parseOk(buildRecord(spec), diagnostics);
    CHECK(mesh.hasVertexColors);
    CHECK(mesh.colors.size() == 3);
    CHECK(nearly(mesh.colors[0][0], 0x11 / 255.0f) && nearly(mesh.colors[0][3], 0x44 / 255.0f));
    CHECK(nearly(mesh.colors[1][0], 0x55 / 255.0f) && nearly(mesh.colors[1][3], 0x88 / 255.0f));
    CHECK(mesh.vertices.size() == 18 && mesh.textureCoordinates.size() == 3);
    // The colour-taking entry point reads the same colours; it does not change what the record means.
    TmntPcGeometryReader reader;
    ObjMesh viaSection;
    std::string error;
    const auto bytes = buildRecord(spec);
    CHECK(reader.parseWithColorSection(bytes.data(), bytes.size(), viaSection, diagnostics, error));
    CHECK(viaSection.colors.size() == 3 && nearly(viaSection.colors[1][0], 0x55 / 255.0f));

    // A colour array longer than the vertex count is what the header declares; its extra entries are read and skipped.
    RecordSpec longer = spec;
    longer.colourCount = 4;
    longer.colours.push_back(0x00000000u);
    const ObjMesh longerMesh = parseOk(buildRecord(longer), diagnostics);
    CHECK(longerMesh.colors.size() == 3 && nearly(longerMesh.colors[2][0], 0xCC / 255.0f));
}

static void testColourRefusals() {
    RecordSpec fewer;
    fewer.hasColours = true;
    fewer.colourCount = 2;
    fewer.colours = {1, 2};
    expectRefused(buildRecord(fewer), TmntPcGeometryDiagnostics::kCauseColors);

    RecordSpec flagOnly;
    flagOnly.hasColours = true;  // flag set, no colour count behind it
    expectRefused(buildRecord(flagOnly), TmntPcGeometryDiagnostics::kCauseColors);
}

static void testHeaderRefusals() {
    RecordSpec revision;
    revision.revision = 12;
    expectRefused(buildRecord(revision), TmntPcGeometryDiagnostics::kCauseTypeOrRevision);

    RecordSpec type;
    type.type = 2;
    expectRefused(buildRecord(type), TmntPcGeometryDiagnostics::kCauseTypeOrRevision);

    RecordSpec noVertices;
    noVertices.positions.clear();
    noVertices.triangles.clear();
    noVertices.elements.clear();
    noVertices.elements.push_back({0, 0});  // keeps the group count valid; the vertex count is the refusal
    expectRefused(buildRecord(noVertices), TmntPcGeometryDiagnostics::kCauseVertexCount);

    RecordSpec noGroups;
    noGroups.elements.clear();
    expectRefused(buildRecord(noGroups), TmntPcGeometryDiagnostics::kCauseGroupCount);

    // The sentinel that the actor records carry where the group count is read: refused on the count alone,
    // without an allocation of that many element headers.
    auto sentinel = geometryPayload();
    for (int i = 0; i < 4; ++i) sentinel[32 + size_t(i)] = uint8_t(0xF0CEFACEu >> (8 * i));
    expectRefused(sentinel, TmntPcGeometryDiagnostics::kCauseGroupCount);

    // Every static condition that fires is named, not only the first: a wrong revision and a zero group count.
    auto two = geometryPayload();
    two[4] = 12;
    for (int i = 0; i < 4; ++i) two[32 + size_t(i)] = 0;
    expectRefused(two, TmntPcGeometryDiagnostics::kCauseTypeOrRevision | TmntPcGeometryDiagnostics::kCauseGroupCount);

    // A record shorter than its header is refused before any header word is trusted.
    auto shortRecord = geometryPayload();
    shortRecord.resize(43);
    expectRefused(shortRecord, TmntPcGeometryDiagnostics::kCauseHeaderTooShort);

    // The published header words describe what was read, whatever the refusal.
    TmntPcGeometryReader reader;
    ObjMesh mesh;
    TmntPcGeometryDiagnostics diagnostics;
    std::string error;
    auto metadata = geometryPayload();
    for (int i = 0; i < 4; ++i) metadata[36 + size_t(i)] = uint8_t(7u >> (8 * i));
    CHECK(reader.parse(metadata.data(), metadata.size(), mesh, diagnostics, error) == true);
    CHECK(diagnostics.headerMetadata == 7u && diagnostics.headerGroupCount == 1u && diagnostics.headerHasColors == 0u);
}

static void testPostHeaderRefusals() {
    RecordSpec strips;
    strips.stripFlag = 1;  // strip data is not read here: refused rather than guessed at
    expectRefused(buildRecord(strips), TmntPcGeometryDiagnostics::kCauseMetadata);

    RecordSpec position;
    position.triangles = {3, 1, 2, 0, 1, 2};  // index equal to the vertex count
    expectRefused(buildRecord(position), 0);

    RecordSpec uv;
    uv.triangles = {0, 1, 2, 3, 1, 2};  // UV index equal to the UV count
    expectRefused(buildRecord(uv), 0);

    // Truncation after the header: refused, and no header cause is recorded for it.
    auto truncated = geometryPayload();
    truncated.resize(127);
    expectRefused(truncated, 0);

    // A success after a refusal does not inherit the refusal's cause bits.
    TmntPcGeometryDiagnostics diagnostics;
    parseOk(geometryPayload(), diagnostics);
    CHECK(diagnostics.headerRejectCauses == 0);
}

static void testOptimizedTail() {
    RecordSpec spec;
    spec.tail = optimizedTail(1);
    TmntPcGeometryDiagnostics diagnostics;
    const ObjMesh mesh = parseOk(buildRecord(spec), diagnostics);
    CHECK(mesh.triangleCount == 1);
    CHECK(diagnostics.opaqueTailBytes == spec.tail.size());
    CHECK(spec.tail.size() == 52);

    // The object's element count must match the record's element count.
    RecordSpec mismatched;
    mismatched.tail = optimizedTail(2);
    expectRefused(buildRecord(mismatched), TmntPcGeometryDiagnostics::kCauseMetadata);

    // The object must end exactly where the record does.
    RecordSpec extra;
    extra.tail = optimizedTail(1);
    extra.tail.push_back(0);
    expectRefused(buildRecord(extra), TmntPcGeometryDiagnostics::kCauseMetadata);

    // The vertex buffer size counts from its type word; a size that disagrees with the points is refused.
    RecordSpec badBuffer;
    badBuffer.tail = optimizedTail(1, 27);
    expectRefused(buildRecord(badBuffer), TmntPcGeometryDiagnostics::kCauseMetadata);
}

static void testSkinnedRecord() {
    // Code word with the 0xC0DE2002 bits: a ponderation block precedes the normal flag. It is skipped, and the
    // bind-pose geometry that follows is read exactly as the plain record is.
    RecordSpec skinned;
    skinned.code = 0xC0DE2002u;
    put16(skinned.ponderation, 0);  // flags
    put16(skinned.ponderation, 1);  // one list
    put16(skinned.ponderation, 0);  // matrix index
    put16(skinned.ponderation, 3);  // three weights
    for (int i = 0; i < 68; ++i) skinned.ponderation.push_back(0);  // Jade_Matrix: 16 floats and a type word
    for (int i = 0; i < 3; ++i) put32(skinned.ponderation, 0u);     // one weight each
    TmntPcGeometryDiagnostics diagnostics;
    const ObjMesh plain = parseOk(geometryPayload(), diagnostics);
    const ObjMesh bound = parseOk(buildRecord(skinned), diagnostics);
    CHECK(bound.vertices == plain.vertices);
    CHECK(bound.textureCoordinates == plain.textureCoordinates);
    CHECK(diagnostics.headerRejectCauses == 0);

    // A ponderation cut short is refused after the header, with no header cause.
    auto cut = buildRecord(skinned);
    cut.resize(40 + 4 + 40);
    expectRefused(cut, 0);
}

// The ponderation weights are kept per expanded vertex: bone i16, weight count u16, a 68-byte matrix, then one u32
// per weight with the vertex index in the low half and the upper half of a float32 weight in the high half.
static uint32_t weightWord(uint32_t vertex, uint32_t floatBits) {
    return (floatBits & 0xFFFF0000u) | (vertex & 0xFFFFu);
}

static void putList(std::vector<uint8_t>& out, uint16_t bone, const std::vector<uint32_t>& words) {
    put16(out, bone);
    put16(out, uint16_t(words.size()));
    for (int i = 0; i < 68; ++i) out.push_back(0);
    for (uint32_t w : words) put32(out, w);
}

static void testSkinWeights() {
    // Three vertices, one triangle. Bone 5 weights vertices 0 and 1 (1.0 and 0.25); bone 7 weights vertices 1
    // and 2 (0.75 and 1.0). Every drawn corner therefore keeps its own influences in list order.
    const uint32_t one = 0x3F800000u, quarter = 0x3E800000u, threeQuarters = 0x3F400000u;
    RecordSpec weighted;
    weighted.code = 0xC0DE2002u;
    put16(weighted.ponderation, 0);  // flags
    put16(weighted.ponderation, 2);  // two lists
    putList(weighted.ponderation, 5, {weightWord(0, one), weightWord(1, quarter)});
    putList(weighted.ponderation, 7, {weightWord(1, threeQuarters), weightWord(2, one)});
    TmntPcGeometryDiagnostics diagnostics;
    const ObjMesh plain = parseOk(geometryPayload(), diagnostics);
    // Vertex 2 has no weight, so the skin stays unset and the geometry is still read as the plain record.
    RecordSpec unweighted = weighted;
    unweighted.ponderation.clear();
    put16(unweighted.ponderation, 0);
    put16(unweighted.ponderation, 1);
    putList(unweighted.ponderation, 5, {weightWord(0, one), weightWord(1, quarter)});
    const ObjMesh partial = parseOk(buildRecord(unweighted), diagnostics);
    CHECK(partial.vertices == plain.vertices);
    CHECK(partial.boneIndices.empty());
    CHECK(partial.boneWeights.empty());

    const ObjMesh skinned = parseOk(buildRecord(weighted), diagnostics);
    CHECK(skinned.vertices == plain.vertices);
    CHECK(skinned.boneIndices.size() == 3);
    CHECK(skinned.boneWeights.size() == 3);
    if (skinned.boneIndices.size() == 3 && skinned.boneWeights.size() == 3) {
        CHECK((skinned.boneIndices[0] == std::array<uint16_t, 4>{5, 0, 0, 0}));
        CHECK((skinned.boneWeights[0] == std::array<float, 4>{1.0f, 0.0f, 0.0f, 0.0f}));
        CHECK((skinned.boneIndices[1] == std::array<uint16_t, 4>{5, 7, 0, 0}));
        CHECK((skinned.boneWeights[1] == std::array<float, 4>{0.25f, 0.75f, 0.0f, 0.0f}));
        CHECK((skinned.boneIndices[2] == std::array<uint16_t, 4>{7, 0, 0, 0}));
        CHECK((skinned.boneWeights[2] == std::array<float, 4>{1.0f, 0.0f, 0.0f, 0.0f}));
    }

    // A weight that names a vertex the record does not have, or is not a number, refuses the record.
    RecordSpec outOfRange = weighted;
    outOfRange.ponderation.clear();
    put16(outOfRange.ponderation, 0);
    put16(outOfRange.ponderation, 1);
    putList(outOfRange.ponderation, 5, {weightWord(9, one)});
    expectRefused(buildRecord(outOfRange), 0);
    RecordSpec notNumber = outOfRange;
    notNumber.ponderation.clear();
    put16(notNumber.ponderation, 0);
    put16(notNumber.ponderation, 1);
    putList(notNumber.ponderation, 5, {weightWord(0, 0x7FC00000u)});
    expectRefused(buildRecord(notNumber), 0);
}

static std::vector<uint8_t> gaoPayload(uint32_t geometryKey, uint32_t materialKey) {
    const std::string name = "Triangle.gao";
    const uint32_t nameBytes = static_cast<uint32_t>(name.size() + 1);
    const size_t linkOffset = nameBytes + 122;
    std::vector<uint8_t> out(linkOffset + 8, 0);
    std::memcpy(out.data(), ".gao", 4);
    set32(out, 4, 13);
    set32(out, 8, 8);
    set32(out, 12, 0x17100);
    set32(out, 16, nameBytes);
    std::memcpy(out.data() + 20, name.data(), name.size());
    out[20 + name.size()] = 0;
    const size_t matrixOffset = nameBytes + 30;
    const float matrix[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 10,20,30,0};
    for (size_t i = 0; i < 16; ++i) {
        uint32_t bits;
        std::memcpy(&bits, &matrix[i], sizeof(bits));
        set32(out, matrixOffset + i * 4, bits);
    }
    set32(out, linkOffset, geometryKey);
    set32(out, linkOffset + 4, materialKey);
    return out;
}

static void appendEntry(std::vector<uint8_t>& out, uint32_t key,
                        const std::vector<uint8_t>& payload) {
    put32(out, static_cast<uint32_t>(payload.size()));
    put32(out, TmntPcFileEntryReader::kObservedMagic);
    put32(out, key);
    out.insert(out.end(), payload.begin(), payload.end());
}

static void testScene() {
    constexpr uint32_t kGaoKey = 0x10001234;
    constexpr uint32_t kGeometryKey = 0x10001235;
    constexpr uint32_t kMaterialKey = 0x2c001234;
    std::vector<uint8_t> stream;
    appendEntry(stream, kGaoKey, gaoPayload(kGeometryKey, kMaterialKey));
    appendEntry(stream, kGeometryKey, geometryPayload());
    std::vector<uint8_t> materialPack(16, 0);
    set32(materialPack, 0, 4);
    set32(materialPack, 8, 1);
    constexpr uint32_t kMaterialRecordKey = 0x12345678;
    constexpr uint32_t kTextureKey = 0x76543210;
    constexpr uint32_t kPaletteKey = 0x24681357;
    set32(materialPack, 12, kMaterialRecordKey);
    appendEntry(stream, kMaterialKey, materialPack);
    std::vector<uint8_t> materialRecord(71, 0);
    set32(materialRecord, 0, TmntPcMaterialReader::kMaterialRecordType);
    set32(materialRecord, 4, TmntPcMaterialReader::kObservedMaterialVersion);
    set32(materialRecord, 67, kTextureKey);
    appendEntry(stream, kMaterialRecordKey, materialRecord);
    std::vector<uint8_t> textureDescriptor(TmntPcIndexedTextureReader::kDescriptorBytes, 0);
    set32(textureDescriptor, 0, kTextureKey);
    set32(textureDescriptor, 44, 2);
    set32(textureDescriptor, 48, 2);
    set32(textureDescriptor, 52, 0);
    set32(textureDescriptor, 56, kPaletteKey);
    appendEntry(stream, kTextureKey, textureDescriptor);
    auto texturePixels = textureDescriptor;
    texturePixels.insert(texturePixels.end(), {0, 1, 2, 3});
    appendEntry(stream, kTextureKey, texturePixels);
    std::vector<uint8_t> palette(TmntPcIndexedTextureReader::kPaletteRecordBytes, 0);
    set32(palette, 0, kPaletteKey);
    appendEntry(stream, kPaletteKey, palette);

    TmntPcSceneReader reader;
    ObjMesh mesh;
    TmntPcSceneDiagnostics diagnostics;
    std::string error;
    assert(reader.decodeStaticGeometry(stream.data(), stream.size(), mesh, diagnostics, error));
    // The combination census, one step below the walk: a record that trips a single check and a record that
    // trips two are counted as one mask each, and only the single-check kind is a population a reader change
    // could open on its own. Pinning it here means the archive's `*_reject_alone` numbers are a defined
    // quantity rather than something the reporting tool invented.
    {
        std::vector<uint8_t> sigStream;
        appendEntry(sigStream, 0x10001240u, gaoPayload(0x10002001u, kMaterialKey));
        appendEntry(sigStream, 0x10001241u, gaoPayload(0x10002002u, kMaterialKey));
        std::vector<uint8_t> coloursOnly = geometryPayload();
        set32(coloursOnly, 24, 1u);  // hasColors, and nothing else out of line
        appendEntry(sigStream, 0x10002001u, coloursOnly);
        std::vector<uint8_t> threeCauses = geometryPayload();
        set32(threeCauses, 24, 1u);   // hasColors
        set32(threeCauses, 32, 0u);   // groupCount zero
        set32(threeCauses, 36, 5u);   // code word without the skinning bits: not a refusal of its own
        appendEntry(sigStream, 0x10002002u, threeCauses);
        ObjMesh sigMesh;
        TmntPcSceneDiagnostics sigDiag;
        std::string sigError;
        reader.decodeStaticGeometry(sigStream.data(), sigStream.size(), sigMesh, sigDiag, sigError);
        assert(sigDiag.geometryParseFailures == 2);
        assert(sigDiag.rejectedGeometrySignatures[8u] == 1);
        assert(sigDiag.rejectedGeometrySignatures[8u | 32u] == 1);
        assert(sigDiag.rejectedGeometryAlone[3] == 1);  // kCauseColors is bit 3
        assert(sigDiag.rejectedGeometryAlone[5] == 0 && sigDiag.rejectedGeometryAlone[6] == 0);
        assert(sigDiag.rejectedGeometryCauses[3] == 2 && sigDiag.rejectedGeometryCauses[5] == 1);
    }
    assert(diagnostics.fileEntries == 7);
    assert(diagnostics.version13Objects == 1);
    assert(diagnostics.linkedObjects == 1 && diagnostics.renderedObjects == 1);
    assert(diagnostics.triangles == 1 && mesh.vertices.size() == 18);
    assert(mesh.textureCoordinates.size() == 3);
    assert(mesh.geometryGroups.size() == 1 && mesh.geometryGroups[0].sourceMaterialSlot == 0);
    assert(mesh.geometryGroups[0].hasCandidateMaterialKey);
    assert(mesh.geometryGroups[0].candidateMaterialKey == kMaterialRecordKey);
    assert(mesh.geometryGroups[0].hasCandidateIndexedTexture);
    assert(mesh.geometryGroups[0].candidateTextureKey == kTextureKey);
    assert(mesh.geometryGroups[0].candidatePaletteKey == kPaletteKey);
    assert(mesh.geometryGroups[0].candidateTextureWidth == 2);
    assert(mesh.geometryGroups[0].candidateTextureHeight == 2);
    assert(mesh.geometryGroups[0].candidateTextureIndexBytes == 4);
    assert(mesh.geometryGroups[0].hasRetainedIndexedTexture);
    assert(mesh.geometryGroups[0].indexedTextureCandidateIndex == 0);
    assert(mesh.indexedTextureCandidates.size() == 1);
    assert(mesh.indexedTextureCandidates[0].indices == std::vector<uint8_t>({0, 1, 2, 3}));
    assert(mesh.indexedTextureCandidates[0].paletteBytes[0] == 0);
    assert(mesh.indexedTextureCandidates[0].mipLevels.size() == 1);
    assert(diagnostics.indexedTexturesRetained == 1);
    assert(diagnostics.retainedTextureIndexBytes == 4);
    assert(diagnostics.supportedMaterialPacks == 1);
    assert(diagnostics.groupMaterialKeysCandidateResolved == 1);
    assert(diagnostics.indexedTextureCandidateAttempts == 1);
    assert(diagnostics.groupIndexedTextureCandidates == 1);
    assert(mesh.boundsMin[0] == 10 && mesh.boundsMax[0] == 11);
    assert(mesh.boundsMin[1] == 20 && mesh.boundsMax[1] == 21);
    assert(mesh.boundsMin[2] == 30 && mesh.boundsMax[2] == 30);

    // A slot outside the supported zero-based key-array range remains raw only.
    auto outOfRangeGeometry = geometryPayload();
    set32(outOfRangeGeometry, 108, 1);
    std::vector<uint8_t> outOfRangeStream;
    appendEntry(outOfRangeStream, kGaoKey, gaoPayload(kGeometryKey, kMaterialKey));
    appendEntry(outOfRangeStream, kGeometryKey, outOfRangeGeometry);
    appendEntry(outOfRangeStream, kMaterialKey, materialPack);
    assert(reader.decodeStaticGeometry(outOfRangeStream.data(), outOfRangeStream.size(),
                                       mesh, diagnostics, error));
    assert(mesh.geometryGroups.size() == 1);
    assert(mesh.geometryGroups[0].sourceMaterialSlot == 1);
    assert(!mesh.geometryGroups[0].hasCandidateMaterialKey);
    assert(diagnostics.groupMaterialKeysCandidateUnresolved == 1);

    // An unresolved key must not be reinterpreted as geometry.
    set32(stream, 12 + (13 + 122), 0xdeadbeef);
    mesh = ObjMesh{};
    diagnostics = TmntPcSceneDiagnostics{};
    assert(!reader.decodeStaticGeometry(stream.data(), stream.size(), mesh, diagnostics, error));
    assert(mesh.vertices.empty());
    // …while the refusal still reports what it walked past: seven FileEntry records and the objects they
    // linked, because "no supported linked PC static geometry" has to be distinguishable from "this is not a
    // scene at all". The mesh is empty on purpose; the counts are not.
    assert(diagnostics.fileEntries == 7);
    assert(diagnostics.version13Objects >= 1);
    assert(diagnostics.renderedObjects == 0);

    // A key shared by a geometry record and a foreign sibling must not cost the level its geometry.
    std::vector<uint8_t> siblingShared;
    appendEntry(siblingShared, kGaoKey, gaoPayload(kGeometryKey, kMaterialKey));
    appendEntry(siblingShared, kGeometryKey, geometryPayload());
    appendEntry(siblingShared, kGeometryKey, std::vector<uint8_t>(16, 0));  // same key, type 0
    set32(siblingShared, siblingShared.size() - 16, 9);                     // a record type nobody reads
    appendEntry(siblingShared, kMaterialKey, materialPack);
    mesh = ObjMesh{};
    diagnostics = TmntPcSceneDiagnostics{};
    assert(reader.decodeStaticGeometry(siblingShared.data(), siblingShared.size(), mesh, diagnostics, error));
    assert(mesh.vertices.size() == 18);
    assert(diagnostics.renderedObjects == 1);

    // A GAO that names no material still names its own geometry, so the object is drawn untextured instead of
    // dropped: "no material" and "no object" are different statements, and the second is the one that would
    // cost a walkable level its floor. The archive put 63 refused levels in exactly this shape — a type-1
    // record their own GAOs name, assembled into nothing.
    std::vector<uint8_t> noMaterial;
    appendEntry(noMaterial, kGaoKey, gaoPayload(kGeometryKey, 0));
    appendEntry(noMaterial, kGeometryKey, geometryPayload());
    mesh = ObjMesh{};
    diagnostics = TmntPcSceneDiagnostics{};
    assert(reader.decodeStaticGeometry(noMaterial.data(), noMaterial.size(), mesh, diagnostics, error));
    assert(diagnostics.renderedObjects == 1);
    assert(diagnostics.gaoWithoutMaterialLink == 1);
    // Nothing was referenced, so nothing dangled: the unresolved-reference count is for a key that names no
    // pack, and folding "no key" into it would make the two indistinguishable in a report.
    assert(diagnostics.materialReferencesUnresolvedLocally == 0);
    assert(diagnostics.geometryRecordsNamedHere == 1);

    // …while a GAO whose geometry link is the "none" sentinel stays skipped. That is the case the rule above
    // must not be read as covering: the object has no geometry to name, and inventing one from the records
    // sitting nearby is the guess this reader refuses.
    std::vector<uint8_t> noGeometry;
    appendEntry(noGeometry, kGaoKey, gaoPayload(0xffffffffu, kMaterialKey));
    appendEntry(noGeometry, kGeometryKey, geometryPayload());
    mesh = ObjMesh{};
    diagnostics = TmntPcSceneDiagnostics{};
    assert(!reader.decodeStaticGeometry(noGeometry.data(), noGeometry.size(), mesh, diagnostics, error));
    assert(diagnostics.gaoWithoutGeometryLink == 1);
    assert(diagnostics.renderedObjects == 0);
    assert(diagnostics.geometryRecordsHere == 1 && diagnostics.geometryRecordsNamedHere == 0);
    // Two records of the same key *and* type stay refused, because there is no fact in the stream that
    // picks one; this is the half of the change that must not be widened by the next person.
    std::vector<uint8_t> genuinelyAmbiguous;
    appendEntry(genuinelyAmbiguous, kGaoKey, gaoPayload(kGeometryKey, kMaterialKey));
    appendEntry(genuinelyAmbiguous, kGeometryKey, geometryPayload());
    appendEntry(genuinelyAmbiguous, kGeometryKey, geometryPayload());
    mesh = ObjMesh{};
    diagnostics = TmntPcSceneDiagnostics{};
    assert(!reader.decodeStaticGeometry(genuinelyAmbiguous.data(), genuinelyAmbiguous.size(), mesh,
                                        diagnostics, error));
    assert(mesh.vertices.empty());
    assert(diagnostics.linkedObjects == 0);
    assert(diagnostics.fileEntries == 3);
    // What the ambiguity is *not*: both records here carry the key the GAO names, so the level is not short
    // of a name, it is short of a tie-breaker. The archive walk reports these two counts per refused level,
    // and the fixture has to be able to tell the two shapes apart.
    assert(diagnostics.geometryRecordsHere == 2);
    assert(diagnostics.geometryRecordsNamedHere == 2);

    // Material keys can be global and absent from this one FileEntry stream;
    // they must not prevent a directly resolved geometry preview.
    std::vector<uint8_t> withoutLocalMaterial;
    appendEntry(withoutLocalMaterial, kGaoKey, gaoPayload(kGeometryKey, kMaterialKey));
    appendEntry(withoutLocalMaterial, kGeometryKey, geometryPayload());
    assert(reader.decodeStaticGeometry(withoutLocalMaterial.data(), withoutLocalMaterial.size(),
                                       mesh, diagnostics, error));
    assert(diagnostics.renderedObjects == 1);
    assert(diagnostics.materialReferencesUnresolvedLocally == 1);
    assert(mesh.geometryGroups.size() == 1);
    assert(!mesh.geometryGroups[0].hasCandidateMaterialKey);
}

// A GAO's geometry link does not always name a record inside its own resource: the real archive measured 284
// levels whose key is absent from the FileEntry stream that carries the GAO. These fixtures pin what the reader
// does about it, because the failure mode of a resolver is silently assembling a level from the wrong bytes.
class FakeExternalSource final : public TmntPcExternalRecordSource {
public:
    std::map<std::pair<uint32_t, uint32_t>, std::vector<uint8_t>> records;
    size_t calls = 0;

    bool findRecord(uint32_t key, uint32_t type, std::vector<uint8_t>& payload,
                    std::string& error) override {
        ++calls;
        const auto found = records.find({key, type});
        if (found == records.end()) {
            error = "the fake source holds no record " + std::to_string(key) + " of type " +
                    std::to_string(type);
            return false;
        }
        payload = found->second;
        return true;
    }
};

static void testSceneExternal() {
    constexpr uint32_t kGaoKey = 0x10001234;
    constexpr uint32_t kGeometryKey = 0x10001235;
    constexpr uint32_t kMaterialKey = 0x2c001234;
    const std::vector<uint8_t> geometry = geometryPayload();

    TmntPcSceneReader reader;
    ObjMesh mesh;
    TmntPcSceneDiagnostics diagnostics;
    std::string error;

    // The geometry record lives outside: the level still assembles, and the counters say the triangle came
    // from the resolver rather than from a record the reader invented.
    std::vector<uint8_t> foreignGeometryStream;
    appendEntry(foreignGeometryStream, kGaoKey, gaoPayload(kGeometryKey, kMaterialKey));
    FakeExternalSource source;
    source.records[{kGeometryKey, TmntPcGeometryReader::kPayloadType}] = geometry;
    assert(reader.decodeStaticGeometry(foreignGeometryStream.data(), foreignGeometryStream.size(), mesh,
                                       diagnostics, error, &source));
    assert(source.calls == 1);
    assert(diagnostics.triangles == 1 && mesh.vertices.size() == 18);
    assert(diagnostics.externalRecordsResolved == 1);
    // The count that classifies a refusal: this stream genuinely did not contain the key. Without it the
    // bucket would also collect GAOs whose link bytes were never readable, which is what the real archive
    // turned up on the first cross-resource run.
    // Nothing in the level's own stream is unnamed, because nothing in it is geometry: the bytes are in
    // another resource, which is the fact that makes this level a cross-resource case and not a naming one.
    assert(diagnostics.geometryRecordsHere == 0);
    assert(diagnostics.geometryRecordsNamedHere == 0);
    assert(diagnostics.geometryKeyMissingHere == 1);
    assert(diagnostics.externalRecordsRefused == 0);
    assert(diagnostics.externalBytes == geometry.size());

    // A record in the resource itself is used in preference to the resolver, which is what keeps a level that
    // already assembles from assembling differently once the resolver exists.
    std::vector<uint8_t> localStream;
    appendEntry(localStream, kGaoKey, gaoPayload(kGeometryKey, kMaterialKey));
    appendEntry(localStream, kGeometryKey, geometry);
    FakeExternalSource competing;
    competing.records[{kGeometryKey, TmntPcGeometryReader::kPayloadType}] =
        std::vector<uint8_t>(geometry.size() * 2, 0);
    TmntPcSceneDiagnostics localDiagnostics;
    assert(reader.decodeStaticGeometry(localStream.data(), localStream.size(), mesh, localDiagnostics, error,
                                       &competing));
    assert(competing.calls == 0);
    assert(localDiagnostics.triangles == 1);
    assert(localDiagnostics.externalRecordsResolved == 0);
    assert(localDiagnostics.externalBytes == 0);

    // Nothing in the archive answers the key: the refusal is counted, and the entry and object counts survive
    // it, because the refusal shape of a real level is read out of those counters.
    TmntPcSceneDiagnostics refusedDiagnostics;
    FakeExternalSource empty;
    assert(!reader.decodeStaticGeometry(foreignGeometryStream.data(), foreignGeometryStream.size(), mesh,
                                        refusedDiagnostics, error, &empty));
    assert(refusedDiagnostics.externalRecordsRefused == 1);
    assert(refusedDiagnostics.externalRecordsResolved == 0);
    assert(refusedDiagnostics.geometryKeyMissingHere == 1);
    assert(refusedDiagnostics.fileEntries == 1);
    assert(refusedDiagnostics.version13Objects == 1);
    assert(refusedDiagnostics.linkedObjects == 0);

    // A GAO too short to hold its two link DWORDs is counted as unreadable, not as a missing geometry key:
    // nothing was asked of anyone, and the walk's refusal shape has to say so.
    std::vector<uint8_t> truncatedGao = gaoPayload(kGeometryKey, kMaterialKey);
    truncatedGao.resize(truncatedGao.size() - 8);
    std::vector<uint8_t> shortStream;
    appendEntry(shortStream, kGaoKey, truncatedGao);
    TmntPcSceneDiagnostics shortDiagnostics;
    assert(!reader.decodeStaticGeometry(shortStream.data(), shortStream.size(), mesh, shortDiagnostics,
                                        error, &source));
    assert(shortDiagnostics.version13Objects == 1);
    assert(shortDiagnostics.gaoLinkBytesUnreadable == 1);
    assert(shortDiagnostics.geometryKeyMissingHere == 0);
    assert(shortDiagnostics.externalRecordsRefused == 0);

    // A resolver that hands back no bytes is refused too: accepting them would let the reader report a link
    // it resolved while assembling geometry from nothing.
    TmntPcSceneDiagnostics blankDiagnostics;
    FakeExternalSource blank;
    blank.records[{kGeometryKey, TmntPcGeometryReader::kPayloadType}] = {};
    assert(!reader.decodeStaticGeometry(foreignGeometryStream.data(), foreignGeometryStream.size(), mesh,
                                        blankDiagnostics, error, &blank));
    assert(blank.calls == 1);
    assert(blankDiagnostics.externalRecordsRefused == 1);
    assert(blankDiagnostics.externalBytes == 0);
}

int main() {
    testPlainRecord();
    testNormalSectionSkipped();
    testColoursRead();
    testColourRefusals();
    testHeaderRefusals();
    testPostHeaderRefusals();
    testOptimizedTail();
    testSkinnedRecord();
    testSkinWeights();
    testScene();
    testSceneExternal();
    std::cout << "TMNT PC geometry/scene reader tests passed\n";
}
