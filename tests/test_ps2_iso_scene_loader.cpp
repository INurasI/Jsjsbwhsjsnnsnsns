#include "resources/ps2_iso_scene_loader.h"

#include <iostream>
#include <string>

int main() {
    tmnt::resources::Ps2IsoSceneLoader loader;
    tmnt::resources::Ps2JadeScene scene;
    tmnt::resources::Ps2IsoSceneLoadReport report;
    std::string error;
    if (loader.load(-1, 0, 1245, scene, report, error)) {
        std::cerr << "scene loader accepted an invalid ISO descriptor\n";
        return 1;
    }
    if (scene.gameObjectCount != 0 || !scene.meshes.empty() || !scene.instances.empty()) {
        std::cerr << "scene loader did not leave a clean scene after failure\n";
        return 2;
    }
    if (error.empty()) {
        std::cerr << "scene loader did not report the invalid ISO descriptor\n";
        return 3;
    }
    std::cout << "PS2 ISO scene loader tests passed: invalid fd rejected safely\n";
    return 0;
}
