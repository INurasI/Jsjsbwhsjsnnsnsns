# renderer — Stage 4 графика жүйесі

**Status:** 4.0 Stub — нақты GPU жоқ, бірақ архитектура дайын.

Task §6 зерттелетін функциялар (vertex/pixel shaders, texture formats, filtering, blending, depth/stencil, render targets, shadow, lighting, post-processing, camera, frame sync) — біртіндеп, `renderer.h` абстракциясы арқылы.

План:
- 4.0 Stub — қазір (interface + factory + frame count, DarkArshyn smoke сияқты)
- 4.1 GLES — EGL + ES3 clear+quad (Mali/Adreno fallback)
- 4.2 Vulkan — VkInstance/Device/Swapchain (Adreno primary, DarkArshyn+dekamaru үлгісі)
- 4.3 Menu scene — 1-5 decoded объект (DARKARSHYN_STUDY §2 Milestone 5 аналогы)

Vulkan vs GLES таңдауы `Backend` enum арқылы, `BUILD_GUIDE.md` бойынша.
