// 리눅스 시험용: 창 없이 그리고 화면을 PPM으로 저장
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <cstdio>
#include <vector>
#include <string>
#include <atomic>
#include "video.hpp"
#include "GL/glcorearb.h"
static EGLDisplay d; static EGLSurface s; static EGLContext c;
double ob_now(), ob_gtime();
void* ob_gl_proc(const char* n) { return (void*)eglGetProcAddress(n); }
bool ob_video_init() {
    if (c) return eglMakeCurrent(d, s, s, c);
    auto gpd = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    d = gpd(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    if (!eglInitialize(d, 0, 0)) { fprintf(stderr, "eglInitialize 실패\n"); return false; }
    eglBindAPI(EGL_OPENGL_API); EGLConfig cf; EGLint n;
    EGLint a[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_NONE};
    if (!eglChooseConfig(d, a, &cf, 1, &n) || !n) { fprintf(stderr, "eglChooseConfig 실패\n"); return false; }
    EGLint p[] = {EGL_WIDTH, ob_width(), EGL_HEIGHT, ob_height(), EGL_NONE}; s = eglCreatePbufferSurface(d, cf, p);
    EGLint k[] = {EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 3, EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
    c = eglCreateContext(d, cf, EGL_NO_CONTEXT, k);
    bool ok = c && eglMakeCurrent(d, s, s, c);
    if (ok) printf("[video] %s\n", ((PFNGLGETSTRINGPROC)ob_gl_proc("glGetString"))(GL_RENDERER));
    return ok;
}
void ob_video_quit() {}
std::string ob_shot_name; std::atomic<bool> ob_shot_want;
void ob_video_swap() {
    static std::vector<double> at; static bool init = false; static size_t next = 0;
    if (!init) { init = true; if (const char* e = getenv("OB_SHOTS")) while (*e) { char* q; at.push_back(strtod(e, &q)); e = *q ? q + 1 : q; } }
    const bool req = ob_shot_want;
    if (req || (next < at.size() && ob_gtime() >= at[next])) {
        int w = ob_width(), h = ob_height(); std::vector<unsigned char> b(w * h * 3);
        ((PFNGLPIXELSTOREIPROC)ob_gl_proc("glPixelStorei"))(GL_PACK_ALIGNMENT, 1);
        ((PFNGLREADPIXELSPROC)ob_gl_proc("glReadPixels"))(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, b.data());
        char fn[64]; if (req) snprintf(fn, sizeof fn, "shots/%.50s.ppm", ob_shot_name.c_str()); else snprintf(fn, sizeof fn, "shots/s%05d.ppm", (int)(at[next] * 10)); FILE* f = fopen(fn, "wb"); fprintf(f, "P6 %d %d 255\n", w, h);
        for (int y = h - 1; y >= 0; y--) fwrite(&b[y * w * 3], 1, w * 3, f); fclose(f); if (req) ob_shot_want = false; else next++;
    }
    eglSwapBuffers(d, s);
}
void ob_boost(bool) {}
