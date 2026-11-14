#pragma once
// Stage 11 — performance measurement harness
// Frame-time sampling around the gameplay loop; stats for min/max/avg/p95 FPS.
// No Android API — host-testable. On device, the same sampler wraps the
// render+tick loop in tmnt_jni.cpp.

#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::perf {

struct PerfStats {
    uint32_t frames = 0;
    double avgMs = 0;     // mean frame time
    double minMs = 0;
    double maxMs = 0;
    double p95Ms = 0;     // 95th-percentile frame time
    double fps = 0;       // derived from avgMs
};

class FrameSampler {
public:
    void beginFrame();   // call at loop top
    void endFrame();     // call at loop bottom — records delta
    // Finalize and return stats (consumes nothing; sampler can keep running)
    PerfStats compute() const;
    std::string report() const { return format(compute()); }

    void reset() { samples_.clear(); }

private:
    std::vector<double> samples_;   // ms per frame
    double frameStart_ = 0;         // beginFrame timestamp

    static std::string format(const PerfStats& s);
};

// System clock now, in ms (steady clock — monotonic)
double nowMs();

} // namespace tmnt::perf
