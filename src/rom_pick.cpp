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
#include "game.hpp"
__attribute__((weak)) void game_rom_expand(const std::vector<uint8_t>&, std::vector<uint8_t>&) {}      // 게임 코드가 압축되어 있으면 풀어서 따로 만든다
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
static std::vector<uint8_t> g_rom, g_code;
const std::vector<uint8_t>& ob_rom_ref() { return g_rom; }
const std::vector<uint8_t>& ob_code_ref() { return g_code.empty() ? g_rom : g_code; }     // 기계어로 바꿀 코드. 압축을 푼 게임은 카트리지와 다르다
void ob_code_free() { std::vector<uint8_t>().swap(g_code); }
bool ob_have_rom() { return !g_rom.empty(); }
bool ob_take_rom(std::vector<uint8_t>& d) { if (g_rom.empty()) return false; d = std::move(g_rom); g_rom.clear(); return true; }
static std::vector<std::filesystem::path> candidates(const std::string& p) {     // 폴더면 그 안의 파일들, 파일이면 그것 하나 (울트라64NX가 고른 롬)
    std::error_code ec; std::vector<std::filesystem::path> v; struct stat s; if (!stat(p.c_str(), &s) && S_ISREG(s.st_mode)) return {p};
    for (auto& e : std::filesystem::directory_iterator(p.back() == ':' ? p + "/" : p, ec)) v.push_back(e.path()); return v;
}
bool ob_pick_rom(const std::string& dir, uint64_t& hash_out) {
    std::error_code ec; std::string best; int best_bad = 1000000; bool any = false;
    for (auto& e : candidates(dir)) {
        std::string p = e.string(), name = e.filename().string(), x = e.extension().string(); for (auto& c : x) c = tolower(c);
        if (x != ".z64" && x != ".n64" && x != ".v64") continue;
        any = true; std::vector<uint8_t> d; std::string why; int bad = 999999;
        if (read_all(p, d, why)) {
            char id[160]; int order = normalize(d);
            if (order < 0) { snprintf(id, sizeof id, "N64 롬이 아닙니다 (%zu바이트)", d.size()); why = id; }
            else {
                uint64_t h = XXH3_64bits(d.data(), d.size()); std::string diff; int total = 0; std::vector<uint8_t> code; if (!memcmp(&d[0x3B], game.rom_code, 4)) game_rom_expand(d, code);
                const auto& cr = code.empty() ? d : code; bad = live_check(cr.data(), cr.size(), total, diff);
                printf("[롬] %s 크기=%zu 순서=%d ID=%.4s 버전=%d CRC=%02X%02X%02X%02X 지문=%016llX 다른 코드=%d/%d%s\n", name.c_str(), d.size(), order, (const char*)&d[0x3B], d[0x3F], d[0x10], d[0x11], d[0x12], d[0x13], (unsigned long long)h, bad, total, diff.c_str());
                // 코드가 조금 다른 판(번역 패치)도 받는다. 열에 하나 넘게 다르면 다른 게임이거나 다른 판이다
                if (!memcmp(&d[0x3B], game.rom_code, 4) && bad * 10 <= total) { game_rom_ready(d, true); g_rom = std::move(d); g_code = std::move(code); hash_out = XXH3_64bits(g_rom.data(), g_rom.size()); return true; }
                snprintf(id, sizeof id, "크기 %.1fMB, ID %.4s, 버전 %d\n게임 코드 %d곳 중 %d곳이 다릅니다", d.size() / 1048576.0, (const char*)&d[0x3B], d[0x3F], total, bad); why = id;
            }
        }
        printf("[롬] 사용 못 함: %s: %s\n", name.c_str(), why.c_str());
        if (bad < best_bad) { best_bad = bad; best = name + "\n" + why; }
    }
    plat_fatal(any ? "이 롬은 쓸 수 없습니다.\n\n" + best : plat_installed() ? "설치된 파일에 롬이 없습니다.\nNSP를 다시 만들어 주세요." : std::string("롬 파일이 없습니다.\n롬(.z64)을 switch/") + game.folder + " 폴더에 넣어 주세요.");
    return false;
}
