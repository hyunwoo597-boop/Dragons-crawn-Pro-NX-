// 스위치 화면: SDL이 만든 창에 OpenGL(mesa)로 그린다
#include <cstdio>
#include <SDL.h>
#include <switch.h>
#include "video.hpp"
extern SDL_Window* ob_window; static SDL_GLContext g_ctx;
void* ob_gl_proc(const char* n) { return SDL_GL_GetProcAddress(n); }
void ob_enable_program_binary();
bool ob_video_init() {
    if (!g_ctx) {
        g_ctx = SDL_GL_CreateContext(ob_window); if (!g_ctx) { printf("[GL] %s\n", SDL_GetError()); return false; }
        SDL_GL_MakeCurrent(ob_window, g_ctx); SDL_GL_SetSwapInterval(1); ob_enable_program_binary();
        auto gs = (const unsigned char* (*)(unsigned))SDL_GL_GetProcAddress("glGetString"); if (gs) printf("[GL] %s / %s\n", gs(0x1F01), gs(0x1F02));
    }
    return SDL_GL_MakeCurrent(ob_window, g_ctx) == 0;
}
void ob_video_quit() {}
void ob_video_swap() { SDL_GL_SwapWindow(ob_window); }
// 외부 라이브러리 모드는 쓰지 않는다 (librecomp가 이름만 요구)
extern "C" void* dlsym(void*, const char*) { return nullptr; }
void ob_boost(bool on) { appletSetCpuBoostMode(on ? ApmCpuBoostMode_FastLoad : ApmCpuBoostMode_Normal); }

// 이 mesa는 셰이더 캐시 없이 빌드돼 "저장 가능한 형식 수"가 0이지만 저장/복원 코드는 들어 있다.
// 그 값만 1로 올린다. 위치가 맞는지 GL에 되물어 보고, 다르면 원래대로 둔다.
extern "C" void* _glapi_get_context(void);
extern "C" void __wrap_st_get_program_binary_driver_sha1(void*, unsigned char* sha1) { for (int i = 0; i < 20; i++) sha1[i] = 0x40 + i; }  // 원래 함수는 아무것도 안 채운다
void ob_enable_program_binary() {
    auto geti = (void (*)(unsigned, int*))SDL_GL_GetProcAddress("glGetIntegerv"); auto ctx = (unsigned char*)_glapi_get_context(); if (!geti || !ctx) return;
    int n = -1; geti(0x87FE, &n); if (n != 0) { printf("[GL] 셰이더 저장 형식 %d\n", n); return; }
    auto* v = (unsigned*)(ctx + 0x1130C); const unsigned old = *v; if (old != 0) { printf("[GL] 셰이더 저장: 위치가 다름\n"); return; }
    *v = 1; geti(0x87FE, &n); if (n != 1) *v = old; printf("[GL] 셰이더 저장 %s\n", n == 1 ? "켬" : "못 켬");
}
