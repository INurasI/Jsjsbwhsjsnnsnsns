#include <jni.h>
#include <cerrno>
#include <cstdlib>
#include <string>
#include <sstream>
#include <utility>
#include <vector>
#include <android/log.h>
#include "renderer/renderer.h"
#include "renderer/stub_renderer.h"
#include "input/input.h"
#include "game/game_loop.h"
#include "resources/folder_scanner.h"
#include "resources/bf_reader.h"
#include "resources/virtus_reader.h"
#include "audio/sound_reader.h"
#include "game/save.h"
#include "audio/audio_engine.h"
#include "testing/test_runner.h"

#define LOG_TAG "TMNT2007"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

static tmnt::renderer::Renderer* g_renderer = nullptr;

// Stage 10 — touch + gamepad input wired through InputManager
static tmnt::input::InputManager g_input(tmnt::input::InputConfig{});
static int g_screenW = 0, g_screenH = 0;

// Stage 12 — main game loop (owns its own InputManager + Gameplay)
static tmnt::game::GameLoop* g_loop = nullptr;

// Stage 9 — audio engine (Oboe on device, stub on host)
static tmnt::audio::AudioEngine g_audio;
static bool g_audioInit = false;

static float normX(int px) { return g_screenW > 0 ? (float)px / (float)g_screenW : 0.0f; }
static float normY(int px) { return g_screenH > 0 ? (float)px / (float)g_screenH : 0.0f; }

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
    if (uri == nullptr) return env->NewStringUTF("Empty folder reference");
    const char* cstr = env->GetStringUTFChars(uri, nullptr);
    if (cstr == nullptr || env->ExceptionCheck()) return nullptr;
    std::string dir(cstr);
    std::string msg;
    if (dir.rfind("content://", 0) == 0) {
        // SAF URIs are not POSIX filesystem paths. Only DocumentFile enumeration may handle them.
        msg = "SAF URI must be enumerated through DocumentFile; raw opendir/fopen is not supported.";
    } else if (!dir.empty()) {
        tmnt::resources::FolderScanner scanner;
        tmnt::resources::ScanReport rep;
        std::string err;
        if (scanner.scan(dir, rep, err)) {
            std::ostringstream oss;
            oss << "Scanned " << dir << " — " << rep.summary() << "\n";
            for (const auto& f : rep.files) {
                if (f.kind == "unknown") continue;
                oss << "  [" << f.kind << "] " << f.name
                    << " (" << f.size << " B, " << f.detail << ")\n";
            }
            if (rep.files.empty()) oss << "  (no recognized TMNT files)\n";
            msg = oss.str();
            LOGI("nativeOnGameFolderPicked: %s", rep.summary().c_str());
        } else {
            msg = "Scan failed: " + err;
            LOGW("nativeOnGameFolderPicked: %s", err.c_str());
        }
    } else {
        msg = "Empty folder path";
    }
    if (cstr) env->ReleaseStringUTFChars(uri, cstr);
    jstring out = env->NewStringUTF(msg.c_str());
    return out;
}

