#pragma once
// Stage 4 — графика абстракциясы. Vulkan | GLES таңдауы runtime-да емес, build-да шешіледі (task §4).
// Бастапқы мақсат — меню немесе тест көрінісі, толық ойын емес.

#include <cstdint>

namespace tmnt::renderer {

enum class Backend { Vulkan, GLES, Stub };

struct Config {
    Backend backend = Backend::Stub; // stub — foundation, Vulkan/GLES Stage 4.1-де белсенді
    uint32_t width = 0;
    uint32_t height = 0;
    bool vsync = true;
};

class Renderer {
public:
    virtual ~Renderer() = default;
    virtual bool init(const Config& cfg) = 0;
    virtual void resize(uint32_t w, uint32_t h) = 0;
    virtual void render() = 0; // бір frame: clear + (келешекте) quad/mesh
    virtual void shutdown() = 0;
    virtual const char* name() const = 0;
};

// Factory — task талабы: Vulkan қолдау деңгейіне қарай, GLES балама
Renderer* createRenderer(Backend backend);
void destroyRenderer(Renderer* r);

} // namespace tmnt::renderer
