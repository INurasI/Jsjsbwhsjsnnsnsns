#pragma once
// Stage 12 — басты ойын циклі (main loop)
// Input → Gameplay → Renderer → PerfSampler, бір tick-де.
// Пайдаланылмайтын platform API — host-те тест мүмкін; JNI-де әр frame
// nativeLoopStep() шақырылады.

#include <cstdint>
#include <string>

#include "game/gameplay.h"
#include "input/input.h"
#include "perf/perf.h"
#include "renderer/renderer.h"

namespace tmnt::game {

struct GameLoopConfig {
    float tickDt = 1.0f / 60.0f;   // fixed-step 60Hz
    bool renderEveryTick = true;
};

class GameLoop {
public:
    GameLoop();
    ~GameLoop();

    // Bind subsystems (renderer is not owned — external lifetime)
    bool init(tmnt::renderer::Renderer* renderer, const tmnt::input::InputConfig& inCfg,
              const PhysicsConfig& physCfg, const CameraConfig& camCfg, std::string& error);

    // One loop iteration: input tick → gameplay tick → (render) → sample
    void step();

    // Direct access to subsystems (tests / JNI diagnostics)
    tmnt::input::InputManager& input() { return *input_; }
    tmnt::game::Gameplay& gameplay() { return *gameplay_; }
    const tmnt::game::Gameplay& gameplay() const { return *gameplay_; }
    const tmnt::perf::PerfStats& perf() const { return perf_; }

    // Reset perf samples (keep loop running)
    void resetPerf() { sampler_.reset(); }

private:
    GameLoopConfig cfg_;
    tmnt::renderer::Renderer* renderer_ = nullptr;
    tmnt::input::InputManager* input_ = nullptr;
    tmnt::game::Gameplay* gameplay_ = nullptr;
    tmnt::perf::FrameSampler sampler_;
    tmnt::perf::PerfStats perf_;
    bool initialized_ = false;
};

} // namespace tmnt::game
