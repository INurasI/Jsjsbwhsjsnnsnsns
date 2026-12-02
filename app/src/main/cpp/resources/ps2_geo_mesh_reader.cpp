#include "ps2_geo_mesh_reader.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <unordered_map>

namespace tmnt::resources {
namespace {
constexpr uint32_t kFileEntryMagic = 0xEEFFC099u;
constexpr uint32_t kElementMarker = 0xF0CEFACEu;
constexpr uint32_t kElementsEnd = 0xDEADBEEFu;
constexpr size_t kBoneCountOffset = 0x18;
constexpr size_t kBoneRecordBytes = 72;
constexpr size_t kVuMemoryBytes = 0x4000;
constexpr uint32_t kMaxBones = 4096;
constexpr uint32_t kMaxElements = 128;
constexpr uint32_t kMaxDmaProgramsPerElement = 4096;
constexpr uint32_t kMaxStreams = 64;
constexpr uint32_t kMaxStreamBytes = 64u * 1024u * 1024u;
constexpr size_t kMaxOutputTriangles = 300000;

bool rangeOk(size_t length, size_t offset, size_t count) {
    return offset <= length && count <= length - offset;
}

bool readU32(const uint8_t* data, size_t length, size_t offset, uint32_t& out) {
    if (!rangeOk(length, offset, 4)) return false;
    out = uint32_t(data[offset]) | (uint32_t(data[offset + 1]) << 8) |
          (uint32_t(data[offset + 2]) << 16) | (uint32_t(data[offset + 3]) << 24);
    return true;
}

bool readI32(const uint8_t* data, size_t length, size_t offset, int32_t& out) {
    uint32_t value;
    if (!readU32(data, length, offset, value)) return false;
    std::memcpy(&out, &value, sizeof(out));
    return true;
}

bool readF32(const uint8_t* data, size_t length, size_t offset, float& out) {
    uint32_t value;
    if (!readU32(data, length, offset, value)) return false;
    std::memcpy(&out, &value, sizeof(out));
    return std::isfinite(out);
}

uint32_t u32At(const std::array<uint8_t, kVuMemoryBytes>& memory, size_t offset) {
    return uint32_t(memory[offset]) | (uint32_t(memory[offset + 1]) << 8) |
           (uint32_t(memory[offset + 2]) << 16) | (uint32_t(memory[offset + 3]) << 24);
}

int32_t i32At(const std::array<uint8_t, kVuMemoryBytes>& memory, size_t offset) {
    const uint32_t value = u32At(memory, offset);
    int32_t result;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}

float f32At(const std::array<uint8_t, kVuMemoryBytes>& memory, size_t offset) {
    const uint32_t value = u32At(memory, offset);
    float result;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}

struct ElementInfo {
    std::array<float, 8> bounds{};
    uint32_t triangleCount = 0;
    std::vector<uint8_t> palette;
    std::unordered_map<int32_t, std::vector<uint8_t>> vifStreams;
};

struct VertexSkin {
    std::array<uint16_t, 4> joints{};
    std::array<float, 4> weights{};
};

void appendVertexSkin(const VertexSkin& skin, ObjMesh& out) {
    out.boneIndices.push_back(skin.joints);
    out.boneWeights.push_back(skin.weights);
}

bool emitTriangle(const std::array<float, 3>& a, const std::array<float, 3>& b,
                  const std::array<float, 3>& c, const VertexSkin& skinA,
                  const VertexSkin& skinB, const VertexSkin& skinC,
                  const std::array<float, 3>* sourceNormals,
                  const std::array<float, 4>* sourceColors,
                  ObjMesh& out, std::string& error) {
    const float ux=b[0]-a[0], uy=b[1]-a[1], uz=b[2]-a[2];
    const float vx=c[0]-a[0], vy=c[1]-a[1], vz=c[2]-a[2];
    float nx=uy*vz-uz*vy, ny=uz*vx-ux*vz, nz=ux*vy-uy*vx;
    const float magnitude=std::sqrt(nx*nx+ny*ny+nz*nz);
    if (!std::isfinite(magnitude) || magnitude < 1e-12f) {
        error = "GEO strip contains a degenerate triangle";
        return false;
    }
    nx/=magnitude; ny/=magnitude; nz/=magnitude;
    const std::array<float, 3> points[3] = {a,b,c};
    const VertexSkin skins[3] = {skinA,skinB,skinC};
    const float faceNormal[3] = {nx, ny, nz};
    const size_t faceOrder[2][3] = {{0,1,2},{0,2,1}};
    for (size_t face = 0; face < 2; ++face) {
        for (size_t corner = 0; corner < 3; ++corner) {
            const size_t index = faceOrder[face][corner];
            const auto& p = points[index];
            std::array<float, 3> normal = {faceNormal[0], faceNormal[1], faceNormal[2]};
            if (sourceNormals != nullptr) {
                const auto& supplied = sourceNormals[index];
                const float length = std::sqrt(supplied[0]*supplied[0] + supplied[1]*supplied[1] + supplied[2]*supplied[2]);
                if (std::isfinite(length) && length > 1e-6f) {
                    normal = {supplied[0]/length, supplied[1]/length, supplied[2]/length};
                    if (face == 1) for (float& component : normal) component = -component;
                }
            } else if (face == 1) {
                for (float& component : normal) component = -component;
            }
            out.vertices.insert(out.vertices.end(), {p[0],p[1],p[2],normal[0],normal[1],normal[2]});
            if (out.hasVertexColors) {
                const std::array<float, 4> color = sourceColors != nullptr
                    ? sourceColors[index] : std::array<float, 4>{1.0f, 1.0f, 1.0f, 1.0f};
                out.colors.push_back(color);
            }
            appendVertexSkin(skins[index], out);
        }
    }
    out.triangleCount += 2;
    return true;
}

bool decodeSnapshot(const std::array<uint8_t, kVuMemoryBytes>& memory, int32_t dmaId,
                    const ElementInfo& element, ObjMesh& out, uint64_t& sourceVertices,
                    uint64_t& sourceTriangles, std::string& error) {
    // The observed DMA-ID-1 layout uses 40 slots when a local bone palette is
    // present and 64 slots for static/unskinned elements.
    const bool skinnedLayout = element.palette.size() >= 2;
    const size_t slots = skinnedLayout ? 40 : 64;
    const uint64_t gifTag = uint64_t(u32At(memory, 32)) |
                            (uint64_t(u32At(memory, 36)) << 32);
    const uint32_t nloop = static_cast<uint32_t>(gifTag & 0x7fffu);
    const bool primitiveInTag = (gifTag & (uint64_t{1} << 46)) != 0;
    const uint32_t primitiveType = static_cast<uint32_t>((gifTag >> 47) & 7u);
    if (primitiveInTag && primitiveType != 3u && primitiveType != 4u && primitiveType != 5u) {
        error = "GEO GIFtag selects non-triangle or unsupported primitive type " +
                std::to_string(primitiveType);
        return false;
    }
    if (nloop == 0 || nloop > slots) { error = "GEO GIFtag NLOOP is outside the observed VU staging record"; return false; }
    const bool hasUvs = dmaId == 0 || dmaId == 1 || dmaId == 3;
    const bool hasNormals = dmaId == 1 || dmaId == 2;
    const bool hasColors = dmaId == -1 || dmaId == 0 || dmaId == 2;
    const size_t positionOffset = (skinnedLayout ? 0x53u : 0x03u) * 16;
    const size_t attributeOffset = positionOffset + slots * 16;
    const size_t uvOffset = attributeOffset;
    const size_t normalOffset = attributeOffset + (hasUvs ? slots * 16 : 0);
    size_t colorOffset = attributeOffset;
    if (dmaId == -1) colorOffset += slots * 16; // opaque padding precedes colors
    else {
        if (hasUvs) colorOffset += slots * 16;
        if (hasNormals) colorOffset += slots * 16;
    }
    if (hasColors && !out.hasVertexColors) {
        out.colors.resize(out.vertices.size() / 6, {1.0f, 1.0f, 1.0f, 1.0f});
        out.hasVertexColors = true;
    }
    std::array<std::array<float, 3>, 64> positions{};
    std::array<std::array<float, 3>, 64> normals{};
    std::array<std::array<float, 4>, 64> colors{};
    if (hasColors) {
        for (size_t i = 0; i < nloop; ++i) {
            for (size_t channel = 0; channel < 4; ++channel) {
                colors[i][channel] = std::min(1.0f,
                    2.0f * static_cast<float>(memory[colorOffset + i * 16 + channel * 4]) / 255.0f);
            }
        }
    }
    if (hasNormals) {
        for (size_t i = 0; i < nloop; ++i) {
            for (size_t axis = 0; axis < 3; ++axis) {
                normals[i][axis] = static_cast<float>(i32At(memory, normalOffset + i * 16 + axis * 4));
            }
        }
    }
    for (size_t i = 0; i < nloop; ++i) {
        for (size_t axis = 0; axis < 3; ++axis) {
            positions[i][axis] = f32At(memory, positionOffset + i * 16 + axis * 4);
            if (!std::isfinite(positions[i][axis]) ||
                positions[i][axis] < element.bounds[axis] - 1e-4f ||
                positions[i][axis] > element.bounds[axis + 4] + 1e-4f) {
                error = "decoded GEO vertex is non-finite or outside its stored element bounds";
                return false;
            }
        }
        const float w = f32At(memory, positionOffset + i * 16 + 12);
        if (!std::isfinite(w)) { error = "decoded GEO vertex has a non-finite fourth component"; return false; }
    }

    std::array<VertexSkin, 64> vertexSkins{};
    if (skinnedLayout) {
        const size_t indexOffset = 48;
        const size_t weightOffset = indexOffset + slots * 16;
        for (size_t vertex = 0; vertex < nloop; ++vertex) {
            float sum = 0.0f;
            for (size_t influence = 0; influence < 3; ++influence) {
                const int32_t encodedIndex = i32At(memory, indexOffset + vertex * 16 + influence * 4);
                const float weight = f32At(memory, weightOffset + vertex * 16 + influence * 4);
                if (!std::isfinite(weight) || weight < -1e-6f) {
                    error = "GEO vertex has a negative or non-finite bone weight"; return false;
                }
                if (weight <= 1e-7f) continue;
                if (encodedIndex <= 0 || encodedIndex % 4 != 0) {
                    error = "GEO vertex has an invalid encoded bone-palette offset"; return false;
                }
                const size_t paletteSlot = static_cast<size_t>(encodedIndex / 4 - 1);
                if (paletteSlot >= element.palette.size()) {
                    error = "GEO vertex bone-palette slot exceeds the element palette"; return false;
                }
                vertexSkins[vertex].joints[influence] = element.palette[paletteSlot];
                vertexSkins[vertex].weights[influence] = weight;
                sum += weight;
            }
            if (std::fabs(sum - 1.0f) > 0.01f) {
                error = "GEO vertex bone weights do not sum to one"; return false;
            }
        }
    } else {
        for (size_t vertex = 0; vertex < nloop; ++vertex) {
            vertexSkins[vertex].joints[0] = 0;
            vertexSkins[vertex].weights[0] = 1.0f;
        }
    }

    sourceVertices += nloop;
    const auto stripFlagAt = [&](size_t vertex) {
        if (hasUvs) return i32At(memory, uvOffset + vertex * 16 + 8);
        if (hasNormals) return i32At(memory, normalOffset + vertex * 16 + 12);
        return vertex < 2 ? 1 : 0;
    };
    const auto appendSourceTriangle = [&](size_t a, size_t b, size_t c) {
        if (out.triangleCount + 2 > kMaxOutputTriangles) {
            error = "GEO mesh exceeds output triangle safety limit";
            return false;
        }
        const std::array<float, 3> triangleNormals[3] = {normals[a], normals[b], normals[c]};
        const std::array<float, 4> triangleColors[3] = {colors[a], colors[b], colors[c]};
        if (!emitTriangle(positions[a], positions[b], positions[c],
                          vertexSkins[a], vertexSkins[b], vertexSkins[c],
                          triangleNormals, hasColors ? triangleColors : nullptr,
                          out, error)) return false;
        ++sourceTriangles;
        return true;
    };
    const uint32_t topology = primitiveInTag ? primitiveType : 4u;
    if (topology == 3u) {
        if (nloop % 3u != 0) {
            error = "GEO triangle-list GIFtag has a vertex count not divisible by three";
            return false;
        }
        for (size_t i = 0; i < nloop; i += 3)
            if (!appendSourceTriangle(i, i + 1, i + 2)) return false;
    } else if (topology == 4u) {
        for (size_t i = 2; i < nloop; ++i) {
            if (stripFlagAt(i) != 0) continue;
            // PS2 triangle strips alternate winding for every new triangle.
            const size_t first = (i & 1u) ? i - 1 : i - 2;
            const size_t second = (i & 1u) ? i - 2 : i - 1;
            if (!appendSourceTriangle(first, second, i)) return false;
        }
    } else { // GIF PRIM 5: triangle fan
        for (size_t i = 2; i < nloop; ++i) {
            if (stripFlagAt(i) != 0) continue;
            if (!appendSourceTriangle(0, i - 1, i)) return false;
        }
    }

    for (size_t i = 0; i < nloop; ++i) for (size_t axis = 0; axis < 3; ++axis) {
        const float value = positions[i][axis];
        out.boundsMin[axis] = std::min(out.boundsMin[axis], value);
        out.boundsMax[axis] = std::max(out.boundsMax[axis], value);
    }
    return true;
}

bool executeVif(const std::vector<uint8_t>& program, int32_t dmaId, const ElementInfo& element,
                ObjMesh& out, uint64_t& sourceVertices, uint64_t& sourceTriangles,
                std::string& error) {
    if (program.empty() || program.size() % 4 != 0) { error = "assembled GEO VIF stream is empty or unaligned"; return false; }
    std::array<uint8_t, kVuMemoryBytes> memory{};
    size_t cursor = 0;
    bool pendingWrites = false;
    uint32_t cycleLength = 1, writeLength = 1, mode = 0, mask = 0;
    uint32_t base = 0, offsetReg = 0, tops = 0;
    bool doubleBuffer = false;
    std::array<uint32_t, 4> row{}, col{};
    while (cursor < program.size()) {
        if (program.size() - cursor < 4) { error = "truncated GEO VIF command"; return false; }
        const uint32_t word = uint32_t(program[cursor]) | (uint32_t(program[cursor+1]) << 8) |
                              (uint32_t(program[cursor+2]) << 16) | (uint32_t(program[cursor+3]) << 24);
        cursor += 4;
        const uint32_t command = (word >> 24) & 0x7fu;
        const uint32_t number = (word >> 16) & 0xffu;
        const uint32_t immediate = word & 0xffffu;
        if (command == 0x00) continue; // NOP
        if (command == 0x01) { // STCYCL
            cycleLength = immediate & 0xffu;
            writeLength = (immediate >> 8) & 0xffu;
            if (cycleLength == 0) cycleLength = 256;
            if (writeLength == 0) writeLength = 256;
            continue;
        }
        if (command == 0x02) { // OFFSET resets the double-buffer state and TOPS
            offsetReg = immediate & 0x3ffu;
            tops = base;
            doubleBuffer = false;
            continue;
        }
        if (command == 0x03) { base = immediate & 0x3ffu; continue; } // BASE
        if (command == 0x04) continue; // ITOP is not used by the mesh staging subset
        if (command == 0x05) { mode = immediate & 3u; continue; } // STMOD
        if (command == 0x20) { // STMASK
            if (program.size() - cursor < 4) { error = "truncated GEO VIF STMASK payload"; return false; }
            mask = uint32_t(program[cursor]) | (uint32_t(program[cursor+1]) << 8) |
                   (uint32_t(program[cursor+2]) << 16) | (uint32_t(program[cursor+3]) << 24);
            cursor += 4;
            continue;
        }
        if (command == 0x30 || command == 0x31) { // STROW / STCOL
            if (program.size() - cursor < 16) { error = "truncated GEO VIF STROW/STCOL payload"; return false; }
            auto& values = command == 0x30 ? row : col;
            for (size_t lane = 0; lane < 4; ++lane) {
                const size_t at = cursor + lane * 4;
                values[lane] = uint32_t(program[at]) | (uint32_t(program[at+1]) << 8) |
                               (uint32_t(program[at+2]) << 16) | (uint32_t(program[at+3]) << 24);
            }
            cursor += 16;
            continue;
        }
        if (command == 0x10 || command == 0x11 || command == 0x13 ||
            command == 0x14 || command == 0x15 || command == 0x17) {
            // Flush/MSCAL commands delimit CPU-visible batches. They do not
            // execute the absent PS2 VU microprogram in this importer.
            if (command == 0x14 || command == 0x15 || command == 0x17) {
                if (pendingWrites) {
                    if (!decodeSnapshot(memory, dmaId, element, out, sourceVertices, sourceTriangles, error)) return false;
                    pendingWrites = false;
                }
                if (doubleBuffer) {
                    tops = base;
                    doubleBuffer = false;
                } else {
                    tops = base + offsetReg;
                    doubleBuffer = true;
                }
            }
            continue;
        }
        if (command < 0x60 || command > 0x7f) {
            error = "GEO VIF opcode 0x" + std::to_string(command) + " at byte " + std::to_string(cursor - 4) + " is outside the observed NOP/UNPACK/MSCNT subset";
            return false;
        }
        const bool masked = (command & 0x10u) != 0;
        const uint32_t components = ((command >> 2) & 3u) + 1u;
        const uint32_t format = command & 3u;
        const bool packedV4_5 = format == 3u;
        if (packedV4_5 && components != 4u) {
            error = "GEO V4_5 UNPACK is only valid for a four-component vector"; return false;
        }
        // V4_5 is one packed 16-bit word per vector, expanded to 4 lanes.
        const uint32_t width = format == 0 ? 4u : format == 1 ? 2u : format == 2 ? 1u : 2u;
        const uint32_t count = number ? number : 256u;
        if (count > 256u) { error = "GEO UNPACK count exceeds VIF limit"; return false; }
        const uint32_t targetWord = ((immediate & 0x3ffu) +
                                     ((immediate & 0x8000u) ? tops : 0u)) & 0x3ffu;
        size_t targetAddress = static_cast<size_t>(targetWord) * 16;
        const bool unsignedData = (immediate & 0x4000u) != 0;
        const bool fillCycle = cycleLength < writeLength;
        size_t sourceOffset = 0;
        uint32_t cycleCursor = 0;
        for (uint32_t vector = 0; vector < count; ++vector) {
            const uint32_t maskRow = std::min(cycleCursor, 3u);
            std::array<bool, 4> sourceLanes{};
            bool packedSourceUsed = false;
            for (uint32_t lane = 0; lane < 4; ++lane) {
                const uint32_t maskMode = masked ? ((mask >> (maskRow * 8 + lane * 2)) & 3u) : 0u;
                const uint32_t sourceComponent = lane % components;
                uint32_t value = 0;
                if (maskMode == 0) {
                    const size_t source = cursor + sourceOffset +
                                          (packedV4_5 ? 0u : sourceComponent * width);
                    if (!rangeOk(program.size(), source, width)) {
                        error = "GEO VIF UNPACK source data is truncated"; return false;
                    }
                    if (packedV4_5) {
                        const uint16_t packed = uint16_t(program[source]) |
                                                (uint16_t(program[source+1]) << 8);
                        switch (lane) {
                            case 0: value = (packed & 0x001fu) << 3; break;
                            case 1: value = (packed & 0x03e0u) >> 2; break;
                            case 2: value = (packed & 0x7c00u) >> 7; break;
                            default: value = (packed & 0x8000u) >> 8; break;
                        }
                        packedSourceUsed = true;
                    } else if (width == 4) {
                        value = uint32_t(program[source]) | (uint32_t(program[source+1]) << 8) |
                                (uint32_t(program[source+2]) << 16) | (uint32_t(program[source+3]) << 24);
                    } else if (width == 2) {
                        const uint16_t raw = uint16_t(program[source]) | (uint16_t(program[source+1]) << 8);
                        value = unsignedData ? raw : static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(raw)));
                    } else {
                        const uint8_t raw = program[source];
                        value = unsignedData ? raw : static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(raw)));
                    }
                    if (!packedV4_5) {
                        if (mode == 1 || mode == 2) value += row[lane];
                        if (mode == 2 || mode == 3) row[lane] = value;
                    }
                    if (components == 1) sourceLanes[0] = true;
                    else if (components == 2) sourceLanes[lane % 2] = true;
                    else if (components == 3) { if (lane < 3) sourceLanes[lane] = true; }
                    else sourceLanes[lane] = true;
                } else if (maskMode == 1) {
                    value = row[lane];
                } else if (maskMode == 2) {
                    value = col[maskRow];
                } // mode 3 preserves the prior VU word

