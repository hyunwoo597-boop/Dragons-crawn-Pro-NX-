// 게임마다 다른 것. 엔진의 나머지는 모든 게임이 같이 쓴다
#pragma once
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>
struct GameInfo {
    const char *id, *folder, *title, *rom_title, *rom_code;      // 저장 이름, SD카드 폴더, 창에 보이는 이름, 롬 머리글의 이름과 코드
    uint32_t entry, entry_size;
    uint32_t audio_rom, audio_size, audio_ram;                    // 소리 처리 프로그램
    uint32_t extra_rom, extra_size, extra_ram;                    // 그 밖의 처리 프로그램 (없으면 0)
    int save;                                                     // recomp::SaveType
    uint32_t state;                                               // 지금 장면 번호(2바이트)가 있는 주소
    int states;
    uint16_t key_x, key_y, key_zl, key_zr;                        // 스위치 X, Y, ZL, ZR가 맡는 N64 단추
    int pak;                                                     // 컨트롤러에 꽂은 것: 0 없음, 1 진동팩, 2 메모리팩
    const char* log;                                             // 로그 앞머리
};
extern const GameInfo game;
struct LiveHook { const char* bank; uint32_t pc; const char* name; };     // 이 명령 앞에서 엔진 함수를 부른다
extern const LiveHook live_hooks[]; extern const size_t live_hook_count;
void game_rom_ready(std::vector<uint8_t>& rom, bool live);        // 메모리에 올린 롬을 고칠 곳이 있으면 고친다
void game_rom_expand(const std::vector<uint8_t>& rom, std::vector<uint8_t>& code);      // 압축된 게임 코드를 풀어 롬과 같은 배치로 따로 만든다 (없으면 만들지 않아도 된다)
void ob_load_bank(uint32_t rom);                                  // 압축을 풀어 올린 구역을 등록한다
void game_init(uint8_t* rdram);
void game_frame(uint8_t* rdram);                                  // 조작을 읽을 때마다
bool game_key(int key, bool down);                                // ZR처럼 게임마다 뜻이 다른 단추. true = 게임 단추로 넘기지 않는다
bool game_stick_is_dpad();                                       // 왼쪽 스틱도 십자 단추로 (만들지 않으면 아니오)
std::string game_stat();
std::string game_option(const char* name);                        // 제작기에서 고른 설정. 없으면 빈 글
