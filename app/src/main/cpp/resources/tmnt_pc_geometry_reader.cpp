#include "tmnt_pc_geometry_reader.h"

#include "tmnt_pc_geometry_color_section.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <new>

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

bool take(size_t& offset, size_t bytes, size_t size) {
    if (offset > size || bytes > size - offset) return false;
    offset += bytes;
    return true;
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
}

bool TmntPcGeometryReader::parseWithColorSection(
        const uint8_t* data, size_t size, ObjMesh& out,
        TmntPcGeometryDiagnostics& diagnostics, std::string& error) const {
    return parseInto(data, size, out, diagnostics, error, true);
}

bool TmntPcGeometryReader::parse(const uint8_t* data, size_t size, ObjMesh& out,
                                 TmntPcGeometryDiagnostics& diagnostics,
                                 std::string& error) const {
    return parseInto(data, size, out, diagnostics, error, false);
}

bool TmntPcGeometryReader::parseInto(const uint8_t* data, size_t size, ObjMesh& out,
                                     TmntPcGeometryDiagnostics& diagnostics,
                                     std::string& error, bool allowColorSection) const {
    out = ObjMesh{};
    diagnostics = TmntPcGeometryDiagnostics{};
    error.clear();
    const auto fail = [&](const char* message) {
        out = ObjMesh{};
        // the refusal's header reading survives the reset
        const uint32_t causes = diagnostics.headerRejectCauses;
        const uint32_t group = diagnostics.headerGroupCount;
        const uint32_t meta = diagnostics.headerMetadata;
        const uint32_t colors = diagnostics.headerHasColors;
        const uint32_t colorWords = diagnostics.headerColorCount;
        const uint32_t vertexWords = diagnostics.headerVertexCount;
        const uint32_t uvWords = diagnostics.headerUvCount;
        diagnostics = TmntPcGeometryDiagnostics{};
        diagnostics.headerRejectCauses = causes;
        diagnostics.headerGroupCount = group;
        diagnostics.headerMetadata = meta;
        diagnostics.headerHasColors = colors;
        diagnostics.headerColorCount = colorWords;
        diagnostics.headerVertexCount = vertexWords;
        diagnostics.headerUvCount = uvWords;
        error = message;
        return false;
    };
    if (!data || size < 44) {
        diagnostics.headerRejectCauses |= TmntPcGeometryDiagnostics::kCauseHeaderTooShort;
        return fail("PC geometry is shorter than its revision-13 header");
    }

    const uint32_t payloadType = readLe32(data);
    const uint32_t revision = readLe32(data + 4);
    if (payloadType != kPayloadType || revision != kRevision) {
        diagnostics.headerRejectCauses |= TmntPcGeometryDiagnostics::kCauseTypeOrRevision;
        return fail("unsupported PC geometry payload type or revision");
    }

    const uint32_t vertexCount = readLe32(data + 16);
    const uint32_t colorCount = readLe32(data + 20);
    const uint32_t hasColors = readLe32(data + 24);
    const uint32_t uvCount = readLe32(data + 28);
    const uint32_t groupCount = readLe32(data + 32);
    const uint32_t metadata = readLe32(data + 36);
    diagnostics.headerGroupCount = groupCount;
    diagnostics.headerMetadata = metadata;
    diagnostics.headerHasColors = hasColors;
    diagnostics.headerColorCount = colorCount;
    diagnostics.headerVertexCount = vertexCount;
    diagnostics.headerUvCount = uvCount;
    if (vertexCount == 0 || vertexCount > kMaxVertices)
        diagnostics.headerRejectCauses |= TmntPcGeometryDiagnostics::kCauseVertexCount;
    if (colorCount > vertexCount || hasColors != 0)
        diagnostics.headerRejectCauses |= TmntPcGeometryDiagnostics::kCauseColors;
    if (uvCount > kMaxVertices)
        diagnostics.headerRejectCauses |= TmntPcGeometryDiagnostics::kCauseUvCount;
    if (groupCount == 0 || groupCount > kMaxGroups)
        diagnostics.headerRejectCauses |= TmntPcGeometryDiagnostics::kCauseGroupCount;
    if (metadata != 0)
        diagnostics.headerRejectCauses |= TmntPcGeometryDiagnostics::kCauseMetadata;
    // The one header refusal this reader is willing to work past is the colour requirement, and only where
    // the record itself says where its array is: the probe below derives the array's place and width from the
    // counts, then checks the body read *through* it — the group table, the face indices, finite coordinates,
    // and components inside [0,1] — so the layout is the record's answer rather than a constant from here. A
    // record that agrees with two readings is refused, because choosing between them is the guess this reader
    // has refused to make. Every other header condition refuses exactly as it did, and so does this one when
    // the array it declares is not one the record will confirm.
    TmntPcColorSectionLayout colorLayout{};
    const bool coloursAloneAndPerVertex = allowColorSection &&
        diagnostics.headerRejectCauses == TmntPcGeometryDiagnostics::kCauseColors &&
        hasColors != 0u && colorCount == vertexCount && colorCount != 0u;
    if (diagnostics.headerRejectCauses != 0) {
        uint32_t candidates = 0;
        if (!coloursAloneAndPerVertex ||
            !findTmntPcColorSection(data, size, vertexCount, uvCount, groupCount,
                                    colorLayout, candidates)) {
            return fail("PC geometry counts or optional sections are outside the supported static subset");
        }
        diagnostics.colorSectionPlacement = colorLayout.placement;
        diagnostics.colorSectionBytesPerVertex = colorLayout.bytesPerVertex;
    }
    const TmntPcColorSectionLayout* colors =
        coloursAloneAndPerVertex && diagnostics.colorSectionBytesPerVertex != 0 ? &colorLayout : nullptr;

    size_t offset = 40;
    uint64_t totalTriangles = 0;
    std::vector<ObjMesh::GeometryGroup> groups;
    try {
        groups.reserve(groupCount);
    } catch (const std::bad_alloc&) {
        return fail("PC geometry group allocation failed");
    }
    const uint32_t normalFlag = readLe32(data + offset);
    if (normalFlag > 1) return fail("unsupported PC geometry normal-section flag");
    if (!take(offset, 4, size)) return fail("truncated PC geometry normal flag");

    std::vector<std::array<float, 3>> positions;
    std::vector<std::array<float, 3>> normals;
    std::vector<std::array<float, 2>> uvs;
    std::vector<std::array<float, 4>> colorByVertex;
    if (colors && colors->placement == TmntPcColorSectionLayout::kPlacementBeforePositions) {
        // stepped over rather than copied: the values themselves are read once, below, from the offset the
        // probe located — which is the same offset whether the array sits here or after the UVs.
        if (!take(offset, size_t(colors->bytesPerVertex) * vertexCount, size))
            return fail("truncated PC geometry colour section");
    }
    try {
        positions.resize(vertexCount);
        if (normalFlag) normals.resize(vertexCount);
        uvs.resize(uvCount);
        const size_t positionBytes = size_t(vertexCount) * 3 * sizeof(float);
        if (!take(offset, positionBytes, size)) return fail("truncated PC geometry positions");
        const size_t positionOffset = offset - positionBytes;
        for (uint32_t i = 0; i < vertexCount; ++i) {
            for (size_t axis = 0; axis < 3; ++axis) {
                positions[i][axis] = readLeFloat(data + positionOffset + (size_t(i) * 3 + axis) * 4);
                if (!std::isfinite(positions[i][axis])) return fail("non-finite PC geometry position");
            }
        }
        if (normalFlag) {
            const size_t normalBytes = size_t(vertexCount) * 3 * sizeof(float);
            if (!take(offset, normalBytes, size)) return fail("truncated PC geometry normals");
            const size_t normalOffset = offset - normalBytes;
            for (uint32_t i = 0; i < vertexCount; ++i)
                for (size_t axis = 0; axis < 3; ++axis) {
                    normals[i][axis] = readLeFloat(data + normalOffset + (size_t(i) * 3 + axis) * 4);
                    if (!std::isfinite(normals[i][axis])) return fail("non-finite PC geometry normal");
                }
        }
        const size_t uvBytes = size_t(uvCount) * 2 * sizeof(float);
        if (!take(offset, uvBytes, size)) return fail("truncated PC geometry UV coordinates");
        const size_t uvOffset = offset - uvBytes;
        for (uint32_t i = 0; i < uvCount; ++i)
            for (size_t axis = 0; axis < 2; ++axis) {
                uvs[i][axis] = readLeFloat(data + uvOffset + (size_t(i) * 2 + axis) * 4);
                if (!std::isfinite(uvs[i][axis])) return fail("non-finite PC geometry UV coordinate");
            }
        if (colors && colors->placement == TmntPcColorSectionLayout::kPlacementBeforeGroups) {
            if (!take(offset, size_t(colors->bytesPerVertex) * vertexCount, size))
                return fail("truncated PC geometry colour section");
        }
        if (colors) {
            // The probe already refused any record whose components were not finite numbers inside [0,1];
            // they are checked again here because this is the path that ships, and a value used as a colour
            // by the renderer has to be one on the way in. An alpha the array does not carry is opaque, which
            // is the absence of a blend rather than a claim about one.
            colorByVertex.resize(vertexCount);
            for (uint32_t i = 0; i < vertexCount; ++i) {
                std::array<float, 4> color = {0.0f, 0.0f, 0.0f, 1.0f};
                for (uint32_t c = 0; c < colors->components; ++c) {
                    const float value = readLeFloat(data + colors->colorOffset +
                                                    (size_t(i) * colors->components + c) * sizeof(float));
                    if (!std::isfinite(value) || value < 0.0f || value > 1.0f)
                        return fail("PC geometry colour component outside the supported range");
                    color[c] = value;
                }
                colorByVertex[i] = color;
            }
        }

        for (uint32_t group = 0; group < groupCount; ++group) {
            if (!take(offset, 8, size)) return fail("truncated PC geometry group table");
            const uint32_t count = readLe32(data + offset - 8);
            const int32_t materialSlot = static_cast<int32_t>(readLe32(data + offset - 4));
            if (count == 0 || materialSlot < 0) return fail("invalid PC geometry group count or material slot");
            groups.push_back({totalTriangles, count, materialSlot});
            totalTriangles += count;
            if (totalTriangles > kMaxTriangles) return fail("PC geometry triangle count exceeds the limit");
        }
        out.geometryGroups = groups;
        if (uvCount != 0) out.textureCoordinates.reserve(static_cast<size_t>(totalTriangles) * 3);
        const size_t indexCount = static_cast<size_t>(totalTriangles) * 8;
        if (indexCount > (std::numeric_limits<size_t>::max() / sizeof(uint16_t)))
            return fail("PC geometry index table size overflow");
        const size_t faceBytes = indexCount * sizeof(uint16_t);
        if (!take(offset, faceBytes, size)) return fail("truncated PC geometry face table");
        const size_t faceOffset = offset - faceBytes;

        out.vertices.reserve(static_cast<size_t>(totalTriangles) * 3 * 6);
        for (uint64_t face = 0; face < totalTriangles; ++face) {
            uint16_t vi[3]{};
            uint16_t ti[3]{};
            for (size_t corner = 0; corner < 3; ++corner) {
                vi[corner] = readLe16(data + faceOffset + (static_cast<size_t>(face) * 8 + corner) * 2);
                ti[corner] = readLe16(data + faceOffset + (static_cast<size_t>(face) * 8 + 3 + corner) * 2);
                if (vi[corner] >= vertexCount) return fail("PC geometry position index is out of range");
                if (uvCount != 0 && ti[corner] >= uvCount)
                    return fail("PC geometry UV index is out of range");
            }
            const float* a = positions[vi[0]].data();
            const float* b = positions[vi[1]].data();
            const float* c = positions[vi[2]].data();
            float normal[3];
            faceNormal(a, b, c, normal);
            const uint16_t ids[3] = {vi[0], vi[1], vi[2]};
            for (size_t corner = 0; corner < 3; ++corner) {
                const auto& p = positions[ids[corner]];
                out.vertices.insert(out.vertices.end(),
                    {p[0], p[1], p[2], normal[0], normal[1], normal[2]});
                if (uvCount != 0) out.textureCoordinates.push_back(uvs[ti[corner]]);
                if (!colorByVertex.empty()) out.colors.push_back(colorByVertex[ids[corner]]);
                includeBounds(out, p.data(), out.vertices.size() == 6);
            }
        }
    } catch (const std::bad_alloc&) {
        return fail("PC geometry allocation failed");
    } catch (...) {
        return fail("PC geometry parsing failed unexpectedly");
    }

    if (colors && colors->placement == TmntPcColorSectionLayout::kPlacementTail) {
        // An in-body array has already been walked past. A tail array is what the walk would otherwise
        // report as opaque bytes, and it is not opaque, so the tail count says so rather than hiding it.
        if (!take(offset, size_t(colors->bytesPerVertex) * vertexCount, size))
            return fail("truncated PC geometry colour section");
    }
    if (!colorByVertex.empty()) out.hasVertexColors = true;
    out.sourceVertexCount = vertexCount;
    out.triangleCount = totalTriangles;
    diagnostics.sourceVertexCount = vertexCount;
    diagnostics.sourceTriangleCount = static_cast<uint32_t>(totalTriangles);
    diagnostics.opaqueTailBytes = size - offset;
    return true;
}

} // namespace tmnt::resources
