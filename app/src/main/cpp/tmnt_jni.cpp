#include <jni.h>
#include <string>
#include <android/log.h>
#include "renderer/renderer.h"
#include "renderer/stub_renderer.h"

#define LOG_TAG "TMNT2007"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

static tmnt::renderer::Renderer* g_renderer = nullptr;

static const char* kVersion = "TMNT2007 foundation 0.1.0 | arm64-v8a | C++17 | Vulkan planned";

extern "C" {

JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeGetVersion(JNIEnv* env, jobject /*thiz*/) {
    LOGI("nativeGetVersion: %s", kVersion);
    return env->NewStringUTF(kVersion);
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInit(JNIEnv* /*env*/, jobject /*thiz*/) {
    LOGI("nativeInit: foundation lib loaded — no game logic yet");
    if (!g_renderer) {
        tmnt::renderer::Config cfg{};
        cfg.backend = tmnt::renderer::Backend::Stub;
        cfg.width = 800; cfg.height = 600;
        g_renderer = tmnt::renderer::createRenderer(cfg.backend);
        if (g_renderer && g_renderer->init(cfg)) {
            LOGI("Renderer init: %s", g_renderer->name());
        }
    } else {
        LOGI("Renderer already init: %s", g_renderer->name());
    }
    LOGI("Next: BF header inspector -> renderer bring-up. See docs/RESEARCH_FINDINGS.md");
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeResize(JNIEnv* /*env*/, jobject /*thiz*/, jint w, jint h) {
    if (g_renderer) {
        g_renderer->resize((uint32_t)w, (uint32_t)h);
        LOGI("Renderer resize %dx%d", w, h);
    }
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeRender(JNIEnv* /*env*/, jobject /*thiz*/) {
    if (g_renderer) g_renderer->render();
}

JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeRendererInfo(JNIEnv* env, jobject /*thiz*/) {
    const char* info = g_renderer ? g_renderer->name() : "no renderer";
    return env->NewStringUTF(info);
}

JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeOnGameFolderPicked(JNIEnv* env, jobject /*thiz*/, jstring uri) {
    const char* cstr = env->GetStringUTFChars(uri, nullptr);
    std::string msg = "Picked (not yet scanned): ";
    msg += (cstr ? cstr : "<null>");
    msg += " — loader in Stage 5 (see docs/ARCHITECTURE.md)";
    LOGI("nativeOnGameFolderPicked: %s", msg.c_str());
    if (cstr) env->ReleaseStringUTFChars(uri, cstr);
    jstring out = env->NewStringUTF(msg.c_str());
    return out;
}

} // extern "C"

// JNI_OnLoad — verify ABI at load time; future stages init Vulkan here.
JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
    LOGI("JNI_OnLoad: %s", kVersion);
    // Renderer lazy-init in nativeInit; Stage 4.1 will create VkInstance/EGL after device caps check.
    (void)vm;
    return JNI_VERSION_1_6;
}

JNIEXPORT void JNICALL JNI_OnUnload(JavaVM* /*vm*/, void* /*reserved*/) {
    if (g_renderer) {
        g_renderer->shutdown();
        tmnt::renderer::destroyRenderer(g_renderer);
        g_renderer = nullptr;
    }
    LOGI("JNI_OnUnload: renderer released");
}
