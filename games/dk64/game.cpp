// 동키콩 64 (N64, 1999, 일본판)
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "recomp.h"
#include "librecomp/game.hpp"
#include "librecomp/addresses.hpp"
#include "miniz_tinfl.h"
#include "../../src/game.hpp"
#include "../../src/plat.hpp"
#include "../../src/module_loader.hpp"
#include "../../src/live.hpp"
// 0x80000400 시작 구역이 압축된 본체(0x805F8B00)를 풀고, 본체가 장면마다 압축된 구역(0x80017000)을 풀어 갈아 끼운다
extern const uint32_t ob_game_main_lo = 0x80000400, ob_game_main_hi = 0x80017000, ob_game_main_size = 0x10620, ob_game_stub_lo = 0, ob_game_stub_hi = 0, ob_game_pi_dev = 0, ob_game_pi_queue = 0;
extern const bool ob_game_drainer = false, live_preempt = true;
extern const GameInfo game = {"dk64", "dk64", "동키콩 64", "DONKEY KONG 64", "NDOJ", 0x80000400, 0x50, 0x21480D0, 0xC30, 0x80740BD0, 0, 0, 0, (int)recomp::SaveType::Eep16k, 0x8076A29A, 0xD8,
    0x0008, 0x0002, 0x2000, 0x2000, 1, "DK64"};      // X = C위, Y = C왼쪽, ZL·ZR = Z
