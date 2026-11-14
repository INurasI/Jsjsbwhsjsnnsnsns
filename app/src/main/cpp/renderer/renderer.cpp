#include "renderer.h"
#include "stub_renderer.h"
#ifdef __ANDROID__
#include <android/log.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "TMNT2007-Renderer", __VA_ARGS__)
#else
#include <cstdio>
#define LOGI(...) printf(__VA_ARGS__); printf("\n")
#endif

namespace tmnt::renderer {

Renderer* createRenderer(Backend backend) {
    // Stage 4.0 — тек Stub. Vulkan/GLES Stage 4.1-де қосылады.
    // Task §6 талаптары: vertex/pixel shaders, texture formats, filtering, blending,
    // depth/stencil, render targets, shadow, lighting, post-processing, camera, sync —
    // бәрі бөлек зерттеліп қосылады, бірден емес.
    LOGI("createRenderer backend=%d (0=Vulkan,1=GLES,2=Stub)", (int)backend);
    (void)backend; // future: switch
    return new StubRenderer();
}

void destroyRenderer(Renderer* r) {
    delete r;
}

} // namespace tmnt::renderer
