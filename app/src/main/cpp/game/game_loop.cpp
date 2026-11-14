#include "game/game_loop.h"

namespace tmnt::game {

GameLoop::GameLoop() = default;

GameLoop::~GameLoop() {
    // subsystems constructed on the heap in init() — free in reverse order
    if (gameplay_) { delete gameplay_; gameplay_ = nullptr; }
    if (input_) { delete input_; input_ = nullptr; }
}

bool GameLoop::init(tmnt::renderer::Renderer* renderer, const tmnt::input::InputConfig& inCfg,
                    const PhysicsConfig& physCfg, const CameraConfig& camCfg, std::string& error) {
    if (initialized_) { error = "already initialized"; return false; }
    renderer_ = renderer;
    // InputManager and Gameplay have no default ctors — heap-construct
    input_ = new tmnt::input::InputManager(inCfg);
    gameplay_ = new Gameplay(inCfg, physCfg, camCfg);
    // Synthetic menu scene so the loop runs before real assets load
    Scene sc; SceneDiagnostics sd;
    sc.createSyntheticMenu(sd);
    gameplay_->setScene(sc);
    gameplay_->setTurtle(Turtle::Leo);
    initialized_ = true;
    return true;
}

void GameLoop::step() {
    sampler_.beginFrame();
    auto st = input_->tick();
    gameplay_->tick(cfg_.tickDt, st);
    if (cfg_.renderEveryTick && renderer_) {
        renderer_->render();
    }
    sampler_.endFrame();
    perf_ = sampler_.compute();
}

} // namespace tmnt::game
