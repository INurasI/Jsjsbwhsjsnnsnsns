#include "gles_renderer.h"
#include "renderer.h"

#ifdef __ANDROID__
#include <android/log.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "TMNT2007-GLES", __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, "TMNT2007-GLES", __VA_ARGS__)
#else
#include <cstdio>
#define LOGI(...) do{ printf(__VA_ARGS__); printf("\n"); }while(0)
#define LOGW(...) do{ printf(__VA_ARGS__); printf("\n"); }while(0)
#endif

namespace tmnt::renderer { Renderer* createGLESRendererImpl(){ return new GLESRenderer(); } }

namespace tmnt::renderer {

bool GLESRenderer::init(const Config& cfg){
    cfg_=cfg; inited_=true; frame_=0;
    LOGI("GLESRenderer init %ux%u vsync=%d", cfg.width, cfg.height, cfg.vsync);
#ifdef __ANDROID__
    if(!initEGL()){
        LOGW("EGL init failed — fallback to stub clear");
    }
    // Next: compile shaders (vertex/pixel), create program, VBO for quad,
    // texture DDS decode, depth/stencil, blending — task §6 incremental
#else
    LOGI("Host build — no EGL, stub render");
#endif
    return true;
}

void GLESRenderer::resize(uint32_t w, uint32_t h){
    cfg_.width=w; cfg_.height=h;
    LOGI("GLES resize %ux%u", w,h);
#ifdef __ANDROID__
    // glViewport + framebuffer resize
#endif
}

void GLESRenderer::render(){
    frame_++;
#ifdef __ANDROID__
    drawClear();
    // Future: draw quad/mesh: glUseProgram -> glDrawArrays(GL_TRIANGLES)
    // DarkArshyn 14,994 tris analog → TMNT 1-quad first
    // eglSwapBuffers if surface valid
#endif
    if(frame_%60==0) LOGI("GLES frame %llu", (unsigned long long)frame_);
}

void GLESRenderer::shutdown(){
    LOGI("GLES shutdown frames %llu", (unsigned long long)frame_);
#ifdef __ANDROID__
    // eglMakeCurrent(..., EGL_NO_CONTEXT) etc.
#endif
    inited_=false;
}

#ifdef __ANDROID__
bool GLESRenderer::initEGL(){
    // Minimal EGL probe — real window surface created in Stage 6.1 with ANativeWindow
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if(d==EGL_NO_DISPLAY) return false;
    EGLint maj, mn; if(!eglInitialize(d,&maj,&mn)) return false;
    LOGI("EGL %d.%d", maj,mn);
    // Config chooser, context creation deferred to SurfaceView path
    eglTerminate(d);
    return true;
}
void GLESRenderer::drawClear(){
    // If we had a current context: glClearColor(0.17,0.47,0.19,1) TMNT green, glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT)
}
#endif

} // namespace tmnt::renderer
