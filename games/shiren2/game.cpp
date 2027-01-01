// 이상한 던전 풍래의 시렌 2 (N64, 2000, 일본판)
#include <cstdio>
#include <cstdlib>
#include "recomp.h"
#include "librecomp/game.hpp"
#include "../../src/game.hpp"
#include "../../src/plat.hpp"
#include "../../src/module_loader.hpp"
#include "../../src/live.hpp"
// 0x80025C00 상주 구역이 나머지 본체(0x800413C0)와 갈아 끼우는 두 구역(0x801E4EA0)을 롬에서 읽어 온다
extern const uint32_t ob_game_main_lo = 0x80025C00, ob_game_main_hi = 0x80039000, ob_game_main_size = 0x13400, ob_game_stub_lo = 0, ob_game_stub_hi = 0, ob_game_pi_dev = 0, ob_game_pi_queue = 0;
extern const bool ob_game_drainer = false, live_preempt = true;
extern const GameInfo game = {"shiren2", "shiren2", "풍래의 시렌 2", "F3 SHIREN2", "NSIJ", 0x80025C00, 0x40, 0x10AEB0, 0xC60, 0x80137E70, 0, 0, 0, (int)recomp::SaveType::Sram, 0, 0,
    0x0008, 0x0002, 0x2000, 0x2000, 2, "SHIREN2"};
extern const LiveHook live_hooks[] = {{"", 0, ""}};
extern const size_t live_hook_count = 0;
extern "C" { void ob_epi_read(uint8_t*, recomp_context*); void ob_epi_write(uint8_t*, recomp_context*); }
extern const ObImport game_imports[] = {{"ob_epi_read", (void*)ob_epi_read}, {"ob_epi_write", (void*)ob_epi_write}};
extern const size_t game_import_count = sizeof game_imports / sizeof *game_imports;
void game_rom_ready(std::vector<uint8_t>&, bool) {}
// 한글 패치는 글자 표를 메모리에 올리지 않고 카트리지(0xB1F00100)에서 곧바로 읽는다. 장치 자리는 메모리 끝의 빈 구역으로 이어져 있으니 그 자리에 표를 놓아 둔다
void game_init(uint8_t* rdram) { const auto rom = recomp::get_rom(); if (rom.size() >= 0x1F01000) for (uint32_t i = 0x100; i < 0x1000; i += 4) { const uint8_t* p = &rom[0x1F00000 + i]; MEM_W(0, (gpr)(int32_t)(0xB1F00000 + i)) = (int32_t)((uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]); } }
void game_frame(uint8_t*) {}
bool game_stick_is_dpad() { return true; }
bool game_key(int, bool) { return false; }
std::string game_stat() { return ""; }
