# perf — Stage 11 (performance + testing)

**Status:** 11.0 — frame-time sampler + gameplay smoke test. JNI-wired.

`FrameSampler` (`perf.h/.cpp`) — `beginFrame()/endFrame()` per loop iteration,
`compute()` returns frames/avg/min/max/p95/fps (steady clock, monotonic).
Host-testable; integrated into GameLoop step() — every frame is sampled.

**JNI:** `nativeLoopPerfReport()` returns current stats string (also logged to logcat).

Smoke test: 100-frame sampler test + 600-frame gameplay loop — passes; host avg
frame time is sub-microsecond (synthetic scene, no GPU work yet). Real GPU/load
numbers come once the renderer renders real assets.

Next (on device): FPS log via `adb shell dumpsys gfxinfo`, Jank/dropped-frame
counter, Vulkan pipeline profiling when the renderer lands.
