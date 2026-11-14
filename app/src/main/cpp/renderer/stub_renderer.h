#pragma once
#include "renderer.h"
#ifdef __ANDROID__
#include <android/log.h>
#endif

namespace tmnt::renderer {

// Stub — нақты GPU-сыз сынақ үшін. Vulkan/GLES қосылғанша foundation-ды бұзбайды.
// DarkArshyn engine bootstrap сияқты: алдымен textured quad (checkerboard), кейін scene.
class StubRenderer : public Renderer {
public:
    bool init(const Config& cfg) override {
#ifdef __ANDROID__
        __android_log_print(ANDROID_LOG_INFO, "TMNT2007-Renderer",
            "StubRenderer init %ux%u backend=%d vsync=%d — Stage 4.0, no GPU yet",
            cfg.width, cfg.height, (int)cfg.backend, cfg.vsync);
#else
        (void)cfg;
#endif
        width_ = cfg.width;
        height_ = cfg.height;
        initialized_ = true;
        frame_ = 0;
        return true;
    }
    void resize(uint32_t w, uint32_t h) override {
        width_ = w; height_ = h;
    }
    void render() override {
        // Болашақта: clear color, depth test, fog, decal — DarkArshyn үлгісімен
        // Қазір тек frame санауыш — TESTING.md бойынша “жалған FPS” жоқ, лог қана
        ++frame_;
    }
    void shutdown() override {
        initialized_ = false;
    }
    const char* name() const override { return "Stub (Stage 4.0)"; }
    uint64_t frameCount() const { return frame_; }
    bool isInitialized() const { return initialized_; }
private:
    uint32_t width_ = 0, height_ = 0;
    uint64_t frame_ = 0;
    bool initialized_ = false;
};
} // namespace tmnt::renderer
