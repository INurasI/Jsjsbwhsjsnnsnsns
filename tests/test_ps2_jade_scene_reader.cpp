#include "resources/ps2_jade_scene_reader.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {
void putU32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) bytes[offset + i] = static_cast<uint8_t>(value >> (i * 8));
}
void putF32(std::vector<uint8_t>& bytes, size_t offset, float value) {
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    putU32(bytes, offset, bits);
}
std::vector<uint8_t> makeGao() {
    std::vector<uint8_t> payload(0x100, 0);
    std::memcpy(payload.data(), ".gao", 4);
    putU32(payload, 4, 13);
    putU32(payload, 12, 0x5000); // observed geometry/material reference flags
    // Binary Montreal v13 header includes length-prefixed object name, packed
    // status/visibility/design bytes, then Jade_Matrix at 30 + name length.
    putU32(payload, 16, 4);
    std::memcpy(payload.data() + 20, "Unit", 4);
    const size_t matrixAt = 34;
    const float identity[16] = {
        1,0,0,1, 0,1,0,1, 0,0,1,1, 4.5f,-2.0f,7.25f,1
    };
    for (size_t i = 0; i < 16; ++i) putF32(payload, matrixAt + i * 4, identity[i]);
    putU32(payload, matrixAt + 64, 0x0e); // Translation | Rotation | Scale
    putU32(payload, 126, 0x12345678); // geometry key at nameBytes + 122
    putU32(payload, 130, 0x87654321); // material key
    return payload;
}
std::vector<uint8_t> makeFileEntry(const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> entry(12 + payload.size(), 0);
    putU32(entry, 0, static_cast<uint32_t>(payload.size()));
    putU32(entry, 4, 0xeeffc099);
    putU32(entry, 8, 0x11223344);
    std::copy(payload.begin(), payload.end(), entry.begin() + 12);
    return entry;
}
}

int main() {
    tmnt::resources::Ps2JadeSceneReader reader;
    std::string error;
    std::array<float, 16> matrix{};
    auto payload = makeGao();
    if (!reader.readGameObjectTransform(payload.data(), payload.size(), matrix, error)) {
        std::cerr << "version-13 GAO transform failed: " << error << '\n'; return 1;
    }
    if (std::fabs(matrix[0] - 1.0f) > 1e-6f || std::fabs(matrix[5] - 1.0f) > 1e-6f ||
        std::fabs(matrix[10] - 1.0f) > 1e-6f || std::fabs(matrix[12] - 4.5f) > 1e-6f ||
        std::fabs(matrix[13] + 2.0f) > 1e-6f || std::fabs(matrix[14] - 7.25f) > 1e-6f ||
        std::fabs(matrix[15] - 1.0f) > 1e-6f) return 2;

    putF32(payload, 34 + 60, 0.0f); // serialized W is not part of Jade TRS extraction
    if (!reader.readGameObjectTransform(payload.data(), payload.size(), matrix, error) ||
        matrix[15] != 1.0f || std::fabs(matrix[12] - 4.5f) > 1e-6f) {
        std::cerr << "finite non-unit Jade_Matrix W normalization failed: " << error << '\n'; return 11;
    }
    putF32(payload, 34 + 60, 7.25f);
    if (!reader.readGameObjectTransform(payload.data(), payload.size(), matrix, error) ||
        matrix[15] != 1.0f) {
        std::cerr << "finite Jade_Matrix W value was rejected: " << error << '\n'; return 12;
    }
    payload[4] = 12;
    if (reader.readGameObjectTransform(payload.data(), payload.size(), matrix, error)) return 3;
    payload = makeGao();
    putF32(payload, 34, std::numeric_limits<float>::infinity());
    if (reader.readGameObjectTransform(payload.data(), payload.size(), matrix, error)) return 4;
    payload = makeGao();
    putU32(payload, 34 + 64, 0xffffffffu);
    if (reader.readGameObjectTransform(payload.data(), payload.size(), matrix, error)) return 5;
    payload = makeGao();
    putU32(payload, 16, 0xffffffffu);
    if (reader.readGameObjectTransform(payload.data(), payload.size(), matrix, error)) return 6;
    payload.resize(40);
    if (reader.readGameObjectTransform(payload.data(), payload.size(), matrix, error)) return 7;

    const auto sceneEntry = makeFileEntry(makeGao());
    tmnt::resources::Ps2JadeScene scene;
    if (reader.decodeResource(sceneEntry.data(), sceneEntry.size(), scene, error)) {
        std::cerr << "scene without its referenced external GEO was unexpectedly accepted\n";
        return 8;
    }
    tmnt::resources::Ps2JadeSceneMesh externalMesh;
    externalMesh.geometryKey = 0x12345678;
    externalMesh.mesh.vertices = {0,0,0, 0,0,1};
    externalMesh.mesh.sourceVertexCount = 1;
    std::vector<tmnt::resources::Ps2JadeSceneMesh> externalMeshes;
    externalMeshes.push_back(std::move(externalMesh));
    if (!reader.decodeResource(sceneEntry.data(), sceneEntry.size(), scene, error,
                               &externalMeshes) || scene.instances.size() != 1 ||
        scene.meshes.size() != 1 || scene.instances[0].meshIndex != 0 ||
        scene.instances[0].geometryKey != 0x12345678 || scene.instancesWithoutMesh != 0) {
        std::cerr << "scene external GEO reference resolution failed: " << error << '\n';
        return 9;
    }

    auto invalidTransformPayload = makeGao();
    putU32(invalidTransformPayload, 34 + 64, 0xffffffffu);
    const auto invalidTransformEntry = makeFileEntry(invalidTransformPayload);
    std::vector<tmnt::resources::Ps2JadeSceneMesh> invalidTransformMeshes(1);
    invalidTransformMeshes[0].geometryKey = 0x12345678;
    invalidTransformMeshes[0].mesh.vertices = {0,0,0, 0,0,1};
    if (reader.decodeResource(invalidTransformEntry.data(), invalidTransformEntry.size(), scene, error,
                              &invalidTransformMeshes) ||
        error.find("references with mesh=1")==std::string::npos ||
        error.find("rejected GAO transforms=1")==std::string::npos ||
        error.find("unsupported TypeFlags")==std::string::npos) {
        std::cerr << "invalid-transform scene diagnostic did not identify the blocker: " << error << '\n';
        return 10;
    }

    std::cout << "PS2 Jade scene reader tests passed: transforms and local/external GEO placement\n";
    return 0;
}
