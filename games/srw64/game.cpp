// 슈퍼로봇대전 64 (N64, 1999, 일본판)
#include <cstdio>
#include <cstdlib>
#include "recomp.h"
#include "librecomp/game.hpp"
#include "../../src/game.hpp"
#include "../../src/plat.hpp"
#include "../../src/module_loader.hpp"
#include "../../src/live.hpp"
// 상주 본체(0x80076610)가 장면마다 롬에서 구역 하나를 0x801C2600(또는 0x801C4500, 0x80400000)에 읽어 온다
extern const uint32_t ob_game_main_lo = 0x80076610, ob_game_main_hi = 0x800D1240, ob_game_main_size = 0x5AC30, ob_game_stub_lo = 0, ob_game_stub_hi = 0, ob_game_pi_dev = 0, ob_game_pi_queue = 0;
extern const bool ob_game_drainer = false, live_preempt = true;
extern const GameInfo game = {"srw64", "srw64", "슈퍼로봇대전 64", "SUPER ROBOT WARS 64", "NS4J", 0x80076610, 0x50, 0x4F300, 0xE20, 0x800C4910, 0, 0, 0, (int)recomp::SaveType::Sram, 0, 0,
    0x0008, 0x0002, 0x2000, 0x2000, 2, "SRW64"};      // X = C위, Y = C왼쪽, ZL·ZR = Z
extern const LiveHook live_hooks[] = {{"", 0, ""}};
extern const size_t live_hook_count = 0;
extern "C" { void ob_pfs_is_plug(uint8_t*, recomp_context*); static void ob_none(uint8_t*, recomp_context*) {} }
extern const ObImport game_imports[] = {{"ob_none", (void*)ob_none}, {"ob_pfs_is_plug", (void*)ob_pfs_is_plug}};
extern const size_t game_import_count = sizeof game_imports / sizeof *game_imports;
void game_rom_ready(std::vector<uint8_t>&, bool) {}
void game_init(uint8_t*) {}
void game_frame(uint8_t*) {}
bool game_key(int, bool) { return false; }
std::string game_stat() { return ""; }
