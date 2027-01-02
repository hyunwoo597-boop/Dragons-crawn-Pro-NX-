// 기계마다 다른 것. 스위치는 plat_switch.cpp, PC 시험용은 ../test/plat_pc.cpp
#pragma once
#include <string>
#include <vector>
#include "bytes.hpp"
#include "nsp.hpp"
enum Btn : uint32_t { A = 1, B = 2, X = 4, Y = 8, UP = 16, DOWN = 32, LEFT = 64, RIGHT = 128, PLUS = 256, MINUS = 512 };
struct Input { uint32_t down = 0; bool tap = false; int x = 0, y = 0; };
namespace plat {
bool init(std::string& error); void quit();
bool poll(Input& in);                                    // false면 끝내야 한다
void present(const uint32_t* px);                        // 1280x720, 0xAABBGGRR
std::string root(); std::string data();                  // 사용자 폴더, 프로그램 안의 자료
std::vector<std::string> rom_dirs(), key_files();
struct Font { const uint8_t* data; size_t size; int index; }; std::vector<Font> fonts();
int installed(uint64_t tid, std::string& version);       // 1 설치됨, 0 아님, -1 알 수 없음
bool enough_memory(); uint64_t host_title();             // 지금 홈브루를 열고 있는 게임
int64_t free_space(bool nand); void install(const Package& p, const GameInfo& g, bool nand, const Progress& pr);
struct Online { Online(); ~Online(); };                  // 살아 있는 동안 인터넷을 쓸 수 있다. 연결이 없으면 Fail
std::string feed(), self(); void drop_data();            // 업데이트 주소, 이 앱의 파일, 앱 파일을 바꾸기 전에 놓아 주기
bool launch(const std::string& nro, const std::string& rom); bool keyboard(const std::string& head, std::string& text); void busy(bool on);
}
