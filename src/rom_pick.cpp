// 폴더에서 롬을 찾아 게임 코드가 엔진과 맞는지 확인하고 메모리에 올려 둔다. 사용자 롬은 건드리지 않는다.
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <sys/stat.h>
#include <vector>
#include <string>
#include "plat.hpp"
#define XXH_INLINE_ALL
#include "xxHash/xxhash.h"
#include "live.hpp"
#include "rom_ranges.inc"
static bool read_all(const std::string& p, std::vector<uint8_t>& d, std::string& why) {
    FILE* f = fopen(p.c_str(), "rb"); if (!f) { why = "파일을 열 수 없습니다"; return false; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); d.resize(n > 0 ? n : 0); size_t got = 0;
    while (got < d.size()) { size_t want = d.size() - got; if (want > 0x400000) want = 0x400000; size_t r = fread(d.data() + got, 1, want, f); if (!r) break; got += r; }
    fclose(f); if (got != d.size()) { why = "파일을 끝까지 읽지 못했습니다 (" + std::to_string(got) + "/" + std::to_string(d.size()) + ")"; return false; }
    return true;
}
static int normalize(std::vector<uint8_t>& d) {
    if (d.size() < 0x1000) return -1; d.resize((d.size() + 3) & ~size_t(3)); uint32_t m = d[0] << 24 | d[1] << 16 | d[2] << 8 | d[3];
    if (m == 0x80371240) return 0;
    if (m == 0x37804012) { for (size_t i = 0; i < d.size(); i += 2) std::swap(d[i], d[i + 1]); return 1; }
    if (m == 0x40123780) { for (size_t i = 0; i < d.size(); i += 4) { std::swap(d[i], d[i + 3]); std::swap(d[i + 1], d[i + 2]); } return 2; }
    return -1;
}
static std::vector<uint8_t> g_rom;
int ob_title_clean(uint8_t* rom, size_t n); bool ob_bubble_fix(uint8_t* rom, size_t n); struct OptionSlot { char mark[16]; unsigned flags, spare[3]; }; extern "C" volatile OptionSlot ob_option_slot;
static void options(bool live) {   // 메모리에 올린 롬만 고친다: 말풍선 잘림 고치기, 제작기에서 고른 설정 (한글판일 때만)
    if (live && !getenv("OB_NOFIX")) printf("[롬] 말풍선 자리 고침: %s\n", ob_bubble_fix(g_rom.data(), g_rom.size()) ? "예" : "코드가 달라 그대로 둠");
    static const uint8_t ko[] = {6, 0xd4, 0x66, 0xe4, 0xd0, 0xac, 0xd4, 0x78}; unsigned f = ob_option_slot.flags;
#ifndef __SWITCH__
    if (getenv("OB_TITLE")) f |= 1;
#endif
    if (!(f & 1)) return; for (size_t i = 0; i < sizeof ko; i++) if (g_rom[live_patched[i]] != ko[i]) return;
    printf("[롬] 타이틀 표기 지움: %d\n", ob_title_clean(g_rom.data(), g_rom.size()));
}
const std::vector<uint8_t>& ob_rom_ref() { return g_rom; }
bool ob_have_rom() { return !g_rom.empty(); }
bool ob_take_rom(std::vector<uint8_t>& d) { if (g_rom.empty()) return false; d = std::move(g_rom); g_rom.clear(); return true; }
static int check(const std::vector<uint8_t>& d, bool any, int& total, std::string& diff) {     // any = 일본판 원본도 받는다 (기기에서 변환할 때)
    if (any) return live_check(d.data(), d.size(), total, diff);
    int bad = 0; total = 0;
    auto one = [&](const RomRange& r) {
        total++; bool ok = r.end <= d.size();
        if (ok) ok = XXH3_64bits(d.data() + r.start, r.end - r.start) == r.hash;
        if (!ok) { bad++; diff += std::string(" ") + r.name; } };
    for (auto& r : rom_ranges) one(r);
    return bad;
}
static std::vector<std::filesystem::path> candidates(const std::string& p) {     // 폴더면 그 안의 파일들, 파일이면 그것 하나 (울트라64NX가 고른 롬)
    std::error_code ec; std::vector<std::filesystem::path> v; struct stat s; if (!stat(p.c_str(), &s) && S_ISREG(s.st_mode)) return {p};
    for (auto& e : std::filesystem::directory_iterator(p.back() == ':' ? p + "/" : p, ec)) v.push_back(e.path()); return v;
}
bool ob_pick_rom(const std::string& dir, uint64_t& hash_out, bool any_ver) {
    std::error_code ec; std::string best; int best_bad = 1000; bool any = false;
    for (auto& e : candidates(dir)) {
        std::string p = e.string(), name = e.filename().string(), x = e.extension().string(); for (auto& c : x) c = tolower(c);
        if (x != ".z64" && x != ".n64" && x != ".v64") continue;
        any = true; std::vector<uint8_t> d; std::string why; int bad = 999;
        if (read_all(p, d, why)) {
            char id[96]; int order = normalize(d);
            if (order < 0) { snprintf(id, sizeof id, "N64 롬이 아닙니다 (%zu바이트)", d.size()); why = id; }
            else {
                uint64_t h = XXH3_64bits(d.data(), d.size()); std::string diff; int total = 0; bad = check(d, any_ver, total, diff);
                printf("[롬] %s 크기=%zu 순서=%d ID=%.4s 버전=%d CRC=%02X%02X%02X%02X 지문=%016llX 다른 코드=%d/%d%s\n", name.c_str(), d.size(), order, (const char*)&d[0x3B], d[0x3F], d[0x10], d[0x11], d[0x12], d[0x13], (unsigned long long)h, bad, total, diff.c_str());
                // 기기에서 바꿀 때는 코드가 조금 다른 판(카트리지판, 새 패치)도 받는다. 열에 하나 넘게 다르면 다른 게임이거나 다른 판이다
                if (!bad || (any_ver && !memcmp(&d[0x3B], "NOBJ", 4) && bad * 10 <= total)) {
                    g_rom = std::move(d); options(any_ver); std::filesystem::remove(dir + "/ob64-kr.cache", ec); std::filesystem::remove(dir + "/ob64-kr.cache.txt", ec);   // 예전 판이 만든 사본 정리
                    hash_out = h; return true;
                }
                char t[200]; snprintf(t, sizeof t, "크기 %.1fMB, ID %.4s, 버전 %d\n게임 코드 %d곳 중 %d곳이 다릅니다", d.size() / 1048576.0, (const char*)&d[0x3B], d[0x3F], total, bad); why = t; if (bad == 1 && !any_ver) why += "\n1.5판이 아닌 예전 한글판입니다";
            }
        }
        printf("[롬] 사용 못 함: %s: %s\n", name.c_str(), why.c_str());
        if (bad < best_bad) { best_bad = bad; best = name + "\n" + why; }
    }
    plat_fatal(any ? "이 롬은 쓸 수 없습니다.\n\n" + best : plat_installed() ? "설치된 파일에 롬이 없습니다.\nNSP를 다시 만들어 주세요." : "롬 파일이 없습니다.\n한글판 롬(.z64)을 switch/ob64kr 폴더에 넣어 주세요.");
    return false;
}
