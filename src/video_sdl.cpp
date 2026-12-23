// 스위치 화면: SDL이 만든 창에 OpenGL(mesa)로 그린다
#include <cstdio>
#include <SDL.h>
#include "video.hpp"
extern SDL_Window* ob_window; static SDL_GLContext g_ctx;
void* ob_gl_proc(const char* n) { return SDL_GL_GetProcAddress(n); }
bool ob_video_init() {
    if (!g_ctx) {
        g_ctx = SDL_GL_CreateContext(ob_window); if (!g_ctx) { printf("[GL] %s\n", SDL_GetError()); return false; }
        SDL_GL_MakeCurrent(ob_window, g_ctx); SDL_GL_SetSwapInterval(1);
        auto gs = (const unsigned char* (*)(unsigned))SDL_GL_GetProcAddress("glGetString"); if (gs) printf("[GL] %s / %s\n", gs(0x1F01), gs(0x1F02));
    }
    return SDL_GL_MakeCurrent(ob_window, g_ctx) == 0;
}
void ob_video_quit() {}
void ob_video_swap() { SDL_GL_SwapWindow(ob_window); }
// 외부 라이브러리 모드는 쓰지 않는다 (librecomp가 이름만 요구)
extern "C" void* dlsym(void*, const char*) { return nullptr; }
