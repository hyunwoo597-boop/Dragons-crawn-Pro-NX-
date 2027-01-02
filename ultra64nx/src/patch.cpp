#include <algorithm>
#include <array>
#include "patch.hpp"
constexpr size_t LIMIT = 0x4000000;      // 64MB보다 큰 N64 롬은 없다
[[noreturn]] static void bad() { throw Fail("패치 파일이 손상됐습니다"); }
namespace {
// ---- xz 흐름 풀기. 구역마다 끊겨 들어오지만 한 흐름이라 모두 이어 붙인 것을 받는다 (끝맺음이 없어도 된다) ----
class Xz {
public:
    Xz(const Bytes& in, size_t total) : b(in), o(total) {
        static const uint8_t magic[6] = {0xfd, '7', 'z', 'X', 'Z', 0}; if (b.size() < 24 || memcmp(&b[0], magic, 6)) bad(); p = 12 + (b[12] + 1) * 4; LP.resize(0x3000); bool state = false;
        while (n < total) {
            const int c = u8(); if (!c) bad();
            if (c < 0x80) { if (c > 2) bad(); size_t k = u8() << 8; k += u8() + 1; if (n + k > total || p + k > b.size()) bad(); if (c == 1) base = n; memcpy(&o[n], &b[p], k); n += k; p += k; continue; }
            size_t k = size_t(c & 31) << 16; k += u8() << 8; k += u8() + 1; size_t z = u8() << 8; z += u8() + 1; const int f = c >> 5 & 3; if (f == 3) base = n;
            if (f >= 2) { int v = u8(); if (v >= 225) bad(); pb = v / 45; v %= 45; lp = v / 9; lc = v % 9; if (lc + lp > 4) bad(); } if (f) { reset(); state = true; } if (!state || n + k > total || p + z > b.size() || z < 5) bad();
            const size_t e = p + z; range = ~0u; code = be32(&b[p + 1]); p += 5; chunk(n + k); norm(); if (p != e) bad();
        }
    }
    Bytes take() { return std::move(o); }
private:
    using P = uint16_t; struct Len { P c[2], lo[128], mid[128], hi[256]; };
    const Bytes& b; Bytes o; size_t p = 0, n = 0, base = 0; std::vector<P> LP; int lc = 0, lp = 0, pb = 0, st = 0; uint32_t r0 = 0, r1 = 0, r2 = 0, r3 = 0, range = 0, code = 0;
    P M[192], R[12], R0[12], R1[12], R2[12], RL[192], SL[4][64], SP[128], AL[16]; Len LN, RN;
    int u8() { if (p >= b.size()) bad(); return b[p++]; }
    template <class T> static void fill(T& t) { std::fill_n(reinterpret_cast<P*>(&t), sizeof t / sizeof(P), P(1024)); }
    void reset() { std::fill(LP.begin(), LP.end(), P(1024)); fill(M); fill(R); fill(R0); fill(R1); fill(R2); fill(RL); fill(SL); fill(SP); fill(AL); fill(LN); fill(RN); st = 0; r0 = r1 = r2 = r3 = 0; }
    void norm() { if (range < 0x1000000) { range <<= 8; code = code << 8 | u8(); } }
    int bit(P& v) { norm(); const uint32_t x = (range >> 11) * v; if (code < x) { range = x; v = P(v + ((2048 - v) >> 5)); return 0; } range -= x; code -= x; v = P(v - (v >> 5)); return 1; }
    uint32_t tree(P* T, int k) { uint32_t m = 1; for (int i = 0; i < k; i++) m = m << 1 | bit(T[m]); return m - (1u << k); }
    uint32_t rtree(P* T, int k) { uint32_t m = 1, v = 0; for (int i = 0; i < k; i++) { const uint32_t c = bit(T[m]); m = m << 1 | c; v |= c << i; } return v; }
    uint32_t direct(int k) { uint32_t v = 0; while (k--) { norm(); range >>= 1; if (code >= range) { code -= range; v = v << 1 | 1; } else v <<= 1; } return v; }
    uint32_t length(Len& L, int ps) { return bit(L.c[0]) ? bit(L.c[1]) ? 18 + tree(L.hi, 8) : 10 + tree(L.mid + (ps << 3), 3) : 2 + tree(L.lo + (ps << 3), 3); }
    void chunk(size_t end) {
        while (n < end) {
            const int ps = int(n - base) & ((1 << pb) - 1);
            if (!bit(M[st * 16 + ps])) {
                const int prev = n > base ? o[n - 1] : 0; P* t = &LP[0x300 * (((int(n - base) & ((1 << lp) - 1)) << lc) + (prev >> (8 - lc)))]; uint32_t m = 1;
                if (st >= 7) { uint32_t q = o[n - r0 - 1]; do { const uint32_t mb = q >> 7 & 1; q <<= 1; const uint32_t c = bit(t[((1 + mb) << 8) + m]); m = m << 1 | c; if (mb != c) break; } while (m < 256); }
                while (m < 256) m = m << 1 | bit(t[m]); o[n++] = uint8_t(m); st = st < 4 ? 0 : st < 10 ? st - 3 : st - 6; continue;
            }
            uint32_t k;
            if (bit(R[st])) {
                if (!bit(R0[st])) { if (!bit(RL[st * 16 + ps])) { if (r0 >= n) bad(); o[n] = o[n - r0 - 1]; n++; st = st < 7 ? 9 : 11; continue; } }
                else { uint32_t d; if (!bit(R1[st])) d = r1; else { if (!bit(R2[st])) d = r2; else { d = r3; r3 = r2; } r2 = r1; } r1 = r0; r0 = d; }
                k = length(RN, ps); st = st < 7 ? 8 : 11;
            } else {
                r3 = r2; r2 = r1; r1 = r0; k = length(LN, ps); st = st < 7 ? 7 : 10; const uint32_t z = tree(SL[std::min(k - 2, 3u)], 6);
                if (z < 4) r0 = z; else { const int f = int(z >> 1) - 1; r0 = (2 | (z & 1)) << f; if (z < 14) r0 += rtree(SP + (r0 - z), f); else { r0 += direct(f - 4) << 4; r0 += rtree(AL, 4); } }
            }
            if (r0 >= n || n + k > end) bad(); for (size_t a = n - r0 - 1; k--;) o[n++] = o[a++];
        }
    }
};
// ---- xdelta ----
struct Rd { const uint8_t* b; size_t p, e; int u8() { if (p >= e) bad(); return b[p++]; } size_t vi() { size_t v = 0; int c; do { if (v >> 40) bad(); c = u8(); v = v << 7 | (c & 127); } while (c & 128); return v; } bool end() const { return p >= e; } };
struct Win { size_t at, sl = 0, sp = 0, n; int z; bool has = false; uint32_t sum = 0; size_t s[3][2]; Bytes d[3]; bool packed[3] = {}; };
struct Op { uint8_t k, z, m; };
uint32_t adler(const uint8_t* d, size_t n) { uint32_t a = 1, b = 0; for (size_t i = 0; i < n;) { const size_t e = std::min(i + 3800, n); for (; i < e; i++) { a += d[i]; b += a; } a %= 65521; b %= 65521; } return b << 16 | a; }
std::vector<Win> windows(const Bytes& b) {
    Rd r{b.data(), 4, b.size()}; const int hi = r.u8(); if ((hi & 2) || ((hi & 1) && r.u8() != 2)) throw Fail("지원하지 않는 패치 형식입니다"); if (hi & 4) { const size_t n = r.vi(); if (n > r.e - r.p) bad(); r.p += n; }
    std::vector<Win> W; size_t at = 0;
    while (!r.end()) {
        const int f = r.u8(); if (f & 2) throw Fail("지원하지 않는 패치 형식입니다"); Win w; w.at = at; if (f & 1) { w.sl = r.vi(); w.sp = r.vi(); if (w.sl > LIMIT || w.sp > LIMIT) bad(); } const size_t n = r.vi(), e = r.p + n; w.n = r.vi(); w.z = r.u8(); if (at + w.n > LIMIT) bad(); if ((w.z && !(hi & 1)) || w.z > 7) throw Fail("지원하지 않는 패치 형식입니다");
        size_t l[3]; for (auto& x : l) { x = r.vi(); if (x > b.size()) bad(); } if (f & 4) { w.has = true; for (int i = 0; i < 4; i++) w.sum = w.sum << 8 | r.u8(); } for (int k = 0; k < 3; k++) { w.s[k][0] = r.p; r.p += l[k]; w.s[k][1] = r.p; } if (r.p != e || r.p > b.size()) bad(); at += w.n; W.push_back(std::move(w));
    }
    for (int k = 0; k < 3; k++) {     // 구역 셋(자료, 명령, 주소)마다 모든 창의 것을 이어 한 흐름으로 압축해 두었다
        Bytes c; size_t total = 0; std::vector<std::pair<Win*, size_t>> L; for (auto& w : W) if (w.z >> k & 1) { Rd q{b.data(), w.s[k][0], w.s[k][1]}; const size_t n = q.vi(); total += n; if (total > LIMIT * 2) bad(); L.push_back({&w, n}); c.insert(c.end(), &b[0] + q.p, &b[0] + q.e); } if (L.empty()) continue;
        const Bytes o = Xz(c, total).take(); size_t q = 0; for (auto& [w, n] : L) { w->d[k].assign(o.begin() + q, o.begin() + q + n); w->packed[k] = true; q += n; }
    }
    return W;
}
const std::vector<std::array<Op, 2>>& ops() {     // k: 0 없음, 1 더하기, 2 되풀이, 3 베끼기
    static const auto T = [] { std::vector<std::array<Op, 2>> t; auto add = [&](Op a, Op b = {0, 0, 0}) { t.push_back({a, b}); }; using u = uint8_t; add({2, 0, 0}); for (int z = 0; z < 18; z++) add({1, u(z), 0}); for (int m = 0; m < 9; m++) { add({3, 0, u(m)}); for (int z = 4; z < 19; z++) add({3, u(z), u(m)}); }
        for (int m = 0; m < 6; m++) for (int a = 1; a < 5; a++) for (int c = 4; c < 7; c++) add({1, u(a), 0}, {3, u(c), u(m)}); for (int m = 6; m < 9; m++) for (int a = 1; a < 5; a++) add({1, u(a), 0}, {3, 4, u(m)}); for (int m = 0; m < 9; m++) add({3, 4, u(m)}, {1, 1, 0}); return t; }();
    return T;
}
Patched xdelta(const Bytes& b, const Bytes& src) {
    const auto W = windows(b); size_t size = 0, need = 0; for (auto& w : W) { size = w.at + w.n; need = std::max(need, w.sp + w.sl); } if (src.size() < need || !size) throw Fail("이 롬에 맞는 패치가 아닙니다"); Bytes out(size); size_t wrong = 0; bool checked = true;
    for (auto& w : W) {
        auto sec = [&](int k) { return w.packed[k] ? Rd{w.d[k].data(), 0, w.d[k].size()} : Rd{b.data(), w.s[k][0], w.s[k][1]}; }; Rd dt = sec(0), ins = sec(1), ad = sec(2); size_t near[4] = {}, same[768] = {}; int ni = 0; size_t o = 0; uint8_t* t = &out[0] + w.at; const uint8_t* S = src.data() + w.sp;
        while (!ins.end()) for (const Op& x : ops()[ins.u8()]) {
            if (!x.k) continue; const size_t z = x.z ? x.z : ins.vi(); if (o + z > w.n) bad();
            if (x.k == 1) { if (z > dt.e - dt.p) bad(); memcpy(t + o, dt.b + dt.p, z); dt.p += z; } else if (x.k == 2) memset(t + o, dt.u8(), z);
            else { size_t a; if (x.m == 0) a = ad.vi(); else if (x.m == 1) { a = ad.vi(); if (a > w.sl + o) bad(); a = w.sl + o - a; } else if (x.m < 6) a = near[x.m - 2] + ad.vi(); else a = same[(x.m - 6) * 256 + ad.u8()];
                near[ni] = a; ni = (ni + 1) & 3; same[a % 768] = a; if (a >= w.sl + o && z) bad(); if (a + z <= w.sl) memcpy(t + o, S + a, z); else for (size_t i = 0; i < z; i++, a++) t[o + i] = a < w.sl ? S[a] : t[a - w.sl]; }
            o += z;
        }
        if (o != w.n) bad(); if (!w.has) checked = false; else if (adler(t, w.n) != w.sum) wrong++;
    }
    const bool exact = !wrong && (checked || !rom_header_ok(src) || rom_header_ok(out)); return {std::move(out), exact};
}
Bytes ips(const Bytes& p, const Bytes& src) {
    Bytes o = src; size_t at = 5; auto u = [&](int n) { size_t v = 0; while (n--) { if (at >= p.size()) bad(); v = v << 8 | p[at++]; } return v; };
    for (;;) { if (at + 3 > p.size()) bad(); if (!memcmp(&p[at], "EOF", 3)) { at += 3; if (at + 3 <= p.size()) { const size_t n = u(3); if (n && n < o.size()) o.resize(n); } return o; }
        const size_t a = u(3), n = u(2); if (n) { if (at + n > p.size()) bad(); if (a + n > o.size()) o.resize(a + n); memcpy(&o[a], &p[at], n); at += n; } else { const size_t k = u(2); const int v = int(u(1)); if (a + k > o.size()) o.resize(a + k); memset(&o[a], v, k); } }
}
size_t num(const Bytes& p, size_t& at) { size_t v = 0, s = 1; for (;;) { if (at >= p.size() || s >> 42) bad(); const int c = p[at++]; v += (c & 127) * s; if (c & 128) return v; s <<= 7; v += s; } }
Bytes bps(const Bytes& p, const Bytes& src) {
    if (p.size() < 19 || crc32_of(&p[0], p.size() - 4) != g32(&p[p.size() - 4])) bad(); const size_t end = p.size() - 12; size_t at = 4; const size_t n = num(p, at), m = num(p, at), z = num(p, at); if (m > LIMIT || z > end) bad(); at += z;
    if (src.size() != n || crc32_of(src.data(), src.size()) != g32(&p[end])) throw Fail("이 롬에 맞는 패치가 아닙니다"); Bytes o(m); size_t q = 0; int64_t rs = 0, rt = 0;
    while (at < end) { const size_t d = num(p, at); const int c = d & 3; size_t k = (d >> 2) + 1; if (q + k > m) bad();
        if (c == 0) { if (q + k > n) bad(); memcpy(&o[q], &src[q], k); q += k; } else if (c == 1) { if (at + k > end) bad(); memcpy(&o[q], &p[at], k); at += k; q += k; }
        else { const size_t e = num(p, at); const int64_t v = e & 1 ? -int64_t(e >> 1) : int64_t(e >> 1); if (c == 2) { rs += v; if (rs < 0 || rs + k > n) bad(); memcpy(&o[q], &src[rs], k); rs += k; q += k; } else { rt += v; if (rt < 0 || size_t(rt) >= q) bad(); while (k--) o[q++] = o[rt++]; } } }
    if (crc32_of(o.data(), o.size()) != g32(&p[end + 4])) throw Fail("패치 결과가 맞지 않습니다"); return o;
}
}
std::string patch_kind(const Bytes& p) { if (p.size() < 8) return ""; return p[0] == 0xd6 && p[1] == 0xc3 && p[2] == 0xc4 ? "xdelta" : !memcmp(&p[0], "BPS1", 4) ? "bps" : !memcmp(&p[0], "PATCH", 5) ? "ips" : ""; }
bool patch_source(const Bytes& p, uint64_t& size, uint32_t& crc) { if (patch_kind(p) != "bps" || p.size() < 19) return false; size_t at = 4; size = num(p, at); crc = g32(&p[p.size() - 12]); return true; }
Patched patch_apply(const Bytes& p, const Bytes& src) {
    const std::string k = patch_kind(p); if (k == "ips") return {ips(p, src), true}; if (k == "bps") return {bps(p, src), true}; if (k != "xdelta") throw Fail("지원하지 않는 패치 형식입니다"); return xdelta(p, src);
}
bool rom_header_ok(const Bytes& d) {
    if (d.size() < 0x101000) return false; const uint32_t want[2] = {be32(&d[16]), be32(&d[20])}; static const struct { uint32_t seed; int cic; } K[4] = {{0xF8CA4DDC, 2}, {0xA3886759, 3}, {0xDF26F436, 5}, {0x1FEA617A, 6}};
    for (auto& c : K) {
        uint32_t t1 = c.seed, t2 = t1, t3 = t1, t4 = t1, t5 = t1, t6 = t1;
        for (size_t i = 0x1000; i < 0x101000; i += 4) { const uint32_t v = be32(&d[i]), k = v & 31, r = k ? v << k | v >> (32 - k) : v, s = t6 + v; if (s < t6) t4++; t6 = s; t3 ^= v; t5 += r; t2 = t2 > v ? t2 ^ r : t2 ^ t6 ^ v; t1 += c.cic == 5 ? be32(&d[0x750 + (i & 0xff)]) ^ v : t5 ^ v; }
        const uint32_t a = c.cic == 3 ? (t6 ^ t4) + t3 : c.cic == 6 ? t6 * t4 + t3 : t6 ^ t4 ^ t3, e = c.cic == 3 ? (t5 ^ t2) + t1 : c.cic == 6 ? t5 * t2 + t1 : t5 ^ t2 ^ t1; if (a == want[0] && e == want[1]) return true;
    }
    return false;
}
