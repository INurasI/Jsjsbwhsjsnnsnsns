#include "game/fixed_step_clock.h"

#include <cmath>
#include <iostream>
#include <limits>

int main() {
    using tmnt::game::FixedStepClock;
    FixedStepClock clock;
    const auto first = clock.advance(1.0f / 120.0f);
    const auto second = clock.advance(1.0f / 120.0f);
    if (first.steps != 0 || second.steps != 1 ||
        std::fabs(second.simulationSeconds - 1.0f / 60.0f) > 1e-6f) {
        std::cerr << "120 Hz render frames did not accumulate to one 60 Hz simulation step\n";
        return 1;
    }

    clock.reset();
    const auto regular = clock.advance(0.09f);
    if (regular.steps != 5 || regular.discardedSeconds != 0.0f ||
        regular.interpolationAlpha < 0.30f || regular.interpolationAlpha > 0.50f) {
        std::cerr << "regular 90 ms interval did not advance five fixed steps and retain its remainder\n";
        return 2;
    }

    clock.reset();
    const auto hitch = clock.advance(1.0f);
    if (hitch.steps != 5 || hitch.discardedSeconds < 0.9f ||
        hitch.interpolationAlpha >= 1.0f) {
        std::cerr << "long hitch was not bounded and accounted as discarded time\n";
        return 3;
    }
    const auto invalid = clock.advance(std::numeric_limits<float>::quiet_NaN());
    if (invalid.steps != 0 || invalid.simulationSeconds != 0.0f) {
        std::cerr << "non-finite frame time affected the simulation\n";
        return 4;
    }
    std::cout << "Fixed-step tests passed: variable refresh, regular cadence, hitch cap and invalid delta\n";
    return 0;
}