// SAF metadata batches only: each line is a validated relative-path|signed-size pair.
// No file descriptor or content URI reaches the filesystem scanner; CAB contents are never read.
JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeScanFolderEntries(JNIEnv* env, jobject /*thiz*/, jstring entries) {
    if (entries == nullptr) return env->NewStringUTF("scan rejected: null input");
    constexpr jsize kMaxUtfBytes = 2 * 1024 * 1024;
    constexpr size_t kMaxEntries = 20000;
    const jsize byteLength = env->GetStringUTFLength(entries);
    if (env->ExceptionCheck()) return nullptr;
    if (byteLength < 0 || byteLength > kMaxUtfBytes) {
        LOGW("SAF batch rejected: input bytes=%d limit=%d", (int)byteLength, (int)kMaxUtfBytes);
        return env->NewStringUTF("scan rejected: batch too large");
    }
    const char* chars = env->GetStringUTFChars(entries, nullptr);
    if (chars == nullptr || env->ExceptionCheck()) return nullptr;

    std::vector<std::pair<std::string, int64_t>> rows;
    rows.reserve(256);
    std::istringstream input(chars);
    std::string line;
    size_t lineNumber = 0;
    size_t invalidRows = 0;
    while (std::getline(input, line)) {
        ++lineNumber;
        if (line.empty()) continue;
        if (line.size() > 4096) {
            ++invalidRows;
            LOGW("SAF row %zu rejected: line exceeds 4096 bytes", lineNumber);
            continue;
        }
        const size_t separator = line.rfind('|');
        if (separator == std::string::npos || separator == 0 || separator + 1 >= line.size()) {
            ++invalidRows;
            LOGW("SAF row %zu rejected: malformed path/size record", lineNumber);
            continue;
        }
        const std::string path = line.substr(0, separator);
        const std::string sizeText = line.substr(separator + 1);
        errno = 0;
        char* end = nullptr;
        const long long size = std::strtoll(sizeText.c_str(), &end, 10);
        if (errno != 0 || end == sizeText.c_str() || *end != '\0' || size < -1) {
            ++invalidRows;
            LOGW("SAF row %zu rejected: invalid size", lineNumber);
            continue;
        }
        rows.emplace_back(path, static_cast<int64_t>(size));
        if (rows.size() >= kMaxEntries) {
            LOGW("SAF batch row limit reached (%zu)", kMaxEntries);
            break;
        }
    }
    env->ReleaseStringUTFChars(entries, chars);

    tmnt::resources::FolderScanner scanner;
    tmnt::resources::ScanReport report;
    std::string error;
    if (!scanner.scanEntries(rows, report, error)) {
        LOGW("SAF native scan failed: %s", error.c_str());
        return env->NewStringUTF("scan failed: native metadata validation error");
    }
    for (const auto& file : report.files) {
        LOGI("SAF_FILE path=%s name=%s size=%lld ext=%s kind=%s detail=%s",
             file.path.c_str(), file.name.c_str(), (long long)file.size,
             file.extension.c_str(), file.kind.c_str(), file.detail.c_str());
    }
    for (const auto& issue : report.issues) LOGW("SAF_SCAN_ISSUE %s", issue.c_str());
    std::ostringstream result;
    result << "batch files=" << report.files.size() << " " << report.summary()
           << " malformed_rows=" << invalidRows;
    return env->NewStringUTF(result.str().c_str());
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInputSetScreen(JNIEnv* /*env*/, jobject /*thiz*/, jint w, jint h) {
    g_screenW = (int)w; g_screenH = (int)h;
    LOGI("Input screen: %dx%d", g_screenW, g_screenH);
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInputTouchDown(JNIEnv* /*env*/, jobject /*thiz*/, jint id, jfloat nx, jfloat ny) {
    g_input.onTouchDown((int)id, (float)nx, (float)ny);
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInputTouchMove(JNIEnv* /*env*/, jobject /*thiz*/, jint id, jfloat nx, jfloat ny) {
    g_input.onTouchMove((int)id, (float)nx, (float)ny);
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInputTouchUp(JNIEnv* /*env*/, jobject /*thiz*/, jint id) {
    g_input.onTouchUp((int)id);
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInputGamepadButton(JNIEnv* /*env*/, jobject /*thiz*/, jint act, jboolean pressed) {
    g_input.onGamepadButton((tmnt::input::Action)(int)act, pressed);
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInputGamepadStick(JNIEnv* /*env*/, jobject /*thiz*/, jboolean left, jfloat x, jfloat y) {
    g_input.onGamepadStick(left != 0, (float)x, (float)y);
}

JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInputTick(JNIEnv* env, jobject /*thiz*/) {
    auto s = g_input.tick();
    std::string d = g_input.debug();
    LOGI("Input tick: %s", d.c_str());
    return env->NewStringUTF(d.c_str());
}

// Stage 12 — main game loop

JNIEXPORT jboolean JNICALL
Java_com_tmnt2007_port_MainActivity_nativeLoopInit(JNIEnv* /*env*/, jobject /*thiz*/) {
    if (g_loop) { LOGI("Loop already init"); return JNI_TRUE; }
    // Use the shared renderer created by nativeInit — if absent, create one.
    // This way nativeResize() affects the loop's renderer (same instance).
    tmnt::renderer::Config rcfg{};
    rcfg.backend = tmnt::renderer::Backend::Stub;
    rcfg.width = g_screenW > 0 ? (uint32_t)g_screenW : 800;
    rcfg.height = g_screenH > 0 ? (uint32_t)g_screenH : 600;
    tmnt::renderer::Renderer* r = g_renderer;
    if (!r) {
        r = tmnt::renderer::createRenderer(rcfg.backend);
        if (!r || !r->init(rcfg)) {
            LOGW("Loop init: renderer unavailable");
            return JNI_FALSE;
        }
        g_renderer = r;
    }
    g_loop = new tmnt::game::GameLoop();
    std::string err;
    bool ok = g_loop->init(r, tmnt::input::InputConfig{}, tmnt::game::PhysicsConfig{}, tmnt::game::CameraConfig{}, err);
    if (!ok) { LOGW("Loop init: %s", err.c_str()); delete g_loop; g_loop = nullptr; }
    else { LOGI("Loop init ok — %s renderer (shared)", r->name()); }
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeLoopStep(JNIEnv* /*env*/, jobject /*thiz*/) {
    if (g_loop) g_loop->step();
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeLoopSetSavePath(JNIEnv* env, jobject /*thiz*/, jstring path, jstring levelId, jint intervalFrames) {
    if (!g_loop) return;
    const char* cpath = env->GetStringUTFChars(path, nullptr);
    const char* cid = env->GetStringUTFChars(levelId, nullptr);
    if (cpath) g_loop->setSaveConfig(cpath, cid ? cid : "", (uint32_t)intervalFrames);
    if (cpath) env->ReleaseStringUTFChars(path, cpath);
    if (cid) env->ReleaseStringUTFChars(levelId, cid);
    LOGI("nativeLoopSetSavePath: path=%s level=%s interval=%d",
         cpath ? cpath : "<null>", cid ? cid : "<null>", (int)intervalFrames);
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeLoopSetAudio(JNIEnv* /*env*/, jobject /*thiz*/, jint jumpSoundId, jint attackSoundId) {
    if (!g_loop) return;
    // g_audio is the shared engine — wire it to the loop
    g_loop->setAudio(&g_audio, (int32_t)jumpSoundId, (int32_t)attackSoundId);
    LOGI("nativeLoopSetAudio: jump=%d attack=%d", (int)jumpSoundId, (int)attackSoundId);
}

JNIEXPORT jboolean JNICALL
Java_com_tmnt2007_port_MainActivity_nativeLoopLoadSave(JNIEnv* env, jobject /*thiz*/, jstring path) {
    if (!g_loop) return JNI_FALSE;
    const char* cpath = env->GetStringUTFChars(path, nullptr);
    std::string err;
    bool ok = g_loop->loadSave(cpath ? cpath : "", err);
    if (cpath) env->ReleaseStringUTFChars(path, cpath);
    if (!ok) LOGW("nativeLoopLoadSave: %s", err.c_str());
    else LOGI("nativeLoopLoadSave: ok");
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeLoopPerfReport(JNIEnv* env, jobject /*thiz*/) {
    if (!g_loop) return env->NewStringUTF("loop not init");
    auto p = g_loop->perf();
    std::ostringstream oss;
    oss << "frames=" << p.frames << " avg=" << p.avgMs << "ms p95=" << p.p95Ms << "ms fps=" << p.fps;
    LOGI("Loop perf: %s", oss.str().c_str());
    return env->NewStringUTF(oss.str().c_str());
}

JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeRunTests(JNIEnv* env, jobject /*thiz*/) {
    auto results = tmnt::testing::runAllStages();
    std::string log = tmnt::testing::formatLog(results);
    __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "%s", log.c_str());
    return env->NewStringUTF(log.c_str());
}

// Stage 8.13 — save system through JNI
// Save: pass path + levelId + x,y,turtle → writes binary save, returns "ok" or error
JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeSaveGame(JNIEnv* env, jobject /*thiz*/, jstring path, jstring levelId, jfloat x, jfloat y, jint turtle) {
    const char* cpath = env->GetStringUTFChars(path, nullptr);
    const char* cid = env->GetStringUTFChars(levelId, nullptr);
    tmnt::game::SaveData d;
    if (cpath) d.levelId = cid ? cid : "";
    d.pos[0] = (float)x; d.pos[1] = 0.0f; d.pos[2] = (float)y;
    d.turtle = (int)turtle;
    std::string err;
    bool ok = tmnt::game::SaveSystem{}.save(cpath ? cpath : "", d, err);
    if (cpath) env->ReleaseStringUTFChars(path, cpath);
    if (cid) env->ReleaseStringUTFChars(levelId, cid);
    std::string out = ok ? "ok" : "error: " + err;
    LOGI("nativeSaveGame: %s", out.c_str());
    return env->NewStringUTF(out.c_str());
}

// Load: pass path → returns "ok:<levelId>,<x>,<y>,<turtle>,<checksum>" or error
JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeLoadGame(JNIEnv* env, jobject /*thiz*/, jstring path) {
    const char* cpath = env->GetStringUTFChars(path, nullptr);
    tmnt::game::SaveData d;
    std::string err;
    bool ok = tmnt::game::SaveSystem{}.load(cpath ? cpath : "", d, err);
    if (cpath) env->ReleaseStringUTFChars(path, cpath);
    std::string out;
    if (!ok) {
        out = "error: " + err;
    } else {
        std::ostringstream oss;
        oss << "ok:" << d.levelId << "," << d.pos[0] << "," << d.pos[2]
            << "," << d.turtle << "," << d.checksum;
        out = oss.str();
    }
    LOGI("nativeLoadGame: %s", out.c_str());
    return env->NewStringUTF(out.c_str());
}

// Stage 5+scanner: open the .bf file found in a user-picked folder
// Flow: scan dir → find first .bf → BfReader open + parse header → report
// SAF bridge: Kotlin owns the original ParcelFileDescriptor; BfReader duplicates the FD.
JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInspectBfFd(JNIEnv* env, jobject /*thiz*/, jint fd, jlong size) {
    tmnt::resources::BfReader reader;
    std::string err;
    if (!reader.openFd((int)fd, size < 0 ? UINT64_MAX : (uint64_t)size, err))
        return env->NewStringUTF(("BF open failed: " + err).c_str());
    tmnt::resources::BfHeader hdr;
    tmnt::resources::BfDiagnostics diag;
    if (!reader.parseHeader(hdr, diag)) {
        tmnt::resources::VirtusReader virtus;
        std::string virtusError;
        if (!virtus.openFd((int)fd, size < 0 ? UINT64_MAX : (uint64_t)size, virtusError))
            return env->NewStringUTF(("Archive probe failed: " + virtusError).c_str());
        tmnt::resources::VirtusHeader vh;
        tmnt::resources::VirtusDiagnostics vd;
        if (!virtus.probeHeader(vh, vd))
            return env->NewStringUTF("Unknown archive: BIG v37 rejected; Virtus probe failed");
        std::ostringstream probe;
        probe << "No confirmed BIG v37 layout. Virtus diagnostic probe only"
              << "\nsize=" << vh.fileSize << " header=" << vh.magicHex << "\n";
        for (const auto& p : vh.probes)
            probe << p.field << ": " << p.value << " (confidence="
                  << (p.conf == tmnt::resources::Confidence::Verified ? "verified" :
                      p.conf == tmnt::resources::Confidence::Probable ? "probable" : "unknown")
                  << ")\n";
        for (const auto& note : vd.notes) probe << "note: " << note << "\n";
        return env->NewStringUTF(probe.str().c_str());
    }
    std::vector<tmnt::resources::BfEntry> entries;
    reader.listEntries(entries, 100, diag);
    reader.readMetadata(entries, diag);
    std::ostringstream out;
    out << "BF: " << tmnt::resources::BfReader::typeName(hdr.type)
        << "\nsize=" << hdr.fileSize << " entries=" << hdr.entryCount
        << " capacity=" << hdr.capacity << "\n";
    for (const auto& w : diag.warnings) out << "warning: " << w << "\n";
    for (size_t i=0; i<entries.size(); ++i) {
        const auto& e=entries[i];
        out << "[" << i << "] id=" << e.id << " block=" << e.blockOffset << " size=" << e.storedSize;
        if (e.hasName) out << " name=" << e.name;
        if (!e.diagnostic.empty()) out << " diagnostic=" << e.diagnostic;
        out << "\n";
    }
    return env->NewStringUTF(out.str().c_str());
}

JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeOpenBfFromFolder(JNIEnv* env, jobject /*thiz*/, jstring folder) {
    const char* cdir = env->GetStringUTFChars(folder, nullptr);
    std::string dir = cdir ? cdir : "";
    std::string msg;
    if (dir.empty()) {
        msg = "Empty folder path";
    } else {
        tmnt::resources::FolderScanner scanner;
        tmnt::resources::ScanReport rep;
        std::string err;
        if (!scanner.scan(dir, rep, err)) {
            msg = "Scan failed: " + err;
        } else if (rep.bfCount == 0) {
            msg = "No .bf archive found in folder";
        } else {
            // Find first .bf file path
            std::string bfPath;
            for (const auto& f : rep.files) {
                if (f.kind == "bf") {
                    bfPath = dir + "/" + f.name;
                    break;
                }
            }
            tmnt::resources::BfReader reader;
            std::string oerr;
            if (!reader.open(bfPath, oerr)) {
                msg = "BfReader open failed: " + oerr;
            } else {
                tmnt::resources::BfHeader hdr;
                tmnt::resources::BfDiagnostics dg;
                reader.parseHeader(hdr, dg);
                std::ostringstream oss;
                oss << "BF: " << bfPath << "\n"
                    << "  type=" << tmnt::resources::BfReader::typeName(hdr.type)
                    << " ver=" << hdr.version
                    << " entries=" << hdr.entryCount
                    << " capacity=" << hdr.capacity
                    << " w36=" << hdr.w36
                    << " idx=" << hdr.indexOffset << "\n";
                if (!dg.warnings.empty())
                    for (const auto& w : dg.warnings) oss << "  warn: " << w << "\n";
                msg = oss.str();
                const std::string typeName = tmnt::resources::BfReader::typeName(hdr.type);
                LOGI("nativeOpenBfFromFolder: %s", typeName.c_str());
            }
        }
    }
    if (cdir) env->ReleaseStringUTFChars(folder, cdir);
    return env->NewStringUTF(msg.c_str());
}

// Stage 5.2 — open sound.big/.fat pair from a user-picked folder
// Flow: scan dir → find .big and .fat → SoundReader opens pair → list entries
JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeOpenSoundPair(JNIEnv* env, jobject /*thiz*/, jstring folder) {
    const char* cdir = env->GetStringUTFChars(folder, nullptr);
    std::string dir = cdir ? cdir : "";
    std::string msg;
    if (dir.empty()) {
        msg = "Empty folder path";
    } else {
        tmnt::resources::FolderScanner scanner;
        tmnt::resources::ScanReport rep;
        std::string err;
        if (!scanner.scan(dir, rep, err)) {
            msg = "Scan failed: " + err;
        } else if (rep.bigCount == 0 || rep.fatCount == 0) {
            msg = "sound.big and/or sound.fat not found (big=" + std::to_string(rep.bigCount)
                  + " fat=" + std::to_string(rep.fatCount) + ")";
        } else {
            std::string bigPath, fatPath;
            for (const auto& f : rep.files) {
                if (f.kind == "big") { bigPath = dir + "/" + f.name; }
                if (f.kind == "fat") { fatPath = dir + "/" + f.name; }
            }
            tmnt::audio::SoundReader reader;
            std::string oerr;
            if (!reader.openPair(bigPath, fatPath, oerr)) {
                msg = "SoundReader openPair failed: " + oerr;
            } else {
                tmnt::audio::SoundFatHeader hdr;
                tmnt::audio::SoundDiagnostics dg;
                reader.parseFatHeader(hdr, dg);
                std::vector<tmnt::audio::SoundEntry> entries;
                reader.listEntries(entries, 100, dg);
                std::ostringstream oss;
                oss << "Sound pair: " << bigPath << " + " << fatPath << "\n"
                    << "  entries=" << hdr.entryCount
                    << " entrySize=" << hdr.entrySize
                    << " LE=" << (hdr.littleEndian ? "yes" : "no")
                    << " listed=" << entries.size() << "\n";
                for (size_t i = 0; i < std::min(entries.size(), (size_t)10); ++i) {
                    oss << "  [" << i << "] off=" << entries[i].offset
                        << " size=" << entries[i].size << "\n";
                }
                msg = oss.str();
                LOGI("nativeOpenSoundPair: %lu entries", (unsigned long)entries.size());
            }
        }
    }
    if (cdir) env->ReleaseStringUTFChars(folder, cdir);
    return env->NewStringUTF(msg.c_str());
}

// Stage 9 — audio engine through JNI
// init: sampleRate, channels, masterVolume → opens Oboe stream on device
JNIEXPORT jboolean JNICALL
Java_com_tmnt2007_port_MainActivity_nativeAudioInit(JNIEnv* /*env*/, jobject /*thiz*/, jint sampleRate, jint channels, jfloat volume) {
    tmnt::audio::AudioConfig cfg;
    cfg.sampleRate = (int32_t)sampleRate;
    cfg.channelCount = (int32_t)channels;
    cfg.masterVolume = (float)volume;
    std::string err;
    bool ok = g_audio.init(cfg, nullptr, err);
    g_audioInit = ok;
    LOGI("nativeAudioInit: %s (rate=%d ch=%d vol=%.2f)", ok ? "ok" : err.c_str(), (int)sampleRate, (int)channels, (float)volume);
    return ok ? JNI_TRUE : JNI_FALSE;
}

// load: pass PCM s16le bytes (interleaved), logical id, loop flag
JNIEXPORT jboolean JNICALL
Java_com_tmnt2007_port_MainActivity_nativeAudioLoad(JNIEnv* env, jobject /*thiz*/, jint id, jint sampleRate, jint channels, jbyteArray pcm, jboolean loop) {
    if (!g_audioInit) return JNI_FALSE;
    jsize len = env->GetArrayLength(pcm);
    if (len <= 0 || len % 2 != 0) return JNI_FALSE;  // s16le = 2 bytes/sample
    jbyte* bytes = env->GetByteArrayElements(pcm, nullptr);
    tmnt::audio::PcmSound s;
    s.id = (int32_t)id;
    s.sampleRate = (int32_t)sampleRate;
    s.channelCount = (int32_t)channels;
    s.loop = loop != 0;
    s.pcm.resize(len / 2);
    for (int i = 0; i < len / 2; ++i) {
        s.pcm[i] = (int16_t)((uint16_t)(uint8_t)bytes[2*i] | ((uint16_t)(uint8_t)bytes[2*i+1] << 8));
    }
    env->ReleaseByteArrayElements(pcm, bytes, JNI_ABORT);
    std::string err;
    bool ok = g_audio.load(s, err);
    LOGI("nativeAudioLoad id=%d: %s", (int)id, ok ? "ok" : err.c_str());
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_com_tmnt2007_port_MainActivity_nativeAudioPlay(JNIEnv* /*env*/, jobject /*thiz*/, jint id) {
    std::string err;
    bool ok = g_audio.play(id, err);
    LOGI("nativeAudioPlay id=%d: %s", (int)id, ok ? "ok" : err.c_str());
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_com_tmnt2007_port_MainActivity_nativeAudioStop(JNIEnv* /*env*/, jobject /*thiz*/, jint id) {
    bool ok = g_audio.stop(id);
    LOGI("nativeAudioStop id=%d: %s", (int)id, ok ? "ok" : "not found");
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jint JNICALL
Java_com_tmnt2007_port_MainActivity_nativeAudioActiveCount(JNIEnv* /*env*/, jobject /*thiz*/) {
    return (jint)g_audio.activeCount();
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
    // Save-on-exit: persist player position before destroying the loop
    if (g_loop) {
        std::string serr;
        if (g_loop->saveNow(serr)) {
            LOGI("JNI_OnUnload: save-on-exit ok (total=%u)", g_loop->totalSaves());
        } else {
            LOGW("JNI_OnUnload: save-on-exit failed: %s", serr.c_str());
        }
    }
    // Cleanup order: loop (uses renderer) → audio → renderer
    if (g_loop) {
        delete g_loop;
        g_loop = nullptr;
        LOGI("JNI_OnUnload: game loop released");
    }
    // Audio engine: AudioEngine is non-copyable, so destroy + reconstruct in place
    g_audio.~AudioEngine();
    new (&g_audio) tmnt::audio::AudioEngine{};
    g_audioInit = false;
    LOGI("JNI_OnUnload: audio engine released");
    if (g_renderer) {
        g_renderer->shutdown();
        tmnt::renderer::destroyRenderer(g_renderer);
        g_renderer = nullptr;
    }
    LOGI("JNI_OnUnload: renderer released");
}
