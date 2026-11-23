#include <jni.h>
#include <array>
#include <cstddef>
#include <cerrno>
#include <cctype>
#include <cstdlib>
#include <string>
#include <sstream>
#include <utility>
#include <vector>
#include <mutex>
#include <cmath>
#include <algorithm>
#include <chrono>
#include <limits>
#include <exception>
#include <new>
#include <unistd.h>
#include <android/log.h>
#include <GLES2/gl2.h>
#include "renderer/renderer.h"
#include "renderer/stub_renderer.h"
#include "renderer/normal_matrix.h"
#include "renderer/scene_clip_range.h"
#include "renderer/frustum_culling.h"
#include "input/input.h"
#include "input/edge_latch.h"
#include "game/game_loop.h"
#include "game/ps2_scene_collision.h"
#include "game/pc_scene_collision.h"
#include "game/player_proxy.h"
#include "game/fixed_step_clock.h"
#include "resources/folder_scanner.h"
#include "resources/bf_reader.h"
#include "resources/tmnt_big42_reader.h"
#include "resources/tmnt_pc_resource_decoder.h"
#include "resources/tmnt_pc_scene_reader.h"
#include "resources/virtus_reader.h"
#include "resources/installshield_reader.h"
#include "resources/ps2_fat_reader.h"
#include "resources/ps2_iso_reader.h"
#include "resources/ps2_big_reader.h"
#include "resources/ps2_resource_decoder.h"
#include "resources/wavefront_obj_reader.h"
#include "resources/ps2_geo_mesh_reader.h"
#include "resources/ps2_iso_geo_loader.h"
#include "resources/ps2_iso_scene_loader.h"
#include "resources/ps2_jade_scene_reader.h"
#include "resources/ps2_iso_bulk_scanner.h"
#include "resources/ps2_skeleton_reader.h"
#include "resources/ps2_skeleton_debug.h"
#include "resources/ps2_skinning.h"
#include "resources/ps2_animation_reader.h"
#include "resources/ps2_animation_pose.h"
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
static tmnt::input::InputEdgeLatch g_gameInputEdges;
static int g_screenW = 0, g_screenH = 0;

// Stage 12 — main game loop (owns its own InputManager + Gameplay)
static tmnt::game::GameLoop* g_loop = nullptr;

// Stage 9 — audio engine (Oboe on device, stub on host)
static tmnt::audio::AudioEngine g_audio;
static std::mutex g_gameMutex;
static GLuint g_gameProgram = 0;
static GLint g_gamePosition = -1;
static GLint g_gameNormal = -1;
static GLint g_gameVertexColor = -1;
static GLint g_gameTexCoord = -1;
static GLint g_gameUseIndexedTexture = -1;
static GLint g_gameIndexSampler = -1;
static GLint g_gamePaletteSampler = -1;
static GLint g_gamePaletteMode = -1;
static GLint g_gameColor = -1;
static GLint g_gameMvp = -1;
static GLint g_gameNormalMatrix = -1;
static tmnt::resources::ObjMesh g_originalMesh;
static int g_paletteChannelMode = 0;
static tmnt::resources::ObjMesh g_candidateAnimatedMesh;
static bool g_candidateAnimationReady = false;
static bool g_showCandidateAnimation = false;
static size_t g_candidateAnimationClip = 0;
static float g_candidateAnimationSeconds = 0.0f;
static tmnt::resources::Ps2JadeScene g_levelScene;
static bool g_levelSceneLoaded = false;
static uint64_t g_sceneContentGeneration = 1;
#ifdef __ANDROID__
struct SceneGpuMesh { GLuint vertexBuffer=0, colorBuffer=0; GLsizei vertexCount=0; };
struct IndexedTextureGpu { GLuint indexTexture=0, paletteTexture=0; };
static std::vector<SceneGpuMesh> g_sceneGpuMeshes;
static std::vector<IndexedTextureGpu> g_indexedTextureGpu;
static uint64_t g_sceneGpuGeneration = 0;
static uint64_t g_indexedTextureGpuGeneration = 0;
#endif
static tmnt::resources::ObjMesh g_bindSkinnedMesh;
static std::vector<std::array<float, 6>> g_bindSkeletonSegments;
static std::vector<std::array<float, 6>> g_candidateSkeletonSegments;
static bool g_bindSkinningReady = false;
static bool g_showBindSkinning = false;
static float g_bindSkinningMaxPositionDelta = -1.0f;
static bool g_showSkeletonOverlay = false;
static bool g_originalMeshLoaded = false;
// PC walk mode: the decoded PC static geometry is drawn in its own world transform and the gameplay
// collision under the player is the triangle set extracted from that same mesh, so the floor the player
// stands on and the floor they can see come from one pass over the data. g_pcWalkModel is that pass's
// transform, carried into the renderer instead of being re-derived there.
static bool g_pcWalkMode = false;
static std::array<float, 16> g_pcWalkModel{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
static std::array<float, 3> g_pcWalkBoundsMin{}, g_pcWalkBoundsMax{};
static bool g_pcWalkHasBounds = false;
static tmnt::resources::ObjMesh g_playerProxy;
static int g_gameWidth = 1, g_gameHeight = 1;
// The imported GEO is the player avatar in this playable movement slice. The
// character remains in the verified bind pose; animation/materials are not inferred.
static tmnt::game::Gameplay g_nativeGameplay(tmnt::input::InputConfig{},
    tmnt::game::PhysicsConfig{}, tmnt::game::CameraConfig{});
static tmnt::game::FixedStepClock g_gameClock;
static std::chrono::steady_clock::time_point g_lastGameFrameTime{};
static bool g_gameClockStarted = false;
static bool g_audioInit = false;
// Per-viewer session counters. They reset when a GL surface is created, and the viewer reads them when it closes
// (nativeGameSessionReport), so a black screen on a later open can be told from a scene that drew nothing.
static uint64_t g_framesThisSurface = 0;
static uint64_t g_lastFrameInstancesDrawn = 0;
static bool g_lastFrameOriginalMeshDrawn = false;

// Clear rig-dependent diagnostics whenever a non-rigged asset replaces the ISO GEO.
static void clearBindDiagnostics() {
    g_bindSkinnedMesh = {};
    g_candidateAnimatedMesh = {};
    g_candidateAnimationReady = false;
    g_showCandidateAnimation = false;
    g_candidateAnimationClip = 0;
    g_candidateAnimationSeconds = 0.0f;
    g_bindSkeletonSegments.clear();
    g_candidateSkeletonSegments.clear();
    g_bindSkinningReady = false;
    g_showBindSkinning = false;
    g_bindSkinningMaxPositionDelta = -1.0f;
    g_showSkeletonOverlay = false;
}

static float normX(int px) { return g_screenW > 0 ? (float)px / (float)g_screenW : 0.0f; }
static float normY(int px) { return g_screenH > 0 ? (float)px / (float)g_screenH : 0.0f; }

static bool readFdBounded(int fd, uint64_t bytes, uint64_t maximum,
                          std::vector<uint8_t>& out, std::string& error) {
    if (fd < 0 || bytes == 0 || bytes > maximum) {
        error = "input is empty or exceeds the bounded import size";
        return false;
    }
    out.resize(static_cast<size_t>(bytes));
    uint64_t offset = 0;
    while (offset < bytes) {
        const size_t request = static_cast<size_t>(std::min<uint64_t>(bytes - offset, 1024u * 1024u));
        const ssize_t got = pread(fd, out.data() + offset, request, static_cast<off_t>(offset));
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) { error = "short read from selected asset"; out.clear(); return false; }
        offset += static_cast<uint64_t>(got);
    }
    return true;
}

static const char* kVersion = "TMNT2007 PC diagnostic indexed-texture preview 0.6.0 | GLES2 | arm64-v8a";

