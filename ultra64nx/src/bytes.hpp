// 바이트 다루기, 해시, 암호. 스위치와 PC에서 같은 코드가 돈다 (PC에서 시험한 것이 그대로 기기에서 돈다)
#pragma once
#include <cstdint>
#include <cstring>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
using Bytes = std::vector<uint8_t>;
using Progress = std::function<void(float)>;
struct Fail : std::runtime_error { using std::runtime_error::runtime_error; };   // 사용자에게 그대로 보여 줄 까닭
inline void p16(uint8_t* d, uint16_t v) { memcpy(d, &v, 2); }
inline void p32(uint8_t* d, uint32_t v) { memcpy(d, &v, 4); }
inline void p64(uint8_t* d, uint64_t v) { memcpy(d, &v, 8); }
inline uint32_t g32(const uint8_t* d) { uint32_t v; memcpy(&v, d, 4); return v; }
inline uint64_t g64(const uint8_t* d) { uint64_t v; memcpy(&v, d, 8); return v; }
inline uint32_t be32(const uint8_t* d) { return __builtin_bswap32(g32(d)); }
inline void pbe32(uint8_t* d, uint32_t v) { p32(d, __builtin_bswap32(v)); }
inline uint64_t align(uint64_t v, uint64_t a) { return (v + a - 1) / a * a; }
std::string hex(const uint8_t* d, size_t n);
uint32_t crc32_of(const uint8_t* d, size_t n);

class Sha {
public:
    Sha(); void update(const uint8_t* d, size_t n); void digest(uint8_t out[32]);
private:
    uint32_t h[8]; uint64_t n = 0; uint8_t tail[64]; size_t k = 0;
};
void sha256(const uint8_t* d, size_t n, uint8_t out[32]);

struct Aes { uint32_t w[44]; explicit Aes(const uint8_t key[16]); void block(const uint8_t in[16], uint8_t out[16]) const; };
void aes_ctr(const Aes& a, uint64_t at, uint8_t* d, size_t n);      // at: 파일 안의 위치 (16의 배수)
void aes_xts(const uint8_t key[32], uint8_t* d, size_t n);          // NCA 머리말: 0x200마다 한 구역, 구역 번호는 빅엔디언
