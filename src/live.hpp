// 롬의 게임 코드를 기기 안에서 바로 기계어로 바꾸는 변환기. 엔진에는 게임 코드가 들어 있지 않고,
// 주소표(live_table.cpp)와 사용자의 롬만으로 ObModule과 같은 모양을 만들어 준다.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>
#include "ob_module.h"
struct LiveFn { uint32_t ram, size; uint16_t sum; };  // size 0 = 엔진이 대신하는 시스템 함수, 홀수 = 안에서만 쓰는 조각. sum = 기준 롬의 지문 (0이면 보지 않음)
struct LiveJt { uint32_t jr, table; int count; };   // 점프표
struct LiveBank { const char* name; uint32_t rom, ram, size, ram_end; const LiveFn* fn; int nfn; const LiveJt* jt; int njt; };
extern const bool live_preempt;    // 반복문에서 끼어들기 (게임마다)
struct LiveSys { uint32_t ram; const char* name; };
extern const LiveBank live_banks[]; extern const size_t live_bank_count, live_fixed;   // 0번은 시작 코드, 1번부터 live_fixed개는 한 번 올라오면 바뀌지 않는 구역 (다른 구역이 곧바로 부를 수 있다)
struct LiveCave { uint32_t ram, rom, size; }; extern std::vector<LiveCave> live_caves;      // 한글 패치가 묶음 바깥에 따로 올리는 코드 (게임이 켤 때 채운다)
extern const LiveSys live_sys[]; extern const size_t live_sys_count;
extern const uint32_t live_patched[]; extern const size_t live_patched_count;  // 한글 패치가 고치는 코드 바이트 자리 (지문을 잴 때 0으로 본다)
// 게임 코드가 기준과 다른 함수 수. where에는 앞의 몇 곳을 적는다
int live_check(const uint8_t* rom, size_t size, int& total, std::string& where);

typedef void* (*LiveImport)(const char* name);
struct LiveOptions {
    LiveImport import;          // 엔진 기능 이름 → 주소
    bool direct_main = true;    // 본체 함수는 찾지 않고 바로 부른다
    bool check_sp = false;      // 시험용: 부른 함수가 스택 위치를 되돌려 놓았는지 확인
    bool hooks = true;
    bool strict = false;        // 시험용: 주소를 매번 새로 계산
    std::vector<LiveCave> fixed;    // 먼저 바꿔 둔, 늘 올라와 있는 묶음들
};
// 한 묶음을 바꾼다. rom은 스위치가 읽는 순서(리틀 엔디언 32비트)로 뒤집지 않은 원본 바이트.
// main_fn: 본체 함수 주소표(정렬됨)에서 찾는 함수, 없으면 nullptr
struct LiveCode { void** fn = nullptr; void* code = nullptr; size_t size = 0; std::string error; std::vector<std::pair<uint32_t, void*>> extra; int changed = 0; };   // extra: 표에 없어 스스로 찾은 함수, changed: 기준과 다른 함수 수
typedef void* (*LiveFind)(uint32_t ram);
bool live_compile_bank(const LiveBank& b, const uint8_t* rom, const LiveOptions& o, LiveFind find_main, LiveCode& out);
// 시험용: 임의의 코드 조각 하나를 바꾼다. fn: 함수가 앞의 몇 명령인지 (나머지는 패치가 덧붙인 조각). cut: 함수 경계로 삼을 자리들
void* live_compile_words(const uint32_t* words_be, int n, uint32_t ram, const LiveOptions& o, std::string& err, int fn = 0, const std::vector<int>& cut = {});
extern "C" void live_rare(uint8_t* rdram, void* ctx, uint32_t w);
const ObModule* live_build(const uint8_t* rom, size_t rom_size, LiveImport import, void (*progress)(int done, int total), std::string& err);
bool live_build_rsp(const uint8_t* rom, void*& audio, void*& jpeg, std::string& err);