#ifdef __ANDROID__
static GLuint compileGameShader(GLenum type, const char* source) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok != GL_TRUE) {
        char log[512]{}; glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        LOGW("original-mesh shader compile failed: %s", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

static void clearSceneGpuBuffers() {
    for (const SceneGpuMesh& mesh : g_sceneGpuMeshes) {
        if (mesh.vertexBuffer) glDeleteBuffers(1, &mesh.vertexBuffer);
        if (mesh.colorBuffer) glDeleteBuffers(1, &mesh.colorBuffer);
    }
    g_sceneGpuMeshes.clear();
    g_sceneGpuGeneration = 0;
}

static void ensureSceneGpuBuffers() {
    if (g_sceneGpuGeneration == g_sceneContentGeneration &&
        g_sceneGpuMeshes.size() == g_levelScene.meshes.size()) return;
    clearSceneGpuBuffers();
    g_sceneGpuMeshes.resize(g_levelScene.meshes.size());
    constexpr uint64_t kMaxSingleBufferBytes = 256ull * 1024ull * 1024ull;
    for (size_t i = 0; i < g_levelScene.meshes.size(); ++i) {
        const auto& mesh = g_levelScene.meshes[i].mesh;
        SceneGpuMesh& gpu = g_sceneGpuMeshes[i];
        if (mesh.vertices.empty() || mesh.vertices.size() % 6 != 0 ||
            mesh.vertices.size() > kMaxSingleBufferBytes / sizeof(float) ||
            mesh.vertices.size() / 6 > static_cast<size_t>(std::numeric_limits<GLsizei>::max()))
            continue;
        gpu.vertexCount = static_cast<GLsizei>(mesh.vertices.size() / 6);
        glGenBuffers(1, &gpu.vertexBuffer);
        if (gpu.vertexBuffer) {
            glBindBuffer(GL_ARRAY_BUFFER, gpu.vertexBuffer);
            glBufferData(GL_ARRAY_BUFFER,
                         static_cast<GLsizeiptr>(mesh.vertices.size() * sizeof(float)),
                         mesh.vertices.data(), GL_STATIC_DRAW);
        }
        const size_t vertexCount = mesh.vertices.size() / 6;
        if (mesh.hasVertexColors && mesh.colors.size() == vertexCount &&
            mesh.colors.size() <= kMaxSingleBufferBytes / sizeof(mesh.colors[0])) {
            glGenBuffers(1, &gpu.colorBuffer);
            if (gpu.colorBuffer) {
                glBindBuffer(GL_ARRAY_BUFFER, gpu.colorBuffer);
                glBufferData(GL_ARRAY_BUFFER,
                             static_cast<GLsizeiptr>(mesh.colors.size() * sizeof(mesh.colors[0])),
                             mesh.colors.data(), GL_STATIC_DRAW);
            }
        }
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    g_sceneGpuGeneration = g_sceneContentGeneration;
}

static void clearIndexedTextureGpu() {
    for (const IndexedTextureGpu& texture : g_indexedTextureGpu) {
        if (texture.indexTexture) glDeleteTextures(1, &texture.indexTexture);
        if (texture.paletteTexture) glDeleteTextures(1, &texture.paletteTexture);
    }
    g_indexedTextureGpu.clear();
    g_indexedTextureGpuGeneration = 0;
}

static void ensureIndexedTextureGpu() {
    if (g_indexedTextureGpuGeneration == g_sceneContentGeneration &&
        g_indexedTextureGpu.size() == g_originalMesh.indexedTextureCandidates.size()) return;
    clearIndexedTextureGpu();
    g_indexedTextureGpu.resize(g_originalMesh.indexedTextureCandidates.size());
    GLint maxTextureSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    for (size_t i = 0; i < g_originalMesh.indexedTextureCandidates.size(); ++i) {
        const auto& source = g_originalMesh.indexedTextureCandidates[i];
        IndexedTextureGpu& gpu = g_indexedTextureGpu[i];
        if (source.width == 0 || source.height == 0 || maxTextureSize <= 0 ||
            source.width > static_cast<uint32_t>(maxTextureSize) ||
            source.height > static_cast<uint32_t>(maxTextureSize) ||
            source.mipLevels.empty() || source.mipLevels.size() > 14 ||
            source.mipLevels.size() != static_cast<size_t>(source.maxMipLevel) + 1 ||
            source.indices.size() > 8u * 1024u * 1024u) continue;
        bool valid = true;
        for (const auto& mip : source.mipLevels) {
            if (mip.width == 0 || mip.height == 0 || mip.width > static_cast<uint32_t>(maxTextureSize) ||
                mip.height > static_cast<uint32_t>(maxTextureSize) ||
                mip.byteOffset > source.indices.size() ||
                mip.byteCount > source.indices.size() - static_cast<size_t>(mip.byteOffset) ||
                mip.byteCount != static_cast<uint64_t>(mip.width) * mip.height) {
                valid = false;
                break;
            }
        }
        if (!valid) continue;

        const bool powerOfTwo = (source.width & (source.width - 1)) == 0 &&
                                (source.height & (source.height - 1)) == 0;
        glGenTextures(1, &gpu.indexTexture);
        glBindTexture(GL_TEXTURE_2D, gpu.indexTexture);
        const size_t uploadMipCount = powerOfTwo ? source.mipLevels.size() : 1;
        for (size_t level = 0; level < uploadMipCount; ++level) {
            const auto& mip = source.mipLevels[level];
            glTexImage2D(GL_TEXTURE_2D, static_cast<GLint>(level), GL_LUMINANCE,
                         static_cast<GLsizei>(mip.width), static_cast<GLsizei>(mip.height),
                         0, GL_LUMINANCE, GL_UNSIGNED_BYTE,
                         source.indices.data() + static_cast<size_t>(mip.byteOffset));
        }
        const GLint minFilter = powerOfTwo && source.mipLevels.size() > 1
            ? GL_NEAREST_MIPMAP_NEAREST : GL_NEAREST;
        const GLint wrapMode = powerOfTwo ? GL_REPEAT : GL_CLAMP_TO_EDGE;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minFilter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrapMode);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrapMode);

        glGenTextures(1, &gpu.paletteTexture);
        glBindTexture(GL_TEXTURE_2D, gpu.paletteTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     source.paletteBytes.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        if (glGetError() != GL_NO_ERROR) {
            LOGW("skipping PC indexed texture candidate %u after GLES upload error", source.key);
            if (gpu.indexTexture) glDeleteTextures(1, &gpu.indexTexture);
            if (gpu.paletteTexture) glDeleteTextures(1, &gpu.paletteTexture);
            gpu = {};
        }
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glBindTexture(GL_TEXTURE_2D, 0);
    g_indexedTextureGpuGeneration = g_sceneContentGeneration;
}

static void multiply4(const float a[16], const float b[16], float out[16]) {
    for (int col = 0; col < 4; ++col)
        for (int row = 0; row < 4; ++row) {
            out[col * 4 + row] = 0.0f;
            for (int k = 0; k < 4; ++k) out[col * 4 + row] += a[k * 4 + row] * b[col * 4 + k];
        }
}

static void uploadNormalMatrix(const float model[16]) {
    float normalMatrix[9];
    tmnt::renderer::inverseTransposeNormalMatrix(model, normalMatrix);
    glUniformMatrix3fv(g_gameNormalMatrix, 1, GL_FALSE, normalMatrix);
}

static void perspective4(float fovy, float aspect, float nearZ, float farZ, float out[16]) {
    std::fill(out, out + 16, 0.0f);
    const float f = 1.0f / std::tan(fovy * 0.5f);
    out[0] = f / std::max(0.01f, aspect);
    out[5] = f;
    out[10] = (farZ + nearZ) / (nearZ - farZ);
    out[11] = -1.0f;
    out[14] = (2.0f * farZ * nearZ) / (nearZ - farZ);
}

static void lookAt4(const float eye[3], const float target[3], float out[16]) {
    float fx = target[0] - eye[0], fy = target[1] - eye[1], fz = target[2] - eye[2];
    float fl = std::sqrt(fx*fx + fy*fy + fz*fz); fx /= fl; fy /= fl; fz /= fl;
    float sx = -fz, sy = 0.0f, sz = fx;
    float sl = std::sqrt(sx*sx + sy*sy + sz*sz); sx /= sl; sy /= sl;
    const float ux = sy*fz - sz*fy, uy = sz*fx - sx*fz, uz = sx*fy - sy*fx;
    const float values[16] = {
        sx, ux, -fx, 0.0f,
        sy, uy, -fy, 0.0f,
        sz, uz, -fz, 0.0f,
        -(sx*eye[0] + sy*eye[1] + sz*eye[2]),
        -(ux*eye[0] + uy*eye[1] + uz*eye[2]),
        fx*eye[0] + fy*eye[1] + fz*eye[2], 1.0f
    };
    std::copy(values, values + 16, out);
}
#endif

// The game program and its GL state belong to the current EGL context. They are created here under
// g_gameMutex, both when a surface is created and lazily from the frame when the program is missing: a
// destroy callback can arrive after the new surface has created its program (the views swap), and the
// frame must not then draw with program 0 and show a black screen until the process restarts.
static void createGameProgram() {
#ifdef __ANDROID__
    // Palette modes are diagnostic byte reorderings only: raw RGBA, BGRA, ARGB,
    // and ABGR. The user can cycle them; none is asserted as the game's format.
    static const char* vertex = "attribute vec3 aPosition; attribute vec3 aNormal; attribute vec4 aVertexColor; attribute vec2 aTexCoord; uniform mat4 uMvp; uniform mat3 uNormalMatrix; varying float vLight; varying vec4 vColor; varying vec2 vTexCoord; void main(){ gl_Position=uMvp*vec4(aPosition,1.0); vLight=0.35+0.65*max(dot(normalize(uNormalMatrix*aNormal),normalize(vec3(0.35,0.8,0.45))),0.0); vColor=aVertexColor; vTexCoord=aTexCoord; }";
    static const char* fragment = "precision mediump float; uniform vec4 uColor; uniform int uUseIndexedTexture; uniform sampler2D uIndexTexture; uniform sampler2D uPaletteTexture; uniform int uPaletteMode; varying float vLight; varying vec4 vColor; varying vec2 vTexCoord; void main(){ vec4 texel=vec4(1.0); if(uUseIndexedTexture==1){ float indexValue=floor(texture2D(uIndexTexture,vTexCoord).r*255.0+0.5); texel=texture2D(uPaletteTexture,vec2((indexValue+0.5)/256.0,0.5)); if(uPaletteMode==1) texel=texel.bgra; else if(uPaletteMode==2) texel=texel.gbar; else if(uPaletteMode==3) texel=texel.abgr; if(texel.a<0.5) discard; } gl_FragColor=vec4(uColor.rgb*texel.rgb*vColor.rgb*vLight,uColor.a*texel.a*vColor.a); }";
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
    g_gameNormal = glGetAttribLocation(program, "aNormal");
    g_gameVertexColor = glGetAttribLocation(program, "aVertexColor");
    g_gameTexCoord = glGetAttribLocation(program, "aTexCoord");
    g_gameUseIndexedTexture = glGetUniformLocation(program, "uUseIndexedTexture");
    g_gameIndexSampler = glGetUniformLocation(program, "uIndexTexture");
    g_gamePaletteSampler = glGetUniformLocation(program, "uPaletteTexture");
    g_gamePaletteMode = glGetUniformLocation(program, "uPaletteMode");
    g_gameColor = glGetUniformLocation(program, "uColor");
    g_gameMvp = glGetUniformLocation(program, "uMvp");
    g_gameNormalMatrix = glGetUniformLocation(program, "uNormalMatrix");
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    // GEO triangles are submitted twice with opposite winding and opposite
    // normals so back-facing surfaces remain visible; culling selects the
    // correctly oriented copy instead of letting the later duplicate overwrite it.
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    LOGI("Original-mesh GLES renderer ready");
#endif
}

extern "C" {

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeGameSurfaceCreated(JNIEnv*, jobject) {
    {
        std::lock_guard<std::mutex> lock(g_gameMutex);
        g_gameClock.reset();
        g_gameClockStarted = false;
        g_paletteChannelMode = 0;
        g_framesThisSurface = 0;
        g_lastFrameInstancesDrawn = 0;
        g_lastFrameOriginalMeshDrawn = false;
#ifdef __ANDROID__
        clearSceneGpuBuffers();
        clearIndexedTextureGpu();
#endif
        createGameProgram();
    }
}

JNIEXPORT jint JNICALL
Java_com_tmnt2007_port_MainActivity_nativeGameCyclePaletteMode(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lock(g_gameMutex);
    if (g_originalMesh.indexedTextureCandidates.empty()) return -1;
    // The cycle offers only the byte orders the archive leaves open. Measured over the palettes of all 269
    // grounded levels (docs/artifacts/pc_big42_walk_host.json, `palette_channels`): of 1013 fully populated
    // candidate palettes, 715 have exactly one constant channel and it is byte 3, whose values are 88.1%
    // 0xFF at mean 238 — alpha, last. Byte-first alpha (the ARGB/ABGR readings) contradicts those bytes, so
    // those modes were dropped from the cycle rather than merely de-prioritised. RGBA-vs-BGRA — whether the
    // first byte is R or B — is not settled by this measurement and stays a user-visible toggle.
    g_paletteChannelMode = g_paletteChannelMode ^ 1;
    return g_paletteChannelMode;
}

JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeLoadOriginalObjFd(JNIEnv* env, jobject, jint fd, jlong fileBytes) {
    if (fileBytes <= 0) return env->NewStringUTF("OBJ import failed: file size is unavailable or empty.");
    try {
        tmnt::resources::ObjMesh candidate;
        std::string error;
        tmnt::resources::WavefrontObjReader reader;
        if (!reader.parseFd(static_cast<int>(fd), static_cast<uint64_t>(fileBytes), candidate, error))
            return env->NewStringUTF(("OBJ import failed: " + error).c_str());
        std::lock_guard<std::mutex> lock(g_gameMutex);
        clearBindDiagnostics();
        g_originalMesh = std::move(candidate);
        g_originalMeshLoaded = true;
        g_levelSceneLoaded = false;
        g_levelScene = {};
        ++g_sceneContentGeneration;
        g_nativeGameplay.setGroundTriangles({});
        g_nativeGameplay.resetPlayer();
        std::ostringstream message;
        message << "Loaded original mesh: " << g_originalMesh.sourceVertexCount << " source vertices, "
                << g_originalMesh.triangleCount << " triangles. No animation/materials loaded.";
        return env->NewStringUTF(message.str().c_str());
    } catch (const std::exception& exc) {
        return env->NewStringUTF(("OBJ import failed safely: " + std::string(exc.what())).c_str());
    } catch (...) {
        return env->NewStringUTF("OBJ import failed safely: unknown error.");
    }
}

JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeLoadOriginalGeoFd(JNIEnv* env, jobject, jint fd, jlong fileBytes) {
    try {
        std::vector<uint8_t> bytes;
        std::string error;
        if (fileBytes <= 0) return env->NewStringUTF("GEO import failed: file size is unavailable or empty.");
        if (!readFdBounded(static_cast<int>(fd), static_cast<uint64_t>(fileBytes),
                           tmnt::resources::Ps2GeoMeshReader::kMaxPayloadBytes, bytes, error))
            return env->NewStringUTF(("GEO import failed: " + error).c_str());
        tmnt::resources::ObjMesh candidate;
        tmnt::resources::Ps2GeoMeshReader reader;
        if (!reader.decode(bytes.data(), bytes.size(), candidate, error))
            return env->NewStringUTF(("GEO import failed: " + error).c_str());
        std::lock_guard<std::mutex> lock(g_gameMutex);
        clearBindDiagnostics();
        g_originalMesh = std::move(candidate);
        g_originalMeshLoaded = true;
        g_levelSceneLoaded = false;
        g_levelScene = {};
        ++g_sceneContentGeneration;
        g_nativeGameplay.setGroundTriangles({});
        g_nativeGameplay.resetPlayer();
        std::ostringstream message;
        message << "Loaded original PS2 GEO: " << g_originalMesh.sourceVertexCount << " vertices, "
                << g_originalMesh.triangleCount / 2 << " strip triangles. GEO skin influences decoded; static bind pose, no animation/materials.";
        return env->NewStringUTF(message.str().c_str());
    } catch (const std::exception& exc) {
        return env->NewStringUTF(("GEO import failed safely: " + std::string(exc.what())).c_str());
    } catch (...) {
        return env->NewStringUTF("GEO import failed safely: unknown error.");
    }
}

// The user's ISO remains at its SAF location; the loader reads its descriptor in place.
JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeLoadPs2GeoFd(JNIEnv* env, jobject, jint fd, jlong imageBytes,
                                                        jint resourceIndex, jlong geoKey) {
    if (imageBytes <= 0 || resourceIndex < 0 || geoKey < 0 || uint64_t(geoKey) > 0xffffffffull)
        return env->NewStringUTF("GEO import failed: invalid ISO size, resource index, or FileEntry key.");
    try {
        tmnt::resources::ObjMesh candidate;
        tmnt::resources::Ps2IsoGeoLoadReport report;
        std::string error;
        tmnt::resources::Ps2IsoGeoLoader loader;
        const uint32_t modelKey = static_cast<uint32_t>(geoKey) == tmnt::resources::Ps2SkeletonReader::kBlackGatorGeoKey
            ? tmnt::resources::Ps2SkeletonReader::kBlackGatorModelKey : 0;
        if (!loader.load(static_cast<int>(fd), static_cast<uint64_t>(imageBytes),
                         static_cast<uint32_t>(resourceIndex), static_cast<uint32_t>(geoKey),
                         candidate, report, error, modelKey,
                         tmnt::resources::Ps2SkeletonReader::kBlackGatorBoneReferencesOffset,
                         modelKey == 0 ? 0 : tmnt::resources::Ps2AnimationReader::kBlackGatorActionKitKey))
            return env->NewStringUTF(("GEO import failed: " + error).c_str());
        std::vector<std::array<float, 6>> skeletonSegments;
        std::string skeletonDebugError;
        if (!candidate.skeleton.empty() &&
            !tmnt::resources::buildBindSkeletonSegments(candidate.skeleton, skeletonSegments,
                                                        skeletonDebugError)) {
            LOGW("Bind skeleton overlay unavailable: %s", skeletonDebugError.c_str());
        }
        tmnt::resources::ObjMesh bindSkinnedCandidate;
        bool bindSkinningReady = false;
        float bindSkinningMaxPositionDelta = -1.0f;
        if (!candidate.skeleton.empty()) {
            std::vector<tmnt::resources::Ps2CpuSkinner::Matrix4> localBindPose;
            localBindPose.reserve(candidate.skeleton.size());
            for (const auto& bone : candidate.skeleton) localBindPose.push_back(bone.localBindMatrix);
            std::vector<tmnt::resources::Ps2CpuSkinner::Matrix4> skinMatrices;
            tmnt::resources::Ps2CpuSkinner skinner;
            std::string skinError;
            if (skinner.buildSkinMatrices(candidate.skeleton, localBindPose, skinMatrices, skinError) &&
                skinner.apply(candidate, skinMatrices, bindSkinnedCandidate, skinError)) {
                bindSkinningReady = true;
                bindSkinningMaxPositionDelta = 0.0f;
                for (size_t vertex = 0; vertex < candidate.vertices.size() / 6; ++vertex) {
                    const size_t base = vertex * 6;
                    const float dx = candidate.vertices[base] - bindSkinnedCandidate.vertices[base];
                    const float dy = candidate.vertices[base + 1] - bindSkinnedCandidate.vertices[base + 1];
                    const float dz = candidate.vertices[base + 2] - bindSkinnedCandidate.vertices[base + 2];
                    bindSkinningMaxPositionDelta = std::max(bindSkinningMaxPositionDelta,
                        static_cast<float>(std::sqrt(dx * dx + dy * dy + dz * dz)));
                }
            } else {
                LOGW("Bind-pose CPU skin diagnostic unavailable: %s", skinError.c_str());
            }
        }
        std::lock_guard<std::mutex> lock(g_gameMutex);
        clearBindDiagnostics();
        g_originalMesh = std::move(candidate);
        g_bindSkinnedMesh = std::move(bindSkinnedCandidate);
        g_bindSkinningReady = bindSkinningReady;
        g_showBindSkinning = false;
        g_bindSkinningMaxPositionDelta = bindSkinningMaxPositionDelta;
        g_bindSkeletonSegments = std::move(skeletonSegments);
        g_showSkeletonOverlay = false;
        g_originalMeshLoaded = true;
        g_levelSceneLoaded = false;
        g_levelScene = {};
        ++g_sceneContentGeneration;
        g_nativeGameplay.setGroundTriangles({});
        g_nativeGameplay.resetPlayer();
        std::ostringstream message;
        message << "Loaded original PS2 GEO directly from ISO resource " << report.resourceIndex << ": "
                << g_originalMesh.sourceVertexCount << " vertices, " << g_originalMesh.triangleCount / 2
                << " strip triangles; " << report.skeletonBoneCount << " skeleton bones, "
                << report.animationClipCount << " candidate clips, " << report.uniqueAnimationListCount
                << " unique EVE lists (" << report.uniqueAnimationTrackCount << " tracks, "
                << report.uniqueAnimationKeyCount << " keys). ";
        if (bindSkinningReady) {
            message << "CPU bind-pose skin diagnostic ready; maximum vertex position delta from source GEO = "
                    << bindSkinningMaxPositionDelta << " source units. ";
        } else {
            message << "CPU bind-pose skin comparison unavailable for this GEO/skeleton. ";
        }
        if (report.animationClipCount > 0) {
            message << "Candidate raw-gizmo channel profile "
                    << "(translation tracks/keys; rotation tracks/keys; rotation keys <1 degree from identity): ";
            for (size_t index = 0; index < report.candidateGizmoProfiles.size(); ++index) {
                const auto& profile = report.candidateGizmoProfiles[index];
                if (index) message << "; ";
                if (profile.gizmo == 0xffff) message << "gizmo 0xffff";
                else message << "gizmo " << profile.gizmo;
                message << " T=" << profile.translationTracks << "/" << profile.translationKeys
                        << " Q=" << profile.rotationTracks << "/" << profile.rotationKeys
                        << " near-I=" << profile.nearIdentityRotationKeys << "/" << profile.rotationKeys;
            }
        } else {
            message << "No candidate ACT/EVE profile was requested for this GEO key. ";
        }
        message << "Playback is not connected; no candidate pose is applied.";
        return env->NewStringUTF(message.str().c_str());
    } catch (const std::exception& exc) {
        return env->NewStringUTF(("GEO import failed safely: " + std::string(exc.what())).c_str());
    } catch (...) {
        return env->NewStringUTF("GEO import failed safely: unknown error.");
    }
}

// Loads one selected original scene-resource candidate plus the Turtle GEO
// directly from the user-selected ISO fd. No staged ISO copy is created.
JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeLoadPs2LevelFd(JNIEnv* env, jobject, jint fd,
                                                          jlong imageBytes, jint levelResource,
                                                          jint turtleResource, jlong turtleGeoKey) {
    if (imageBytes <= 0 || levelResource < 0 || turtleResource < 0 || turtleGeoKey < 0 ||
        uint64_t(turtleGeoKey) > 0xffffffffull)
        return env->NewStringUTF("Level import failed: invalid ISO size, resource index, or Turtle GEO key.");
    try {
        tmnt::resources::Ps2JadeScene loadedScene;
        tmnt::resources::Ps2IsoSceneLoadReport sceneReport;
        tmnt::resources::Ps2IsoSceneLoader sceneLoader;
        std::string error;
        if (!sceneLoader.load(static_cast<int>(fd), static_cast<uint64_t>(imageBytes),
                              static_cast<uint32_t>(levelResource), loadedScene, sceneReport, error))
            return env->NewStringUTF(("Level import failed: " + error).c_str());

        tmnt::game::Ps2SceneCollisionResult collisionBuild =
            tmnt::game::buildPs2SceneGround(loadedScene);

        tmnt::resources::ObjMesh turtle;
        tmnt::resources::Ps2IsoGeoLoadReport turtleReport;
        tmnt::resources::Ps2IsoGeoLoader geoLoader;
        const uint32_t turtleKey = static_cast<uint32_t>(turtleGeoKey);
        const uint32_t animationModelKey = turtleKey == tmnt::resources::Ps2SkeletonReader::kBlackGatorGeoKey
            ? tmnt::resources::Ps2SkeletonReader::kBlackGatorModelKey : 0;
        if (!geoLoader.load(static_cast<int>(fd), static_cast<uint64_t>(imageBytes),
                            static_cast<uint32_t>(turtleResource), turtleKey,
                            turtle, turtleReport, error, animationModelKey,
                            tmnt::resources::Ps2SkeletonReader::kBlackGatorBoneReferencesOffset,
                            animationModelKey == 0 ? 0 :
                                tmnt::resources::Ps2AnimationReader::kBlackGatorActionKitKey))
            return env->NewStringUTF(("Scene candidate decoded, but Turtle model import failed: " + error).c_str());

        std::lock_guard<std::mutex> lock(g_gameMutex);
        g_levelScene = std::move(loadedScene);
        ++g_sceneContentGeneration;
        g_levelSceneLoaded = true;
        g_nativeGameplay.setGroundTriangles(std::move(collisionBuild.groundTriangles));
        g_originalMesh = std::move(turtle);
        g_originalMeshLoaded = true;
        clearBindDiagnostics();
        const auto start = g_levelScene.hasStartPoint ? g_levelScene.startPoint : std::array<float, 3>{0,0,0};
        // Original PS2 assets are Z-up; the native gameplay world is Y-up.
        g_nativeGameplay.resetPlayer({start[0], start[2], -start[1]});
        std::ostringstream message;
        message << "Loaded original PS2 scene candidate resource " << sceneReport.resourceIndex
                << ": " << sceneReport.sceneInstances << " candidate GAO/GEO placements, "
                << sceneReport.geoDecoded << "/" << sceneReport.geoCandidates << " GEO meshes decoded";
        if (sceneReport.geoRejected > 0)
            message << " (" << sceneReport.geoRejected << " local candidates rejected; most common: "
                    << sceneReport.commonGeoRejection << ")";
        if (sceneReport.hierarchyFlags > 0)
            message << "; GAO hierarchy " << sceneReport.hierarchyParentsResolved << "/"
                    << sceneReport.hierarchyFlags << " parent transforms composed ("
                    << sceneReport.hierarchyLocalsResolved << " local matrices, "
                    << sceneReport.hierarchyCycles << " cycles)";
        message << "; scene draw set: " << sceneReport.sceneInstances << " instances ("
                << sceneReport.instancesWithoutMesh << " GAOs without decoded mesh), "
                << sceneReport.drawVertexCount << " vertices, "
                << sceneReport.drawTriangleCount << " submitted triangles";
        if (sceneReport.hasWorldBounds)
            message << "; PS2 bounds [" << sceneReport.worldBoundsMin[0] << ","
                    << sceneReport.worldBoundsMin[1] << "," << sceneReport.worldBoundsMin[2]
                    << "]..[" << sceneReport.worldBoundsMax[0] << ","
                    << sceneReport.worldBoundsMax[1] << "," << sceneReport.worldBoundsMax[2] << "]";
        message << "; Turtle GEO " << g_originalMesh.sourceVertexCount << " vertices, "
                << turtleReport.skeletonBoneCount << " bones and "
                << turtleReport.animationClipCount << " candidate animation clips. ";
        if (sceneReport.referencedGeometryKeys > 0) {
            message << "; external GEO lookup " << sceneReport.externalGeometryRefsResolved
                    << "/" << sceneReport.referencedGeometryKeys << " keys resolved, "
                    << sceneReport.externalGeometryKeysFound << " key matches, "
                    << sceneReport.unresolvedGeometryKeys << " unresolved across "
                    << sceneReport.externalResourcesScanned << " resources scanned";
            if (!sceneReport.commonExternalGeoRejection.empty())
                message << " (common rejection: " << sceneReport.commonExternalGeoRejection << ")";
        }
        if (sceneReport.hasStartPoint) message << "Spawned at the level STARTPOINT. ";
        else message << "No STARTPOINT transform was decoded; spawn is at origin. ";
        message << "; extracted " << collisionBuild.groundTriangles.size()
                << " walkable surface triangles for provisional ground collision";
        if (collisionBuild.skippedNonWalkable > 0)
            message << " (" << collisionBuild.skippedNonWalkable << " non-walkable/degenerate faces skipped)";
        if (collisionBuild.truncated) message << " (collision triangle budget reached)";
        message << ". Materials/textures, walls, scripted collision and AI are not loaded yet.";
        return env->NewStringUTF(message.str().c_str());
    } catch (const std::exception& exc) {
        return env->NewStringUTF(("Level import failed safely: " + std::string(exc.what())).c_str());
    } catch (...) {
        return env->NewStringUTF("Level import failed safely: unknown error.");
    }
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeGameSetSkeletonOverlay(JNIEnv*, jobject, jboolean enabled) {
    std::lock_guard<std::mutex> lock(g_gameMutex);
    g_showSkeletonOverlay = enabled == JNI_TRUE;
}

JNIEXPORT jboolean JNICALL
Java_com_tmnt2007_port_MainActivity_nativeGameSetBindSkinning(JNIEnv*, jobject, jboolean enabled) {
    std::lock_guard<std::mutex> lock(g_gameMutex);
    g_showBindSkinning = enabled == JNI_TRUE && g_bindSkinningReady;
    if (g_showBindSkinning) g_showCandidateAnimation = false;
    return g_showBindSkinning ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jint JNICALL
Java_com_tmnt2007_port_MainActivity_nativeGameGetCandidateAnimationClipCount(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lock(g_gameMutex);
    return static_cast<jint>(std::min<size_t>(g_originalMesh.animations.size(), 512));
}

JNIEXPORT jboolean JNICALL
Java_com_tmnt2007_port_MainActivity_nativeGameSetCandidateAnimation(JNIEnv*, jobject, jboolean enabled) {
    std::lock_guard<std::mutex> lock(g_gameMutex);
    const bool available = !g_originalMesh.skeleton.empty() && !g_originalMesh.animations.empty();
    g_showCandidateAnimation = enabled == JNI_TRUE && available;
    if (g_showCandidateAnimation) {
        g_showBindSkinning = false;
        g_candidateAnimationClip = std::min(g_candidateAnimationClip,
                                            g_originalMesh.animations.size() - 1);
        g_candidateAnimationSeconds = 0.0f;
    }
    return g_showCandidateAnimation ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jint JNICALL
Java_com_tmnt2007_port_MainActivity_nativeGameCycleCandidateAnimationClip(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lock(g_gameMutex);
    if (g_originalMesh.animations.empty()) return -1;
    g_candidateAnimationClip = (g_candidateAnimationClip + 1) % g_originalMesh.animations.size();
    g_candidateAnimationSeconds = 0.0f;
    g_candidateAnimationReady = false;
    if (g_showCandidateAnimation) g_candidateAnimatedMesh = {};
    return static_cast<jint>(g_candidateAnimationClip);
}

JNIEXPORT jfloat JNICALL
Java_com_tmnt2007_port_MainActivity_nativeGameGetBindSkinningMaxDelta(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lock(g_gameMutex);
    return g_bindSkinningMaxPositionDelta;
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
    ++g_framesThisSurface;
    const tmnt::input::InputState state = g_input.tick();
    g_gameInputEdges.observe(state);
    const auto now = std::chrono::steady_clock::now();
    float elapsedSeconds = g_gameClock.stepSeconds();
    if (g_gameClockStarted)
        elapsedSeconds = std::chrono::duration<float>(now - g_lastGameFrameTime).count();
    g_lastGameFrameTime = now;
    g_gameClockStarted = true;
    const tmnt::game::FixedStepAdvance timing = g_gameClock.advance(elapsedSeconds);
    if (timing.steps > 0) {
        const tmnt::input::InputState firstTickInput = g_gameInputEdges.consumeForTick(state);
        g_nativeGameplay.tick(g_gameClock.stepSeconds(), firstTickInput);
        for (uint32_t step = 1; step < timing.steps; ++step)
            g_nativeGameplay.tick(g_gameClock.stepSeconds(), state);
    }
    const tmnt::game::Vec3 player = g_nativeGameplay.playerPos();
    if (g_showCandidateAnimation && timing.steps > 0 &&
        g_candidateAnimationClip < g_originalMesh.animations.size()) {
        const auto& clip = g_originalMesh.animations[g_candidateAnimationClip];
        g_candidateAnimationSeconds += timing.simulationSeconds;
        constexpr float kCandidateAnimationFps = 30.0f; // source timing is still a hypothesis
        const uint64_t frameCount = uint64_t(clip.durationFrames) + 1;
        const uint32_t sampleFrame = static_cast<uint32_t>(
            static_cast<uint64_t>(std::fmod(g_candidateAnimationSeconds * kCandidateAnimationFps,
                                            static_cast<float>(frameCount))));
        std::vector<tmnt::resources::Ps2CpuSkinner::Matrix4> localPose, skinMatrices;
        tmnt::resources::Ps2CandidatePoseReport poseReport;
        tmnt::resources::Ps2AnimationPoseEvaluator evaluator;
        tmnt::resources::Ps2CpuSkinner skinner;
        std::string animationError;
        if (evaluator.evaluateLocalPose(g_originalMesh.skeleton, clip, sampleFrame,
                                        localPose, poseReport, animationError) &&
            skinner.buildSkinMatrices(g_originalMesh.skeleton, localPose, skinMatrices, animationError) &&
            skinner.apply(g_originalMesh, skinMatrices, g_candidateAnimatedMesh, animationError)) {
            g_candidateAnimationReady = true;
            std::string skeletonError;
            if (!tmnt::resources::buildPoseSkeletonSegments(g_originalMesh.skeleton, localPose,
                                                             g_candidateSkeletonSegments,
                                                             skeletonError)) {
                g_candidateSkeletonSegments.clear();
                LOGW("Animated skeleton overlay unavailable: %s", skeletonError.c_str());
            }
        } else {
            LOGW("Candidate EVE playback stopped safely at frame %u: %s",
                 sampleFrame, animationError.c_str());
            g_candidateAnimationReady = false;
            g_showCandidateAnimation = false;
            g_candidateAnimatedMesh = {};
            g_candidateSkeletonSegments.clear();
        }
    }
#ifdef __ANDROID__
    if (!g_gameProgram) createGameProgram();
    glClearColor(0.025f, 0.03f, 0.04f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (!g_levelSceneLoaded && g_sceneGpuGeneration != 0) clearSceneGpuBuffers();
    g_lastFrameInstancesDrawn = 0;
    g_lastFrameOriginalMeshDrawn = false;
    if (g_originalMeshLoaded && g_gameProgram && !g_originalMesh.vertices.empty()) {
        g_lastFrameOriginalMeshDrawn = true;
        const tmnt::game::Vec3 cameraEye = g_nativeGameplay.cameraEye();
        const tmnt::game::Vec3 cameraTarget = g_nativeGameplay.cameraTarget();
        const float target[3] = {cameraTarget.x, cameraTarget.y, cameraTarget.z};
        const float eye[3] = {cameraEye.x, cameraEye.y, cameraEye.z};
        float view[16], projection[16], viewProjection[16], mvp[16];
        lookAt4(eye, target, view);
        float farPlane = 1000.0f;
        if (g_pcWalkMode && g_pcWalkHasBounds) {
            // The PC level's own bounds, already mapped into native axes by the collision build, so the
            // clip distance cannot disagree with what the player can walk on.
            const std::array<float, 3> walkEye{eye[0], eye[1], eye[2]};
            farPlane = tmnt::renderer::sceneFarPlane(g_pcWalkBoundsMin, g_pcWalkBoundsMax, walkEye);
        } else if (g_levelSceneLoaded && g_levelScene.hasWorldBounds) {
            // PS2 source bounds are Z-up; reorder/reflect them into the native
            // Y-up world before measuring the camera-to-level clip distance.
            const std::array<float, 3> boundsMin{
                g_levelScene.worldBoundsMin[0], g_levelScene.worldBoundsMin[2],
                -g_levelScene.worldBoundsMax[1]};
            const std::array<float, 3> boundsMax{
                g_levelScene.worldBoundsMax[0], g_levelScene.worldBoundsMax[2],
                -g_levelScene.worldBoundsMin[1]};
            const std::array<float, 3> cameraEye{eye[0], eye[1], eye[2]};
            farPlane = tmnt::renderer::sceneFarPlane(boundsMin, boundsMax, cameraEye);
        }
        perspective4(0.82f, static_cast<float>(g_gameWidth)/static_cast<float>(g_gameHeight),
                    0.05f, farPlane, projection);
        multiply4(projection, view, viewProjection);
        glUseProgram(g_gameProgram);
        const GLsizei stride = 6 * static_cast<GLsizei>(sizeof(float));
        const auto bindVertexColors = [](const tmnt::resources::ObjMesh& mesh) {
            if (g_gameVertexColor < 0) return;
            const size_t vertexCount = mesh.vertices.size() / 6;
            if (mesh.hasVertexColors && mesh.colors.size() == vertexCount) {
                glEnableVertexAttribArray(static_cast<GLuint>(g_gameVertexColor));
                glVertexAttribPointer(static_cast<GLuint>(g_gameVertexColor), 4, GL_FLOAT, GL_FALSE,
                                      4 * static_cast<GLsizei>(sizeof(float)), mesh.colors.data());
            } else {
                glDisableVertexAttribArray(static_cast<GLuint>(g_gameVertexColor));
                glVertexAttrib4f(static_cast<GLuint>(g_gameVertexColor), 1.0f, 1.0f, 1.0f, 1.0f);
            }
        };
        const auto drawGroupsWithCandidateTextures = [&](const tmnt::resources::ObjMesh& mesh,
                                                         GLsizei vertexCount,
                                                         bool enableIndexedTextures,
                                                         float neutralR, float neutralG, float neutralB) {
            const size_t expectedVertices = mesh.vertices.size() / 6;
            const bool validUvStream = mesh.textureCoordinates.size() == expectedVertices &&
                                       g_gameTexCoord >= 0 && !mesh.geometryGroups.empty();
            if (!validUvStream) {
                glUniform1i(g_gameUseIndexedTexture, 0);
                glUniform4f(g_gameColor, neutralR, neutralG, neutralB, 1.0f);
                glDrawArrays(GL_TRIANGLES, 0, vertexCount);
                return;
            }
            if (enableIndexedTextures) ensureIndexedTextureGpu();
            glEnableVertexAttribArray(static_cast<GLuint>(g_gameTexCoord));
            glVertexAttribPointer(static_cast<GLuint>(g_gameTexCoord), 2, GL_FLOAT, GL_FALSE,
                                  2 * static_cast<GLsizei>(sizeof(float)),
                                  mesh.textureCoordinates.data());
            glUniform1i(g_gameIndexSampler, 0);
            glUniform1i(g_gamePaletteSampler, 1);
            const uint64_t totalTriangles = expectedVertices / 3;
            for (const auto& group : mesh.geometryGroups) {
                if (group.firstTriangle > totalTriangles ||
                    group.triangleCount > totalTriangles - group.firstTriangle ||
                    group.firstTriangle > static_cast<uint64_t>(std::numeric_limits<GLint>::max()) / 3 ||
                    group.triangleCount > static_cast<uint64_t>(std::numeric_limits<GLsizei>::max()) / 3)
                    continue;
                const GLint firstVertex = static_cast<GLint>(group.firstTriangle * 3);
                const GLsizei groupVertexCount = static_cast<GLsizei>(group.triangleCount * 3);
                const size_t firstUv = static_cast<size_t>(group.firstTriangle * 3);
                const size_t uvCount = static_cast<size_t>(group.triangleCount * 3);
                const bool groupHasFiniteUvs = std::all_of(
                    mesh.textureCoordinates.begin() + static_cast<std::ptrdiff_t>(firstUv),
                    mesh.textureCoordinates.begin() + static_cast<std::ptrdiff_t>(firstUv + uvCount),
                    [](const std::array<float, 2>& uv) {
                        return std::isfinite(uv[0]) && std::isfinite(uv[1]);
                    });
                const bool hasGpuTexture = groupHasFiniteUvs && enableIndexedTextures &&
                    group.hasRetainedIndexedTexture &&
                    group.indexedTextureCandidateIndex < g_indexedTextureGpu.size() &&
                    g_indexedTextureGpu[group.indexedTextureCandidateIndex].indexTexture != 0 &&
                    g_indexedTextureGpu[group.indexedTextureCandidateIndex].paletteTexture != 0;
                glUniform1i(g_gameUseIndexedTexture, hasGpuTexture ? 1 : 0);
                if (hasGpuTexture) {
                    const IndexedTextureGpu& texture =
                        g_indexedTextureGpu[group.indexedTextureCandidateIndex];
                    glActiveTexture(GL_TEXTURE0);
                    glBindTexture(GL_TEXTURE_2D, texture.indexTexture);
                    glActiveTexture(GL_TEXTURE1);
                    glBindTexture(GL_TEXTURE_2D, texture.paletteTexture);
                    glActiveTexture(GL_TEXTURE0);
                    glUniform1i(g_gamePaletteMode, g_paletteChannelMode);
                    glUniform4f(g_gameColor, 1.0f, 1.0f, 1.0f, 1.0f);
                } else {
                    glUniform4f(g_gameColor, neutralR, neutralG, neutralB, 1.0f);
                }
                glDrawArrays(GL_TRIANGLES, firstVertex, groupVertexCount);
            }
            glUniform1i(g_gameUseIndexedTexture, 0);
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, 0);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, 0);
            glDisableVertexAttribArray(static_cast<GLuint>(g_gameTexCoord));
        };
        const float ps2ToNative[16] = {
            1,0,0,0, 0,0,-1,0, 0,1,0,0, 0,0,0,1
        };
        if (g_levelSceneLoaded) {
            ensureSceneGpuBuffers();
            // Render original level GEO instances using each version-13 GAO transform.
            for (const auto& instance : g_levelScene.instances) {
                if (instance.meshIndex >= g_levelScene.meshes.size()) continue;
                const auto& mesh = g_levelScene.meshes[instance.meshIndex];
                if (mesh.mesh.vertices.empty() || mesh.mesh.vertices.size() % 6 != 0 ||
                    mesh.mesh.vertices.size() / 6 >
                        static_cast<size_t>(std::numeric_limits<GLsizei>::max())) continue;
                float model[16], objectMvp[16];
                multiply4(ps2ToNative, instance.transform.data(), model);
                multiply4(viewProjection, model, objectMvp);
                const std::array<float, 3> meshMin{
                    mesh.mesh.boundsMin[0], mesh.mesh.boundsMin[1], mesh.mesh.boundsMin[2]};
                const std::array<float, 3> meshMax{
                    mesh.mesh.boundsMax[0], mesh.mesh.boundsMax[1], mesh.mesh.boundsMax[2]};
                if (tmnt::renderer::aabbOutsideClip(meshMin, meshMax, objectMvp)) continue;
                ++g_lastFrameInstancesDrawn;
                glUniformMatrix4fv(g_gameMvp, 1, GL_FALSE, objectMvp);
                uploadNormalMatrix(model);
                glFrontFace(tmnt::renderer::reversesWinding(model) ? GL_CW : GL_CCW);
                // The source material system is not decoded yet; show original
                // geometry neutrally rather than invent per-object materials.
                glUniform4f(g_gameColor, mesh.mesh.hasVertexColors ? 1.0f : 0.46f,
                            mesh.mesh.hasVertexColors ? 1.0f : 0.49f,
                            mesh.mesh.hasVertexColors ? 1.0f : 0.46f, 1.0f);
                glEnableVertexAttribArray(static_cast<GLuint>(g_gamePosition));
                glEnableVertexAttribArray(static_cast<GLuint>(g_gameNormal));
                const SceneGpuMesh& gpu = g_sceneGpuMeshes[instance.meshIndex];
                if (gpu.vertexBuffer) {
                    glBindBuffer(GL_ARRAY_BUFFER, gpu.vertexBuffer);
                    glVertexAttribPointer(static_cast<GLuint>(g_gamePosition), 3, GL_FLOAT, GL_FALSE,
                                          stride, reinterpret_cast<const void*>(0));
                    glVertexAttribPointer(static_cast<GLuint>(g_gameNormal), 3, GL_FLOAT, GL_FALSE,
                                          stride, reinterpret_cast<const void*>(3 * sizeof(float)));
                } else {
                    glBindBuffer(GL_ARRAY_BUFFER, 0);
                    glVertexAttribPointer(static_cast<GLuint>(g_gamePosition), 3, GL_FLOAT, GL_FALSE, stride,
                                          mesh.mesh.vertices.data());
                    glVertexAttribPointer(static_cast<GLuint>(g_gameNormal), 3, GL_FLOAT, GL_FALSE, stride,
                                          mesh.mesh.vertices.data() + 3);
                }
                if (gpu.colorBuffer && g_gameVertexColor >= 0) {
                    glBindBuffer(GL_ARRAY_BUFFER, gpu.colorBuffer);
                    glEnableVertexAttribArray(static_cast<GLuint>(g_gameVertexColor));
                    glVertexAttribPointer(static_cast<GLuint>(g_gameVertexColor), 4, GL_FLOAT, GL_FALSE,
                                          4 * static_cast<GLsizei>(sizeof(float)), reinterpret_cast<const void*>(0));
                } else {
                    glBindBuffer(GL_ARRAY_BUFFER, 0);
                    bindVertexColors(mesh.mesh);
                }
                glDrawArrays(GL_TRIANGLES, 0, gpu.vertexCount > 0 ? gpu.vertexCount :
                    static_cast<GLsizei>(mesh.mesh.vertices.size() / 6));
            }
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            // Original Turtle GEO, in source units, follows the native player state.
            const tmnt::resources::ObjMesh& playerMesh =
                g_showCandidateAnimation && g_candidateAnimationReady
                    ? g_candidateAnimatedMesh : g_originalMesh;
            const float bottom = g_originalMesh.boundsMin[2];
            const float facingCos = std::cos(g_nativeGameplay.facingYaw());
            const float facingSin = std::sin(g_nativeGameplay.facingYaw());
            // Rotate around native Y, then map source PS2 Z-up axes into Y-up.
            float playerModel[16] = {
                facingCos,0,-facingSin,0,
                facingSin,0,facingCos,0,
                0,-1,0,0,
                player.x, player.y - bottom, player.z, 1
            };
            multiply4(viewProjection, playerModel, mvp);
            glUniformMatrix4fv(g_gameMvp, 1, GL_FALSE, mvp);
            uploadNormalMatrix(playerModel);
            glFrontFace(tmnt::renderer::reversesWinding(playerModel) ? GL_CW : GL_CCW);
            glUniform4f(g_gameColor, playerMesh.hasVertexColors ? 1.0f : 0.26f,
                        playerMesh.hasVertexColors ? 1.0f : 0.55f,
                        playerMesh.hasVertexColors ? 1.0f : 0.34f, 1.0f);
            glEnableVertexAttribArray(static_cast<GLuint>(g_gamePosition));
            glEnableVertexAttribArray(static_cast<GLuint>(g_gameNormal));
            glVertexAttribPointer(static_cast<GLuint>(g_gamePosition), 3, GL_FLOAT, GL_FALSE, stride,
                                  playerMesh.vertices.data());
            glVertexAttribPointer(static_cast<GLuint>(g_gameNormal), 3, GL_FLOAT, GL_FALSE, stride,
                                  playerMesh.vertices.data() + 3);
            bindVertexColors(playerMesh);
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(playerMesh.vertices.size() / 6));
        } else if (g_pcWalkMode) {
            // A decoded PC level walked on rather than inspected: the mesh is drawn through the very
            // matrix the floor triangles were built with, so "the part of the picture you can stand on"
            // is a single decision made once at load time.
            const auto& levelMesh = g_originalMesh;
            if (!levelMesh.vertices.empty() && levelMesh.vertices.size() % 6 == 0) {
                float levelModel[16], levelMvp[16];
                for (size_t i = 0; i < 16; ++i) levelModel[i] = g_pcWalkModel[i];
                multiply4(viewProjection, levelModel, levelMvp);
                glUniformMatrix4fv(g_gameMvp, 1, GL_FALSE, levelMvp);
                uploadNormalMatrix(levelModel);
                // Culling stays off for this mesh: the PC geometry stream carries one winding per face and
                // the order the authors used has not been verified, so a culled back face is indistinguishable
                // from a missing floor tile. Depth testing still resolves the picture.
                glDisable(GL_CULL_FACE);
                glEnableVertexAttribArray(static_cast<GLuint>(g_gamePosition));
                glEnableVertexAttribArray(static_cast<GLuint>(g_gameNormal));
                glVertexAttribPointer(static_cast<GLuint>(g_gamePosition), 3, GL_FLOAT, GL_FALSE, stride,
                                      levelMesh.vertices.data());
                glVertexAttribPointer(static_cast<GLuint>(g_gameNormal), 3, GL_FLOAT, GL_FALSE, stride,
                                      levelMesh.vertices.data() + 3);
                bindVertexColors(levelMesh);
                drawGroupsWithCandidateTextures(levelMesh,
                    static_cast<GLsizei>(levelMesh.vertices.size() / 6),
                    &levelMesh == &g_originalMesh,
                    levelMesh.hasVertexColors ? 1.0f : 0.46f,
                    levelMesh.hasVertexColors ? 1.0f : 0.49f,
                    levelMesh.hasVertexColors ? 1.0f : 0.46f);
                glEnable(GL_CULL_FACE);
            }
            // The body is a box, and it is labelled as one on screen: there is no decoded PC turtle rig to
            // put in its place, and pretending otherwise would make every movement observation suspect.
            if (!g_playerProxy.vertices.empty()) {
                const float facingCos = std::cos(g_nativeGameplay.facingYaw());
                const float facingSin = std::sin(g_nativeGameplay.facingYaw());
                const float proxyModel[16] = {
                    facingCos, 0.0f, -facingSin, 0.0f,
                    0.0f, 1.0f, 0.0f, 0.0f,
                    facingSin, 0.0f, facingCos, 0.0f,
                    player.x, player.y, player.z, 1.0f
                };
                float proxyMvp[16];
                multiply4(viewProjection, proxyModel, proxyMvp);
                glUniformMatrix4fv(g_gameMvp, 1, GL_FALSE, proxyMvp);
                uploadNormalMatrix(proxyModel);
                glFrontFace(GL_CCW);
                glUniform4f(g_gameColor, 0.30f, 0.95f, 0.45f, 1.0f);
                glEnableVertexAttribArray(static_cast<GLuint>(g_gamePosition));
                glEnableVertexAttribArray(static_cast<GLuint>(g_gameNormal));
                glVertexAttribPointer(static_cast<GLuint>(g_gamePosition), 3, GL_FLOAT, GL_FALSE, stride,
                                      g_playerProxy.vertices.data());
                glVertexAttribPointer(static_cast<GLuint>(g_gameNormal), 3, GL_FLOAT, GL_FALSE, stride,
                                      g_playerProxy.vertices.data() + 3);
                if (g_gameVertexColor >= 0) {
                    glDisableVertexAttribArray(static_cast<GLuint>(g_gameVertexColor));
                    glVertexAttrib4f(static_cast<GLuint>(g_gameVertexColor), 1.0f, 1.0f, 1.0f, 1.0f);
                }
                glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(g_playerProxy.vertices.size() / 6));
            }
        } else {
            const tmnt::resources::ObjMesh& renderMesh =
                g_showCandidateAnimation && g_candidateAnimationReady ? g_candidateAnimatedMesh :
                (g_showBindSkinning && g_bindSkinningReady ? g_bindSkinnedMesh : g_originalMesh);
            const float centerX = (g_originalMesh.boundsMin[0] + g_originalMesh.boundsMax[0]) * 0.5f;
            const float centerY = (g_originalMesh.boundsMin[1] + g_originalMesh.boundsMax[1]) * 0.5f;
            const float rangeX = g_originalMesh.boundsMax[0] - g_originalMesh.boundsMin[0];
            const float rangeY = g_originalMesh.boundsMax[1] - g_originalMesh.boundsMin[1];
            const float rangeZ = g_originalMesh.boundsMax[2] - g_originalMesh.boundsMin[2];
            const float modelScale = 1.8f / std::max({rangeX, rangeY, rangeZ, 0.001f});
            float model[16] = {
                modelScale,0,0,0, 0,0,-modelScale,0, 0,modelScale,0,0,
                -centerX*modelScale, -g_originalMesh.boundsMin[2]*modelScale,
                centerY*modelScale, 1
            };
            multiply4(viewProjection, model, mvp);
            glUniformMatrix4fv(g_gameMvp, 1, GL_FALSE, mvp);
            uploadNormalMatrix(model);
            glFrontFace(tmnt::renderer::reversesWinding(model) ? GL_CW : GL_CCW);
            glUniform4f(g_gameColor, renderMesh.hasVertexColors ? 1.0f : 0.36f,
                        renderMesh.hasVertexColors ? 1.0f : 0.52f,
                        renderMesh.hasVertexColors ? 1.0f : 0.34f, 1.0f);
            glEnableVertexAttribArray(static_cast<GLuint>(g_gamePosition));
            glEnableVertexAttribArray(static_cast<GLuint>(g_gameNormal));
            glVertexAttribPointer(static_cast<GLuint>(g_gamePosition), 3, GL_FLOAT, GL_FALSE, stride, renderMesh.vertices.data());
            glVertexAttribPointer(static_cast<GLuint>(g_gameNormal), 3, GL_FLOAT, GL_FALSE, stride, renderMesh.vertices.data() + 3);
            bindVertexColors(renderMesh);
            drawGroupsWithCandidateTextures(renderMesh,
                static_cast<GLsizei>(renderMesh.vertices.size() / 6),
                &renderMesh == &g_originalMesh,
                renderMesh.hasVertexColors ? 1.0f : 0.36f,
                renderMesh.hasVertexColors ? 1.0f : 0.52f,
                renderMesh.hasVertexColors ? 1.0f : 0.34f);
        }
        const auto& skeletonSegments = g_showCandidateAnimation && g_candidateAnimationReady &&
                                       !g_candidateSkeletonSegments.empty()
            ? g_candidateSkeletonSegments : g_bindSkeletonSegments;
        if (g_showSkeletonOverlay && !skeletonSegments.empty()) {
            std::vector<float> lineVertices;
            lineVertices.reserve(skeletonSegments.size() * 12);
            for (const auto& segment : skeletonSegments) {
                for (size_t endpoint = 0; endpoint < 2; ++endpoint) {
                    const size_t offset = endpoint * 3;
                    lineVertices.insert(lineVertices.end(), segment.begin() + offset,
                                        segment.begin() + offset + 3);
                    lineVertices.insert(lineVertices.end(), {0.0f, 0.0f, 1.0f});
                }
            }
            glUniform4f(g_gameColor, 0.12f, 0.92f, 1.0f, 1.0f);
            if (g_gameVertexColor >= 0) {
                glDisableVertexAttribArray(static_cast<GLuint>(g_gameVertexColor));
                glVertexAttrib4f(static_cast<GLuint>(g_gameVertexColor), 1.0f, 1.0f, 1.0f, 1.0f);
            }
            glDisable(GL_DEPTH_TEST);
            glVertexAttribPointer(static_cast<GLuint>(g_gamePosition), 3, GL_FLOAT, GL_FALSE,
                                  stride, lineVertices.data());
            glVertexAttribPointer(static_cast<GLuint>(g_gameNormal), 3, GL_FLOAT, GL_FALSE,
                                  stride, lineVertices.data() + 3);
            glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(lineVertices.size() / 6));
            glEnable(GL_DEPTH_TEST);
        }
        glDisableVertexAttribArray(static_cast<GLuint>(g_gamePosition));
        glDisableVertexAttribArray(static_cast<GLuint>(g_gameNormal));
        if (g_gameVertexColor >= 0) glDisableVertexAttribArray(static_cast<GLuint>(g_gameVertexColor));
    }
#endif
}

JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeGameSessionReport(JNIEnv* env, jobject) {
    std::lock_guard<std::mutex> lock(g_gameMutex);
    std::ostringstream out;
    out << "frames=" << g_framesThisSurface
        << " originalMeshVertices=" << (g_originalMeshLoaded ? g_originalMesh.vertices.size() / 6 : 0)
        << " levelLoaded=" << (g_levelSceneLoaded ? 1 : 0)
        << " levelInstancesLastFrame=" << g_lastFrameInstancesDrawn
        << " originalMeshDrawnLastFrame=" << (g_lastFrameOriginalMeshDrawn ? 1 : 0)
        << " walkMode=" << (g_pcWalkMode ? 1 : 0)
        << " walkBounds=" << (g_pcWalkHasBounds ? 1 : 0);
    return env->NewStringUTF(out.str().c_str());
}

// Called when a viewer closes. Every viewer is opened only after a level load, so clearing the session here
// means the next load starts from the same state a fresh process has, instead of inheriting walk bounds,
// ground triangles, camera and player from the previous session.
JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeGameResetSession(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lock(g_gameMutex);
    g_originalMeshLoaded = false;
    g_originalMesh = {};
    g_levelSceneLoaded = false;
    g_levelScene = {};
    ++g_sceneContentGeneration;
    g_pcWalkMode = false;
    g_pcWalkHasBounds = false;
    g_playerProxy = {};
    g_nativeGameplay.setGroundTriangles({});
    g_nativeGameplay.resetPlayer();
    g_showCandidateAnimation = false;
    g_candidateAnimationReady = false;
    g_candidateAnimatedMesh = {};
    g_candidateSkeletonSegments.clear();
    g_showSkeletonOverlay = false;
    g_showBindSkinning = false;
    g_bindSkinningReady = false;
    g_bindSkinnedMesh = {};
    g_bindSkeletonSegments.clear();
    g_gameClockStarted = false;
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeGameSurfaceDestroyed(JNIEnv*, jobject) {
#ifdef __ANDROID__
    std::lock_guard<std::mutex> lock(g_gameMutex);
    clearSceneGpuBuffers();
    clearIndexedTextureGpu();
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
    LOGI("nativeInit: native asset inspection tools and original-OBJ runtime loader ready");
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
    LOGI("Static original GEO mesh rendering is available via user-supplied OBJ; animation/runtime decoding remains future work");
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
Java_com_tmnt2007_port_MainActivity_nativeScanAllPs2ResourcesFd(JNIEnv* env, jobject /*thiz*/,
                                                                jint sourceFd, jlong imageBytes) {
    if (sourceFd < 0 || imageBytes <= 0)
        return env->NewStringUTF("Толық сканерлеу басталмады: ISO дескрипторы немесе өлшемі жарамсыз.");
    try {
        tmnt::resources::Ps2IsoBulkScanner scanner;
        tmnt::resources::Ps2IsoBulkScanSummary summary;
        std::string report, error;
        if (!scanner.scanFd(static_cast<int>(sourceFd), static_cast<uint64_t>(imageBytes),
                            report, summary, error))
            return env->NewStringUTF(("Толық PS2 ISO сканері тоқтады: " + error).c_str());
        LOGI("PS2 full ISO scan: resources=%u decoded=%u fileEntries=%llu GEO=%u/%u reportBytes=%zu omitted=%llu",
             summary.indexedResources, summary.resourcesDecoded,
             static_cast<unsigned long long>(summary.fileEntryCount),
             summary.geoDecoded, summary.geoCandidates, report.size(),
             static_cast<unsigned long long>(summary.omittedReportLines));
        return env->NewStringUTF(report.c_str());
    } catch (const std::bad_alloc&) {
        return env->NewStringUTF("Толық PS2 ISO сканері жад шегіне жетті. ISO өзгертілмеді; басқа қолданбаларды жауып, қайта көріңіз.");
    } catch (const std::exception& exc) {
        return env->NewStringUTF(("Толық PS2 ISO сканеріндегі қате: " + std::string(exc.what())).c_str());
    } catch (...) {
        return env->NewStringUTF("Толық PS2 ISO сканерінде белгісіз қате болды; ISO өзгертілмеді.");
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
    g_gameInputEdges.reset();
}

JNIEXPORT void JNICALL
Java_com_tmnt2007_port_MainActivity_nativeInputResetTouches(JNIEnv* /*env*/, jobject /*thiz*/) {
    std::lock_guard<std::mutex> lock(g_gameMutex);
    g_input.resetTouches();
    g_gameInputEdges.reset();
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
    g_input.tick();          // advances the edge state; the debug string below is the whole answer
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

// Enumerate validated index entries for the in-app read-only PC asset browser.
JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeListPcBig42Resources(JNIEnv* env, jobject /*thiz*/,
                                                               jint fd, jlong size) {
    tmnt::resources::TmntBig42Reader reader;
    std::string error;
    if (!reader.openFd(static_cast<int>(fd), size < 0 ? UINT64_MAX : static_cast<uint64_t>(size), error))
        return env->NewStringUTF(("error:" + error).c_str());
    tmnt::resources::TmntBig42Index index;
    if (!reader.readIndex(index, error) || index.version != 42)
        return env->NewStringUTF(("error:" + (error.empty() ? "not a supported BIG v42 archive" : error)).c_str());
    std::ostringstream listing;
    for (const auto& entry : index.entries) {
        listing << entry.index << '\t' << entry.payloadSize << '\t'
                << (entry.dataRangeValid ? 1 : 0) << '\t' << entry.path << '\n';
    }
    return env->NewStringUTF(listing.str().c_str());
}

namespace {

// Shared front half of both PC .bin entries: BIG v42 index lookup, bounded resource decode, then
// revision-13 static-geometry assembly. Kept in one place because the caps (32 MiB decoded, .bin name
// check, entry bounds) are the safety boundary for both; a copy of that logic is a second place to forget
// to clamp. Error text is returned unprefixed so each entry can name itself.
bool decodePcBig42StaticMesh(jint fd, jlong size, jint entryIndex,
                             tmnt::resources::ObjMesh& candidate,
                             tmnt::resources::TmntPcSceneDiagnostics& sceneStats,
                             size_t& oversizedBlocks,
                             std::string& error) {
    if (entryIndex < 0) { error = "invalid entry index."; return false; }
    tmnt::resources::TmntBig42Reader archive;
    if (!archive.openFd(static_cast<int>(fd), size < 0 ? UINT64_MAX : static_cast<uint64_t>(size), error))
        return false;
    tmnt::resources::TmntBig42Index index;
    if (!archive.readIndex(index, error) || index.version != 42 ||
        static_cast<size_t>(entryIndex) >= index.entries.size()) {
        if (error.empty()) error = "invalid BIG v42 entry";
        return false;
    }
    const auto& entry = index.entries[static_cast<size_t>(entryIndex)];
    std::string extension = entry.name.size() >= 4 ? entry.name.substr(entry.name.size() - 4) : "";
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (extension != ".bin") { error = "resource name is not a .bin file."; return false; }

    std::vector<uint8_t> stored, decoded, opaqueTail;
    if (!archive.readPayload(entry, stored, error)) return false;
    tmnt::resources::TmntPcDecodeStats decodeStats;
    tmnt::resources::TmntPcResourceDecoder decoder;
    // One budget for one load, stated once: the stored side is TmntBig42Reader::kMaxResourceBytes and this
    // is the expanded side, so a caller cannot end up with a reader that accepts a resource the decoder
    // then refuses (which is what the 32 MiB figure against a 64 MiB store did: half the levels were
    // rejected in the middle of a load rather than at the door).
    constexpr size_t kMaxPcPreviewDecodedBytes = 64u * 1024u * 1024u;
    if (!decoder.decode(stored.data(), stored.size(), decoded, opaqueTail, decodeStats, error,
                        kMaxPcPreviewDecodedBytes)) {
        error = "bounded resource decode: " + error;
        return false;
    }
    oversizedBlocks = decodeStats.oversizedBlockCount;
    tmnt::resources::TmntPcSceneReader sceneReader;
    return sceneReader.decodeStaticGeometry(decoded.data(), decoded.size(), candidate, sceneStats, error);
}

} // namespace

// Decode a selected PC .bin and assemble bounded revision-13 static geometry.
// Local type-4/group/texture chains are surfaced as candidates only; rendering,
// channel-order semantics, and world/gameplay data remain outside this loader.
//
// The opening words of the success message are the sentinel MainActivity.kt matches on (LOADED_PC_SCENE).
// Reword the sentence after the entry number freely, but keep that opening or change both ends: nothing
// here fails loudly when they drift, the UI just reports a successful load as a failure.
JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeLoadPcBig42Scene(JNIEnv* env, jobject /*thiz*/,
                                                            jint fd, jlong size, jint entryIndex) {
    try {
        tmnt::resources::ObjMesh candidate;
        tmnt::resources::TmntPcSceneDiagnostics sceneStats;
        std::string error;
        size_t oversizedBlocks = 0;
        if (!decodePcBig42StaticMesh(fd, size, entryIndex, candidate, sceneStats,
                                    oversizedBlocks, error))
            return env->NewStringUTF(("PC scene preview failed: " + error).c_str());

        std::lock_guard<std::mutex> lock(g_gameMutex);
        clearBindDiagnostics();
        g_originalMesh = std::move(candidate);
        g_originalMeshLoaded = true;
        g_levelSceneLoaded = false;
        g_levelScene = {};
        ++g_sceneContentGeneration;
        // This entry is a geometry preview, not a walk. It deliberately leaves the player with no
        // triangle floor: nothing here claims the level's collision is understood.
        // nativeLoadPcBig42SceneWalkable is the entry that extracts floor triangles and applies them.
        g_pcWalkMode = false;
        g_pcWalkHasBounds = false;
        g_playerProxy = {};
        g_nativeGameplay.setGroundTriangles({});
        g_nativeGameplay.resetPlayer();
        std::ostringstream message;
        message << "Loaded PC static-geometry preview from BIG v42 #" << entryIndex
                << ": " << sceneStats.linkedObjects << " linked objects, " << sceneStats.renderedObjects
                << " rendered, " << sceneStats.triangles << " triangles (" << sceneStats.fileEntries
                << " FileEntries); " << sceneStats.rejectedGeometry << " linked geometry records outside the supported subset; "
                << sceneStats.materialReferencesUnresolvedLocally
                << " material references were not present uniquely in this resource; "
                << sceneStats.groupMaterialKeysCandidateResolved << " geometry groups have candidate material keys; "
                << sceneStats.groupIndexedTextureCandidates
                << " groups reach a bounded local indexed-texture candidate; "
                << sceneStats.indexedTexturesRetained << " unique raw texture candidates retained ("
                << sceneStats.retainedTextureIndexBytes << " index bytes)."
                << " Diagnostic texture rendering is enabled; alpha's byte position is measured from the archive"
                      " (last byte of the palette entries); R/B order is a user toggle (tap the mode button)."
                << " Animation, visibility, world logic and gameplay are not loaded.";
        if (oversizedBlocks) {
            message << " " << oversizedBlocks << " stored block(s) were larger than the 128 KiB envelope "
                    << "the corpus validated, so this resource's framing is only partly observed." << " ";
        }
        return env->NewStringUTF(message.str().c_str());
    } catch (const std::exception& exc) {
        return env->NewStringUTF(("PC scene preview failed safely: " + std::string(exc.what())).c_str());
    } catch (...) {
        return env->NewStringUTF("PC scene preview failed safely: unknown error.");
    }
}

// The same decoded level, plus the one piece of world logic that turns it into somewhere you can move:
// walkable floor triangles for CollisionWorld, an up axis picked from the geometry, a spawn placed on
// floor, and a placeholder body. No character model, no walls, no level scripts.
//
// LOADED_PC_WALKABLE in MainActivity.kt matches the opening of the success message below.
JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeLoadPcBig42SceneWalkable(JNIEnv* env, jobject /*thiz*/,
                                                                    jint fd, jlong size, jint entryIndex) {
    try {
        tmnt::resources::ObjMesh candidate;
        tmnt::resources::TmntPcSceneDiagnostics sceneStats;
        std::string error;
        size_t oversizedBlocks = 0;
        if (!decodePcBig42StaticMesh(fd, size, entryIndex, candidate, sceneStats,
                                    oversizedBlocks, error))
            return env->NewStringUTF(("PC walkable level failed: " + error).c_str());

        // The PC stream's up axis is not recorded in anything decoded so far, so the geometry is asked
        // instead of assumed, and a weak answer is reported as weak rather than hidden.
        const tmnt::game::PcUpAxisAssessment axisChoice = tmnt::game::assessPcUpAxis(candidate);
        const tmnt::game::PcUpAxis axis = axisChoice.usable ? axisChoice.chosen
                                                            : tmnt::game::PcUpAxis::NativeYUp;
        const tmnt::game::PcGroundBuildResult ground =
            tmnt::game::buildPcSceneGround(candidate, axis);

        std::lock_guard<std::mutex> lock(g_gameMutex);
        clearBindDiagnostics();
        g_originalMesh = std::move(candidate);
        g_originalMeshLoaded = true;
        g_levelSceneLoaded = false;
        g_levelScene = {};
        ++g_sceneContentGeneration;
        g_nativeGameplay.setGroundTriangles(std::vector<tmnt::game::GroundTriangle>(ground.groundTriangles));
        g_playerProxy = tmnt::game::buildPlayerProxyMesh();
        g_pcWalkMode = true;
        std::copy(std::begin(ground.modelMatrix), std::end(ground.modelMatrix), g_pcWalkModel.begin());
        g_pcWalkHasBounds = ground.hasBounds;
        if (ground.hasBounds) {
            std::copy(std::begin(ground.boundsMin), std::end(ground.boundsMin), g_pcWalkBoundsMin.begin());
            std::copy(std::begin(ground.boundsMax), std::end(ground.boundsMax), g_pcWalkBoundsMax.begin());
        }
        if (ground.hasSpawn)
            g_nativeGameplay.resetPlayer({ground.spawn[0], ground.spawn[1], ground.spawn[2]});
        else
            g_nativeGameplay.resetPlayer();

        auto percent = [](float fraction) { return static_cast<int>(fraction * 100.0f + 0.5f); };
        std::ostringstream message;
        message << "Loaded PC walkable level preview from BIG v42 #" << entryIndex
                << ": " << sceneStats.linkedObjects << " linked objects, " << sceneStats.renderedObjects
                << " rendered, " << sceneStats.triangles << " triangles (" << sceneStats.fileEntries << " FileEntries)."
                << " Up axis read from the level: " << tmnt::game::pcUpAxisName(axis)
                << " (" << percent(axisChoice.upwardAreaFraction[0]) << "% of face area is horizontal for Y-up, "
                << percent(axisChoice.upwardAreaFraction[1]) << "% for Z-up; "
                << (!axisChoice.usable ? "too few faces to tell, Y-up used"
                    : axisChoice.ambiguous ? "the two are close, so this is a guess" : "the choice is clear")
                << ")."
                << " Provisional floor: " << ground.groundTriangles.size() << " of "
                << ground.trianglesConsidered << " faces (" << ground.skippedNonWalkable
                << " too steep or degenerate, " << ground.skippedNonFinite << " non-finite)";
        if (ground.truncated) message << ", triangle budget reached so the rest of the level has no floor";
        if (ground.hasSpawn) {
            message << ". Spawn placed on the most floored cell at (" << ground.spawn[0] << ", "
                    << ground.spawn[1] << ", " << ground.spawn[2] << "), floor height "
                    << ground.spawnFloorHeight << ".";
        } else {
            message << ". No floor cell was found, so the player starts at the origin with no decoded"
                    << " surface under them and will fall.";
        }
        if (oversizedBlocks) {
            message << " " << oversizedBlocks << " stored block(s) were larger than the 128 KiB envelope the"
                    << " corpus validated, so part of this level was decoded outside the observed framing.";
        }
        message << " The body is a placeholder box, not a turtle. Level geometry is drawn two-sided because"
                << " the source winding convention is unverified. Materials, textures, walls, ceilings,"
                << " visibility and scripted gameplay are not loaded, and this is not a game launch.";
        return env->NewStringUTF(message.str().c_str());
    } catch (const std::exception& exc) {
        return env->NewStringUTF(("PC walkable level failed safely: " + std::string(exc.what())).c_str());
    } catch (...) {
        return env->NewStringUTF("PC walkable level failed safely: unknown error.");
    }
}

// Decode a stored BIG v42 entry only when it is explicitly named as Wavefront
// OBJ, then hand the recognized triangle mesh to the same GLES viewer path.
JNIEXPORT jstring JNICALL
Java_com_tmnt2007_port_MainActivity_nativeLoadPcBig42Obj(JNIEnv* env, jobject /*thiz*/,
                                                          jint fd, jlong size, jint entryIndex) {
    if (entryIndex < 0) return env->NewStringUTF("PC OBJ import failed: invalid entry index.");
    try {
        tmnt::resources::TmntBig42Reader archive;
        std::string error;
        if (!archive.openFd(static_cast<int>(fd), size < 0 ? UINT64_MAX : static_cast<uint64_t>(size), error))
            return env->NewStringUTF(("PC OBJ import failed: " + error).c_str());
        tmnt::resources::TmntBig42Index index;
        if (!archive.readIndex(index, error) || index.version != 42 ||
            static_cast<size_t>(entryIndex) >= index.entries.size())
            return env->NewStringUTF(("PC OBJ import failed: " + (error.empty() ? "invalid BIG v42 entry" : error)).c_str());
        const auto& entry = index.entries[static_cast<size_t>(entryIndex)];
        const std::string& name = entry.name;
        std::string extension = name.size() >= 4 ? name.substr(name.size() - 4) : "";
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (extension != ".obj")
            return env->NewStringUTF("PC OBJ import failed: resource name is not a .obj file.");
        std::vector<uint8_t> bytes;
        if (!archive.readPayload(entry, bytes, error))
            return env->NewStringUTF(("PC OBJ import failed: " + error).c_str());
        tmnt::resources::ObjMesh candidate;
        tmnt::resources::WavefrontObjReader objReader;
        if (!objReader.parseBytes(bytes.data(), bytes.size(), candidate, error))
            return env->NewStringUTF(("PC OBJ import failed: " + error).c_str());
        std::lock_guard<std::mutex> lock(g_gameMutex);
        clearBindDiagnostics();
        g_originalMesh = std::move(candidate);
        g_originalMeshLoaded = true;
        g_levelSceneLoaded = false;
        g_levelScene = {};
        ++g_sceneContentGeneration;
        g_nativeGameplay.setGroundTriangles({});
        g_nativeGameplay.resetPlayer();
        std::ostringstream message;
        message << "Loaded original mesh: " << g_originalMesh.sourceVertexCount << " source vertices, "
                << g_originalMesh.triangleCount << " triangles from PC BIG v42 #" << entryIndex
                << ". Wavefront OBJ only; no animation/materials loaded.";
        return env->NewStringUTF(message.str().c_str());
    } catch (const std::exception& exc) {
        return env->NewStringUTF(("PC OBJ import failed safely: " + std::string(exc.what())).c_str());
    } catch (...) {
        return env->NewStringUTF("PC OBJ import failed safely: unknown error.");
    }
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
        tmnt::resources::TmntBig42Reader pcCandidate;
        std::string pcOpenError;
        if (pcCandidate.openFd((int)fd, size < 0 ? UINT64_MAX : (uint64_t)size, pcOpenError)) {
            tmnt::resources::TmntBig42Index pcIndex;
            std::string pcIndexError;
            if (pcCandidate.readIndex(pcIndex, pcIndexError) && pcIndex.version == 42) {
                std::ostringstream pcReport;
                pcReport << "TMNT PC BIG v42 candidate index (read-only; payloads not decoded)"
                         << "\nraw_payload_bridge=JNI per_resource_limit="
                         << tmnt::resources::TmntBig42Reader::kMaxResourceBytes << " bytes"
                         << "\nsize=" << pcIndex.fileSize << " files=" << pcIndex.fileCount
                         << " directories=" << pcIndex.directoryCount
                         << " index_tables=validated file_records=0x" << std::hex << pcIndex.fileRecordsOffset
                         << " dir_records=0x" << pcIndex.directoryRecordsOffset << std::dec
                         << "\nentries_listed=" << pcIndex.entries.size()
                         << " valid_data_ranges=" << pcIndex.validDataRanges
                         << " size_prefix_matches=" << pcIndex.recordedSizeMatches
                         << " complete=" << (pcIndex.entriesComplete ? "yes" : "no") << "\n";
                for (const auto& note : pcIndex.warnings) pcReport << "note: " << note << "\n";
                const size_t displayCount = std::min<size_t>(pcIndex.entries.size(), 80);
                for (size_t i = 0; i < displayCount; ++i) {
                    const auto& entry = pcIndex.entries[i];
                    pcReport << "[" << entry.index << "] key=0x" << std::hex << entry.key
                             << " offset=0x" << entry.dataOffset << std::dec
                             << " recorded=" << entry.recordedSize << " block=" << entry.payloadSize
                             << " path=" << entry.path;
                    if (!entry.dataRangeValid) pcReport << " invalid=" << entry.diagnostic;
                    pcReport << "\n";
                }
                // The index reader exposes stored payload envelopes, not decoded
                // resource bodies. Do not interpret a filename containing "_wow"
                // or a stored-byte prefix as a .wow header; semantic parsing must
                // happen only after the bounded block decoder and FileEntry reader.
                pcReport << "payload_semantics=not_parsed; .wow names are not format proof\n";
                return env->NewStringUTF(pcReport.str().c_str());
            }
            if (pcIndex.version == 42) {
                const std::string rejected = "TMNT PC BIG v42 candidate index rejected safely: " + pcIndexError;
                return env->NewStringUTF(rejected.c_str());
            }
        }
        tmnt::resources::VirtusHeader vh;
        tmnt::resources::VirtusDiagnostics vd;
        if (!virtus.probeHeader(vh, vd))
            return env->NewStringUTF("Unknown archive: supported BIG layout rejected; Virtus probe failed");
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
