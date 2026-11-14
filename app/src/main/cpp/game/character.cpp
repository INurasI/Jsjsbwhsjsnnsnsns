#include "game/character.h"

namespace tmnt::game {

bool Character::loadSynthetic(Turtle t){
    desc_.turtle = t;
    desc_.skeleton.bones.clear();
    desc_.skeleton.bones.push_back({"root", -1, {0,0,0}});
    desc_.skeleton.bones.push_back({"spine", 0, {0,0.5f,0}});
    desc_.skeleton.bones.push_back({"head", 1, {0,0.3f,0}});
    desc_.skeleton.bones.push_back({"arm_L", 1, {-0.3f,0.2f,0}});
    desc_.skeleton.bones.push_back({"arm_R", 1, {0.3f,0.2f,0}});
    desc_.skeleton.bones.push_back({"leg_L", 0, {-0.15f,-0.4f,0}});
    desc_.skeleton.bones.push_back({"leg_R", 0, {0.15f,-0.4f,0}});
    desc_.clips = {{"idle", 1.5f, 30.f}, {"run", 0.8f, 30.f}, {"jump", 0.6f, 30.f}};
    loaded_ = true;
    time_ = 0;
    return true;
}

float Character::tick(float dt){
    if(!loaded_ || desc_.clips.empty()) return time_;
    time_ += dt;
    float dur = desc_.clips[currentClip_].duration;
    if(time_ > dur) time_ = 0; // loop
    return time_;
}

} // namespace tmnt::game
