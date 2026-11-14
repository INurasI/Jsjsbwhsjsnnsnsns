#include "input/input.h"
#include <cmath>
#include <sstream>

namespace tmnt::input {

namespace {
// Apply deadzone to a raw axis: values inside deadzone → 0, else rescale
// to -1..1. Shared by gamepad sticks and (optionally) touch.
float axisDeadZone(float v, float deadZone) {
    if (deadZone <= 0.0f) return v;
    if (v > -deadZone && v < deadZone) return 0.0f;
    float sign = v < 0 ? -1.0f : 1.0f;
    float range = 1.0f - deadZone;
    return sign * (std::fabs(v) - deadZone) / range;
}
} // namespace

void InputManager::reset(){
    state_=InputState{};
    for(auto &t: touches_) t={};
}

bool InputManager::isInStick(const Touch& t, const VirtualJoystickConfig& jc, Vec2& out) const {
    float dx = t.x - jc.centerX;
    float dy = t.y - jc.centerY;
    // aspect-correct: radius is in x-units; y scaled by assumed 16:9? keep simple for now
    float dist = std::sqrt(dx*dx + dy*dy);
    if(dist > jc.radius + 0.05f) return false;
    if(dist < jc.deadZone) { out={0,0}; return true; }
    float norm = (dist - jc.deadZone) / (jc.radius - jc.deadZone);
    norm = std::min(norm, 1.0f);
    out.x = (dx/dist)*norm;
    out.y = (dy/dist)*norm;
    if(cfg_.invertY) out.y = -out.y;
    return true;
}

void InputManager::onTouchDown(int id, float nx,float ny){
    if(id<0||id>=10) return;
    touches_[id].down=true; touches_[id].x=nx; touches_[id].y=ny;
    // Check sticks
    Vec2 dir;
    if(isInStick(touches_[id], cfg_.leftStick, dir)) state_.move=dir;
    else if(isInStick(touches_[id], cfg_.rightStick, dir)) state_.camera=dir;
    else {
        // tap buttons zone — simplified: right side lower = attack, middle = jump
        if(nx>0.65f && ny>0.75f) state_.attack=true;
        else if(nx>0.45f && ny>0.75f) state_.jump=true;
    }
}
void InputManager::onTouchMove(int id, float nx,float ny){
    if(id<0||id>=10) return;
    touches_[id].x=nx; touches_[id].y=ny;
    Vec2 dir;
    if(isInStick(touches_[id], cfg_.leftStick, dir)) state_.move=dir;
    else if(isInStick(touches_[id], cfg_.rightStick, dir)) state_.camera=dir;
    else {
        // dragged out of both sticks — zero this stick's output if no other touch holds it
        bool anyLeft=false, anyRight=false;
        for(auto &t: touches_) if(t.down){
            if(isInStick(t,cfg_.leftStick,dir)) anyLeft=true;
            if(isInStick(t,cfg_.rightStick,dir)) anyRight=true;
        }
        if(!anyLeft) state_.move={0,0};
        if(!anyRight) state_.camera={0,0};
    }
}
void InputManager::onTouchUp(int id){
    if(id<0||id>=10) return;
    touches_[id].down=false;
    // If no other touch in stick, reset move/camera
    bool anyLeft=false, anyRight=false; Vec2 d;
    for(auto &t: touches_) if(t.down){
        if(isInStick(t,cfg_.leftStick,d)) anyLeft=true;
        if(isInStick(t,cfg_.rightStick,d)) anyRight=true;
    }
    if(!anyLeft) state_.move={0,0};
    if(!anyRight) state_.camera={0,0};
    // button up
    state_.attack=false; state_.jump=false;
}

void InputManager::onGamepadStick(bool left, float x, float y){
    float dz = cfg_.leftStick.deadZone;
    Vec2 out;
    out.x = axisDeadZone(x, dz);
    out.y = axisDeadZone(y, dz);
    if(left){
        state_.move = out;
    } else {
        state_.camera = out;
    }
}

void InputManager::onGamepadAxis(Action act,float v){
    float dz = cfg_.leftStick.deadZone;
    // Map single axis: Move → move.x, Camera → camera.x, with deadzone
    if(act==Action::Move) state_.move.x = axisDeadZone(v, dz);
    else if(act==Action::Camera) state_.camera.x = axisDeadZone(v, dz);
}
void InputManager::onGamepadButton(Action act,bool p){
    if(act==Action::Attack) state_.attack=p;
    else if(act==Action::Jump) state_.jump=p;
    else if(act==Action::Dodge) state_.dodge=p;
    else if(act==Action::Special) state_.special=p;
    else if(act==Action::Pause) state_.pause=p;
}

InputState InputManager::tick(){
    state_.frame++;
    // dodge/special as one-shot? keep simple for now
    return state_;
}

std::string InputManager::debug() const {
    std::ostringstream oss;
    oss<<"frame "<<state_.frame<<" move "<<state_.move.x<<","<<state_.move.y
       <<" cam "<<state_.camera.x<<","<<state_.camera.y
       <<" atk "<<state_.attack<<" jmp "<<state_.jump;
    return oss.str();
}

} // namespace tmnt::input
