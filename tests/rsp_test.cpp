// 소리 처리기 변환 시험: 무작위 프로그램을 돌려 결과의 요약값을 낸다. x86-64와 ARM64에서 같은 값이 나와야 한다.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>
#include <cstdint>
int live_rsp_test(const uint8_t* text, int size, uint8_t* rdram, uint8_t* state, size_t& n, std::string& err);
alignas(16) uint8_t dmem[0x1000]; uint16_t rspReciprocals[512], rspInverseSquareRoots[512];
static uint64_t S; static uint32_t rnd() { S = S * 6364136223846793005ull + 1442695040888963407ull; return S >> 33; } static uint32_t R(uint32_t n) { return rnd() % n; }
int main(int argc, char** argv) {
    int n = argc > 1 ? atoi(argv[1]) : 2000, bad = 0; uint8_t* ram = (uint8_t*)calloc(64 << 20, 1); uint64_t all = 0; bool each = argc > 2;
    static const int vf[] = {0x00, 0x04, 0x05, 0x06, 0x07, 0x08, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x11, 0x14, 0x20, 0x23, 0x28, 0x2C, 0x2A, 0x27, 0x13, 0x15, 0x21, 0x22, 0x29, 0x2B, 0x2D};
    // 명령 하나씩: 어느 명령이 기계마다 다른지 찾는다
    for (int fn : vf) { uint64_t h = 1469598103934665603ull; for (int q = 0; q < 640; q++) { S = fn * 7919ull + q * 104729ull; for (int i = 0; i < 4; i++) rnd(); std::vector<uint8_t> t; for (uint32_t w : {18u << 26 | 1u << 25 | (uint32_t)(q & 15) << 21 | R(32) << 16 | R(32) << 11 | R(32) << 6 | (uint32_t)fn, 13u}) for (int b = 24; b >= 0; b -= 8) t.push_back(w >> b);
        std::vector<uint8_t> st(4096); for (int i = 0; i < 512; i++) st[i] = R(4) ? rnd() : R(2) ? 0xFF : 0; for (int i = 512; i < 512 + 48; i++) st[i] = rnd(); for (int i = 560; i < 640; i += 2) st[i] = st[i + 1] = R(2) ? 0xFF : 0; size_t sz = 640; std::string err; live_rsp_test(t.data(), t.size(), ram, st.data(), sz, err); for (int i = 0; i < 640; i++) h = (h ^ st[i]) * 1099511628211ull; } printf("명령 %02X %016llX\n", fn, (unsigned long long)h); }
    for (int k = 0; k < n; k++) {
        S = k * 1000003ull + 99; for (int i = 0; i < 4; i++) rnd(); std::vector<uint32_t> c;
        auto simple = [&]() -> uint32_t { int d = 1 + R(20), s = R(21), t = R(21); switch (R(12)) {
            case 0: return s << 21 | t << 16 | d << 11 | (int[]){32, 34, 36, 37, 38, 39, 42, 43, 4, 6, 7}[R(11)]; case 1: return t << 16 | d << 11 | R(32) << 6 | (int[]){0, 2, 3}[R(3)]; case 2: return (uint32_t)(int[]){8, 9, 10, 11, 12, 13, 14, 15}[R(8)] << 26 | s << 21 | d << 16 | (rnd() & 0xFFFF);
            case 3: return (uint32_t)(int[]){32, 33, 35, 36, 37}[R(5)] << 26 | s << 21 | d << 16 | R(0x1000); case 4: return (uint32_t)(int[]){40, 41, 43}[R(3)] << 26 | s << 21 | t << 16 | R(0x1000);
            case 5: { static const int o[] = {1, 2, 3, 4, 4, 5}; int q = o[R(6)]; return 50u << 26 | s << 21 | R(32) << 16 | q << 11 | (q == 4 || q == 5 ? 0 : q == 1 ? R(8) * 2 : q == 2 ? R(4) * 4 : R(2) * 8) << 7 | R(128); } case 6: { static const int o[] = {1, 2, 3, 4, 4}; int q = o[R(5)]; return 58u << 26 | s << 21 | R(32) << 16 | q << 11 | (q == 4 ? 0 : q == 1 ? R(8) * 2 : q == 2 ? R(4) * 4 : R(2) * 8) << 7 | R(128); }
            case 7: return 18u << 26 | (R(2) ? 4 : 0) << 21 | d << 16 | R(32) << 11 | R(8) * 2 << 7; default: return 18u << 26 | 1u << 25 | R(16) << 21 | R(32) << 16 | R(32) << 11 | R(32) << 6 | vf[R(sizeof vf / sizeof *vf)]; } };
        int len = 20 + R(80); size_t safe = 0; for (int i = 0; i < len; i++) { if (R(8) == 0 && i + 6 < len) { int o = 2 + R(4); safe = std::max(safe, c.size() + o + 2); uint32_t s = R(21), t = R(21); c.push_back((uint32_t[]){4u << 26 | s << 21 | t << 16, 5u << 26 | s << 21 | t << 16, 6u << 26 | s << 21, 7u << 26 | s << 21, 1u << 26 | s << 21, 1u << 26 | s << 21 | 1 << 16}[R(6)] | o); c.push_back(simple()); i++; } else if (R(20) == 0 && i + 6 < len && c.size() >= safe) { uint32_t to = 0x1080 + (c.size() + 4) * 4; c.push_back(13u << 26 | 0 << 21 | 25 << 16 | to); c.push_back(25 << 21 | 8); c.push_back(simple()); c.push_back(simple()); i += 3; } else c.push_back(simple()); }
        for (int i = 0; i < 8; i++) c.push_back(0); c.push_back(13); std::vector<uint8_t> t; for (uint32_t w : c) for (int q = 24; q >= 0; q -= 8) t.push_back(w >> q);
        for (auto& x : dmem) x = rnd(); std::vector<uint8_t> st(4096); for (int i = 0; i < 512; i++) st[i] = rnd(); size_t sz = 512; std::string err; int r = live_rsp_test(t.data(), t.size(), ram, st.data(), sz, err);
        if (r != 1) { bad++; if (bad < 5) printf("#%d 끝 %d %s\n", k, r, err.c_str()); continue; } uint64_t h = 1469598103934665603ull; for (int i = 0; i < 4096; i++) h = (h ^ dmem[i]) * 1099511628211ull; for (int i = 0; i < 512; i++) h = (h ^ st[i]) * 1099511628211ull; if (each) printf("%d %016llX\n", k, (unsigned long long)h); all = all * 31 + h;
    }
    printf("소리 처리기 시험 %d 실패 %d 요약 %016llX\n", n, bad, (unsigned long long)all); return bad != 0;
}
