#include "resources/ps2_skeleton_reader.h"

#include "resources/ps2_resource_decoder.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace tmnt::resources {
namespace {
constexpr size_t kMaxSkeletonBones = 128;
constexpr size_t kGaoLocalRootMatrixOffset = 0x3c;
constexpr float kBindMatrixTolerance = 5e-4f;

uint32_t readLe32(const uint8_t* data) {
    return uint32_t(data[0]) | (uint32_t(data[1]) << 8) |
           (uint32_t(data[2]) << 16) | (uint32_t(data[3]) << 24);
}

bool isGao(const uint8_t* data, size_t bytes) {
    return bytes >= 4 && data[0] == '.' && data[1] == 'g' && data[2] == 'a' && data[3] == 'o';
}

bool readMatrix(const uint8_t* data, size_t bytes, size_t offset,
                std::array<float, 16>& matrix) {
    if (offset > bytes || bytes - offset < 16 * sizeof(float)) return false;
    for (size_t i = 0; i < matrix.size(); ++i) {
        uint32_t bits = readLe32(data + offset + i * 4);
        std::memcpy(&matrix[i], &bits, sizeof(bits));
        if (!std::isfinite(matrix[i])) return false;
    }
    // This record layout is serialized as row-vector affine matrices. Keeping
    // the row-major values flat is the corresponding column-major C matrix.
    if (std::fabs(matrix[3]) > 1e-4f || std::fabs(matrix[7]) > 1e-4f ||
        std::fabs(matrix[11]) > 1e-4f || std::fabs(matrix[15] - 1.0f) > 1e-4f)
        return false;
    return true;
}

std::array<float, 16> multiply(const std::array<float, 16>& a,
                               const std::array<float, 16>& b) {
    std::array<float, 16> result{};
    for (size_t column = 0; column < 4; ++column) {
        for (size_t row = 0; row < 4; ++row) {
            for (size_t k = 0; k < 4; ++k)
                result[column * 4 + row] += a[k * 4 + row] * b[column * 4 + k];
        }
    }
    return result;
}

bool validBindMatrix(const std::array<float, 16>& local) {
    // Reject malformed/non-rigid candidates; scale/shear support is not verified
    // for the sampled Jade skeleton branch.
    for (size_t first = 0; first < 3; ++first) {
        float norm = 0.0f;
        for (size_t row = 0; row < 3; ++row) {
            const float value = local[first * 4 + row];
            norm += value * value;
        }
        if (std::fabs(norm - 1.0f) > 2e-3f) return false;
        for (size_t second = first + 1; second < 3; ++second) {
            float dot = 0.0f;
            for (size_t row = 0; row < 3; ++row)
                dot += local[first * 4 + row] * local[second * 4 + row];
            if (std::fabs(dot) > 2e-3f) return false;
        }
    }
    return true;
}

} // namespace

