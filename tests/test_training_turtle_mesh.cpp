#include "game/training_turtle_mesh.h"

#include <cassert>
#include <cmath>
#include <string>

int main() {
    tmnt::resources::ObjMesh leo;
    tmnt::resources::ObjMesh raph;
    std::string error;
    assert(tmnt::game::buildTrainingTurtleMesh(0, leo, error));
    assert(error.empty());
    assert(tmnt::game::buildTrainingTurtleMesh(3, raph, error));
    assert(leo.triangleCount > 500);
    assert(leo.vertices.size() == leo.triangleCount * 18);
    assert(leo.colors.size() == leo.vertices.size() / 6);
    assert(leo.hasVertexColors);
    assert(leo.boundsMin[1] < -0.4f && leo.boundsMax[1] > 0.45f);
    assert(leo.boundsMin[2] > 0.0f && leo.boundsMax[2] > 2.0f);

    bool sawMaskDifference = false;
    for (size_t i=0; i<leo.colors.size(); ++i) {
        const auto& a=leo.colors[i];
        const auto& b=raph.colors[i];
        for (float channel : a) assert(std::isfinite(channel) && channel >= 0.0f && channel <= 1.0f);
        if (std::fabs(a[0]-b[0]) > 0.1f || std::fabs(a[1]-b[1]) > 0.1f ||
            std::fabs(a[2]-b[2]) > 0.1f) sawMaskDifference = true;
    }
    assert(sawMaskDifference);
    for (size_t i=0; i<leo.vertices.size(); i+=6) {
        const float normalLength=std::sqrt(leo.vertices[i+3]*leo.vertices[i+3]+
                                           leo.vertices[i+4]*leo.vertices[i+4]+
                                           leo.vertices[i+5]*leo.vertices[i+5]);
        assert(std::isfinite(normalLength) && normalLength > 0.9f && normalLength < 1.1f);
    }
}
