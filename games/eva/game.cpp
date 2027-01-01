// 신세기 에반게리온 (N64, 1999, 일본판)
#include <cstdio>
#include <cstdlib>
#include "recomp.h"
#include "librecomp/game.hpp"
#include "../../src/game.hpp"
#include "../../src/plat.hpp"
#include "../../src/module_loader.hpp"
#include "../../src/live.hpp"
extern const uint32_t ob_game_main_lo = 0x80096400, ob_game_main_hi = 0x800FF2E0, ob_game_main_size = 0x68EE0, ob_game_stub_lo = 0, ob_game_stub_hi = 0, ob_game_pi_dev = 0, ob_game_pi_queue = 0;
extern const bool ob_game_drainer = false, live_preempt = false;
extern const GameInfo game = {"eva64", "eva64", "신세기 에반게리온", "EVANGELION", "NEVJ", 0x80096400, 0x3C, 0x363A0, 0xC60, 0x800CB7A0, 0, 0, 0, (int)recomp::SaveType::Eep16k, 0x800D5114, 86,
    0x0008, 0x0004, 0x2000, 0x0004, 1, "EVA64"};     // X = C위, Y와 ZR = C아래(A.T. 필드), ZL = Z
#ifndef __SWITCH__
// PC 시험용: OB_FORCE=장면(16진). 파일 고르기(1D)에서 다음으로 넘어갈 때 그 장면으로 간다
extern "C" void eva_force(uint8_t* rdram, recomp_context* ctx) {
    static const char* e = getenv("OB_FORCE"); static bool done = false; if (!e || done || (uint32_t)ctx->r2 != 0x1D || (uint32_t)ctx->r3 == 0x1D) return;
    done = true; { recomp_context keep = *ctx; LOOKUP_FUNC(0x800AD280)(rdram, ctx); *ctx = keep; }   // 그 장면들이 미리 읽혀 있다고 믿는 구역
    ctx->r3 = strtol(e, nullptr, 16); MEM_H(0, (gpr)(int32_t)0x800D5114) = (int16_t)ctx->r3; printf("[시험] 장면 %s로 바꿈\n", e);
}
#endif
extern const LiveHook live_hooks[] = {
#ifndef __SWITCH__
    {"main", 0x800AB8F0, "eva_force"},
#endif
    {"main", 0x800A8B04, "ob_thread_park"}, // 첫 스레드가 준비를 마치고 도는 빈 반복문: 다시 깨지 않게 재운다
    {"main", 0x800AD898, "pause_self"},     // 쉬는 스레드: 바깥에서 온 메시지를 나른다
};
extern const size_t live_hook_count = sizeof live_hooks / sizeof *live_hooks;
extern "C" void ob_vi_mode_type(uint8_t*, recomp_context* ctx) { ctx->r2 = 2; }      // osViGetCurrentMode: 320x240 (개발용 글자판만 쓴다)
extern const ObImport game_imports[] = {
    {"ob_vi_mode_type", (void*)ob_vi_mode_type},
#ifndef __SWITCH__
    {"eva_force", (void*)eva_force},
#endif
};
extern const size_t game_import_count = sizeof game_imports / sizeof *game_imports;
void game_rom_ready(std::vector<uint8_t>&, bool) {}
void game_init(uint8_t*) {}
void game_frame(uint8_t*) {}
bool game_key(int, bool) { return false; }
std::string game_stat() { return ""; }
