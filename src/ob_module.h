// 엔진과 게임 모듈(ob64kr_game.bin) 사이의 약속. 엔진에는 게임 코드가 없다.
#pragma once
#include <stdint.h>
#define OB_MODULE_VERSION 1
#define OB_ROM_ID 0x9233FC943C9B0914ull   // 모듈을 만든 한글판 롬(1.5)의 지문. 엔진과 모듈의 짝을 맞추는 데 쓴다
struct ObFn { void* func; uint32_t offset; uint32_t size; };
struct ObBankFn { int32_t ram; void* func; uint32_t size; };
struct ObBank { const char* name; uint32_t rom; int32_t ram; uint32_t size; int32_t ram_end; const struct ObBankFn* funcs; uint64_t count; };
struct ObModule {
    char magic[8]; uint32_t version; uint32_t main_rom; uint64_t rom_hash; uint32_t main_ram, main_size;
    void* entrypoint; const struct ObFn* main_funcs; uint64_t main_count;
    const struct ObBank* banks; uint64_t bank_count; void* audio_ucode; void* njpeg_ucode;
};
