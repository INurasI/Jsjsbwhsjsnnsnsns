#include <jni.h>
#include <cerrno>
#include <cstdlib>
#include <string>
#include <sstream>
#include <utility>
#include <vector>
#include <mutex>
#include <cmath>
#include <algorithm>
#include <exception>
#include <new>
#include <unistd.h>
#include <android/log.h>
#include <GLES2/gl2.h>
#include "renderer/renderer.h"
#include "renderer/stub_renderer.h"
#include "input/input.h"
#include "game/game_loop.h"
#include "resources/folder_scanner.h"
#include "resources/bf_reader.h"
#include "resources/virtus_reader.h"
#include "resources/installshield_reader.h"
#include "resources/ps2_fat_reader.h"
#include "resources/ps2_iso_reader.h"
#include "resources/ps2_big_reader.h"
#include "resources/ps2_resource_decoder.h"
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
static std::mutex g_gameMutex;
static GLuint g_gameProgram = 0;
static GLint g_gamePosition = -1;
static GLint g_gameColor = -1;
static int g_gameWidth = 1, g_gameHeight = 1;
static bool g_audioInit = false;

static float normX(int px) { return g_screenW > 0 ? (float)px / (float)g_screenW : 0.0f; }
static float normY(int px) { return g_screenH > 0 ? (float)px / (float)g_screenH : 0.0f; }

static const char* kVersion = "TMNT2007 native gameplay/control prototype 0.3.0 | GLES2 | arm64-v8a";

#ifdef __ANDROID__
static GLuint compileGameShader(GLenum type, const char* source) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok != GL_TRUE) {
        char log[512]{}; glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        LOGW("prototype shader compile failed: %s", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}
static void drawGameTriangles(const GLfloat* vertices, size_t count, float r, float g, float b) {
    if (!g_gameProgram || count == 0) return;
    glUseProgram(g_gameProgram);
    glUniform4f(g_gameColor, r, g, b, 1.0f);
    glEnableVertexAttribArray(static_cast<GLuint>(g_gamePosition));
    glVertexAttribPointer(static_cast<GLuint>(g_gamePosition), 2, GL_FLOAT, GL_FALSE, 0, vertices);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(count));
    glDisableVertexAttribArray(static_cast<GLuint>(g_gamePosition));
}
static void drawDisk(float cx, float cy, float rx, float ry, float r, float g, float b) {
    constexpr int segments = 28;
    GLfloat vertices[segments * 3 * 2];
    size_t n = 0;
    for (int i = 0; i < segments; ++i) {
        const float a0 = 6.28318530718f * i / segments;
        const float a1 = 6.28318530718f * (i + 1) / segments;
        vertices[n++] = cx; vertices[n++] = cy;
        vertices[n++] = cx + std::cos(a0) * rx; vertices[n++] = cy + std::sin(a0) * ry;
        vertices[n++] = cx + std::cos(a1) * rx; vertices[n++] = cy + std::sin(a1) * ry;
    }
    drawGameTriangles(vertices, n / 2, r, g, b);
}
#endif

