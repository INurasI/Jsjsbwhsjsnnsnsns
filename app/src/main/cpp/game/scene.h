#pragma once
// Stage 7 — Scene loader (task §7)
// Resource → Scene → Character → Camera → Collision chain
// DarkArshyn: 40 objects / 14,994 tris menu scene, 50 decoded objects, fog/rain etc.
// TMNT: start 1-5 objects, incremental

#include <cstdint>
#include <string>
#include <vector>
#include <array>

namespace tmnt::game {

struct Vec3 { float x=0,y=0,z=0; };
struct Quat { float x=0,y=0,z=0,w=1; };

struct SceneObject {
    std::string name; // from BF metadata or synthetic
    Vec3 pos{};
    Quat rot{};
    Vec3 scale{1,1,1};
    uint32_t meshId = 0; // index into mesh pool
    uint32_t materialId = 0;
    bool visible = true;
};

struct SceneDesc {
    std::string id; // e.g., "menu" or level id
    std::vector<SceneObject> objects;
    Vec3 ambient{0.3f,0.3f,0.35f};
};

struct SceneDiagnostics {
    std::vector<std::string> warnings;
    std::vector<std::string> errors;
    bool ok=false;
};

// Minimal scene builder for synthetic test — no proprietary data
class Scene {
public:
    bool createFromDesc(const SceneDesc& desc, SceneDiagnostics& diag);
    bool createSyntheticMenu(SceneDiagnostics& diag); // 3 objects: ground, pillar, sky
    const SceneDesc& desc() const { return desc_; }
    size_t objectCount() const { return desc_.objects.size(); }
    Vec3 getObjectPos(size_t idx) const;
    void setObjectPos(size_t idx, Vec3 p);
private:
    SceneDesc desc_{};
};

} // namespace tmnt::game
