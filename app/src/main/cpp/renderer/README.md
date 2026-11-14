# renderer — Stage 4 (graphics abstraction)

**Status:** 4.0 implemented — Renderer abstraction + Stub + GLES3 fallback. JNI-wired.

## Modules

| File | Purpose |
|---|---|
| `renderer.h` | `Renderer` interface, `Backend` enum (Vulkan/GLES/Stub), `Config`, factory |
| `renderer.cpp` | Factory: `createRenderer(Backend)` / `destroyRenderer` |
| `gles_renderer.h/.cpp` | GLES3 fallback — EGL probe, host stub (not compiled on host) |
| `stub_renderer.h` | Stub backend — frame counter, no GPU (host test) |

## Usage

```cpp
tmnt::renderer::Renderer* r = tmnt::renderer::createRenderer(tmnt::renderer::Backend::Stub);
r->init(tmnt::renderer::Config{Backend::Stub, 800, 600, true});
r->render();  // per frame
r->resize(1024, 768);
r->shutdown();
tmnt::renderer::destroyRenderer(r);
```

## JNI entry points

`nativeInit`, `nativeResize`, `nativeRender`, `nativeRendererInfo` — shared renderer used by GameLoop.

## Planned (needs real GPU + decoded assets)

- 4.1 GLES bring-up — EGL + ES3 clear+quad on device
- 4.2 Vulkan — VkInstance/Device/Swapchain (Adreno primary, per DarkArshyn/dekamaru)
- 4.3 Menu scene — render decoded BF meshes/textures
