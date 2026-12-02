#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace tmnt::game {

struct FixedStepAdvance {
    uint32_t steps = 0;
    float simulationSeconds = 0.0f;
    float interpolationAlpha = 0.0f;
    float discardedSeconds = 0.0f;
};

// Deterministic accumulator for a fixed-rate gameplay simulation. Input and
// rendering may run at a variable refresh rate without changing movement speed.
class FixedStepClock {
public:
    explicit FixedStepClock(float stepSeconds = 1.0f / 60.0f,
                            uint32_t maxCatchUpSteps = 5,
                            float maxFrameSeconds = 0.25f)
        : stepSeconds_(stepSeconds), maxCatchUpSteps_(maxCatchUpSteps),
          maxFrameSeconds_(maxFrameSeconds) {
        if (!std::isfinite(stepSeconds_) || stepSeconds_ <= 0.0f ||
            maxCatchUpSteps_ == 0 || !std::isfinite(maxFrameSeconds_) ||
            maxFrameSeconds_ < stepSeconds_) {
            stepSeconds_ = 1.0f / 60.0f;
            maxCatchUpSteps_ = 5;
            maxFrameSeconds_ = 0.25f;
        }
    }

    FixedStepAdvance advance(float elapsedSeconds) {
        FixedStepAdvance result;
        if (!std::isfinite(elapsedSeconds) || elapsedSeconds <= 0.0f) return result;
        const float accepted = std::min(elapsedSeconds, maxFrameSeconds_);
        result.discardedSeconds = elapsedSeconds - accepted;
        accumulator_ += accepted;
        while (accumulator_ + stepSeconds_ * 1e-6f >= stepSeconds_ &&
               result.steps < maxCatchUpSteps_) {
            accumulator_ = std::max(0.0f, accumulator_ - stepSeconds_);
            ++result.steps;
        }
        if (accumulator_ >= stepSeconds_) {
            const float retained = std::fmod(accumulator_, stepSeconds_);
            result.discardedSeconds += accumulator_ - retained;
            accumulator_ = retained;
        }
        result.simulationSeconds = result.steps * stepSeconds_;
        result.interpolationAlpha = std::clamp(accumulator_ / stepSeconds_, 0.0f, 1.0f);
        return result;
    }

    void reset() { accumulator_ = 0.0f; }
    float stepSeconds() const { return stepSeconds_; }

private:
    float stepSeconds_;
    uint32_t maxCatchUpSteps_;
    float maxFrameSeconds_;
    float accumulator_ = 0.0f;
};

} // namespace tmnt::game
