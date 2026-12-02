#pragma once
// Stage 12 — басты ойын циклі (main loop)
// Input → Gameplay → Renderer → PerfSampler, бір tick-де.
// Пайдаланылмайтын platform API — host-те тест мүмкін; JNI-де әр frame
// nativeLoopStep() шақырылады.

#include <cstdint>
#include <string>

#include "game/gameplay.h"
#include "game/save.h"
#include "audio/audio_engine.h"
#include "input/input.h"
#include "perf/perf.h"
#include "renderer/renderer.h"

namespace tmnt::game {

struct GameLoopConfig {
    float tickDt = 1.0f / 60.0f;   // fixed-step 60Hz
    bool renderEveryTick = true;
    // Auto-save: path + interval in frames (0 = disabled)
    std::string savePath = "";
    uint32_t saveIntervalFrames = 0; // 0 = no auto-save
    std::string saveLevelId = "synthetic_menu";
};

class GameLoop {
public:
    GameLoop();
    explicit GameLoop(const GameLoopConfig& cfg);
    ~GameLoop();

    // Bind subsystems (renderer is not owned — external lifetime)
    bool init(tmnt::renderer::Renderer* renderer, const tmnt::input::InputConfig& inCfg,
              const PhysicsConfig& physCfg, const CameraConfig& camCfg, std::string& error);

    // One loop iteration using the loop-owned input manager.
    void step();
    // One loop iteration with input gathered by the Android UI thread.
    void stepWithInput(const tmnt::input::InputState& input);

    // Direct access to subsystems (tests / JNI diagnostics)
    tmnt::input::InputManager& input() { return *input_; }
    tmnt::game::Gameplay& gameplay() { return *gameplay_; }
    const tmnt::game::Gameplay& gameplay() const { return *gameplay_; }
    const tmnt::perf::PerfStats& perf() const { return perf_; }

    // Reset perf samples (keep loop running)
    void resetPerf() { sampler_.reset(); }

    // Auto-save diagnostics
    uint32_t totalSaves() const { return totalSaves_; }
    const std::string& lastSaveError() const { return lastSaveError_; }
    // Force a save now (returns true on success)
    bool saveNow(std::string& error);
    // Configure auto-save at runtime (path, levelId, interval in frames; 0 = disable)
    void setSaveConfig(const std::string& path, const std::string& levelId, uint32_t intervalFrames);

    // Load a save file and restore position + turtle into Gameplay.
    // Returns true if a save was loaded (file exists + checksum valid).
    // If path is empty or file missing, returns false and leaves state unchanged.
    bool loadSave(const std::string& path, std::string& error);

    // Optional audio integration — play sounds on input edges
    // (audio is not owned; caller keeps lifetime). Pass nullptr to disable.
    void setAudio(tmnt::audio::AudioEngine* audio, int32_t jumpSoundId, int32_t attackSoundId = -1) {
        audio_ = audio;
        jumpSoundId_ = jumpSoundId;
        attackSoundId_ = attackSoundId;
    }

private:
    GameLoopConfig cfg_;
    tmnt::renderer::Renderer* renderer_ = nullptr;
    tmnt::input::InputManager* input_ = nullptr;
    tmnt::game::Gameplay* gameplay_ = nullptr;
    tmnt::perf::FrameSampler sampler_;
    tmnt::perf::PerfStats perf_;
    bool initialized_ = false;
    tmnt::game::SaveSystem save_;
    uint32_t framesSinceSave_ = 0;
    uint32_t totalSaves_ = 0;
    std::string lastSaveError_;
    // Optional audio integration
    tmnt::audio::AudioEngine* audio_ = nullptr;
    int32_t jumpSoundId_ = -1;
    int32_t attackSoundId_ = -1;
    bool prevJump_ = false;
    bool prevAttack_ = false;
};

} // namespace tmnt::game