                const size_t destination = targetAddress + lane * 4;
                if (maskMode != 3) {
                    if (!rangeOk(memory.size(), destination, 4)) {
                        error = "GEO VIF UNPACK target exceeds VU data memory"; return false;
                    }
                    memory[destination] = static_cast<uint8_t>(value);
                    memory[destination+1] = static_cast<uint8_t>(value >> 8);
                    memory[destination+2] = static_cast<uint8_t>(value >> 16);
                    memory[destination+3] = static_cast<uint8_t>(value >> 24);
                }
            }
            size_t sourceBytes = packedV4_5 ? (packedSourceUsed ? 2u : 0u) : 0u;
            if (!packedV4_5)
                for (bool used : sourceLanes) if (used) sourceBytes += width;
            targetAddress = (targetAddress + 16) & 0x3ff0u;
            ++cycleCursor;
            if (fillCycle) {
                if (cycleCursor <= cycleLength) sourceOffset += sourceBytes;
                else if (cycleCursor == writeLength) cycleCursor = 0;
            } else {
                sourceOffset += sourceBytes;
                if (cycleCursor >= writeLength) {
                    targetAddress = (targetAddress + static_cast<size_t>(cycleLength - writeLength) * 16) & 0x3ff0u;
                    cycleCursor = 0;
                }
            }
        }
        const size_t alignedBytes = (sourceOffset + 3u) & ~size_t(3u);
        if (!rangeOk(program.size(), cursor, alignedBytes)) {
            error = "GEO VIF UNPACK source data is truncated"; return false;
        }
        cursor += alignedBytes;
        pendingWrites = true;
    }
    if (pendingWrites && !decodeSnapshot(memory, dmaId, element, out, sourceVertices, sourceTriangles, error)) return false;
    return true;
}

