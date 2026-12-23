// 엔진과 게임 모듈(ob64kr_game.bin) 사이의 약속. 엔진에는 게임 코드가 없다.
#pragma once
#include <stdint.h>
#define OB_MODULE_VERSION 1
struct ObFn { void* func; uint32_t offset; uint32_t size; };
struct ObBankFn { int32_t ram; void* func; uint32_t size; };
struct ObBank { const char* name; uint32_t rom; int32_t ram; uint32_t size; int32_t ram_end; const struct ObBankFn* funcs; uint64_t count; };
struct ObModule {
    char magic[8]; uint32_t version; uint32_t main_rom; uint64_t rom_hash; uint32_t main_ram, main_size;
    void* entrypoint; const struct ObFn* main_funcs; uint64_t main_count;
    const struct ObBank* banks; uint64_t bank_count; void* audio_ucode; void* njpeg_ucode;
};
