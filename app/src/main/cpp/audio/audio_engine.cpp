#include "audio/audio_engine.h"

#ifdef TMNT_USE_OBOE
// Real Oboe path — only compiled in the Android/Gradle build where the
// prebuilt Oboe AAR provides headers via -DTMNT_USE_OBOE.
#include <oboe/Oboe.h>
#endif

namespace tmnt::audio {

AudioEngine::~AudioEngine() {
    // Release stream on destruction (Android path)
#ifdef TMNT_USE_OBOE
    if (oboeStream_) {
        delete static_cast<oboe::AudioStream*>(oboeStream_);
        oboeStream_ = nullptr;
    }
#endif
}

bool AudioEngine::init(const AudioConfig& cfg, void* /*androidContext*/, std::string& error) {
    if (initialized_) {
        error = "already initialized";
        return false;
    }
    cfg_ = cfg;
    if (cfg_.sampleRate <= 0 || cfg_.channelCount <= 0) {
        error = "bad config";
        return false;
    }
#ifdef TMNT_USE_OBOE
    // Open one master output stream; per-sound playback queues onto it.
    oboe::AudioStreamBuilder builder;
    builder.setSampleRate(static_cast<oboe::SampleRate>(cfg_.sampleRate));
    builder.setChannelCount(static_cast<oboe::ChannelCount>(cfg_.channelCount));
    builder.setFormat(oboe::AudioFormat::Float);
    auto* stream = nullptr;
    oboe::Result r = builder.openStream(&stream);
    if (r != oboe::Result::OK || !stream) {
        error = std::string("oboe open failed: ") + oboe::convertToText(r);
        return false;
    }
    oboeStream_ = stream;
#endif
    initialized_ = true;
    paused_ = false;
    lastError_.clear();
    return true;
}

bool AudioEngine::load(const PcmSound& s, std::string& error) {
    if (!initialized_) { error = "not initialized"; return false; }
    if (s.sampleRate != cfg_.sampleRate) {
        // Resampler is a later stage; refuse for now, fail loudly.
        error = "sample rate mismatch (resampler not implemented)";
        return false;
    }
    for (auto& existing : sounds_) {
        if (existing.id == s.id) {
            existing = s;   // replace in place
            return true;
        }
    }
    sounds_.push_back(s);
    playing_.push_back(false);
    return true;
}

bool AudioEngine::unload(int32_t id) {
    for (size_t i = 0; i < sounds_.size(); ++i) {
        if (sounds_[i].id == id) {
            playing_.erase(playing_.begin() + static_cast<long>(i));
            sounds_.erase(sounds_.begin() + static_cast<long>(i));
            return true;
        }
    }
    return false;
}

bool AudioEngine::play(int32_t id, std::string& error) {
    if (!initialized_) { error = "not initialized"; return false; }
    for (size_t i = 0; i < sounds_.size(); ++i) {
        if (sounds_[i].id == id) {
            if (!paused_) playing_[i] = true;
            else {
                // Paused: mark as requested-play, resumed via resumeAll
                playing_[i] = true;
            }
            return true;
        }
    }
    error = "unknown sound id";
    return false;
}

bool AudioEngine::stop(int32_t id) {
    for (size_t i = 0; i < sounds_.size(); ++i) {
        if (sounds_[i].id == id) {
            playing_[i] = false;
            return true;
        }
    }
    return false;
}

void AudioEngine::pauseAll() { paused_ = true; }
void AudioEngine::resumeAll() { paused_ = false; }
void AudioEngine::setMasterVolume(float v) { cfg_.masterVolume = v < 0 ? 0 : (v > 1 ? 1 : v); }

bool AudioEngine::isPlaying(int32_t id) const {
    for (size_t i = 0; i < sounds_.size(); ++i) {
        if (sounds_[i].id == id) return playing_[i];
    }
    return false;
}

int32_t AudioEngine::activeCount() const {
    int32_t n = 0;
    for (bool p : playing_) if (p) ++n;
    return n;
}

} // namespace tmnt::audio
