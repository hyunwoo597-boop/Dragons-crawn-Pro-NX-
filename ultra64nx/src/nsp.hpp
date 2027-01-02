// 설치할 게임(NCA 셋과 NSP) 만들기. 형식은 웹판 제작기(nsptool/nsp.js)와 같고, 같은 재료면 결과도 한 바이트까지 같다
#pragma once
#include <array>
#include "bytes.hpp"
struct Keys { uint8_t header[32], area[16]; bool ok = false; };
Keys parse_keys(const std::string& text, std::string& missing);      // 사용자의 prod.keys에서 두 개만 읽는다
struct GameInfo { uint64_t tid; std::string title, author, version; };
struct Nca { Bytes data; uint8_t hash[32]; uint8_t type; std::string name() const { return hex(hash, 16) + (type ? ".nca" : ".cnmt.nca"); } };
struct Package { Nca prog, control, meta; };
extern void (*make_random)(uint8_t* d, size_t n);
constexpr uint32_t SAVE_SIZE = 0x400000, JOURNAL_SIZE = 0x100000;    // 사용자별 세이브 공간 (엔진의 nsp_env.cpp와 같은 값)
Package build_package(const GameInfo& g, const Bytes& icon, const Bytes& main, const Bytes& npdm, const Bytes& rom, const Keys& keys, const Progress& progress);
std::array<const Nca*, 3> nsp_order(const Package& p);
Bytes nsp_head(const Package& p);                                    // NSP 파일의 머리말. 그 뒤에 nsp_order 차례로 이어 쓴다
Bytes make_nacp(const GameInfo& g);
