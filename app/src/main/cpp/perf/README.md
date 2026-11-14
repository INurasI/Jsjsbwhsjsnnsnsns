# perf — Stage 11 (performance + testing)

**Status:** 11.0 — frame-time sampler + gameplay smoke test.

`FrameSampler` (`perf.h/.cpp`) — `beginFrame()/endFrame()` per loop iteration,
`compute()` returns frames/avg/min/max/p95/fps (steady clock, monotonic).
Host-testable; same sampler wraps the render+tick loop on device in `tmnt_jni.cpp`.

Smoke test: 600-frame gameplay loop (move+jump) — passes; host avg frame time
is sub-microsecond (synthetic scene, no GPU work yet). Real GPU/load numbers
come once the renderer renders real assets.

Next: on-device FPS log (Adreno/Mali), Jank/dropped-frame counter, Vulkan
pipeline profiling when the renderer lands.
