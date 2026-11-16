#include "resources/ps2_skinning.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace tmnt::resources {
namespace {
Ps2CpuSkinner::Matrix4 multiply4(const Ps2CpuSkinner::Matrix4& a,
                                 const Ps2CpuSkinner::Matrix4& b) {
    Ps2CpuSkinner::Matrix4 result{};
    for (size_t column = 0; column < 4; ++column)
        for (size_t row = 0; row < 4; ++row)
            for (size_t k = 0; k < 4; ++k)
                result[column * 4 + row] += a[k * 4 + row] * b[column * 4 + k];
    return result;
}
}

bool Ps2CpuSkinner::buildSkinMatrices(const std::vector<ObjMesh::Bone>& skeleton,
                                     const std::vector<Matrix4>& localPose,
                                     std::vector<Matrix4>& skinMatrices,
                                     std::string& error) const {
    skinMatrices.clear();
    if (skeleton.empty() || skeleton.size() != localPose.size() || skeleton.size() > 4096) {
        error = "pose local-matrix count does not match a bounded skeleton";
        return false;
    }
    std::vector<uint8_t> state(skeleton.size(), 0);
    std::vector<Matrix4> global(skeleton.size());
    skinMatrices.resize(skeleton.size());
    const auto build = [&](auto&& self, size_t index) -> bool {
        if (state[index] == 2) return true;
        if (state[index] == 1) return false;
        state[index] = 1;
        const auto& local = localPose[index];
        const auto& inverseBind = skeleton[index].inverseGlobalBindMatrix;
        for (float value : local) if (!std::isfinite(value)) return false;
        for (float value : inverseBind) if (!std::isfinite(value)) return false;
        const int16_t parent = skeleton[index].parentIndex;
        if (parent < -1 || (parent >= 0 && static_cast<size_t>(parent) >= skeleton.size())) return false;
        if (parent >= 0) {
            if (!self(self, static_cast<size_t>(parent))) return false;
            global[index] = multiply4(global[static_cast<size_t>(parent)], local);
        } else {
            global[index] = local;
        }
        skinMatrices[index] = multiply4(global[index], inverseBind);
        state[index] = 2;
        return true;
    };
    for (size_t index = 0; index < skeleton.size(); ++index) {
        if (!build(build, index)) {
            skinMatrices.clear();
            error = "pose hierarchy contains a cycle, invalid parent, or non-finite matrix";
            return false;
        }
    }
    error.clear();
    return true;
}

bool Ps2CpuSkinner::apply(const ObjMesh& bindMesh,
                          const std::vector<Matrix4>& boneMatrices,
                          ObjMesh& posedMesh, std::string& error) const {
    posedMesh = {};
    if (bindMesh.vertices.empty() || bindMesh.vertices.size() % 6 != 0) {
        error = "skinning input has no complete position/normal vertices";
        return false;
    }
    const size_t vertexCount = bindMesh.vertices.size() / 6;
    if (bindMesh.boneIndices.size() != vertexCount || bindMesh.boneWeights.size() != vertexCount) {
        error = "skinning influence arrays do not match the expanded vertex stream";
        return false;
    }
    if (boneMatrices.empty()) {
        error = "skinning pose has no bone matrices";
        return false;
    }
    for (const Matrix4& matrix : boneMatrices) {
        for (float value : matrix) {
            if (!std::isfinite(value)) {
                error = "skinning pose contains a non-finite bone matrix";
                return false;
            }
        }
    }

    posedMesh = bindMesh;
    std::fill(posedMesh.boundsMin, posedMesh.boundsMin + 3, std::numeric_limits<float>::max());
    std::fill(posedMesh.boundsMax, posedMesh.boundsMax + 3, std::numeric_limits<float>::lowest());
    for (size_t vertex = 0; vertex < vertexCount; ++vertex) {
        const size_t base = vertex * 6;
        const float px = bindMesh.vertices[base];
        const float py = bindMesh.vertices[base + 1];
        const float pz = bindMesh.vertices[base + 2];
        const float nx = bindMesh.vertices[base + 3];
        const float ny = bindMesh.vertices[base + 4];
        const float nz = bindMesh.vertices[base + 5];
        if (!std::isfinite(px) || !std::isfinite(py) || !std::isfinite(pz) ||
            !std::isfinite(nx) || !std::isfinite(ny) || !std::isfinite(nz)) {
            error = "skinning input contains a non-finite vertex";
            posedMesh = {};
            return false;
        }
        float outPosition[3] = {0.0f, 0.0f, 0.0f};
        float outNormal[3] = {0.0f, 0.0f, 0.0f};
        float weightSum = 0.0f;
        for (size_t influence = 0; influence < 4; ++influence) {
            const uint16_t joint = bindMesh.boneIndices[vertex][influence];
            const float weight = bindMesh.boneWeights[vertex][influence];
            if (!std::isfinite(weight) || weight < 0.0f) {
                error = "skinning vertex has a negative or non-finite weight";
                posedMesh = {};
                return false;
            }
            if (weight <= 1e-8f) continue;
            if (joint >= boneMatrices.size()) {
                error = "skinning vertex references a bone outside the supplied pose";
                posedMesh = {};
                return false;
            }
            const Matrix4& m = boneMatrices[joint];
            outPosition[0] += weight * (m[0] * px + m[4] * py + m[8] * pz + m[12]);
            outPosition[1] += weight * (m[1] * px + m[5] * py + m[9] * pz + m[13]);
            outPosition[2] += weight * (m[2] * px + m[6] * py + m[10] * pz + m[14]);
            outNormal[0] += weight * (m[0] * nx + m[4] * ny + m[8] * nz);
            outNormal[1] += weight * (m[1] * nx + m[5] * ny + m[9] * nz);
            outNormal[2] += weight * (m[2] * nx + m[6] * ny + m[10] * nz);
            weightSum += weight;
        }
        if (std::fabs(weightSum - 1.0f) > 0.01f) {
            error = "skinning vertex weights do not sum to one";
            posedMesh = {};
            return false;
        }
        const float normalLength = std::sqrt(outNormal[0] * outNormal[0] +
                                             outNormal[1] * outNormal[1] +
                                             outNormal[2] * outNormal[2]);
        if (!std::isfinite(normalLength) || normalLength < 1e-12f) {
            error = "skinning produced an invalid normal";
            posedMesh = {};
            return false;
        }
        for (size_t axis = 0; axis < 3; ++axis) {
            const float position = outPosition[axis];
            const float normal = outNormal[axis] / normalLength;
            if (!std::isfinite(position)) {
                error = "skinning produced a non-finite position";
                posedMesh = {};
                return false;
            }
            posedMesh.vertices[base + axis] = position;
            posedMesh.vertices[base + 3 + axis] = normal;
            posedMesh.boundsMin[axis] = std::min(posedMesh.boundsMin[axis], position);
            posedMesh.boundsMax[axis] = std::max(posedMesh.boundsMax[axis], position);
        }
    }
    error.clear();
    return true;
}

} // namespace tmnt::resources
