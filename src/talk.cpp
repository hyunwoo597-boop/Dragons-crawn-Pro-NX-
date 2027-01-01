// 대사 빨리 넘기기. ZR을 누르고 있는 동안만 동작한다.
// 1) 대화창이 글자를 찍거나 A를 기다리는 순간에만 대화창에게 "A를 눌렀다"고 알려 준다. 대화창 계산이 끝나면 버튼 값을 바로 되돌리므로 메뉴나 필드에는 눌린 것으로 보이지 않고, 선택지에서는 멈춰서 기다린다.
// 2) 이야기 장면에서는 대사 사이의 걷기, 쉼, 화면 전환도 빨라지게 한 화면 몫의 계산을 여러 번 돌린다. 게임의 한 바퀴(장면 - 창 - 그림 - 난수)를 그대로 되풀이하므로 결과는 기다렸을 때와 같다.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include "recomp.h"
#include "plat.hpp"
static constexpr gpr at(uint32_t a) { return (gpr)(int32_t)a; }
static constexpr gpr BOX = at(0x8019D424), BUTTONS = at(0x800C494C), PRESSED = at(0x800E7E70), REPEAT = at(0x800E8470);   // 대화창 자료, 이번에 눌린 버튼 값이 있는 곳, 눌린 버튼과 반복 입력
static constexpr gpr SCENE = at(0x800E8004), NEXT = at(0x800C4996), HALT = at(0x800AED10);                                 // 지금 장면의 함수표, 다음 장면 예약, 멈춤
static constexpr int STEP = 0x3C, TIMED = 0x51, MUTE = 0x48;                // 대화창 단계, A로 못 넘기는 대사 표시, 글자 소리 끄기 표시
static constexpr int SHOW = 3, TIMES = 4;                                   // 다 찍힌 대사를 보여 주는 화면 수 (30분의 1초 단위), 장면 배속
static constexpr uint32_t BOX_FRAME = 0x80198ECC, EVENT_FRAME = 0x80178994;
static recomp_func_t *box, *event; static std::atomic<bool> g_key; static std::atomic<double> g_last{-1}; static std::atomic<uint32_t> n_page, n_frame, n_extra, us_extra; static bool g_more, g_choice;   // 덤으로 돌리는 바퀴, 선택지가 떠 있음
static void box_frame(uint8_t* rdram, recomp_context* ctx) {
    static struct { int step = -1, shown = 0; } win[8]; auto& w = win[ctx->r4 & 7];   // 대화창은 동시에 여러 개가 뜬다. a0: 창 번호
    if (!g_more) { g_last = ob_now(); w.shown++; } const gpr d = MEM_W(0, BOX), b = MEM_W(0, BUTTONS); if (!d || !b) { box(rdram, ctx); return; }
    const int s = MEM_BU(STEP, d); bool press = false; if (s != w.step) { w.step = s; w.shown = 0; }
    switch (s) {
        case 2: press = true; break;                                        // 글자를 찍는 중
        case 3: case 6: case 8: case 11: press = w.shown >= SHOW; break;      // 다음 대사로 넘기기를 기다림, 대사 중간의 쉼
    }                                                                       // 그 밖(선택지 7, 장면의 신호를 기다리는 4 따위)은 그대로 둔다
    if (s == 7) g_choice = true;
    if (!g_key || !press) { box(rdram, ctx); return; }
    if (s != 2 && s != 8) n_page++; const uint16_t was = MEM_HU(0, b); const uint8_t mute = MEM_BU(MUTE, d), timed = MEM_BU(TIMED, d); MEM_H(0, b) = was | 0x8000; MEM_B(MUTE, d) = mute | 1; MEM_B(TIMED, d) = 0;
    box(rdram, ctx); MEM_H(0, b) = was; if (!(mute & 1)) MEM_B(MUTE, d) = MEM_BU(MUTE, d) & ~1; if (timed) MEM_B(TIMED, d) = timed;
}
static void event_frame(uint8_t* rdram, recomp_context* ctx) {
    g_last = ob_now(); const bool choice = g_choice; g_choice = false; const gpr table = MEM_W(0, SCENE); event(rdram, ctx); if (!g_key || choice) return;
    auto go = [&] { const int h = MEM_BU(0, HALT); return MEM_W(0, SCENE) == (int32_t)table && MEM_HU(0, NEXT) == 0xFFFF && (h == 0 || h == 0x83); };
    const auto t = std::chrono::steady_clock::now(); const recomp_context keep = *ctx; const uint16_t p = MEM_HU(0, PRESSED), r = MEM_HU(0, REPEAT); MEM_H(0, PRESSED) = 0; MEM_H(0, REPEAT) = 0; g_more = true;
    for (int i = 1; i < TIMES && go() && !g_choice; i++) {
        for (uint32_t f : {0x80076C58u, 0x80076468u, 0x8017E120u, 0x801832B4u}) LOOKUP_FUNC(f)(rdram, ctx);
        ctx->r4 = at(0x801960C8); LOOKUP_FUNC(0x8016C8B4u)(rdram, ctx); LOOKUP_FUNC(0x8007FBA0u)(rdram, ctx); if (!g_choice) event(rdram, ctx);
        n_extra++;
    }
    g_more = false; MEM_H(0, PRESSED) = p; MEM_H(0, REPEAT) = r; *ctx = keep; n_frame++; us_extra += std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t).count();
}
void* ob_talk_hook(const char* bank, int32_t ram, void* f) {
    if ((uint32_t)ram == BOX_FRAME && !strcmp(bank, "rec2")) { box = (recomp_func_t*)f; return (void*)box_frame; }
    if ((uint32_t)ram == EVENT_FRAME && !strcmp(bank, "strB")) { event = (recomp_func_t*)f; return (void*)event_frame; }
    return f;
}
void ob_talk_key(bool held) { g_key = held; }
bool ob_talk_on() { return ob_now() - g_last < 0.3; }
uint32_t ob_talk_pages() { return n_page; }
std::string ob_talk_stat() {
    static uint32_t was; const uint32_t p = n_page - was, n = n_frame.exchange(0), k = n_extra.exchange(0), us = us_extra.exchange(0); was += p; if (!p && !n) return "";
    char s[96]; snprintf(s, sizeof s, ", 대사 넘김 %u, 장면 %.1f배 (+%.1fms)", p, n ? 1 + double(k) / n : 1.0, n ? us / 1000.0 / n : 0.0); return s;
}