bool assembleDma(const uint8_t* data, size_t length, size_t& cursor, size_t programEnd,
                 const ElementInfo& element, std::vector<uint8_t>& assembled, std::string& error) {
    uint32_t tags = 0;
    while (cursor < programEnd) {
        if (++tags > 4096 || !rangeOk(length, cursor, 16) || cursor + 16 > programEnd) {
            error = "truncated or excessive GEO DMA tag chain"; return false;
        }
        uint64_t tag = 0;
        for (unsigned i = 0; i < 8; ++i) tag |= uint64_t(data[cursor + i]) << (8 * i);
        const uint32_t qwc = static_cast<uint32_t>(tag & 0xffffu);
        const uint32_t tagId = static_cast<uint32_t>((tag >> 28) & 7u);
        const uint32_t address = static_cast<uint32_t>((tag >> 32) & 0x7fffffffu);
        const size_t extraBytes = (tagId == 0 || tagId == 3 || tagId == 4) ? 0 : static_cast<size_t>(qwc) * 16;
        if (extraBytes > kMaxStreamBytes || !rangeOk(length, cursor + 16, extraBytes) || cursor + 16 + extraBytes > programEnd) {
            error = "GEO DMA inline payload exceeds declared bounds"; return false;
        }
        if (assembled.size() > kMaxStreamBytes || extraBytes > kMaxStreamBytes - assembled.size() ||
            8 > kMaxStreamBytes - assembled.size() - extraBytes) {
            error = "assembled GEO VIF stream exceeds limit"; return false;
        }
        assembled.insert(assembled.end(), data + cursor + 8, data + cursor + 16);
        if (tagId == 3) {
            const int32_t streamId = static_cast<int32_t>((address >> 24) & 0xffu);
            const size_t offset = address & 0xffffffu;
            const auto found = element.vifStreams.find(streamId);
            const size_t requested = static_cast<size_t>(qwc) * 16;
            if (found == element.vifStreams.end() || !rangeOk(found->second.size(), offset, requested)) {
                error = "GEO DMA REF references a missing or out-of-range VIF stream"; return false;
            }
            assembled.insert(assembled.end(), found->second.begin() + static_cast<ptrdiff_t>(offset),
                             found->second.begin() + static_cast<ptrdiff_t>(offset + requested));
        } else if (tagId == 1 || tagId == 6 || tagId == 7) {
            assembled.insert(assembled.end(), data + cursor + 16, data + cursor + 16 + extraBytes);
        } else {
            error = "unsupported nonlinear GEO DMA tag ID"; return false;
        }
        cursor += 16 + extraBytes;
    }
    return cursor == programEnd;
}

