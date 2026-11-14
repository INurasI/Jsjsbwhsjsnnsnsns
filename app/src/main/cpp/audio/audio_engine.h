#pragma once
// Stage 9 — Oboe audio engine (Android) + host stub for tests
// Produces PCM frames only; Ubisoft compressed tracks (sound.big) decoded later
// by a codec stage. Engine is a state machine: init → load → play/stop → release.
//
// Android build: define TMNT_USE_OBOE to link Oboe; engine then opens an
// AAudio/Oboe stream and queues PCM frames. Host build (no Oboe): same API,
// frames are "consumed" by the stub so the state machine is testable.

#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::audio {

struct AudioConfig {
    int32_t sampleRate = 44100;
    int32_t channelCount = 2;
    float masterVolume = 1.0f;   // 0..1
};

// One loaded sound: mono/stereo PCM s16le at engine sampleRate
struct PcmSound {
    int32_t id = 0;              // logical id (matches SoundReader entry index)
    int32_t sampleRate = 44100;
    int32_t channelCount = 2;
    std::vector<int16_t> pcm;    // s16le interleaved
    bool loop = false;
};

class AudioEngine {
public:
    AudioEngine() = default;
    ~AudioEngine();
    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    // Android: pass java object (jobject) as context-free token; unused on host.
    // Returns false on Android if Oboe stream cannot be opened.
    bool init(const AudioConfig& cfg, void* androidContext, std::string& error);

    // Load/replace PCM for a logical id. Validates format against engine config
    // (resample not implemented yet — require matching sample rate).
    bool load(const PcmSound& s, std::string& error);
    bool unload(int32_t id);

    bool play(int32_t id, std::string& error);
    bool stop(int32_t id);
    void pauseAll();
    void resumeAll();
    void setMasterVolume(float v);

    // Diagnostics
    bool isPlaying(int32_t id) const;
    int32_t activeCount() const;
    std::string lastError() const { return lastError_; }

private:
#ifdef TMNT_USE_OBOE
    void* oboeStream_ = nullptr;   // oboe::AudioStream* (impl detail)
#else
    struct StubState { bool initialized = false; };
    StubState stub_{};
#endif

    AudioConfig cfg_{};
    std::vector<PcmSound> sounds_;
    std::vector<bool> playing_;
    bool initialized_ = false;
    bool paused_ = false;
    std::string lastError_;
};

} // namespace tmnt::audio
