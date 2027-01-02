// 패치 적용: xdelta3(VCDIFF, LZMA 보조 압축), BPS, IPS. 웹판 제작기의 nsptool/patch.js와 같은 일을 한다
#pragma once
#include "bytes.hpp"
std::string patch_kind(const Bytes& p);                 // "xdelta", "bps", "ips" 또는 빈 글
bool patch_source(const Bytes& p, uint64_t& size, uint32_t& crc);      // BPS에 적힌 원본의 크기와 검사값
struct Patched { Bytes data; bool exact; };             // exact가 아니면 원본이 기준 롬과 조금 다르다 (쓸지는 부르는 쪽이 정한다)
Patched patch_apply(const Bytes& p, const Bytes& src);  // 맞지 않으면 Fail을 던진다
bool rom_header_ok(const Bytes& d);                     // 롬 머리에 적힌 검사값(시작 1MB)이 맞는가
