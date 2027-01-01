#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
struct Pad { uint16_t b = 0; float x = 0, y = 0; bool on = false; };   // b: N64 버튼 (A 8000, B 4000, Z 2000, Start 1000, 십자 0F00, L 20, R 10, C 0F)
void plat_init();                              // 로그, 세이브 공간
std::string plat_dir();                        // 세이브 폴더 (끝에 / 없음)
std::string plat_data();                       // 지워져도 되는 것 (셰이더, 설정표)
std::string plat_rom();                        // 롬 파일
void plat_commit(const std::string& path);     // 세이브 공간에 쓴 것을 확정
void plat_fatal(const std::string& msg);       // 오류 창
bool plat_window();
bool plat_pump();                              // 버튼과 창 처리. 끝낼 때가 되면 false
void plat_pads(Pad (&p)[4]);
bool plat_fast();                              // 빨리 감기 버튼을 누르고 있는지
void plat_rumble(int port, bool on);
void plat_audio(const int16_t* s, size_t n, unsigned rate);   // 왼쪽, 오른쪽. n은 쌍의 수
double plat_audio_left();                      // 아직 안 나간 소리 (초)
std::string plat_stat();
void plat_exit();
double ob_now();
void host_pak_next();                          // 컨트롤러팩 <-> 진동팩