bool Ps2SkeletonReader::decodeModel(const uint8_t* decodedEntries, size_t decodedBytes,
                                    uint32_t modelKey, size_t boneReferencesOffset,
                                    ObjMesh& mesh, std::string& error) const {
    if (!decodedEntries || decodedBytes == 0 || decodedBytes > Ps2ResourceDecoder::kMaxDecodedBytes) {
        error = "decoded FileEntry stream is empty or exceeds the safe resource limit";
        return false;
    }
    if (mesh.skeleton.empty() || mesh.skeleton.size() > kMaxSkeletonBones) {
        error = "selected GEO does not provide a supported inverse-bind skeleton table";
        return false;
    }
    JadeFileEntryReport report;
    Ps2ResourceDecoder decoder;
    if (!decoder.inspectFileEntries(decodedEntries, decodedBytes, report, error)) return false;
    std::unordered_map<uint32_t, const JadeFileEntryRecord*> records;
    records.reserve(report.records.size());
    for (const auto& record : report.records) records[record.key] = &record;
    auto modelIt = records.find(modelKey);
    if (modelIt == records.end()) {
        error = "selected model GAO key was not found in the decoded resource";
        return false;
    }
    const auto& modelRecord = *modelIt->second;
    const uint8_t* model = decodedEntries + modelRecord.payloadOffset;
    const size_t modelBytes = modelRecord.payloadBytes;
    if (!isGao(model, modelBytes) || boneReferencesOffset > modelBytes ||
        mesh.skeleton.size() > (modelBytes - boneReferencesOffset) / 8) {
        error = "model GAO does not contain the expected bounded bone-reference array";
        return false;
    }

    const size_t boneCount = mesh.skeleton.size();
    std::vector<uint32_t> boneKeys(boneCount, 0);
    std::unordered_map<uint32_t, size_t> boneIndexByKey;
    boneIndexByKey.reserve(boneCount);
    for (size_t reference = 0; reference < boneCount; ++reference) {
        const size_t offset = boneReferencesOffset + reference * 8;
        const uint32_t key = readLe32(model + offset);
        const uint32_t storedIndex = readLe32(model + offset + 4);
        if (key == 0 || storedIndex >= boneCount || boneKeys[storedIndex] != 0 ||
            !boneIndexByKey.emplace(key, storedIndex).second) {
            error = "model GAO bone-reference array has invalid or duplicate key/index pairs";
            return false;
        }
        boneKeys[storedIndex] = key;
    }
    if (std::find(boneKeys.begin(), boneKeys.end(), 0) != boneKeys.end()) {
        error = "model GAO bone-reference array is missing a skeleton index";
        return false;
    }

    std::vector<const JadeFileEntryRecord*> boneRecords(boneCount, nullptr);
    for (size_t index = 0; index < boneCount; ++index) {
        auto it = records.find(boneKeys[index]);
        if (it == records.end()) {
            error = "model GAO references a bone GAO absent from the decoded resource";
            return false;
        }
        const auto& record = *it->second;
        if (!isGao(decodedEntries + record.payloadOffset, record.payloadBytes)) {
            error = "model bone reference does not resolve to a GAO payload";
            return false;
        }
        boneRecords[index] = &record;
        mesh.skeleton[index].fileEntryKey = boneKeys[index];
        mesh.skeleton[index].parentIndex = -1;
    }

    size_t rootCount = 0;
    for (size_t index = 0; index < boneCount; ++index) {
        const auto& record = *boneRecords[index];
        const uint8_t* payload = decodedEntries + record.payloadOffset;
        const size_t payloadBytes = record.payloadBytes;
        size_t matrixOffset = kGaoLocalRootMatrixOffset;
        size_t parentHits = 0;
        size_t parentIndex = 0;
        if (index != 0) {
            for (size_t offset = 0; offset + 4 <= payloadBytes; ++offset) {
                auto parent = boneIndexByKey.find(readLe32(payload + offset));
                if (parent == boneIndexByKey.end() || parent->second == index) continue;
                ++parentHits;
                parentIndex = parent->second;
                matrixOffset = offset + 4;
            }
            if (parentHits != 1 || parentIndex >= boneCount || matrixOffset > payloadBytes ||
                payloadBytes - matrixOffset < 64) {
                error = "bone GAO does not contain one unambiguous parent-key/local-matrix pair";
                return false;
            }
            mesh.skeleton[index].parentIndex = static_cast<int16_t>(parentIndex);
        } else {
            // The observed root bone has a local transform at 0x3c and no
            // reference to another skeleton bone; other builds need revalidation.
            for (size_t offset = 0; offset + 4 <= payloadBytes; ++offset) {
                if (boneIndexByKey.find(readLe32(payload + offset)) != boneIndexByKey.end()) {
                    ++parentHits;
                }
            }
            if (parentHits != 0) {
                error = "root bone GAO unexpectedly references another skeleton bone";
                return false;
            }
            ++rootCount;
        }
        if (!readMatrix(payload, payloadBytes, matrixOffset,
                        mesh.skeleton[index].localBindMatrix) ||
            !validBindMatrix(mesh.skeleton[index].localBindMatrix)) {
            error = "bone GAO local bind matrix is truncated, non-finite, or non-rigid";
            return false;
        }
    }
    if (rootCount != 1 || mesh.skeleton[0].parentIndex != -1) {
        error = "observed skeleton must have exactly one root at model bone index zero";
        return false;
    }

    std::vector<uint8_t> state(boneCount, 0);
    std::vector<std::array<float, 16>> globalBind(boneCount);
    const auto buildGlobal = [&](auto&& self, size_t index) -> bool {
        if (state[index] == 2) return true;
        if (state[index] == 1) return false;
        state[index] = 1;
        const int16_t parent = mesh.skeleton[index].parentIndex;
        if (parent < -1 || (parent >= 0 && static_cast<size_t>(parent) >= boneCount)) return false;
        if (parent >= 0) {
            if (!self(self, static_cast<size_t>(parent))) return false;
            globalBind[index] = multiply(globalBind[static_cast<size_t>(parent)],
                                         mesh.skeleton[index].localBindMatrix);
        } else {
            globalBind[index] = mesh.skeleton[index].localBindMatrix;
        }
        state[index] = 2;
        return true;
    };
    for (size_t index = 0; index < boneCount; ++index) {
        if (!buildGlobal(buildGlobal, index)) {
            error = "bone GAO parent references form a cycle or invalid hierarchy";
            return false;
        }
        const auto bindSkin = multiply(globalBind[index], mesh.skeleton[index].inverseGlobalBindMatrix);
        const float identity[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
        for (size_t component = 0; component < 16; ++component) {
            if (!std::isfinite(bindSkin[component]) ||
                std::fabs(bindSkin[component] - identity[component]) > kBindMatrixTolerance) {
                error = "GAO local hierarchy does not cancel the GEO inverse-bind matrix";
                return false;
            }
        }
    }
    error.clear();
    return true;
}

} // namespace tmnt::resources
