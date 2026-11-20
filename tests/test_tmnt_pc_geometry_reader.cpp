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

static std::vector<uint8_t> geometryPayload() {
    std::vector<uint8_t> out;
    const uint32_t header[10] = {1, 13, 3, 6, 3, 0, 0, 3, 1, 0};
    for (uint32_t value : header) put32(out, value);
    put32(out, 0); // no serialized normals
    const float positions[] = {0,0,0, 1,0,0, 0,1,0};
    for (float value : positions) putFloat(out, value);
    const float uvs[] = {0,0, 1,0, 0,1};
    for (float value : uvs) putFloat(out, value);
    put32(out, 1); // one triangle in the group
    put32(out, 0); // material slot
    const uint16_t face[8] = {0,1,2, 0,1,2, 0,0};
    for (uint16_t value : face) put16(out, value);
    out.insert(out.end(), {'O','P','A','Q'}); // deliberately opaque tail
    return out;
}

// The same record, with the colour array the header says it has: three tints, and no opaque tail, because
// the tail candidate is only believed when the array is what is left. `stride` of 16 makes the fourth
// component a real alpha instead of a value the reader supplies.
static std::vector<uint8_t> geometryPayloadWithColors(uint32_t stride = 12, float colorBase = 0.25f,
                                                       bool keepOpaqueTail = false) {
    std::vector<uint8_t> out = geometryPayload();
    // drop the fixture's "OPAQ" tail unless the caller wants an unexplained tail as well
    if (!keepOpaqueTail) out.resize(out.size() - 4);
    set32(out, 20, 3u);  // colorCount: one entry per vertex
    set32(out, 24, 1u);  // hasColors
    for (uint32_t v = 0; v < 3; ++v)
        for (uint32_t c = 0; c < stride / 4; ++c) putFloat(out, colorBase + 0.25f * float(c));
    return out;
}

