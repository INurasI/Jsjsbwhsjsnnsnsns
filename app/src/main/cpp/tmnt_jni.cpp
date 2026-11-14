#include <jni.h>
#include <string>
#include <android/log.h>

#define LOG_TAG "TMNT2007"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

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
    LOGI("Next: BF header inspector -> renderer bring-up. See docs/RESEARCH_FINDINGS.md");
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
    // No Vulkan init yet — Stage 4 will create VkInstance after checking device caps.
    return JNI_VERSION_1_6;
}
