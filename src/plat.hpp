#pragma once
#include <cstdint>
#include <cstddef>
#include <string>
#include "ultramodern/ultramodern.hpp"
#include "ultramodern/input.hpp"
void plat_init();                              // 로그, 시계
std::string plat_dir();                        // 데이터 폴더 (끝에 / 없음)
std::string plat_asset_dir();                  // 롬과 게임 모듈이 있는 곳 (설치형은 프로그램 안)
bool plat_installed();                         // 설치형(NSP)으로 실행 중인가
void plat_commit(const std::string& path);     // 세이브 공간에 쓴 것을 확정
void plat_fatal(const std::string& msg);       // 오류 창
ultramodern::renderer::WindowHandle plat_window();
void plat_pump();                              // 메인 스레드에서 계속 호출
void plat_audio(int16_t* s, size_t n);
size_t plat_audio_left();
void plat_audio_rate(uint32_t hz);
bool plat_pad(uint16_t* b, float* x, float* y);
void plat_rumble(bool on);
std::string plat_cpu();                         // 지난번 호출 뒤로 코어별 사용률
[[noreturn]] void plat_exit();
double ob_now();
extern uint32_t ob_n_dl, ob_n_vi, ob_n_audio;
extern uint8_t* ob_rdram;
uint16_t ob_scene();
void* ob_turbo_hook(const char* bank, int32_t ram, void* f);   // 필드 계산 함수만 바꿔치기
bool ob_turbo_key();                           // 필드 네 배 속도 켜고 끄기. 쓸 수 없는 화면이면 false
void* ob_talk_hook(const char* bank, int32_t ram, void* f);    // 대화창 계산 함수만 바꿔치기
void ob_talk_key(bool held);                   // 누르고 있는 동안 대사 빨리 넘기기
bool ob_talk_on();                             // 대화창이 떠 있거나 이야기 장면인지
uint32_t ob_talk_pages(); std::string ob_talk_stat();
std::string ob_turbo_stat(); void ob_turbo_mark(bool wide);