static void testColorSectionParse() {
    TmntPcGeometryReader reader;
    std::vector<uint8_t> bytes = geometryPayloadWithColors();
    ObjMesh plain;
    TmntPcGeometryDiagnostics plainDiagnostics;
    std::string plainError;
    assert(!reader.parse(bytes.data(), bytes.size(), plain, plainDiagnostics, plainError));
    assert(plainDiagnostics.headerRejectCauses == TmntPcGeometryDiagnostics::kCauseColors);

    ObjMesh mesh;
    TmntPcGeometryDiagnostics diagnostics;
    std::string error;
    assert(reader.parseWithColorSection(bytes.data(), bytes.size(), mesh, diagnostics, error));
    // the shape the plain parse would build from the same sections, unchanged, plus the tints
    ObjMesh reference;
    TmntPcGeometryDiagnostics referenceDiagnostics;
    std::string referenceError;
    const std::vector<uint8_t> plainRecord = geometryPayload();
    assert(reader.parse(plainRecord.data(), plainRecord.size(), reference, referenceDiagnostics,
                        referenceError));
    assert(mesh.vertices == reference.vertices);
    assert(mesh.textureCoordinates == reference.textureCoordinates);
    assert(mesh.triangleCount == reference.triangleCount);
    for (size_t axis = 0; axis < 3; ++axis) {
        assert(mesh.boundsMin[axis] == reference.boundsMin[axis]);
        assert(mesh.boundsMax[axis] == reference.boundsMax[axis]);
    }
    assert(mesh.hasVertexColors);
    assert(mesh.colors.size() == mesh.vertices.size() / 6);  // one per expanded corner
    assert(mesh.colors[0][0] == 0.25f && mesh.colors[0][1] == 0.5f && mesh.colors[0][2] == 0.75f &&
           mesh.colors[0][3] == 1.0f);
    assert(diagnostics.colorSectionPlacement == 2u && diagnostics.colorSectionBytesPerVertex == 12u);
    // the tail the plain parse would have reported as opaque is now accounted for by the array
    assert(diagnostics.opaqueTailBytes == 0u);

    // four components, read as four: the alpha arrives from the file rather than from the reader
    const std::vector<uint8_t> rgba = geometryPayloadWithColors(16u);
    ObjMesh rgbaMesh;
    TmntPcGeometryDiagnostics rgbaDiagnostics;
    std::string rgbaError;
    assert(reader.parseWithColorSection(rgba.data(), rgba.size(), rgbaMesh, rgbaDiagnostics, rgbaError));
    assert(rgbaDiagnostics.colorSectionBytesPerVertex == 16u);
    assert(rgbaMesh.colors[0][3] == 1.0f);  // 0.25 + 0.75, the fourth component the array carries

    // an array of coordinates is not a colour block, and the entry point that reads colours refuses it
    const std::vector<uint8_t> coordinates = geometryPayloadWithColors(12u, 12.5f);
    ObjMesh refused;
    TmntPcGeometryDiagnostics refusedDiagnostics;
    std::string refusedError;
    assert(!reader.parseWithColorSection(coordinates.data(), coordinates.size(), refused,
                                         refusedDiagnostics, refusedError));
    // The refusal still names the colours cause: the record did refuse for its colour requirement, and the
    // only thing the colour-aware entry point changed is that the reader now *asks* the record where its
    // array is. The census the archive is measured with counts this record, and counts it once.
    assert(refusedDiagnostics.headerRejectCauses == TmntPcGeometryDiagnostics::kCauseColors);
    assert(refusedDiagnostics.colorSectionBytesPerVertex == 0u);  // nothing was read, so nothing is claimed
    assert(refusedError.find("outside the supported static subset") != std::string::npos);

    // A record that carries the array in its tail *and* an unexplained tail after it is refused, and the
    // reason is the rule that keeps the tail reading honest: an array in the tail is believed only when it
    // is exactly what is left, so a record with bytes on both sides of where the array would end cannot be
    // resolved by sliding it somewhere else either: each in-body placement reads the body from a shifted
    // offset, so none of them confirms a reading, and the tail reading leaves bytes it cannot explain.
    const std::vector<uint8_t> ambiguous = geometryPayloadWithColors(12u, 0.25f, /*keepOpaqueTail=*/true);
    ObjMesh tie;
    TmntPcGeometryDiagnostics tieDiagnostics;
    std::string tieError;
    assert(!reader.parseWithColorSection(ambiguous.data(), ambiguous.size(), tie, tieDiagnostics, tieError));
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

static void testGeometry() {
    auto bytes = geometryPayload();
    TmntPcGeometryReader reader;
    ObjMesh mesh;
    TmntPcGeometryDiagnostics diagnostics;
    std::string error;
    assert(reader.parse(bytes.data(), bytes.size(), mesh, diagnostics, error));
    assert(mesh.triangleCount == 1 && mesh.sourceVertexCount == 3);
    assert(mesh.vertices.size() == 18);
    assert(mesh.textureCoordinates.size() == 3);
    assert(mesh.textureCoordinates[0][0] == 0 && mesh.textureCoordinates[0][1] == 0);
    assert(mesh.textureCoordinates[2][0] == 0 && mesh.textureCoordinates[2][1] == 1);
    assert(mesh.geometryGroups.size() == 1);
    assert(mesh.geometryGroups[0].firstTriangle == 0);
    assert(mesh.geometryGroups[0].triangleCount == 1);
    assert(mesh.geometryGroups[0].sourceMaterialSlot == 0);
    assert(diagnostics.opaqueTailBytes == 4);
    assert(mesh.boundsMin[0] == 0 && mesh.boundsMax[0] == 1);
    assert(mesh.boundsMin[1] == 0 && mesh.boundsMax[1] == 1);
    assert(std::fabs(mesh.vertices[5] - 1.0f) < 1e-6f);

    bytes[4] = 12;
    assert(!reader.parse(bytes.data(), bytes.size(), mesh, diagnostics, error));
    assert(mesh.vertices.empty());
    // The refusal decomposes into the reader's own header conditions: revision 12 sets exactly the bit
    // this reader calls type-or-revision, because the census the walk reports is only as honest as this
    // classification.
    assert(diagnostics.headerRejectCauses == TmntPcGeometryDiagnostics::kCauseTypeOrRevision);

    bytes = geometryPayload();
    set32(bytes, 36, 7u);  // metadata: not zero
    assert(!reader.parse(bytes.data(), bytes.size(), mesh, diagnostics, error));
    assert(diagnostics.headerRejectCauses == TmntPcGeometryDiagnostics::kCauseMetadata);
    assert(diagnostics.headerMetadata == 7u && diagnostics.headerGroupCount == 1u &&
           diagnostics.headerHasColors == 0u);

    bytes = geometryPayload();
    set32(bytes, 24, 1u);  // hasColors
    set32(bytes, 32, 0u);  // groupCount: zero
    assert(!reader.parse(bytes.data(), bytes.size(), mesh, diagnostics, error));
    assert(diagnostics.headerRejectCauses ==
           (TmntPcGeometryDiagnostics::kCauseColors | TmntPcGeometryDiagnostics::kCauseGroupCount));
    // The words behind the colours half, published: a flag with nothing counted behind it is a different
    // record from one that declares a colour per vertex, and the reader is what knows the difference.
    assert(diagnostics.headerHasColors == 1u && diagnostics.headerColorCount == 0u &&
           diagnostics.headerVertexCount == 3u);
    // The colour-array probe is asked in terms of these published words rather than by re-reading the
    // payload, so a wrong `headerUvCount` would make every probe in the archive measure the wrong body.
    // Three UVs is what the fixture's header declares, and it is the third of the words the probe takes.
    assert(diagnostics.headerUvCount == 3u);
    // And the same question, asked of a record that declares the flag with no array behind it: nothing in
    // its body is a per-vertex tint block, so the probe has to come back empty-handed rather than reuse the
    // UVs or the opaque tail as one.
    bytes = geometryPayload();
    set32(bytes, 24, 1u);  // hasColors, with colourCount left at zero
    assert(!reader.parse(bytes.data(), bytes.size(), mesh, diagnostics, error));
    assert(diagnostics.headerRejectCauses == TmntPcGeometryDiagnostics::kCauseColors);
    {
        TmntPcColorSectionLayout layout{};
        uint32_t candidates = 0;
        assert(!findTmntPcColorSection(bytes.data(), bytes.size(),
                                      diagnostics.headerVertexCount, diagnostics.headerUvCount,
                                      diagnostics.headerGroupCount, layout, candidates));
        assert(candidates != 1);
    }

    // The shape the device-captured actor geometry shows: a 0xF0CEFACE word exactly where the reader
    // reads groupCount, and 1 exactly where it reads metadata. Pinning the pair here is what lets the
    // archive-wide census speak about actors without anyone re-reading the capture.
    bytes = geometryPayload();
    set32(bytes, 32, 0xF0CEFACEu);
    set32(bytes, 36, 1u);
    assert(!reader.parse(bytes.data(), bytes.size(), mesh, diagnostics, error));
    assert(diagnostics.headerRejectCauses ==
           (TmntPcGeometryDiagnostics::kCauseGroupCount | TmntPcGeometryDiagnostics::kCauseMetadata));

    // A refusal after the header stage carries no cause bits — the census measures its own stage only —
    // and a success after a refusal must not inherit the refusal's bits.
    bytes = geometryPayload();
    bytes.resize(127);
    assert(!reader.parse(bytes.data(), bytes.size(), mesh, diagnostics, error));
    assert(diagnostics.headerRejectCauses == 0);
    bytes = geometryPayload();
    assert(reader.parse(bytes.data(), bytes.size(), mesh, diagnostics, error));
    assert(diagnostics.headerRejectCauses == 0);

    bytes = geometryPayload();
    bytes[112] = 3; // first position index equals vertexCount
    assert(!reader.parse(bytes.data(), bytes.size(), mesh, diagnostics, error));
    assert(mesh.vertices.empty());

    bytes = geometryPayload();
    bytes.resize(127); // truncate the final position/UV index table, not its opaque tail
    assert(!reader.parse(bytes.data(), bytes.size(), mesh, diagnostics, error));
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
    // trips three are counted as one mask each, and only the single-check kind is a population a reader change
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
        set32(threeCauses, 36, 5u);   // metadata non-zero
        appendEntry(sigStream, 0x10002002u, threeCauses);
        ObjMesh sigMesh;
        TmntPcSceneDiagnostics sigDiag;
        std::string sigError;
        reader.decodeStaticGeometry(sigStream.data(), sigStream.size(), sigMesh, sigDiag, sigError);
        assert(sigDiag.geometryParseFailures == 2);
        assert(sigDiag.rejectedGeometrySignatures[8u] == 1);
        assert(sigDiag.rejectedGeometrySignatures[8u | 32u | 64u] == 1);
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

// The width census, driven on records whose leftover after the face table is known by construction. The
// fixture's face table is one triangle (16 bytes) and the array is three vertices, so the tint tail leaves
// 36 bytes: 12 per vertex. The opaque-tail variant leaves 40, which is not a whole number per vertex. A
// record cut short before its face table is not measured at all, and the census has to say so rather than
// report a width it never saw.
static void testColorWidthCensus() {
    using Census = TmntPcColorSectionCensus;
    uint64_t verdictTotal = 0;

    TmntPcColorSectionCensus tinted{};
    const std::vector<uint8_t> tint = geometryPayloadWithColors();
    measureTmntPcColorSection(tint.data(), tint.size(), 3u, 3u, 1u, tinted);
    assert(tinted.records == 1);
    assert(tinted.accepted == 1 && tinted.ambiguous == 0);
    assert(tinted.tailWidths[12] == 1);
    uint64_t placed = 0;
    for (uint64_t n : tinted.tailWidths) placed += n;
    assert(placed == tinted.records);  // the buckets partition the records
    for (uint64_t n : tinted.verdicts) verdictTotal += n;
    assert(verdictTotal == 6);         // three placements times two widths, one verdict each
    assert(tinted.verdicts[kColorSectionAccepted] == 1);

    TmntPcColorSectionCensus unexplained{};
    const std::vector<uint8_t> opaque = geometryPayloadWithColors(12u, 0.25f, /*keepOpaqueTail=*/true);
    measureTmntPcColorSection(opaque.data(), opaque.size(), 3u, 3u, 1u, unexplained);
    assert(unexplained.accepted == 0);
    assert(unexplained.tailWidths[Census::kWidthNotWhole] == 1);  // 40 bytes over 3 vertices
    assert(unexplained.tailWidths[12] == 0);

    // The coordinate array is refused on its values, not its width, so it is measured at 12 per vertex and
    // accepted by nothing; the census keeps what the width said apart from what the values said.
    TmntPcColorSectionCensus coordinates{};
    const std::vector<uint8_t> coordinateBytes = geometryPayloadWithColors(12u, 12.5f);
    measureTmntPcColorSection(coordinateBytes.data(), coordinateBytes.size(), 3u, 3u, 1u, coordinates);
    assert(coordinates.accepted == 0);
    assert(coordinates.tailWidths[12] == 1);

    TmntPcColorSectionCensus truncated{};
    const std::vector<uint8_t> cut = std::vector<uint8_t>(tint.begin(), tint.begin() + 60);
    measureTmntPcColorSection(cut.data(), cut.size(), 3u, 3u, 1u, truncated);
    assert(truncated.tailWidths[Census::kWidthNotReached] == 1);
    assert(truncated.tailWidths[Census::kWidthNotWhole] == 0);

    // The step census. Every row totals the records it was given, once each, and the rows say where each
    // probe ended. Row 4 is the tail at 12 bytes, row 6 the control with no array. Offsets, for the record
    // with no opaque tail: header and flag 44, positions 36, UVs 24, groups 8, so the face table starts at
    // 112; with the 36 tint bytes that is 164 bytes, and the tail candidate's exact fit is 16 + 36 = 52 from 112.
    const TmntPcColorSectionCensus* censuses[] = {&tinted, &unexplained, &coordinates, &truncated};
    const uint64_t records[] = {1, 1, 1, 1};
    for (size_t c = 0; c < 4; ++c)
        for (uint32_t row = 0; row < TmntPcColorSectionLayout::kCandidateRows; ++row) {
            uint64_t total = 0;
            for (uint32_t step = 0; step < kStageCount; ++step) total += censuses[c]->stages[row][step];
            assert(total == records[c]);
        }
    // the tinted record is accepted by the tail at 12 and nothing else, and the control stops at the face
    // table with 36 bytes it cannot place: the same 36 bytes the width census reads as 12 per vertex
    assert(tinted.stages[4][kStageAccepted] == 1);
    assert(tinted.stages[6][kStageFaces] == 1);
    // with an opaque tail as well, the tail candidate's exact fit fails at the face table
    assert(unexplained.stages[4][kStageFaces] == 1);
    assert(unexplained.stages[6][kStageFaces] == 1);
    // coordinate-range colours get past every structural step and die at the value check
    assert(coordinates.stages[4][kStageComponents] == 1);
    // a record cut short fails at the positions it cannot read, for the tail and for the control alike
    assert(truncated.stages[4][kStagePositions] == 1);
    assert(truncated.stages[6][kStagePositions] == 1);

    // The refusal shape of the tint record: 164 bytes, 112 before the tint, so only 12 bytes per vertex leaves a
    // whole number of 16-byte faces; and the record counts as one of each bucket on its own axis.
    TmntPcColorRefusalShape shape{};
    measureTmntPcColorRefusalShape(tint.data(), tint.size(), 3u, 3u, 1u, shape);
    assert(shape.records == 1);
    assert(shape.fitsByWidth[3] == 1);   // width 12
    assert(shape.fitsByWidth[0] == 0);   // no array
    assert(shape.uvBucket[1] == 1);      // one UV per vertex
    assert(shape.vertexBucket[1] == 1);  // three vertices, floor(log2 3) = 1
    assert(shape.groupBucket[1] == 1);   // one group
    assert(shape.normalBucket[0] == 1);  // no normal section
    // the sweep at the layout the fixture was written with: 8-byte groups and 8-byte UVs (indices 2 and 2), width 12
    assert(shape.sweep[2][2][3] == 1);
    assert(shape.sweep[2][2][0] == 0);
}

int main() {
    testGeometry();
    testColorSectionParse();
    testColorWidthCensus();
    testScene();
    testSceneExternal();
    std::cout << "TMNT PC geometry/scene reader tests passed\n";
}
