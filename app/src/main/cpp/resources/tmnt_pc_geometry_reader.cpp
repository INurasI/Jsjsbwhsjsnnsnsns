#include "tmnt_pc_geometry_reader.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <new>
#include <vector>

namespace tmnt::resources {
namespace {
uint32_t readLe32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
           (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
uint16_t readLe16(const uint8_t* p) {
    return uint16_t(p[0]) | (uint16_t(p[1]) << 8);
}
float readLeFloat(const uint8_t* p) {
    const uint32_t bits = readLe32(p);
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

void includeBounds(ObjMesh& mesh, const float p[3], bool first) {
    for (size_t axis = 0; axis < 3; ++axis) {
        if (first) {
            mesh.boundsMin[axis] = p[axis];
            mesh.boundsMax[axis] = p[axis];
        } else {
            mesh.boundsMin[axis] = std::min(mesh.boundsMin[axis], p[axis]);
            mesh.boundsMax[axis] = std::max(mesh.boundsMax[axis], p[axis]);
        }
    }
}

void faceNormal(const float a[3], const float b[3], const float c[3], float out[3]) {
    const float ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2];
    const float vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
    out[0] = uy * vz - uz * vy;
    out[1] = uz * vx - ux * vz;
    out[2] = ux * vy - uy * vx;
    const float length = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
    if (length > 1.0e-20f && std::isfinite(length)) {
        out[0] /= length; out[1] /= length; out[2] /= length;
    } else {
        out[0] = 0.0f; out[1] = 0.0f; out[2] = 1.0f;
    }
}

// Ray1Map's GEO_GeoObject_PC, as found after the sprites count of a record that is not exactly its own end.
// Its element headers are material plus triangle count (8 bytes: TMNT is under PoP_SoT), there is no end code
// (measured on the archive: every such tail fits without it), and the object must end exactly at the record's
// end. Returns the number of bytes the object takes, or 0 when the tail does not fit that layout.
size_t optimizedTailBytes(const uint8_t* p, size_t size, size_t at, uint32_t elements, bool& elementsMatch) {
    size_t q = at;
    if (q + 4 > size) return 0;
    const uint32_t elementCount = readLe32(p + q);
    q += 4;
    if (uint64_t(elementCount) * 8 > size - q) return 0;
    q += size_t(elementCount) * 8;
    if (q + 4 > size) return 0;
    const uint32_t bufferSize = readLe32(p + q);
    q += 4;
    if (bufferSize != 0) {
        if (q + 4 > size) return 0;
        q += 4;  // vertex buffer type
        const size_t bufferStart = q;
        if (q + 8 > size) return 0;
        const uint32_t pointCount = readLe32(p + q);
        const uint32_t pointSize = readLe32(p + q + 4);
        q += 8;
        if (uint64_t(pointCount) * pointSize > size - q) return 0;
        q += size_t(pointCount) * pointSize;
        if (q - bufferStart != bufferSize) return 0;
        if (q + 4 > size) return 0;
        const uint32_t elementBufferSize = readLe32(p + q);
        q += 4;
        if (uint64_t(elementBufferSize) > size - q) return 0;
        q += elementBufferSize;
    }
    if (q != size) return 0;
    elementsMatch = elementCount == elements;
    return q - at;
}
}

bool TmntPcGeometryReader::parseWithColorSection(const uint8_t* data, size_t size, ObjMesh& out,
                                                 TmntPcGeometryDiagnostics& diagnostics,
                                                 std::string& error) const {
    return parseInto(data, size, out, diagnostics, error, true);
}

bool TmntPcGeometryReader::parse(const uint8_t* data, size_t size, ObjMesh& out,
                                 TmntPcGeometryDiagnostics& diagnostics, std::string& error) const {
    return parseInto(data, size, out, diagnostics, error, false);
}

/* Ray1Map's Montreal record layout, read in the order GEO_GeometricObject serializes it and accepted only when the
 * walk ends exactly at the record's end (optionally followed by the optimized PC object, see above). The header
 * words are: vertex count at 16, colour count at 20, colour flag at 24, UV count at 28, element count at 32 and the
 * code word at 36. A code with the 0xC0DE2002 bits set carries a skinning ponderation before the normal flag at 40.
 * Each list is one bone: bone i16, weight count u16, a 68-byte bind matrix, then one u32 per weight with the vertex
 * index in the low 16 bits and the upper 16 bits of a float32 weight in the high half (the layout the ponderation
 * probe measured on 139 records). The weights are kept per expanded vertex when every drawn vertex has one. Strips
 * (strip flag bit 0) are refused rather than guessed at: their layout is not read here. */
bool TmntPcGeometryReader::parseInto(const uint8_t* data, size_t size, ObjMesh& out,
                                     TmntPcGeometryDiagnostics& diagnostics,
                                     std::string& error, bool allowColorSection) const {
    (void)allowColorSection;  // colours are read from the Ray1Map position whenever the colour flag is set
    diagnostics = TmntPcGeometryDiagnostics{};
    out = ObjMesh{};
    auto fail = [&](uint32_t cause, const char* message) {
        diagnostics.headerRejectCauses |= cause;
        error = message;
        return false;
    };
    // After the header, a refusal names its condition in the message only: the mask is the header's static subset.
    auto refuse = [&](const char* message) {
        error = message;
        return false;
    };
    if (data == nullptr || size < 44) return fail(TmntPcGeometryDiagnostics::kCauseHeaderTooShort,
                                                 "PC geometry record is shorter than its header");
    const uint32_t vertexCount = readLe32(data + 16);
    const uint32_t colorCount = readLe32(data + 20);
    const uint32_t colorFlag = readLe32(data + 24);
    const uint32_t uvCount = readLe32(data + 28);
    const uint32_t elementCount = readLe32(data + 32);
    const uint32_t code = readLe32(data + 36);
    diagnostics.headerVertexCount = vertexCount;
    diagnostics.headerColorCount = colorCount;
    diagnostics.headerHasColors = colorFlag;
    diagnostics.headerUvCount = uvCount;
    diagnostics.headerGroupCount = elementCount;
    diagnostics.headerMetadata = code;

    // Every header condition is evaluated before the refusal is returned, so the mask names all of the static
    // conditions that fired on this record, not only the first one; the message names the first of them.
    const uint32_t payloadType = readLe32(data);
    const uint32_t revision = readLe32(data + 4);
    uint32_t headerCauses = 0;
    if (payloadType != TmntPcGeometryReader::kPayloadType || revision != TmntPcGeometryReader::kRevision)
        headerCauses |= TmntPcGeometryDiagnostics::kCauseTypeOrRevision;
    if (vertexCount == 0 || vertexCount > TmntPcGeometryReader::kMaxVertices)
        headerCauses |= TmntPcGeometryDiagnostics::kCauseVertexCount;
    if (elementCount == 0 || elementCount > TmntPcGeometryReader::kMaxGroups)
        headerCauses |= TmntPcGeometryDiagnostics::kCauseGroupCount;
    if (colorFlag != 0 && colorCount < vertexCount)
        headerCauses |= TmntPcGeometryDiagnostics::kCauseColors;
    if (headerCauses != 0) {
        diagnostics.headerRejectCauses |= headerCauses;
        if (headerCauses & TmntPcGeometryDiagnostics::kCauseTypeOrRevision)
            error = "unsupported PC geometry payload type or revision";
        else if (headerCauses & TmntPcGeometryDiagnostics::kCauseVertexCount)
            error = "PC geometry vertex count is out of range";
        else if (headerCauses & TmntPcGeometryDiagnostics::kCauseGroupCount)
            error = "PC geometry element count is out of range";
        else
            error = "PC geometry has fewer colours than vertices";
        return false;
    }

    size_t at = 40;
    struct Influence {
        uint16_t bone;
        float weight;
    };
    const bool ponderated = (code & 0xC0DE2002u) == 0xC0DE2002u;
    std::vector<std::vector<Influence>> influences;
    if (ponderated) {
        if (at + 4 > size) return refuse("truncated PC geometry ponderation");
        const uint16_t lists = readLe16(data + at + 2);
        at += 4;
        influences.assign(vertexCount, {});
        for (uint16_t i = 0; i < lists; ++i) {
            if (at + 4 + 68 > size) return refuse("truncated PC geometry ponderation");
            const uint16_t bone = readLe16(data + at);
            const uint16_t weights = readLe16(data + at + 2);
            at += 4 + 68;
            if (size_t(weights) * 4 > size - at) return refuse("truncated PC geometry ponderation");
            for (uint16_t w = 0; w < weights; ++w) {
                const uint32_t raw = readLe32(data + at + size_t(w) * 4);
                const uint32_t vertex = raw & 0xFFFFu;
                const uint32_t floatBits = raw & 0xFFFF0000u;
                float weight = 0.0f;
                std::memcpy(&weight, &floatBits, sizeof(weight));
                if (vertex >= vertexCount) return refuse("PC geometry ponderation vertex is out of range");
                if (!std::isfinite(weight) || weight < 0.0f)
                    return refuse("PC geometry ponderation weight is not a non-negative number");
                influences[vertex].push_back({bone, weight});
            }
            at += size_t(weights) * 4;
        }
        for (const auto& vertexInfluences : influences) {
            if (vertexInfluences.size() > 4) return refuse("PC geometry vertex has more than four bone influences");
        }
    }
    if (at + 4 > size) return refuse("PC geometry normal flag is missing");
    const uint32_t normalFlag = readLe32(data + at);
    at += 4;

    if (uint64_t(vertexCount) * 12 > size - at)
        return refuse("truncated PC geometry vertices");
    const size_t positionsAt = at;
    at += size_t(vertexCount) * 12;
    if (normalFlag != 0) {
        if (uint64_t(vertexCount) * 12 > size - at)
            return refuse("truncated PC geometry normals");
        at += size_t(vertexCount) * 12;
    }
    const bool hasColours = colorFlag != 0;
    size_t coloursAt = 0;
    if (hasColours) {
        if (colorCount < vertexCount)
            return refuse("PC geometry has fewer colours than vertices");
        if (uint64_t(colorCount) * 4 > size - at)
            return refuse("truncated PC geometry colours");
        coloursAt = at;
        at += size_t(colorCount) * 4;
    }
    if (uint64_t(uvCount) * 8 > size - at)
        return refuse("truncated PC geometry UVs");
    const size_t uvsAt = at;
    at += size_t(uvCount) * 8;

    if (uint64_t(elementCount) * 8 > size - at)
        return refuse("truncated PC geometry element headers");
    std::vector<uint32_t> triangleCounts(elementCount);
    std::vector<uint32_t> materialIds(elementCount);
    uint64_t totalTriangles = 0;
    for (uint32_t i = 0; i < elementCount; ++i) {
        triangleCounts[i] = readLe32(data + at + size_t(i) * 8);
        materialIds[i] = readLe32(data + at + size_t(i) * 8 + 4);
        totalTriangles += triangleCounts[i];
    }
    at += size_t(elementCount) * 8;
    if (totalTriangles == 0 || totalTriangles > TmntPcGeometryReader::kMaxTriangles)
        return refuse("PC geometry triangle count is out of range");
    if (totalTriangles * 16 > size - at)
        return refuse("truncated PC geometry triangles");
    const size_t trianglesAt = at;
    at += size_t(totalTriangles) * 16;

    if (at + 4 > size) return refuse("PC geometry strip flag is missing");
    const uint32_t stripFlag = readLe32(data + at);
    at += 4;
    if ((stripFlag & 1) != 0)
        return fail(TmntPcGeometryDiagnostics::kCauseMetadata, "PC geometry strips are not read");
    if (at + 4 > size) return refuse("PC geometry sprites count is missing");
    const uint32_t spritesCount = readLe32(data + at);
    at += 4;
    (void)spritesCount;  // zero in every archive record measured; a non-zero count is not read as sprites here

    size_t tailBytes = 0;
    if (at != size) {
        bool elementsMatch = false;
        tailBytes = optimizedTailBytes(data, size, at, elementCount, elementsMatch);
        if (tailBytes == 0 || !elementsMatch)
            return fail(TmntPcGeometryDiagnostics::kCauseMetadata,
                        "PC geometry tail is not an optimized object that ends the record");
    }

    try {
        std::vector<std::array<float, 3>> positions(vertexCount);
        for (uint32_t v = 0; v < vertexCount; ++v) {
            const uint8_t* p = data + positionsAt + size_t(v) * 12;
            positions[v] = {readLeFloat(p), readLeFloat(p + 4), readLeFloat(p + 8)};
        }
        std::vector<std::array<float, 2>> uvs(uvCount);
        for (uint32_t u = 0; u < uvCount; ++u) {
            const uint8_t* p = data + uvsAt + size_t(u) * 8;
            uvs[u] = {readLeFloat(p), readLeFloat(p + 4)};
        }
        std::vector<std::array<float, 4>> colours;
        if (hasColours) {
            colours.resize(vertexCount);
            for (uint32_t v = 0; v < vertexCount; ++v) {
                const uint8_t* p = data + coloursAt + size_t(v) * 4;
                // Jade_Color: red in the low byte, then green, blue and alpha.
                colours[v] = {p[0] / 255.0f, p[1] / 255.0f, p[2] / 255.0f, p[3] / 255.0f};
            }
        }

        out.vertices.reserve(size_t(totalTriangles) * 3 * 6);
        // Per expanded vertex, the four slots of the skin. A drawn vertex with no positive weight leaves the skin
        // unset rather than inventing a bone for it.
        std::vector<std::array<uint16_t, 4>> cornerBones;
        std::vector<std::array<float, 4>> cornerWeights;
        bool skinComplete = ponderated;
        if (ponderated) {
            cornerBones.reserve(size_t(totalTriangles) * 3);
            cornerWeights.reserve(size_t(totalTriangles) * 3);
        }
        if (uvCount != 0) out.textureCoordinates.reserve(size_t(totalTriangles) * 3);
        if (hasColours) out.colors.reserve(size_t(totalTriangles) * 3);
        size_t triangleAt = trianglesAt;
        uint64_t firstTriangle = 0;
        for (uint32_t e = 0; e < elementCount; ++e) {
            for (uint32_t t = 0; t < triangleCounts[e]; ++t) {
                const uint8_t* tri = data + triangleAt;
                triangleAt += 16;
                uint16_t vi[3];
                uint16_t ti[3];
                for (size_t corner = 0; corner < 3; ++corner) {
                    vi[corner] = readLe16(tri + corner * 2);
                    ti[corner] = readLe16(tri + 6 + corner * 2);
                    if (vi[corner] >= vertexCount)
                        return refuse("PC geometry position index is out of range");
                    if (ti[corner] >= uvCount && uvCount != 0)
                        return refuse("PC geometry UV index is out of range");
                }
                const auto& a = positions[vi[0]];
                const auto& b = positions[vi[1]];
                const auto& c = positions[vi[2]];
                float normal[3];
                faceNormal(a.data(), b.data(), c.data(), normal);
                for (size_t corner = 0; corner < 3; ++corner) {
                    const auto& p = positions[vi[corner]];
                    out.vertices.insert(out.vertices.end(),
                                        {p[0], p[1], p[2], normal[0], normal[1], normal[2]});
                    if (uvCount != 0) out.textureCoordinates.push_back(uvs[ti[corner]]);
                    if (hasColours) out.colors.push_back(colours[vi[corner]]);
                    if (ponderated) {
                        std::array<uint16_t, 4> bones{};
                        std::array<float, 4> weights{};
                        size_t slot = 0;
                        for (const auto& influence : influences[vi[corner]]) {
                            if (influence.weight <= 0.0f) continue;
                            bones[slot] = influence.bone;
                            weights[slot] = influence.weight;
                            ++slot;
                        }
                        if (slot == 0) skinComplete = false;
                        cornerBones.push_back(bones);
                        cornerWeights.push_back(weights);
                    }
                    includeBounds(out, p.data(), out.vertices.size() == 6);
                }
            }
            out.geometryGroups.push_back({firstTriangle, triangleCounts[e], static_cast<int32_t>(materialIds[e])});
            firstTriangle += triangleCounts[e];
        }
        if (ponderated && skinComplete) {
            out.boneIndices = std::move(cornerBones);
            out.boneWeights = std::move(cornerWeights);
        }
        out.hasVertexColors = hasColours;
        out.sourceVertexCount = vertexCount;
        out.triangleCount = totalTriangles;
        diagnostics.sourceVertexCount = vertexCount;
        diagnostics.sourceTriangleCount = static_cast<uint32_t>(totalTriangles);
        diagnostics.opaqueTailBytes = tailBytes;
    } catch (const std::bad_alloc&) {
        return refuse("PC geometry allocation failed");
    } catch (...) {
        return refuse("PC geometry parsing failed unexpectedly");
    }
    return true;
}

} // namespace tmnt::resources