extern "C" {

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeGameSurfaceCreated(JNIEnv*, jobject) {
#ifdef __ANDROID__
    static const char* vertex = "attribute vec2 aPosition; void main(){ gl_Position=vec4(aPosition,0.0,1.0); }";
    static const char* fragment = "precision mediump float; uniform vec4 uColor; void main(){ gl_FragColor=uColor; }";
    GLuint vs = compileGameShader(GL_VERTEX_SHADER, vertex);
    GLuint fs = compileGameShader(GL_FRAGMENT_SHADER, fragment);
    if (!vs || !fs) return;
    GLuint program = glCreateProgram();
    glAttachShader(program, vs); glAttachShader(program, fs); glLinkProgram(program);
    glDeleteShader(vs); glDeleteShader(fs);
    GLint ok = GL_FALSE; glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (ok != GL_TRUE) { glDeleteProgram(program); LOGW("prototype GLES program link failed"); return; }
    if (g_gameProgram) glDeleteProgram(g_gameProgram);
    g_gameProgram = program;
    g_gamePosition = glGetAttribLocation(program, "aPosition");
    g_gameColor = glGetUniformLocation(program, "uColor");
    glDisable(GL_DEPTH_TEST);
    LOGI("Native GLES prototype renderer ready");
#endif
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeGameSurfaceChanged(JNIEnv*, jobject, jint w, jint h) {
    g_gameWidth = std::max(1, static_cast<int>(w));
    g_gameHeight = std::max(1, static_cast<int>(h));
#ifdef __ANDROID__
    glViewport(0, 0, g_gameWidth, g_gameHeight);
#endif
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeGameFrame(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lock(g_gameMutex);
    if (!g_loop) {
        tmnt::renderer::Config cfg{}; cfg.backend = tmnt::renderer::Backend::Stub;
        cfg.width = static_cast<uint32_t>(g_gameWidth); cfg.height = static_cast<uint32_t>(g_gameHeight);
        if (!g_renderer) { g_renderer = tmnt::renderer::createRenderer(cfg.backend); if (g_renderer) g_renderer->init(cfg); }
        g_loop = new tmnt::game::GameLoop();
        std::string error;
        if (!g_loop->init(g_renderer, tmnt::input::InputConfig{}, tmnt::game::PhysicsConfig{}, tmnt::game::CameraConfig{}, error)) {
            LOGW("prototype game loop init failed: %s", error.c_str()); delete g_loop; g_loop = nullptr;
        }
    }
    tmnt::input::InputState state = g_input.tick();
    if (g_loop && !state.pause) g_loop->stepWithInput(state);
#ifdef __ANDROID__
    glClearColor(0.035f, 0.075f, 0.095f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    // Simple native GLES training yard. Game assets are not yet decoded from the PC installer.
    const GLfloat floor[] = {-1,-1, 1,-1, 1,-0.10f, -1,-1, 1,-0.10f, -1,-0.10f};
    drawGameTriangles(floor, 6, 0.12f, 0.28f, 0.19f);
    // Horizon and a few native geometry markers give a stable camera reference.
    const GLfloat horizon[] = {-1,-0.105f, 1,-0.105f, 1,-0.085f, -1,-0.105f, 1,-0.085f, -1,-0.085f};
    drawGameTriangles(horizon, 6, 0.35f, 0.47f, 0.34f);
    tmnt::game::Vec3 pos{};
    bool attack = state.attack;
    bool dodging = false;
    bool specialActive = false;
    if (g_loop) {
        pos = g_loop->gameplay().playerPos();
        dodging = g_loop->gameplay().dodging();
        specialActive = g_loop->gameplay().specialActive();
    }
    const float scale = std::min(1.0f, static_cast<float>(g_gameHeight) / static_cast<float>(g_gameWidth));
    const float px = std::clamp(pos.x * 0.10f, -0.50f, 0.50f);
    const float py = std::clamp(pos.z * 0.06f, -0.12f, 0.16f);
    const float bodyY = -0.20f + py + std::clamp(pos.y * 0.025f, 0.0f, 0.12f);
    drawDisk(px, bodyY - 0.15f, 0.19f * scale, 0.045f, 0.025f,0.04f,0.035f); // shadow
    drawDisk(px, bodyY, 0.13f * scale, 0.19f * scale, 0.18f,0.48f,0.20f); // shell/body
    drawDisk(px, bodyY + 0.18f * scale, 0.085f * scale, 0.085f * scale, 0.31f,0.68f,0.29f); // head
    // Blue bandana and two legs; deliberately original placeholder geometry, not ripped game art.
    const GLfloat bandana[] = {px-0.083f*scale,bodyY+0.185f*scale, px+0.083f*scale,bodyY+0.185f*scale, px+0.074f*scale,bodyY+0.225f*scale,
                               px-0.083f*scale,bodyY+0.185f*scale, px+0.074f*scale,bodyY+0.225f*scale, px-0.074f*scale,bodyY+0.225f*scale};
    drawGameTriangles(bandana, 6, 0.12f,0.42f,0.92f);
    const GLfloat legs[] = {px-0.09f*scale,bodyY-0.10f*scale, px-0.02f*scale,bodyY-0.10f*scale, px-0.04f*scale,bodyY-0.21f*scale,
                            px+0.02f*scale,bodyY-0.10f*scale, px+0.09f*scale,bodyY-0.10f*scale, px+0.04f*scale,bodyY-0.21f*scale};
    drawGameTriangles(legs, 6, 0.22f,0.56f,0.22f);
    if (attack) drawDisk(px + 0.22f * scale, bodyY + 0.02f, 0.10f * scale, 0.10f * scale, 0.95f,0.78f,0.18f);
    if (dodging) drawDisk(px - 0.18f * scale, bodyY, 0.11f * scale, 0.17f * scale, 0.26f,0.63f,0.72f);
    if (specialActive) drawDisk(px, bodyY + 0.04f, 0.18f * scale, 0.24f * scale, 0.46f,0.88f,0.92f);
#endif
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeGameSurfaceDestroyed(JNIEnv*, jobject) {
#ifdef __ANDROID__
    if (g_gameProgram) { glDeleteProgram(g_gameProgram); g_gameProgram = 0; }
#endif
}

JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeGetVersion(JNIEnv* env, jobject /*thiz*/) {
    LOGI("nativeGetVersion: %s", kVersion);
    return env->NewStringUTF(kVersion);
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInit(JNIEnv* /*env*/, jobject /*thiz*/) {
    LOGI("nativeInit: native asset tools and prototype engine loaded");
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

// SAF folder batches remain metadata-only. CAB parsing is a separate explicit user action below.
// Each scanner row is just a validated relative-path|signed-size pair.
JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInspectPs2FatFd(JNIEnv* env, jobject /*thiz*/, jint fd, jlong tableSize, jlong bigSize) {
    tmnt::resources::Ps2FatReader reader;
    tmnt::resources::Ps2FatReport report;
    std::string error;
    if (tableSize < 0 || !reader.parseFd(static_cast<int>(fd), static_cast<uint64_t>(tableSize), report, error)) {
        const std::string message = "Не удалось разобрать SOUNDPS2.FAT: " + (error.empty() ? std::string("неверный размер таблицы") : error);
        return env->NewStringUTF(message.c_str());
    }
    const uint64_t knownBigSize = bigSize < 0 ? UINT64_MAX : static_cast<uint64_t>(bigSize);
    const std::string result = tmnt::resources::Ps2FatReader::formatReport(report, knownBigSize);
    return env->NewStringUTF(result.c_str());
}

JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInspectPs2IsoFd(JNIEnv* env, jobject /*thiz*/, jint fd, jlong imageBytes) {
    tmnt::resources::Ps2IsoReader reader;
    tmnt::resources::Ps2IsoReport report;
    std::string error;
    const uint64_t knownSize = imageBytes < 0 ? 0 : static_cast<uint64_t>(imageBytes);
    if (!reader.inspectFd(static_cast<int>(fd), knownSize, report, error)) {
        const std::string message = error.empty() ? "Не удалось прочитать образ PS2." : error;
        return env->NewStringUTF(message.c_str());
    }
    const std::string result = tmnt::resources::Ps2IsoReader::formatReport(report);
    return env->NewStringUTF(result.c_str());
}

JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeExtractPs2ResourceFd(JNIEnv* env, jobject /*thiz*/,
                                                                jint sourceFd, jlong imageBytes,
                                                                jint entryIndex, jint outputFd) {
    if (entryIndex < 0) return env->NewStringUTF("Номер ресурса не может быть отрицательным.");
    const uint64_t knownSize = imageBytes < 0 ? 0 : static_cast<uint64_t>(imageBytes);
    tmnt::resources::Ps2IsoReader isoReader;
    tmnt::resources::Ps2IsoReport isoReport;
    std::string error;
    if (!isoReader.inspectFd(static_cast<int>(sourceFd), knownSize, isoReport, error)) {
        return env->NewStringUTF(("Не удалось открыть ISO: " + error).c_str());
    }
    const auto bf = std::find_if(isoReport.recognized.begin(), isoReport.recognized.end(),
        [](const tmnt::resources::Ps2IsoFile& file) { return file.path.find("TURTLES.BF") != std::string::npos; });
    if (bf == isoReport.recognized.end()) return env->NewStringUTF("В ISO не найден DATA/TURTLES.BF.");
    uint32_t copied = 0;
    const uint64_t archiveBase = uint64_t(bf->extentLba) * tmnt::resources::Ps2IsoReader::kExpectedBlockBytes;
    tmnt::resources::Ps2BigReader bigReader;
    if (!bigReader.copyEntryFdRange(static_cast<int>(sourceFd), archiveBase, bf->sizeBytes,
                                    static_cast<uint32_t>(entryIndex), static_cast<int>(outputFd), copied, error)) {
        return env->NewStringUTF(("Ресурс не сохранён: " + error).c_str());
    }
    std::ostringstream message;
    message << "Сырой ресурс TURTLES.BF №" << entryIndex << " сохранён, " << copied
            << " байт. Декодирование формата игры ещё не выполнено.";
    return env->NewStringUTF(message.str().c_str());
}

JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeProbePs2ResourceFd(JNIEnv* env, jobject /*thiz*/,
                                                              jint sourceFd, jlong imageBytes,
                                                              jint entryIndex) {
    if (entryIndex < 0) return env->NewStringUTF("Номер ресурса не может быть отрицательным.");
    try {
        const uint64_t knownSize = imageBytes < 0 ? 0 : static_cast<uint64_t>(imageBytes);
        tmnt::resources::Ps2IsoReader isoReader;
        tmnt::resources::Ps2IsoReport isoReport;
        std::string error;
        if (!isoReader.inspectFd(static_cast<int>(sourceFd), knownSize, isoReport, error))
            return env->NewStringUTF(("Не удалось открыть ISO: " + error).c_str());
        const auto bf = std::find_if(isoReport.recognized.begin(), isoReport.recognized.end(),
            [](const tmnt::resources::Ps2IsoFile& file) { return file.path.find("TURTLES.BF") != std::string::npos; });
        if (bf == isoReport.recognized.end()) return env->NewStringUTF("В ISO не найден DATA/TURTLES.BF.");

        tmnt::resources::Ps2BigReader bigReader;
        std::vector<uint8_t> raw;
        const uint64_t archiveBase = uint64_t(bf->extentLba) * tmnt::resources::Ps2IsoReader::kExpectedBlockBytes;
        if (!bigReader.readEntryFdRange(static_cast<int>(sourceFd), archiveBase, bf->sizeBytes,
                                        static_cast<uint32_t>(entryIndex), raw, error))
            return env->NewStringUTF(("Не удалось прочитать ресурс: " + error).c_str());

        tmnt::resources::Ps2ResourceDecoder decoder;
        std::vector<uint8_t> decoded;
        tmnt::resources::PopLzoStats stats;
        if (!decoder.decodePopLzo(raw.data(), raw.size(), decoded, stats, error))
            return env->NewStringUTF(("LZO-анализ ресурса не выполнен: " + error).c_str());
        tmnt::resources::JadeFileEntryReport fileEntries;
        if (!decoder.inspectFileEntries(decoded.data(), decoded.size(), fileEntries, error))
            return env->NewStringUTF(("LZO распакован, но FileEntry-поток не распознан: " + error).c_str());

        std::ostringstream report;
        report << "Ресурс TURTLES.BF №" << entryIndex << "; сырой размер: " << raw.size() << " байт\n"
               << tmnt::resources::Ps2ResourceDecoder::formatReport(stats, fileEntries);
        return env->NewStringUTF(report.str().c_str());
    } catch (const std::bad_alloc&) {
        return env->NewStringUTF("Не хватает памяти для анализа выбранного ресурса; исходный ISO не изменён.");
    } catch (const std::exception& e) {
        return env->NewStringUTF((std::string("Ошибка анализа ресурса: ") + e.what()).c_str());
    } catch (...) {
        return env->NewStringUTF("Неизвестная ошибка анализа ресурса.");
    }
}

JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeExtractJadeGameObjectFd(JNIEnv* env, jobject /*thiz*/,
                                                                  jint sourceFd, jlong imageBytes,
                                                                  jint resourceIndex, jint gameObjectIndex,
                                                                  jint outputFd) {
    if (resourceIndex < 0 || gameObjectIndex < 0 || sourceFd < 0 || outputFd < 0)
        return env->NewStringUTF("Неверный дескриптор или отрицательный индекс ресурса/.gao.");
    try {
        const uint64_t knownSize = imageBytes < 0 ? 0 : static_cast<uint64_t>(imageBytes);
        tmnt::resources::Ps2IsoReader isoReader;
        tmnt::resources::Ps2IsoReport isoReport;
        std::string error;
        if (!isoReader.inspectFd(static_cast<int>(sourceFd), knownSize, isoReport, error))
            return env->NewStringUTF(("Не удалось открыть ISO: " + error).c_str());
        const auto bf = std::find_if(isoReport.recognized.begin(), isoReport.recognized.end(),
            [](const tmnt::resources::Ps2IsoFile& file) { return file.path.find("TURTLES.BF") != std::string::npos; });
        if (bf == isoReport.recognized.end()) return env->NewStringUTF("В ISO не найден DATA/TURTLES.BF.");

        tmnt::resources::Ps2BigReader bigReader;
        std::vector<uint8_t> raw;
        const uint64_t archiveBase = uint64_t(bf->extentLba) * tmnt::resources::Ps2IsoReader::kExpectedBlockBytes;
        if (!bigReader.readEntryFdRange(static_cast<int>(sourceFd), archiveBase, bf->sizeBytes,
                                        static_cast<uint32_t>(resourceIndex), raw, error))
            return env->NewStringUTF(("Не удалось прочитать ресурс: " + error).c_str());

        tmnt::resources::Ps2ResourceDecoder decoder;
        std::vector<uint8_t> decoded;
        tmnt::resources::PopLzoStats stats;
        if (!decoder.decodePopLzo(raw.data(), raw.size(), decoded, stats, error))
            return env->NewStringUTF(("LZO-декодирование не выполнено: " + error).c_str());
        std::vector<uint8_t> record;
        if (!decoder.extractGameObjectRecord(decoded.data(), decoded.size(),
                                             static_cast<size_t>(gameObjectIndex), record, error))
            return env->NewStringUTF(("Не удалось извлечь .gao FileEntry: " + error).c_str());

        size_t written = 0;
        while (written < record.size()) {
            const ssize_t n = ::write(static_cast<int>(outputFd), record.data() + written,
                                      record.size() - written);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) {
                return env->NewStringUTF("Не удалось полностью записать .gao FileEntry; выходной файл может быть частичным.");
            }
            written += static_cast<size_t>(n);
        }
        std::ostringstream message;
        message << "Из TURTLES.BF №" << resourceIndex << " сохранена .gao FileEntry #"
                << gameObjectIndex << ": " << record.size()
                << " байт (точная запись вместе с 12-байтовой оболочкой). Это сырой элемент, не готовая модель.";
        return env->NewStringUTF(message.str().c_str());
    } catch (const std::bad_alloc&) {
        return env->NewStringUTF("Не хватает памяти для извлечения выбранной записи; ISO не изменён.");
    } catch (const std::exception& e) {
        return env->NewStringUTF((std::string("Ошибка извлечения .gao: ") + e.what()).c_str());
    } catch (...) {
        return env->NewStringUTF("Неизвестная ошибка извлечения .gao.");
    }
}

JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInspectInstallShield(JNIEnv* env, jobject /*thiz*/, jstring path) {
    if (path == nullptr) return env->NewStringUTF("InstallShield inspection failed: empty path.");
    const char* chars = env->GetStringUTFChars(path, nullptr);
    if (chars == nullptr || env->ExceptionCheck()) return nullptr;
    std::string report;
    try {
        report = tmnt::resources::inspectInstallShieldSet(chars);
    } catch (const std::exception& e) {
        report = std::string("InstallShield inspection failed safely: ") + e.what();
    } catch (...) {
        report = "InstallShield inspection failed safely: unknown native error.";
    }
    env->ReleaseStringUTFChars(path, chars);
    return env->NewStringUTF(report.c_str());
}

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
    std::lock_guard<std::mutex> lock(g_gameMutex);
    g_input.setScreenSize(g_screenW, g_screenH);
    LOGI("Input view: %dx%d", g_screenW, g_screenH);
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInputTouchDown(JNIEnv* /*env*/, jobject /*thiz*/, jint id, jfloat nx, jfloat ny) {
    std::lock_guard<std::mutex> lock(g_gameMutex);
    g_input.onTouchDown((int)id, (float)nx, (float)ny);
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInputTouchMove(JNIEnv* /*env*/, jobject /*thiz*/, jint id, jfloat nx, jfloat ny) {
    std::lock_guard<std::mutex> lock(g_gameMutex);
    g_input.onTouchMove((int)id, (float)nx, (float)ny);
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInputTouchUp(JNIEnv* /*env*/, jobject /*thiz*/, jint id) {
    std::lock_guard<std::mutex> lock(g_gameMutex);
    g_input.onTouchUp((int)id);
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInputReset(JNIEnv* /*env*/, jobject /*thiz*/) {
    std::lock_guard<std::mutex> lock(g_gameMutex);
    g_input.reset();
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInputResetTouches(JNIEnv* /*env*/, jobject /*thiz*/) {
    std::lock_guard<std::mutex> lock(g_gameMutex);
    g_input.resetTouches();
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInputDpad(JNIEnv* /*env*/, jobject /*thiz*/, jfloat x, jfloat y) {
    std::lock_guard<std::mutex> lock(g_gameMutex);
    g_input.onGamepadDpad((float)x, (float)y);
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInputGamepadButton(JNIEnv* /*env*/, jobject /*thiz*/, jint act, jboolean pressed) {
    std::lock_guard<std::mutex> lock(g_gameMutex);
    g_input.onGamepadButton((tmnt::input::Action)(int)act, pressed);
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInputGamepadStick(JNIEnv* /*env*/, jobject /*thiz*/, jboolean left, jfloat x, jfloat y) {
    std::lock_guard<std::mutex> lock(g_gameMutex);
    g_input.onGamepadStick(left != 0, (float)x, (float)y);
}

JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInputTick(JNIEnv* env, jobject /*thiz*/) {
    std::lock_guard<std::mutex> lock(g_gameMutex);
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
