#pragma once
#include <cstdint>
#include <cstddef>
#include <string>
#include "ultramodern/ultramodern.hpp"
#include "ultramodern/input.hpp"
void plat_init();                              // 로그, 시계
std::string plat_dir();                        // 데이터 폴더 (끝에 / 없음)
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
