#include "nso.hpp"
static Bytes lz4(const uint8_t* d, size_t n, size_t size) {
    Bytes o(size); size_t p = 0, q = 0; auto bad = [] { throw Fail("엔진 파일을 풀지 못했습니다"); }; auto more = [&](size_t v) { if (v == 15) { int c; do { if (p >= n) bad(); c = d[p++]; v += c; } while (c == 255); } return v; };
    while (p < n) { const int t = d[p++]; size_t k = more(t >> 4); if (p + k > n || q + k > size) bad(); memcpy(&o[q], d + p, k); p += k; q += k; if (p >= n) break; if (p + 2 > n) bad(); const size_t back = d[p] | d[p + 1] << 8; p += 2; k = more(t & 15) + 4; if (!back || back > q || q + k > size) bad(); for (; k--; q++) o[q] = o[q - back]; }
    if (q != size) bad(); return o;
}
struct Seg { uint32_t file, mem, size, packed; bool z; };
static Seg seg(const Bytes& m, int i) { return {g32(&m[0x10 + i * 16]), g32(&m[0x14 + i * 16]), g32(&m[0x18 + i * 16]), g32(&m[0x60 + i * 4]), bool(g32(&m[0xC]) >> i & 1)}; }
static Bytes unpack(const Bytes& m, const Seg& s) { const size_t n = s.z ? s.packed : s.size; if (m.size() < 0x100 || s.file + n > m.size()) throw Fail("엔진 파일이 손상됐습니다"); return s.z ? lz4(&m[s.file], n, s.size) : Bytes(m.begin() + s.file, m.begin() + s.file + n); }
static void check(const Bytes& m) { if (m.size() < 0x100 || memcmp(&m[0], "NSO0", 4)) throw Fail("엔진 파일이 손상됐습니다"); }
static size_t find(const Bytes& b, const char* mark) { for (size_t i = 0; i + 32 <= b.size(); i += 16) if (!memcmp(&b[i], mark, 16)) return i; throw Fail("이 엔진에는 설정을 넣을 자리가 없습니다"); }
Bytes nso_with_slots(const Bytes& m, const std::string& filter, const std::string& conf, uint32_t flags) {
    if (filter.empty() && conf.empty() && !flags) return m; check(m); const Seg s = seg(m, 2); Bytes b = unpack(m, s);
    auto put = [&](const char* mark, const std::string& d, const char* what) { const size_t i = find(b, mark), cap = g32(&b[i + 16]); if (d.size() > cap || i + 24 + cap > b.size()) throw Fail(std::string(what) + " 너무 큽니다"); p32(&b[i + 20], d.size()); memset(&b[i + 24], 0, cap); memcpy(&b[i + 24], d.data(), d.size()); };
    if (!filter.empty()) put("OB64FILTERSLOT1", filter, "필터 파일이"); if (!conf.empty()) put("OB64CONFIGSLOT1", conf, "설정이"); if (flags) p32(&b[find(b, "OB64OPTIONSLOT1") + 16], flags);
    Bytes o(m.begin(), m.begin() + s.file); o.insert(o.end(), b.begin(), b.end()); p32(&o[0xC], g32(&m[0xC]) & ~4u); p32(&o[0x68], s.size); sha256(&b[0], b.size(), &o[0xE0]); return o;     // 마지막 구역만 풀어서 압축하지 않은 채로 다시 넣고 확인값을 고친다
}
Bytes nso_to_nro(const Bytes& m, const Bytes& icon, const Bytes& nacp) {     // 같은 코드라 머리말과 자리만 바꾸면 된다
    check(m); Bytes o; uint32_t at[3], len[3];
    for (int i = 0; i < 3; i++) { const Seg s = seg(m, i); const Bytes b = unpack(m, s); if (s.mem < o.size() || s.mem & 0xFFF) throw Fail("엔진 파일의 배치가 이상합니다"); o.resize(s.mem); o.insert(o.end(), b.begin(), b.end()); o.resize(align(o.size(), 0x1000)); at[i] = s.mem; }
    for (int i = 0; i < 3; i++) len[i] = (i < 2 ? at[i + 1] : uint32_t(o.size())) - at[i]; const uint32_t size = uint32_t(o.size()), bss = uint32_t(align(uint64_t(g32(&m[0x34])) + g32(&m[0x38]) + g32(&m[0x3C]), 0x1000)) - size;
    memset(&o[0x10], 0, 0x70); memcpy(&o[0x10], "NRO0", 4); p32(&o[0x18], size); for (int i = 0; i < 3; i++) { p32(&o[0x20 + i * 8], at[i]); p32(&o[0x24 + i * 8], len[i]); } p32(&o[0x38], bss); memcpy(&o[0x40], &m[0x40], 0x20);
    Bytes a(0x38); memcpy(&a[0], "ASET", 4); p64(&a[8], 0x38); p64(&a[0x10], icon.size()); p64(&a[0x18], 0x38 + icon.size()); p64(&a[0x20], nacp.size()); p64(&a[0x28], 0x38 + icon.size() + nacp.size()); p64(&a[0x30], 0); o.insert(o.end(), a.begin(), a.end()); o.insert(o.end(), icon.begin(), icon.end()); o.insert(o.end(), nacp.begin(), nacp.end()); return o;
}
Bytes nro_new_code(const Bytes& base, const Bytes& mine) {
    struct Part { size_t at, n; }; auto body = [](const Bytes& f) { const size_t n = f.size() > 0x80 && !memcmp(&f[0x10], "NRO0", 4) ? g32(&f[0x18]) : 0; if (!n || f.size() < n + 0x38 || memcmp(&f[n], "ASET", 4)) throw Fail("앱 파일이 이상합니다."); return n; };
    auto part = [](const Bytes& f, size_t n, int k) { const uint64_t a = g64(&f[n + 8 + k * 16]), s = g64(&f[n + 16 + k * 16]); if (a > f.size() || s > f.size() || n + a + s > f.size()) throw Fail("앱 파일이 이상합니다."); return Part{size_t(n + a), size_t(s)}; };
    const size_t b = body(base), m = body(mine); const Part icon = part(mine, m, 0), nacp = part(base, b, 1), data = part(mine, m, 2); if (!data.n || nacp.n != 0x4000) throw Fail("앱 파일이 이상합니다."); const size_t at = align(0x38 + icon.n + nacp.n, 16);
    Bytes o(base.begin(), base.begin() + b); o.resize(b + at); uint8_t* h = &o[b]; memcpy(h, "ASET", 4); p64(h + 8, 0x38); p64(h + 16, icon.n); p64(h + 24, 0x38 + icon.n); p64(h + 32, nacp.n); p64(h + 40, at); p64(h + 48, data.n); memcpy(h + 0x38, &mine[icon.at], icon.n); memcpy(h + 0x38 + icon.n, &base[nacp.at], nacp.n); o.insert(o.end(), mine.begin() + data.at, mine.begin() + data.at + data.n); return o;
}
