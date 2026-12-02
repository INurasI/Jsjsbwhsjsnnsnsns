#include "renderer/normal_matrix.h"

#include <cmath>
#include <iostream>

int main() {
    const float model[16] = {
        0,2,0,0,
        -3,0,0,0,
        0,0,4,0,
        7,-2,1,1
    };
    float normal[9]{};
    tmnt::renderer::inverseTransposeNormalMatrix(model, normal);
    const float expected[9] = {
        0, 0.5f, 0,
        -1.0f/3.0f, 0, 0,
        0, 0, 0.25f
    };
    for (int i = 0; i < 9; ++i) {
        if (std::fabs(normal[i] - expected[i]) > 1e-6f) {
            std::cerr << "normal matrix mismatch at " << i << ": " << normal[i]
                      << " != " << expected[i] << '\n';
            return 1;
        }
    }

    if (tmnt::renderer::reversesWinding(model)) {
        std::cerr << "positive-determinant model incorrectly reverses front-face winding\n";
        return 2;
    }
    const float reflected[16] = {
        -1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1
    };
    if (!tmnt::renderer::reversesWinding(reflected)) {
        std::cerr << "negative-determinant model did not reverse front-face winding\n";
        return 3;
    }

    const float singular[16] = {
        1,0,0,0, 2,0,0,0, 0,0,1,0, 0,0,0,1
    };
    tmnt::renderer::inverseTransposeNormalMatrix(singular, normal);
    if (normal[0] != 1 || normal[4] != 1 || normal[8] != 1 ||
        normal[1] != 0 || normal[2] != 0 || normal[3] != 0 ||
        normal[5] != 0 || normal[6] != 0 || normal[7] != 0) {
        std::cerr << "singular model did not safely fall back to identity normal basis\n";
        return 2;
    }
    std::cout << "Renderer matrix tests passed: inverse-transpose, mirrored winding, singular fallback\n";
}
