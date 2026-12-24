// 필드 게임 속도 두 배. 게임은 한 화면마다 정해진 걸음을 (게임 스피드 설정 + 1)번 되풀이하므로, 필드 계산을 하는 동안만 그 값을 올려
// 걸음 수를 두 배로 만든다. 걸음 하나의 크기는 그대로라 결과는 원래 게임 규칙과 같고, 세이브에 남는 설정값은 바뀌지 않는다.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include "recomp.h"
#include "module_loader.hpp"
#include "plat.hpp"
#include "video.hpp"
#include "GL/glcorearb.h"
static constexpr gpr SPEED = (int32_t)0x800E9983, STATE = (int32_t)0x801EFE00;   // 게임 스피드 설정(0~2), 필드 상태(0 = 시간이 흐름, 나머지는 메뉴·대화 등)
static recomp_func_t* g_field; static std::atomic<bool> g_on; static std::atomic<uint32_t> n_frame, us_frame; static std::atomic<bool> g_flow;
static void field_frame(uint8_t* rdram, recomp_context* ctx) {
    const auto t = std::chrono::steady_clock::now(); const bool flow = MEM_W(0, STATE) == 0; g_flow = flow;
    const uint8_t v = MEM_BU(0, SPEED), up = v * 2 + 1;
    if (g_on && flow && v <= 2) { MEM_BU(0, SPEED) = up; g_field(rdram, ctx); if (MEM_BU(0, SPEED) == up) MEM_BU(0, SPEED) = v; }
    else g_field(rdram, ctx);
    g_flow = MEM_W(0, STATE) == 0; n_frame++; us_frame += std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t).count();
}
void* ob_turbo_hook(const char* bank, int32_t ram, void* f) { if (ram != (int32_t)0x801ADAE0 || strcmp(bank, "rec7")) return f; g_field = (recomp_func_t*)f; return (void*)field_frame; }
bool ob_turbo_key() {   // 필드에서 시간이 흐르는 중이면 켜고 끈다. 그 밖에는 원래 버튼으로 쓰게 false
    if (!g_field || ob_scene() != 3 || !g_flow) return false;
    const bool on = !g_on; g_on = on; printf("[%.2f][속도] 필드 두 배 %s\n", ob_now(), on ? "켬" : "끔"); return true;
}
std::string ob_turbo_stat() { const uint32_t n = n_frame.exchange(0), us = us_frame.exchange(0); if (!n) return ""; char s[80]; snprintf(s, sizeof s, ", 필드 계산 %.1fms%s", us / 1000.0 / n, g_on ? " (두 배)" : ""); return s; }
void ob_turbo_mark(bool wide) {   // 시계 아래에 ▶▶ 를 그린다. 화면을 내보내기 직전에 부른다
    if (!g_on || !g_flow || ob_scene() != 3) return;
    static auto en = (PFNGLENABLEPROC)ob_gl_proc("glEnable"), dis = (PFNGLDISABLEPROC)ob_gl_proc("glDisable"); static auto is = (PFNGLISENABLEDPROC)ob_gl_proc("glIsEnabled");
    static auto sc = (PFNGLSCISSORPROC)ob_gl_proc("glScissor"); static auto cc = (PFNGLCLEARCOLORPROC)ob_gl_proc("glClearColor"); static auto cl = (PFNGLCLEARPROC)ob_gl_proc("glClear");
    static auto gi = (PFNGLGETINTEGERVPROC)ob_gl_proc("glGetIntegerv"); static auto gf = (PFNGLGETFLOATVPROC)ob_gl_proc("glGetFloatv"); static auto gb = (PFNGLGETBOOLEANVPROC)ob_gl_proc("glGetBooleanv"); static auto cm = (PFNGLCOLORMASKPROC)ob_gl_proc("glColorMask");
    GLint box[4]; GLfloat col[4]; GLboolean mask[4]; const bool on = is(GL_SCISSOR_TEST); gi(GL_SCISSOR_BOX, box); gf(GL_COLOR_CLEAR_VALUE, col); gb(GL_COLOR_WRITEMASK, mask);
    const int w = ob_width(), h = ob_height(); const float sy = h / 240.f, sx = wide ? w / 320.f : sy, x0 = wide ? 0 : (w - 320 * sx) / 2;
    auto r = [&](int x, int y, int cw, int ch) { const int a = int(x0 + x * sx + .5f), b = int(x0 + (x + cw) * sx + .5f), c = int(y * sy + .5f), d = int((y + ch) * sy + .5f); sc(a, h - d, b - a, d - c); cl(GL_COLOR_BUFFER_BIT); };
    en(GL_SCISSOR_TEST); cm(1, 1, 1, 1); const int X = 276, Y = 79;   // 원래 320x240 화면에서 첫 삼각형의 왼쪽 가운데
    cc(.10f, .08f, .05f, 1); for (int k = 0; k < 2; k++) for (int i = -1; i < 6; i++) { const int e = i < 0 ? 5 : 5 - i; r(X + k * 8 + i, Y - e, i == 5 ? 1 : 2, e * 2 + 1); }
    cc(1.f, .86f, .42f, 1); for (int k = 0; k < 2; k++) for (int i = 0; i < 5; i++) r(X + k * 8 + i, Y - (4 - i), 1, (4 - i) * 2 + 1);
    cm(mask[0], mask[1], mask[2], mask[3]); cc(col[0], col[1], col[2], col[3]); sc(box[0], box[1], box[2], box[3]); if (!on) dis(GL_SCISSOR_TEST);
}
