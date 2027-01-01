// 런타임에 없는 시스템 함수: 카트리지 자리를 4바이트씩 읽고 쓰기 (롬과 배터리 세이브)
#include <cstdio>
#include "recomp.h"
#include "librecomp/game.hpp"
#include "librecomp/addresses.hpp"
#include "ultramodern/ultra64.h"
void save_write(RDRAM_ARG PTR(void) rdram_address, uint32_t offset, uint32_t count); void save_read(RDRAM_ARG PTR(void) rdram_address, uint32_t offset, uint32_t count);
static uint32_t phys(uint8_t* rdram, recomp_context* ctx) { const uint32_t h = (uint32_t)ctx->r4, base = h ? (uint32_t)MEM_W(0x0C, (gpr)(int32_t)h) : 0; return (base | (uint32_t)ctx->r5) & 0x1FFFFFFF; }
extern "C" void ob_epi_read(uint8_t* rdram, recomp_context* ctx) {       // osEPiReadIo(handle, 자리, 받을 곳)
    const uint32_t a = phys(rdram, ctx), to = (uint32_t)ctx->r6; ctx->r2 = 0;
    if (a >= recomp::rom_base) { const auto rom = recomp::get_rom(); const uint32_t o = a - recomp::rom_base; if (o + 4 <= rom.size()) MEM_W(0, (gpr)(int32_t)to) = rom[o] << 24 | rom[o + 1] << 16 | rom[o + 2] << 8 | rom[o + 3]; else MEM_W(0, (gpr)(int32_t)to) = 0; }
    else if (a >= recomp::sram_base && a + 4 <= recomp::sram_base + 0x8000 && recomp::sram_allowed()) save_read(rdram, (int32_t)to, a - recomp::sram_base, 4);
    else MEM_W(0, (gpr)(int32_t)to) = 0;
}
extern "C" void ob_epi_write(uint8_t* rdram, recomp_context* ctx) {      // osEPiWriteIo(handle, 자리, 값)
    const uint32_t a = phys(rdram, ctx); constexpr uint32_t T = 0x83801080; ctx->r2 = 0;
    if (a >= recomp::sram_base && a + 4 <= recomp::sram_base + 0x8000 && recomp::sram_allowed()) { MEM_W(0, (gpr)(int32_t)T) = (int32_t)ctx->r6; save_write(rdram, (int32_t)T, a - recomp::sram_base, 4); }
}
// osPfsIsPlug(줄, 받을 곳): 어느 컨트롤러에 팩이 꽂혀 있는지 (1번 컨트롤러가 비트 0)
#include "game.hpp"
extern "C" void ob_pfs_is_plug(uint8_t* rdram, recomp_context* ctx) { MEM_B(0, ctx->r5) = game.pak ? 1 : 0; ctx->r2 = 0; }
