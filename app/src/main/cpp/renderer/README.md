# renderer — Stage 4 (graphics abstraction)

**Status:** 4.0 implemented — Renderer abstraction + Stub + GLES3 fallback. JNI-wired.

## Modules

| File | Purpose |
|---|---|
| `renderer.h` | `Renderer` interface, `Backend` enum (Vulkan/GLES/Stub), `Config`, factory |
| `renderer.cpp` | Factory: `createRenderer(Backend)` / `destroyRenderer` |
| `gles_renderer.h/.cpp` | GLES3 fallback — EGL probe, host stub (not compiled on host) |
| `stub_renderer.h` | Stub backend — frame counter, no GPU (host test) |

The Android native gameplay renderer also uses header-only helpers `normal_matrix.h`, `scene_clip_range.h`, and `frustum_culling.h`: nonuniform transforms get inverse-transpose normals, large scenes derive a wider far plane from decoded bounds, and GAO instances wholly outside homogeneous clip space are conservatively skipped. Decoded level GEO vertex/color streams are uploaded once per scene generation into static GLES buffers and shared by their GAO instances. The helpers are independently host-tested; the full GLES path still requires Android/NDK device validation.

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
