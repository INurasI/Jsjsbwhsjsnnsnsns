#pragma once
// Stage 7.4-7.5 — Character model + skeletal animation stub
// Task: turtle-specific movement/animation — GameSpot warns PoP controller cannot be copied verbatim
// DarkArshyn: frozen Prince head, vertex deformation weights, no full actor yet

#include <string>
#include <vector>
#include <cstdint>

namespace tmnt::game {

struct Bone {
    std::string name;
    int parent = -1;
    float bindPos[3]={0,0,0};
    float bindRot[4]={0,0,0,1};
};

struct Skeleton {
    std::vector<Bone> bones;
    bool valid() const { return !bones.empty(); }
};

struct AnimClip {
    std::string id; // e.g., "run", "jump", "wallRun"
    float duration = 0.f;
    float fps = 30.f;
};

enum class Turtle { Leo, Mikey, Don, Raph };

struct CharacterDesc {
    Turtle turtle = Turtle::Leo;
    Skeleton skeleton;
    std::vector<AnimClip> clips;
};

class Character {
public:
    bool loadSynthetic(Turtle t);
    bool isLoaded() const { return loaded_; }
    Turtle turtle() const { return desc_.turtle; }
    size_t boneCount() const { return desc_.skeleton.bones.size(); }
    const Skeleton& skeleton() const { return desc_.skeleton; }
    // Tick animation — returns pose time
    float tick(float dt);
    float currentTime() const { return time_; }
private:
    CharacterDesc desc_{};
    bool loaded_=false;
    float time_=0.f;
    size_t currentClip_=0;
};

} // namespace tmnt::game
