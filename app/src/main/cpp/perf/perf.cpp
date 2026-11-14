#include "perf/perf.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <sstream>

namespace tmnt::perf {

double nowMs() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

void FrameSampler::beginFrame() {
    frameStart_ = nowMs();
}

void FrameSampler::endFrame() {
    samples_.push_back(nowMs() - frameStart_);
}

PerfStats FrameSampler::compute() const {
    PerfStats s;
    s.frames = (uint32_t)samples_.size();
    if (samples_.empty()) return s;
    double sum = 0;
    for (double v : samples_) sum += v;
    s.avgMs = sum / samples_.size();
    auto [minIt, maxIt] = std::minmax_element(samples_.begin(), samples_.end());
    s.minMs = *minIt;
    s.maxMs = *maxIt;
    // p95 — nearest-rank
    std::vector<double> sorted = samples_;
    std::sort(sorted.begin(), sorted.end());
    size_t idx = (size_t)std::ceil(0.95 * sorted.size()) - 1;
    s.p95Ms = sorted[std::min(idx, sorted.size() - 1)];
    s.fps = s.avgMs > 0 ? 1000.0 / s.avgMs : 0;
    return s;
}

std::string FrameSampler::format(const PerfStats& s) {
    std::ostringstream oss;
    oss << "frames=" << s.frames
        << " avg=" << s.avgMs << "ms"
        << " min=" << s.minMs << "ms"
        << " max=" << s.maxMs << "ms"
        << " p95=" << s.p95Ms << "ms"
        << " fps=" << s.fps;
    return oss.str();
}

} // namespace tmnt::perf
