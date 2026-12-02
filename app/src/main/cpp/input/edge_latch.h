#pragma once

#include "input/input.h"

namespace tmnt::input {

// Carries one-shot button presses across render frames that produce no fixed
// simulation tick. Held state always comes from the latest input sample; a
// brief press/release is delivered for one simulation tick instead of lost.
class InputEdgeLatch {
public:
    void observe(const InputState& state) {
        pending_.attack |= state.attack && !previous_.attack;
        pending_.jump |= state.jump && !previous_.jump;
        pending_.dodge |= state.dodge && !previous_.dodge;
        pending_.special |= state.special && !previous_.special;
        pending_.pause |= state.pause && !previous_.pause;
        previous_ = state;
    }

    InputState consumeForTick(const InputState& current) {
        InputState result = current;
        result.attack = result.attack || pending_.attack;
        result.jump = result.jump || pending_.jump;
        result.dodge = result.dodge || pending_.dodge;
        result.special = result.special || pending_.special;
        result.pause = result.pause || pending_.pause;
        pending_ = {};
        return result;
    }

    void reset() { previous_ = {}; pending_ = {}; }

private:
    InputState previous_{};
    InputState pending_{};
};

} // namespace tmnt::input
