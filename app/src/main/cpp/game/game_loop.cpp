#include "game/game_loop.h"

namespace tmnt::game {

GameLoop::GameLoop() = default;

GameLoop::GameLoop(const GameLoopConfig& cfg) : cfg_(cfg) {}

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
    stepWithInput(input_->tick());
}

void GameLoop::stepWithInput(const tmnt::input::InputState& st) {
    sampler_.beginFrame();
    gameplay_->tick(cfg_.tickDt, st);
    // Audio: play sounds on input edges, stop on release
    if (audio_) {
        // Jump: play on false→true, stop on true→false
        if (jumpSoundId_ >= 0) {
            if (st.jump && !prevJump_) {
                std::string aerr;
                audio_->play(jumpSoundId_, aerr);
            } else if (!st.jump && prevJump_) {
                audio_->stop(jumpSoundId_);
            }
        }
        prevJump_ = st.jump;
        // Attack: play on false→true (one-shot, no stop — attack is instant)
        if (attackSoundId_ >= 0 && st.attack && !prevAttack_) {
            std::string aerr;
            audio_->play(attackSoundId_, aerr);
        }
        prevAttack_ = st.attack;
    }
    if (cfg_.renderEveryTick && renderer_) {
        renderer_->render();
    }
    sampler_.endFrame();
    perf_ = sampler_.compute();

    // Auto-save at configured interval
    if (cfg_.saveIntervalFrames > 0) {
        ++framesSinceSave_;
        if (framesSinceSave_ >= cfg_.saveIntervalFrames) {
            framesSinceSave_ = 0;
            saveNow(lastSaveError_);
        }
    }
}

bool GameLoop::saveNow(std::string& error) {
    if (cfg_.savePath.empty()) { error = "no save path configured"; return false; }
    tmnt::game::SaveData d;
    d.levelId = cfg_.saveLevelId;
    d.pos[0] = gameplay_->playerPos().x;
    d.pos[1] = gameplay_->playerPos().y;
    d.pos[2] = gameplay_->playerPos().z;
    d.turtle = static_cast<int>(gameplay_->character().turtle());
    bool ok = save_.save(cfg_.savePath, d, error);
    if (ok) ++totalSaves_;
    return ok;
}

void GameLoop::setSaveConfig(const std::string& path, const std::string& levelId, uint32_t intervalFrames) {
    cfg_.savePath = path;
    cfg_.saveLevelId = levelId;
    cfg_.saveIntervalFrames = intervalFrames;
    framesSinceSave_ = 0;
}

bool GameLoop::loadSave(const std::string& path, std::string& error) {
    if (path.empty()) { error = "no save path"; return false; }
    tmnt::game::SaveData d;
    if (!save_.load(path, d, error)) return false;
    // Restore position into Gameplay physics state
    gameplay_->playerState().pos.x = d.pos[0];
    gameplay_->playerState().pos.y = d.pos[1];
    gameplay_->playerState().pos.z = d.pos[2];
    gameplay_->playerState().vel = {0, 0, 0};
    gameplay_->playerState().onGround = (d.pos[1] <= 0.0f);
    // Restore turtle
    if (d.turtle >= 0 && d.turtle <= 3) {
        gameplay_->setTurtle(static_cast<tmnt::game::Turtle>(d.turtle));
    }
    return true;
}

} // namespace tmnt::game
