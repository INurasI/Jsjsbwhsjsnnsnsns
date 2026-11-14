# Graphics — Stage 4 (Vulkan / GLES)

**Date:** 2026-11-14  
**Status:** 4.0 Stub done — абстракция + фабрика дайын, нақты GPU жоқ. 4.1 GLES / 4.2 Vulkan кезең-кезеңмен.

Task §6 талабы: vertex/pixel shaders, texture formats (DXT1/DXT5/A8R8G8B8), filtering, alpha blending, depth/stencil, render targets, shadow, lighting, post-processing, camera, frame sync — бәрі бірден емес, біртіндеп.

## 4.0 орындалды

* `renderer/renderer.h` — `Renderer` interface + `Backend {Vulkan,GLES,Stub}` + `Config` (width/height/vsync)
* `renderer/stub_renderer.h` — Stub: `init/resize/render/shutdown`, frame counter, log қана (жалған FPS жоқ)
* `renderer/renderer.cpp` — `createRenderer()` фабрикасы (Vulkan/GLES future switch)
* `tmnt_jni.cpp` — `g_renderer` глобаль, `nativeInit` → `create+init(800x600)`, `nativeResize`, `nativeRender`, `nativeRendererInfo`, `JNI_OnUnload` release
* Kotlin — `nativeResize/Render/RendererInfo` extern қосылды
* `CMakeLists.txt` — `renderer/renderer.cpp` компиляцияға қосылды

## 4.1 GLES (келесі)

* EGLDisplay/EGLSurface/EGLContext via `android/native_window.h` + `EGL/egl.h`
* Clear color (TMNT жасыл `#2E7D32`), depth test, resize letterbox — DarkArshyn smoke 80-frame сияқты
* Textured quad (checkerboard) — engine bootstrap аналогы

## 4.2 Vulkan (келесі)

* `vkCreateInstance` + validation, `VkDevice` + queue, swapchain (ANativeWindow), `glslc` shader compile — dekamaru Vulkan frame pacing + mali custom driver ескеріліп
* DarkArshyn 40 objects/14,994 tris scene-ға дейін — TMNT меню 1-5 объектпен басталады

## Тест

* `python3 -m py_compile tools/*.py` — ok
* `g++ -std=c++17 -I app/src/main/cpp -DNO_ANDROID` synthetic: StubRenderer init(1280x720) → render 10 frames → frameCount==10 — өтті
* Device test: `adb logcat -s TMNT2007:V TMNT2007-Renderer:V` → “StubRenderer init 800x600 …” + “Renderer init: Stub (Stage 4.0)” күтіледі. FPS мәлімдемесі жоқ.

## Қалған

* Нақты GLES/Vulkan init (NDK керек) — Stage 4.1/4.2
* Texture DDS/MFT, material, fog — Stage 5 Scene-мен бірге

---
*No gameplay claimed. Stub only proves ABI + lifecycle without GPU.*