bool parseElement(const uint8_t* data, size_t length, size_t& cursor, ObjMesh& out,
                  uint64_t& sourceVertices, uint64_t& sourceTriangles, std::string& error) {
    ElementInfo element;
    if (!rangeOk(length, cursor, 40)) { error = "truncated GEO element header"; return false; }
    for (size_t i = 0; i < 8; ++i) if (!readF32(data, length, cursor + i*4, element.bounds[i])) {
        error = "GEO element has non-finite bounds"; return false;
    }
    cursor += 32;
    uint32_t localBoneCount;
    if (!readU32(data,length,cursor,element.triangleCount) || !readU32(data,length,cursor+4,localBoneCount) || localBoneCount > kMaxBones) {
        error = "invalid GEO triangle or local-bone count"; return false;
    }
    cursor += 8;
    if (!rangeOk(length,cursor,localBoneCount)) { error = "truncated GEO local-bone palette"; return false; }
    element.palette.assign(data+cursor,data+cursor+localBoneCount);
    if (!out.skeleton.empty()) {
        for (uint8_t boneId : element.palette) {
            if (boneId >= out.skeleton.size()) {
                error = "GEO local palette references a bone outside the decoded GEO bone table";
                return false;
            }
        }
    }
    cursor += localBoneCount;
    uint32_t vifCount;
    if (!readU32(data,length,cursor,vifCount) || vifCount > kMaxStreams) { error="invalid GEO VIF stream count"; return false; }
    cursor += 4;
    for (uint32_t i=0;i<vifCount;++i) {
        int32_t streamId; uint32_t streamSize;
        if (!readI32(data,length,cursor,streamId) || !readU32(data,length,cursor+4,streamSize) || streamSize>kMaxStreamBytes) {
            error="invalid GEO VIF stream header"; return false;
        }
        cursor+=8;
        if (!rangeOk(length,cursor,streamSize) || element.vifStreams.count(streamId)) { error="truncated or duplicate GEO VIF stream"; return false; }
        element.vifStreams.emplace(streamId,std::vector<uint8_t>(data+cursor,data+cursor+streamSize));
        cursor+=streamSize;
    }
    uint32_t dmaCount;
    if (!readU32(data,length,cursor,dmaCount)) {
        error="truncated GEO DMA program count"; return false;
    }
    cursor+=4;
    // The Jade PS2 serializer permits zero DMA-chain programs for a mesh
    // element. Such elements contribute no decoded triangles; skip them and
    // continue so later renderable elements in the same GEO remain usable.
    if (dmaCount == 0) return true;
    if (dmaCount > kMaxDmaProgramsPerElement) {
        error="GEO DMA program count " + std::to_string(dmaCount) + " exceeds the bounded 4096 limit";
        return false;
    }
    for (uint32_t dma = 0; dma < dmaCount; ++dma) {
        int32_t dmaId; uint32_t programSize;
        if (!readI32(data,length,cursor,dmaId) || !readU32(data,length,cursor+4,programSize) ||
            programSize > kMaxStreamBytes || programSize%16) {
            error="invalid GEO DMA program header"; return false;
        }
        if (dmaId < -1 || dmaId > 3) {
            error = "GEO DMA ID " + std::to_string(dmaId) +
                    " has no verified VU staging attribute layout";
            return false;
        }
        cursor+=8;
        if (!rangeOk(length,cursor,programSize)) { error="truncated GEO DMA program"; return false; }
        const size_t programEnd=cursor+programSize;
        std::vector<uint8_t> vifProgram;
        if (!assembleDma(data,length,cursor,programEnd,element,vifProgram,error)) return false;
        // DMA ID selects an observed attribute-staging layout, not an opcode set;
        // only Ray1Map's observed -1 and 0..3 layouts are trusted.
        if (vifProgram.empty()) { error="empty GEO VIF program"; return false; }
        // Each observed DMA chain is an independent VIF upload/batch. The
        // bounded VU staging subset is restarted per chain. The stored
        // TrianglesCount field is informational/unused in the Jade serializer,
        // so do not reject otherwise valid batches when it disagrees.
        if (!executeVif(vifProgram,dmaId,element,out,sourceVertices,sourceTriangles,error)) return false;
    }
    return true;
}

} // namespace

