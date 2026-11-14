#include "game/scene.h"

namespace tmnt::game {

bool Scene::createFromDesc(const SceneDesc& desc, SceneDiagnostics& diag){
    if(desc.objects.empty()){
        diag.errors.push_back("empty scene desc");
        return false;
    }
    desc_ = desc;
    diag.ok = true;
    return true;
}

bool Scene::createSyntheticMenu(SceneDiagnostics& diag){
    SceneDesc d;
    d.id = "synthetic_menu";
    d.ambient = {0.4f,0.4f,0.5f};
    d.objects.push_back({"ground", {0,0,0}, {0,0,0,1}, {10,0.1f,10}, 1, 1, true});
    d.objects.push_back({"pillar", {2,0,1}, {0,0,0,1}, {1,3,1}, 2, 2, true});
    d.objects.push_back({"sky", {0,10,0}, {0,0,0,1}, {50,50,50}, 0, 0, true});
    return createFromDesc(d, diag);
}

Vec3 Scene::getObjectPos(size_t idx) const {
    if(idx >= desc_.objects.size()) return {};
    return desc_.objects[idx].pos;
}
void Scene::setObjectPos(size_t idx, Vec3 p){
    if(idx < desc_.objects.size()) desc_.objects[idx].pos = p;
}

} // namespace tmnt::game
