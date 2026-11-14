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
    LOGI("createRenderer backend=%d (0=Vulkan,1=GLES,2=Stub)", (int)backend);
    if (backend == Backend::GLES) {
        // Forward declared — defined in gles_renderer.cpp if __ANDROID__, else stub fallback
        extern Renderer* createGLESRenderer();
        Renderer* g = createGLESRenderer();
        if (g) return g;
    }
    return new StubRenderer();
}

Renderer* createGLESRenderer() {
    extern Renderer* createGLESRendererImpl();
    return createGLESRendererImpl();
}

void destroyRenderer(Renderer* r) {
    delete r;
}

} // namespace tmnt::renderer