bool Ps2GeoMeshReader::decode(const uint8_t* input, size_t inputSize, ObjMesh& out, std::string& error) const {
    out = {};
    std::fill(out.boundsMin, out.boundsMin + 3, std::numeric_limits<float>::max());
    std::fill(out.boundsMax, out.boundsMax + 3, std::numeric_limits<float>::lowest());
    if (!input || inputSize == 0 || inputSize > kMaxPayloadBytes) {
        error="GEO payload is empty or exceeds 64 MiB"; return false;
    }
    const uint8_t* data=input;
    size_t length=inputSize;
    uint32_t magic=0;
    if (readU32(data,length,4,magic) && magic==kFileEntryMagic) {
        uint32_t wrappedSize;
        if (!readU32(data,length,0,wrappedSize) || wrappedSize != length-12) { error="GEO FileEntry wrapper size mismatch"; return false; }
        data+=12; length=wrappedSize;
    }
    if (length < 0x1c) { error="GEO payload shorter than observed prefix"; return false; }
    uint32_t prefixCount=0, bufferSize=0, marker=0;
    size_t boneTableEnd=0;
    bool countedBoneTable=false;
    if (readU32(data,length,kBoneCountOffset,prefixCount) && prefixCount<=kMaxBones) {
        const size_t candidateEnd=0x1c+static_cast<size_t>(prefixCount)*kBoneRecordBytes;
        if (rangeOk(length,candidateEnd,8) && readU32(data,length,candidateEnd,bufferSize) &&
            readU32(data,length,candidateEnd+4,marker) && marker==kElementMarker &&
            bufferSize==length-candidateEnd) {
            boneTableEnd=candidateEnd;
            countedBoneTable=true;
        }
    }
    if (!countedBoneTable) {
        // A small number of verified unskinned siblings place the exact-size
        // marker at an alternate aligned prefix offset; accept only one exact match.
        size_t matchedOffset=0, matchCount=0;
        const size_t scanEnd=std::min<size_t>(0x40,length>=8?length-8:0);
        for (size_t offset=0x1c;offset<=scanEnd;offset+=4) {
            uint32_t sizeWord=0,markerWord=0;
            if (readU32(data,length,offset,sizeWord) && readU32(data,length,offset+4,markerWord) &&
                markerWord==kElementMarker && sizeWord==length-offset) {
                matchedOffset=offset; ++matchCount;
            }
        }
        if (matchCount!=1) {
            error="no unique exact-size GEO element-buffer framing matched"; return false;
        }
        boneTableEnd=matchedOffset;
    }
    if (countedBoneTable && prefixCount > 0) {
        out.skeleton.resize(prefixCount);
        std::vector<bool> seen(prefixCount, false);
        for (uint32_t record = 0; record < prefixCount; ++record) {
            const size_t offset = 0x1c + static_cast<size_t>(record) * kBoneRecordBytes;
            uint32_t boneIndex = 0;
            if (!readU32(data, length, offset, boneIndex) || boneIndex >= prefixCount || seen[boneIndex]) {
                error = "GEO bone table has an invalid or duplicate stored bone index";
                out = {}; return false;
            }
            seen[boneIndex] = true;
            auto& bone = out.skeleton[boneIndex];
            for (size_t value = 0; value < 16; ++value) {
                if (!readF32(data, length, offset + 4 + value * 4,
                             bone.inverseGlobalBindMatrix[value])) {
                    error = "GEO inverse-bind matrix contains a non-finite value";
                    out = {}; return false;
                }
            }
        }
    }

    size_t cursor=boneTableEnd+8;
    uint32_t elementCount;
    if (!readU32(data,length,cursor,elementCount) || elementCount==0 || elementCount>kMaxElements) {
        error="invalid GEO mesh element count"; return false;
    }
    cursor+=4;
    uint64_t sourceVertices=0,sourceTriangles=0;
    for (uint32_t i=0;i<elementCount;++i) {
        if (!parseElement(data,length,cursor,out,sourceVertices,sourceTriangles,error)) { out={}; return false; }
    }
    uint32_t endMarker=0;
    if (!readU32(data,length,cursor,endMarker) || endMarker!=kElementsEnd) {
        out={};
        error="GEO DEADBEEF end marker missing at byte offset " + std::to_string(cursor) +
              " (found decimal value " + std::to_string(endMarker) + ")";
        return false;
    }
    cursor+=4;
    // The Jade serializer bounds ElementDataBuffer by its declared size and
    // explicitly seeks to that boundary if fields remain after DEADBEEF. Keep
    // those bytes opaque; they may belong to a platform/version extension.
    // The complete input is already capped by kMaxPayloadBytes and no tail
    // allocation or interpretation is performed here.
    out.sourceVertexCount=sourceVertices;
    if (sourceTriangles == 0) {
        out = {};
        error = "GEO has no renderable VIF/DMA mesh batches";
        return false;
    }
    return true;
}

} // namespace tmnt::resources
