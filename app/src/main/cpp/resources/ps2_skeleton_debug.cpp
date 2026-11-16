#include "resources/ps2_skeleton_debug.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace tmnt::resources {
namespace {
using Matrix4 = std::array<float, 16>;

Matrix4 multiply(const Matrix4& a, const Matrix4& b) {
    Matrix4 out{};
    for (size_t column = 0; column < 4; ++column) {
        for (size_t row = 0; row < 4; ++row) {
            for (size_t k = 0; k < 4; ++k) {
                out[column * 4 + row] += a[k * 4 + row] * b[column * 4 + k];
            }
        }
    }
    return out;
}
}

bool buildBindSkeletonSegments(const std::vector<ObjMesh::Bone>& skeleton,
                               std::vector<std::array<float, 6>>& segments,
                               std::string& error) {
    segments.clear();
    if (skeleton.empty() || skeleton.size() > 128) {
        error = "bind skeleton debug requires 1..128 bones";
        return false;
    }
    for (const auto& bone : skeleton) {
        if (!std::all_of(bone.localBindMatrix.begin(), bone.localBindMatrix.end(),
                         [](float value) { return std::isfinite(value); })) {
            error = "bind skeleton contains a non-finite local matrix";
            return false;
        }
        if (bone.parentIndex < -1 ||
            (bone.parentIndex >= 0 && static_cast<size_t>(bone.parentIndex) >= skeleton.size())) {
            error = "bind skeleton contains an out-of-range parent index";
            return false;
        }
    }

    std::vector<uint8_t> state(skeleton.size(), 0);
    std::vector<Matrix4> global(skeleton.size());
    const auto buildGlobal = [&](auto&& self, size_t index) -> bool {
        if (state[index] == 2) return true;
        if (state[index] == 1) return false;
        state[index] = 1;
        const int16_t parent = skeleton[index].parentIndex;
        if (parent >= 0) {
            const size_t parentIndex = static_cast<size_t>(parent);
            if (!self(self, parentIndex)) return false;
            global[index] = multiply(global[parentIndex], skeleton[index].localBindMatrix);
        } else {
            global[index] = skeleton[index].localBindMatrix;
        }
        state[index] = 2;
        return true;
    };
    for (size_t index = 0; index < skeleton.size(); ++index) {
        if (!buildGlobal(buildGlobal, index)) {
            segments.clear();
            error = "bind skeleton hierarchy contains a cycle";
            return false;
        }
    }

    size_t rootCount = 0;
    for (size_t index = 0; index < skeleton.size(); ++index) {
        const int16_t parent = skeleton[index].parentIndex;
        if (parent < 0) {
            ++rootCount;
            continue;
        }
        const auto& parentGlobal = global[static_cast<size_t>(parent)];
        const auto& childGlobal = global[index];
        segments.push_back({parentGlobal[12], parentGlobal[13], parentGlobal[14],
                            childGlobal[12], childGlobal[13], childGlobal[14]});
    }
    if (rootCount != 1) {
        segments.clear();
        error = "bind skeleton debug requires exactly one hierarchy root";
        return false;
    }
    error.clear();
    return true;
}

} // namespace tmnt::resources