struct Packed { uint32_t code, data, out, code_size, data_size; };
static const Packed packed[] = {
#include "packed.inl"
};
static uint32_t unzip(const std::vector<uint8_t>& rom, uint32_t at, uint8_t* out, uint32_t size) {       // 돌려주는 값: 압축된 덩어리의 끝 (0 = 실패)
    if (at + 18 > rom.size() || rom[at] != 0x1F || rom[at + 1] != 0x8B || rom[at + 2] != 8 || rom[at + 3]) return 0;
    tinfl_decompressor z; tinfl_init(&z); size_t in = rom.size() - at - 10, n = size;
    if (tinfl_decompress(&z, &rom[at + 10], &in, out, out, &n, TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF) != TINFL_STATUS_DONE || n > size || n + 16 <= size) return 0;
    return at + 10 + (uint32_t)in + 8;
}
// 본체와 소리 프로그램의 자리는 시작 코드의 명령에서 읽는다. 번역 패치는 본체를 옮기고, 본체 바로 앞 메모리(0x805F6000~)에 새 코드를 함께 올린다
void game_rom_expand(const std::vector<uint8_t>& rom, std::vector<uint8_t>& d) {
    if (rom.size() < 0x2000000) return; const Packed& l = packed[sizeof packed / sizeof *packed - 1]; const uint32_t end = l.out + l.code_size + l.data_size;
    auto lo = [&](uint32_t at) { return (int32_t)(int16_t)(rom[at + 2] << 8 | rom[at + 3]); }; auto at = [&](uint32_t hi, uint32_t l) { return (uint32_t)(lo(hi) << 16) + lo(l); };
    const uint32_t pre = at(0x1358, 0x139C), pre_end = at(0x1388, 0x1394), pre_ram = 0x805F0000u | (uint16_t)lo(0x1390), body = at(0x13D0, 0x13E8);
    d.assign(end, 0); memcpy(d.data(), rom.data(), 0x11620); live_caves.clear();
    for (const Packed& p : packed) { const uint32_t c = &p == packed ? body : p.code, e = unzip(rom, c, &d[p.out], p.code_size);
        if (!e || !(unzip(rom, e, &d[p.out + p.code_size], p.data_size) || unzip(rom, p.data, &d[p.out + p.code_size], p.data_size))) { printf("[롬] 압축된 코드를 풀지 못함 %X\n", c); d.clear(); return; } }
    if (pre_end > pre && pre_end - pre > 0xD0 && pre_end <= rom.size() && pre_end - pre <= 0x10000) { d.insert(d.end(), &rom[pre], &rom[pre] + (pre_end - pre)); live_caves.push_back({pre_ram, end, pre_end - pre}); printf("[롬] 덧붙인 코드 %08X %X바이트\n", pre_ram, pre_end - pre); }
}
static gpr g_mode;
extern "C" {
void osAiGetLength_recomp(uint8_t*, recomp_context*); void osViSetMode_recomp(uint8_t*, recomp_context*);
static void dk_load_main(uint8_t*, recomp_context*) { ob_load_bank(packed[0].out); }
static void dk_load(uint8_t*, recomp_context* ctx) { for (const Packed& p : packed) if (p.code == (uint32_t)ctx->r4) ob_load_bank(p.out); }
// 소리 장치의 남은 길이를 장치 자리에서 곧바로 읽는다
static void dk_ai_len(uint8_t* rdram, recomp_context* ctx) { recomp_context k = *ctx; osAiGetLength_recomp(rdram, &k); MEM_W(0, (gpr)(int32_t)0xA4500004) = (int32_t)k.r2; }
// 소리 스레드는 '5'를 받으면 줄에 있는 일을 시작시키고 다음 것을 만든다. 기기가 잠깐 버벅여 '5'가 두 번 오면 시작시킬 일이 없는데도 앞의 일을 영원히 기다린다. 그런 '5'는 버린다
static void dk_audio_tick(uint8_t* rdram, recomp_context* ctx) { if ((uint32_t)ctx->r2 == 5 && !(uint32_t)ctx->r22 && !MEM_W(0x264, ctx->r23)) ctx->r2 = 0; }
static void dk_pi_raw_dma(uint8_t* rdram, recomp_context* ctx) { if (!(uint32_t)ctx->r4) recomp::do_rom_read(rdram, ctx->r6, recomp::rom_base + ((uint32_t)ctx->r5 & 0xFFFFFFF), (uint32_t)ctx->r7); ctx->r2 = 0; }
static void dk_pi_read(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t a = (uint32_t)ctx->r4 & 0x1FFFFFFF; uint32_t v = (a & 0xFFFF) * 0x10001u; const auto rom = recomp::get_rom();      // 아무것도 없는 자리는 주소가 되돌아온다
    if (a >= recomp::rom_base && a - recomp::rom_base + 4 <= rom.size()) { const uint8_t* p = &rom[a - recomp::rom_base]; v = (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
    MEM_W(0, ctx->r5) = (int32_t)v; ctx->r2 = 0; }
static void dk_vi_set_mode(uint8_t* rdram, recomp_context* ctx) { g_mode = ctx->r4; osViSetMode_recomp(rdram, ctx); }
static void dk_vi_mode(uint8_t* rdram, recomp_context* ctx) { ctx->r2 = g_mode ? MEM_BU(0, g_mode) : 2; }
static void dk_none(uint8_t*, recomp_context*) {}
}
#ifndef __SWITCH__
// PC 시험용: 0x80000440에 (장면 번호 + 1) | 입구 << 16을 써 두면 게임이 스스로 그 장면으로 바꾼다
extern "C" void dk_warp(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t w = (uint32_t)MEM_W(0, (gpr)(int32_t)0x80000440); if (!w) return; MEM_W(0, (gpr)(int32_t)0x80000440) = 0;
    recomp_context k = *ctx; k.r29 -= 64; k.r4 = (w & 0xFFFF) - 1; k.r5 = w >> 16; printf("[시험] 장면 %X\n", (unsigned)k.r4); LOOKUP_FUNC(0x805FCD18)(rdram, &k);
}
#endif
extern const LiveHook live_hooks[] = {
#ifndef __SWITCH__
    {"global", 0x805F9940, "dk_warp"},
#endif
    {"boot", 0x800007EC, "dk_load_main"}, {"global", 0x80608B30, "dk_load"}, {"global", 0x805FF8FC, "dk_ai_len"}, {"global", 0x805FF7C4, "dk_audio_tick"}};
extern const size_t live_hook_count = sizeof live_hooks / sizeof *live_hooks;
#define F(n) {#n, (void*)n}
extern const ObImport game_imports[] = {
#ifndef __SWITCH__
    F(dk_warp),
#endif
    F(dk_load_main), F(dk_load), F(dk_ai_len), F(dk_audio_tick), F(dk_pi_raw_dma), F(dk_pi_read), F(dk_vi_set_mode), F(dk_vi_mode), F(dk_none)};
extern const size_t game_import_count = sizeof game_imports / sizeof *game_imports;
void game_rom_ready(std::vector<uint8_t>&, bool) {}
void game_init(uint8_t* rdram) {
    // 켤 때 카트리지 시작 프로그램이 메모리에 남기는 값. 게임이 이것이 있는지 본다
    MEM_W(0, (gpr)(int32_t)0x802FE1C0) = (int32_t)0xAD170014; MEM_W(0, (gpr)(int32_t)0x802FE1C4) = 0x3C09A600;
    recomp::do_rom_read(rdram, (gpr)(int32_t)0x80000008, recomp::rom_base + 0x558, 0x2F8);
    MEM_W(0, (gpr)(int32_t)0x80000310) = 6105;
}
// 화면 한 장을 그리는 데 걸리는 시간: 원래 기계는 보통 두 번의 화면 신호마다 한 장(30장), 오락실 게임과 제트팩(3, 4)은 매번 한 장(60장)
int ob_game_rdp_vis(uint8_t* rdram) { const int m = MEM_BU(0, (gpr)(int32_t)0x80743DAC); return m == 3 || m == 4 ? 0 : 1; }
void game_frame(uint8_t*) {}
bool game_key(int, bool) { return false; }
std::string game_stat() { return ""; }
