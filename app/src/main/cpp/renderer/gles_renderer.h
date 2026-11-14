#pragma once
#include "renderer.h"

// Stage 6 — GLES fallback. On-host stub without EGL, on-Android real EGL.
// Task §7 requires GLES as alternative to Vulkan.

namespace tmnt::renderer {

class GLESRenderer : public Renderer {
public:
    bool init(const Config& cfg) override;
    void resize(uint32_t w, uint32_t h) override;
    void render() override;
    void shutdown() override;
    const char* name() const override { return "GLES3 (Stage 6)"; }
    uint64_t frames() const { return frame_; }
private:
    Config cfg_{};
    uint64_t frame_ = 0;
    bool inited_ = false;
#ifdef __ANDROID__
    void* display_ = nullptr; // EGLDisplay
    void* surface_ = nullptr; // EGLSurface
    void* context_ = nullptr; // EGLContext
    bool initEGL(); // real on device, stub on host
    void drawClear(); // glClear + check error
#endif
};

} // namespace tmnt::renderer
