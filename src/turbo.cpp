// 필드 네 배 속도. 게임은 한 화면마다 "시간 - 예약된 이벤트 - 접촉 확인 - 이동"을 차례로 한 번씩 한다. 그 차례를 그대로 세 번 더 돌린다.
// 걸음 크기와 이벤트 확인 간격이 원래와 같아서 결과는 게임 규칙 그대로이고, 메뉴·대화·전투가 시작되면 그 자리에서 멈춘다. 설정값과 세이브는 건드리지 않는다.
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
static constexpr int TIMES = 4;
static constexpr gpr at(uint32_t a) { return (gpr)(int32_t)a; }
static constexpr gpr SPEED = at(0x800E9983), PAD = at(0x800E7829), STATE = at(0x801EFE00), TALK = at(0x801EFE1C), FLAGS = at(0x801F267D), SCENE_ON = at(0x801F2630), SLOW = at(0x801F007A), TUTORIAL = at(0x80192D80);   // 튜토리얼은 정해진 순서로 스스로 조작하는 시연이라 빨라지면 설명과 어긋난다. 늘 원래 속도로 둔다
// 필드 계산 함수들 (rec7 구역)
enum { F_FRAME, F_CLOCK, F_HOUR, F_TIMED, F_CONTACT, F_PLAN, F_MOVE, F_WANDER, F_N };
static const uint32_t addr[F_N] = {0x801ADAE0, 0x801B05AC, 0x801AFFD8, 0x801E3B20, 0x801C1DF0, 0x801DDDB4, 0x801B0800, 0x801E6A90};
// 처음부터 켜져 있고 ZR로 끄고 켠다
static recomp_func_t* fn[F_N]; static std::atomic<bool> g_on{true}, g_flow; static std::atomic<uint32_t> n_frame, us_frame, n_more;
static bool flowing(uint8_t* rdram) { return MEM_W(0, STATE) == 0 && MEM_W(0, TALK) == 0 && MEM_W(0, SCENE_ON) == 0 && !(MEM_BU(0, FLAGS) & 3); }   // 메뉴, 대화, 연출, 일시 정지가 아님
static bool ready() { for (auto* f : fn) if (!f) return false; return true; }
static void once_more(uint8_t* rdram, recomp_context* ctx) {   // 화면 하나 몫의 필드 계산 (입력과 그리기는 빼고)
    auto ask = [&](uint32_t f, uint32_t a) { ctx->r4 = a; LOOKUP_FUNC(f)(rdram, ctx); return (int32_t)ctx->r2; };
    if (ask(0x801852D0, 0x25)) return;
    fn[F_CLOCK](rdram, ctx);
    ctx->r4 = 1; fn[F_HOUR](rdram, ctx);
    fn[F_TIMED](rdram, ctx);
    if (!(int32_t)ctx->r2) {
        fn[F_CONTACT](rdram, ctx);
        if (MEM_W(0, TALK) == 0 && MEM_W(0, STATE) == 0) for (int i = 0, n = MEM_BU(0, SPEED) + 1; i < n; i++) { if (!MEM_BU(0, SLOW) || i == 0) fn[F_PLAN](rdram, ctx); ctx->r4 = MEM_BU(0, PAD); fn[F_MOVE](rdram, ctx); }
    }
    fn[F_WANDER](rdram, ctx); n_more++;
}
static void field_frame(uint8_t* rdram, recomp_context* ctx) {
    const auto t = std::chrono::steady_clock::now(); const bool demo = MEM_BU(0, TUTORIAL) != 0, go = !demo && MEM_W(0, STATE) == 0; g_flow = go; fn[F_FRAME](rdram, ctx);
    if (g_on && go && flowing(rdram)) { const recomp_context keep = *ctx; for (int i = 1; i < TIMES && flowing(rdram); i++) once_more(rdram, ctx); *ctx = keep; }
    g_flow = !demo && MEM_W(0, STATE) == 0; n_frame++; us_frame += std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t).count();
}
void* ob_turbo_hook(const char* bank, int32_t ram, void* f) { if (!strcmp(bank, "rec7")) for (int i = 0; i < F_N; i++) if ((uint32_t)ram == addr[i]) { fn[i] = (recomp_func_t*)f; if (i == F_FRAME) return (void*)field_frame; } return f; }
bool ob_turbo_key() {   // 필드에서 시간이 흐르는 중이면 켜고 끈다. 그 밖에는 원래 버튼으로 쓰게 false
    if (!ready() || ob_scene() != 3 || !g_flow) return false;
    const bool on = !g_on; g_on = on; printf("[%.2f][속도] 필드 네 배 %s\n", ob_now(), on ? "켬" : "끔"); return true;
}
std::string ob_turbo_stat() { const uint32_t n = n_frame.exchange(0), us = us_frame.exchange(0), k = n_more.exchange(0); if (!n) return ""; char s[96]; snprintf(s, sizeof s, ", 필드 계산 %.1fms (%.1f배)", us / 1000.0 / n, 1 + double(k) / n); return s; }
void ob_turbo_mark(bool wide) {   // 시계 아래에 배수만큼 ▶ 를 그린다. 화면을 내보내기 직전에 부른다
    if (!g_on || !g_flow || ob_scene() != 3) return;
    static auto en = (PFNGLENABLEPROC)ob_gl_proc("glEnable"), dis = (PFNGLDISABLEPROC)ob_gl_proc("glDisable"); static auto is = (PFNGLISENABLEDPROC)ob_gl_proc("glIsEnabled");
    static auto sc = (PFNGLSCISSORPROC)ob_gl_proc("glScissor"); static auto cc = (PFNGLCLEARCOLORPROC)ob_gl_proc("glClearColor"); static auto cl = (PFNGLCLEARPROC)ob_gl_proc("glClear");
    static auto gi = (PFNGLGETINTEGERVPROC)ob_gl_proc("glGetIntegerv"); static auto gf = (PFNGLGETFLOATVPROC)ob_gl_proc("glGetFloatv"); static auto gb = (PFNGLGETBOOLEANVPROC)ob_gl_proc("glGetBooleanv"); static auto cm = (PFNGLCOLORMASKPROC)ob_gl_proc("glColorMask");
    GLint box[4]; GLfloat col[4]; GLboolean mask[4]; const bool on = is(GL_SCISSOR_TEST); gi(GL_SCISSOR_BOX, box); gf(GL_COLOR_CLEAR_VALUE, col); gb(GL_COLOR_WRITEMASK, mask);
    const int w = ob_width(), h = ob_height(); const float sy = h / 240.f, sx = wide ? w / 320.f : sy, x0 = wide ? 0 : (w - 320 * sx) / 2;
    auto r = [&](int x, int y, int cw, int ch) { const int a = int(x0 + x * sx + .5f), b = int(x0 + (x + cw) * sx + .5f), c = int(y * sy + .5f), d = int((y + ch) * sy + .5f); sc(a, h - d, b - a, d - c); cl(GL_COLOR_BUFFER_BIT); };
    en(GL_SCISSOR_TEST); cm(1, 1, 1, 1); const int X = 292 - TIMES * 8, Y = 79;   // 원래 320x240 화면에서 첫 삼각형의 왼쪽 가운데
    cc(.10f, .08f, .05f, 1); for (int k = 0; k < TIMES; k++) for (int i = -1; i < 6; i++) { const int e = i < 0 ? 5 : 5 - i; r(X + k * 8 + i, Y - e, i == 5 ? 1 : 2, e * 2 + 1); }
    cc(1.f, .86f, .42f, 1); for (int k = 0; k < TIMES; k++) for (int i = 0; i < 5; i++) r(X + k * 8 + i, Y - (4 - i), 1, (4 - i) * 2 + 1);
    cm(mask[0], mask[1], mask[2], mask[3]); cc(col[0], col[1], col[2], col[3]); sc(box[0], box[1], box[2], box[3]); if (!on) dis(GL_SCISSOR_TEST);
}
