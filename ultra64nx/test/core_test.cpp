// 웹판 제작기와 결과가 같은지 보는 시험. 사용: core_test nsp 엔진폴더 롬 표지 필터|- 설정|- 키 출력 | patch 패치 원본 출력 | nro 엔진폴더 출력
#include <chrono>
#include <cstdio>
#include "../src/nsp.hpp"
#include "../src/nso.hpp"
#include "../src/patch.hpp"
static Bytes rd(const std::string& p) { FILE* f = fopen(p.c_str(), "rb"); if (!f) { printf("없음 %s\n", p.c_str()); exit(2); } fseek(f, 0, SEEK_END); Bytes b(ftell(f)); rewind(f); if (fread(b.data(), 1, b.size(), f) != b.size()) exit(2); fclose(f); return b; }
static void wr(FILE* f, const Bytes& b) { fwrite(b.data(), 1, b.size(), f); }
static void fixed(uint8_t* d, size_t n) { static uint8_t c = 0; uint8_t h[32]; c++; sha256(&c, 1, h); memcpy(d, h, n); }
int main(int argc, char** a) try {
    const std::string m = argc > 1 ? a[1] : ""; auto t0 = std::chrono::steady_clock::now(); auto sec = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    if (m == "nsp") {
        make_random = fixed; std::string miss; const Bytes k = rd(a[7]), flt = std::string(a[5]) == "-" ? Bytes() : rd(a[5]); std::string conf = a[6]; if (conf == "-") conf = ""; for (auto& c : conf) if (c == ',') c = '\n'; const Keys keys = parse_keys(std::string(k.begin(), k.end()), miss); if (!keys.ok) { printf("키 없음 %s\n", miss.c_str()); return 1; }
        const Bytes main = nso_with_slots(rd(std::string(a[2]) + "/main"), std::string(flt.begin(), flt.end()), conf, argc > 9 ? atoi(a[9]) : 0); const Package p = build_package({0x010E645352570000, "슈퍼로봇대전 64", "루카", "1.4.0"}, rd(a[4]), main, rd(std::string(a[2]) + "/main.npdm"), rd(a[3]), keys, nullptr);
        FILE* f = fopen(a[8], "wb"); wr(f, nsp_head(p)); for (auto* x : nsp_order(p)) wr(f, x->data); fclose(f); printf("NSP %.2f초\n", sec());
    } else if (m == "patch") { const Patched r = patch_apply(rd(a[2]), rd(a[3])); FILE* f = fopen(a[4], "wb"); wr(f, r.data); fclose(f); printf("%s %zu바이트 CRC %08X %s %.2f초\n", patch_kind(rd(a[2])).c_str(), r.data.size(), crc32_of(r.data.data(), r.data.size()), r.exact ? "일치" : "비슷함", sec()); }
    else if (m == "nro") { FILE* f = fopen(a[3], "wb"); wr(f, nso_to_nro(rd(std::string(a[2]) + "/main"), {}, {})); fclose(f); }
    else if (m == "hash") { const uint8_t k[16] = {0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6, 0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c}, in[16] = {0x6b, 0xc1, 0xbe, 0xe2, 0x2e, 0x40, 0x9f, 0x96, 0xe9, 0x3d, 0x7e, 0x11, 0x73, 0x93, 0x17, 0x2a}; uint8_t o[32]; sha256((const uint8_t*)"abc", 3, o);   // 알려진 답 (FIPS-197, FIPS-180)
        uint8_t e[16]; Aes(k).block(in, e); const bool ok = hex(e, 16) == "3ad77bb40d7a3660a89ecaf32466ef97" && hex(o, 32) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" && crc32_of((const uint8_t*)"123456789", 9) == 0xCBF43926; printf("해시와 암호 %s\n", ok ? "맞음" : "틀림"); return !ok; }
    return 0;
} catch (const std::exception& e) { printf("실패: %s\n", e.what()); return 1; }
