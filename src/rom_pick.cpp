// 폴더에서 롬을 찾아 게임 코드가 엔진과 맞는지 확인하고, 실행용 사본(ob64-kr.cache)을 만든다. 사용자 롬은 건드리지 않는다.
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <vector>
#include <string>
#include "plat.hpp"
#define XXH_INLINE_ALL
#include "xxHash/xxhash.h"
#include "rom_ranges.inc"
static bool read_all(const std::string& p, std::vector<uint8_t>& d, std::string& why) {
    FILE* f = fopen(p.c_str(), "rb"); if (!f) { why = "파일을 열 수 없습니다"; return false; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); d.resize(n > 0 ? n : 0); size_t got = 0;
    while (got < d.size()) { size_t want = d.size() - got; if (want > 0x400000) want = 0x400000; size_t r = fread(d.data() + got, 1, want, f); if (!r) break; got += r; }
    fclose(f); if (got != d.size()) { why = "파일을 끝까지 읽지 못했습니다 (" + std::to_string(got) + "/" + std::to_string(d.size()) + ")"; return false; }
    return true;
}
static bool write_all(const std::string& p, const std::vector<uint8_t>& d) {
    remove(p.c_str()); FILE* f = fopen(p.c_str(), "wb"); if (!f) return false; size_t w = 0;
    while (w < d.size()) { size_t n = d.size() - w; if (n > 0x400000) n = 0x400000; size_t r = fwrite(d.data() + w, 1, n, f); if (!r) break; w += r; }
    return fclose(f) == 0 && w == d.size();
}
static int normalize(std::vector<uint8_t>& d) {
    if (d.size() < 0x1000) return -1; d.resize((d.size() + 3) & ~size_t(3)); uint32_t m = d[0] << 24 | d[1] << 16 | d[2] << 8 | d[3];
    if (m == 0x80371240) return 0;
    if (m == 0x37804012) { for (size_t i = 0; i < d.size(); i += 2) std::swap(d[i], d[i + 1]); return 1; }
    if (m == 0x40123780) { for (size_t i = 0; i < d.size(); i += 4) { std::swap(d[i], d[i + 3]); std::swap(d[i + 1], d[i + 2]); } return 2; }
    return -1;
}
bool ob_pick_rom(const std::string& dir, uint64_t& hash_out) {
    std::error_code ec; std::string best; int best_bad = 1000; bool any = false;
    for (auto& e : std::filesystem::directory_iterator(dir, ec)) {
        std::string p = e.path().string(), name = e.path().filename().string(), x = e.path().extension().string(); for (auto& c : x) c = tolower(c);
        if (x != ".z64" && x != ".n64" && x != ".v64") continue;
        any = true; std::vector<uint8_t> d; std::string why; int bad = 999;
        if (read_all(p, d, why)) {
            char id[96]; int order = normalize(d);
            if (order < 0) { snprintf(id, sizeof id, "N64 롬이 아닙니다 (%zu바이트)", d.size()); why = id; }
            else {
                uint64_t h = XXH3_64bits(d.data(), d.size()); std::string diff; bad = 0; int total = 0;
                for (auto& r : rom_ranges) { total++; if (r.end > d.size() || XXH3_64bits(d.data() + r.start, r.end - r.start) != r.hash) { bad++; diff += std::string(" ") + r.name; } }
                printf("[롬] %s 크기=%zu 순서=%d ID=%.4s 버전=%d CRC=%02X%02X%02X%02X 지문=%016llX 다른 코드=%d/%d%s\n", name.c_str(), d.size(), order, (const char*)&d[0x3B], d[0x3F], d[0x10], d[0x11], d[0x12], d[0x13], (unsigned long long)h, bad, total, diff.c_str());
                if (!bad) {
                    const std::string cache = dir + "/ob64-kr.cache", tag = cache + ".txt"; char want[20], have[20] = {0}; snprintf(want, sizeof want, "%016llX", (unsigned long long)h);
                    if (FILE* t = fopen(tag.c_str(), "r")) { if (fread(have, 1, 16, t) != 16) have[0] = 0; fclose(t); }
                    if (strcmp(want, have) || std::filesystem::file_size(cache, ec) != d.size()) {
                        printf("[롬] 실행용 사본 만드는 중\n"); remove(tag.c_str());
                        if (!write_all(cache, d)) { plat_fatal("SD카드에 실행용 파일을 만들지 못했습니다.\n남은 용량(40MB 이상)을 확인해 주세요."); return false; }
                        if (FILE* t = fopen(tag.c_str(), "w")) { fputs(want, t); fclose(t); }
                    }
                    hash_out = h; return true;
                }
                char t[200]; snprintf(t, sizeof t, "크기 %.1fMB, ID %.4s, 버전 %d\n게임 코드 %d곳 중 %d곳이 다릅니다", d.size() / 1048576.0, (const char*)&d[0x3B], d[0x3F], total, bad); why = t;
            }
        }
        printf("[롬] 사용 못 함: %s: %s\n", name.c_str(), why.c_str());
        if (bad < best_bad) { best_bad = bad; best = name + "\n" + why; }
    }
    plat_fatal(any ? "이 롬은 쓸 수 없습니다.\n\n" + best : "롬 파일이 없습니다.\n한글판 롬(.z64)을 switch/ob64kr 폴더에 넣어 주세요.");
    return false;
}
