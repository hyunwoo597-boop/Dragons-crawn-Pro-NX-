// 한글판 타이틀 로고 그림(LH5로 압축된 RGBA 260x94)에서 오른쪽 아래 글자만 투명하게 만든다. 메모리에 올린 롬만 고치고 사용자의 파일은 그대로 둔다
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
typedef std::vector<uint8_t> Bytes;
static constexpr uint32_t AT = 0x8EE82C; static constexpr int W = 260, H = 94, X = 205, Y = 79;
namespace {
struct Codes { uint8_t len[510]; int n = 0, one = -1; uint16_t code[510]; int first[17], start[17]; std::vector<int> sym;
    void build() { int v = 0; sym.clear(); for (int l = 1; l <= 16; l++) { first[l] = v; start[l] = (int)sym.size(); for (int i = 0; i < n; i++) if (len[i] == l) { code[i] = (uint16_t)v++; sym.push_back(i); } v <<= 1; } } };
struct Unpack {
    const uint8_t* d; size_t size, bp = 0; bool bad = false;
    int bit() { if (bp >> 3 >= size) { bad = true; return 0; } const int v = d[bp >> 3] >> (7 - (bp & 7)) & 1; bp++; return v; } int bits(int k) { int v = 0; while (k--) v = v << 1 | bit(); return v; }
    int get(const Codes& c) { if (c.one >= 0) return c.one; int v = 0; for (int l = 1; l <= 16; l++) { v = v << 1 | bit(); const int i = v - c.first[l], e = l < 16 ? c.start[l + 1] : (int)c.sym.size(); if (i >= 0 && c.start[l] + i < e) return c.sym[c.start[l] + i]; } bad = true; return 0; }
    void small(Codes& o, int nb, int sp) { const int c = bits(nb); o.n = 0; o.one = -1; if (!c) { o.one = bits(nb); return; } while (o.n < c && !bad) { int k = bits(3); if (k == 7) while (bit()) k++; if (k > 16) bad = true; o.len[o.n++] = (uint8_t)k; if (o.n == sp) for (int z = bits(2); z--;) o.len[o.n++] = 0; } o.build(); }
    bool run(Bytes& o) { size_t p = 0; const size_t n = o.size();
        while (p < n && !bad) { int c = bits(16); if (!c) c = 65536; Codes t, C, P; small(t, 5, 3); const int cn = bits(9); C.n = 0; C.one = -1; if (!cn) C.one = bits(9); else { while (C.n < cn && !bad) { const int k = get(t); if (k > 2) C.len[C.n++] = (uint8_t)(k - 2); else for (int z = k == 0 ? 1 : k == 1 ? bits(4) + 3 : bits(9) + 20; z-- && C.n < 510;) C.len[C.n++] = 0; } C.build(); }
            small(P, 4, -1); for (; c-- && p < n && !bad;) { const int s = get(C); if (s < 256) { o[p++] = (uint8_t)s; continue; } const int k = get(P); const size_t q = k ? (1u << (k - 1)) + bits(k - 1) : 0; if (q + 1 > p) { bad = true; break; } for (int l = s - 253; l-- && p < n; p++) o[p] = o[p - q - 1]; } }
        return !bad && p == n; }
};
struct Pack {
    Bytes out; uint32_t acc = 0; int nb = 0; void w(uint32_t v, int k) { while (k--) { acc = acc << 1 | (v >> k & 1); if (++nb == 8) { out.push_back((uint8_t)acc); nb = 0; } } }
    static int plen(uint32_t p) { int n = 0; while (p) { n++; p >>= 1; } return n; }
    static void lens(std::vector<int> f, Codes& o) {   // 길이 제한 허프만
        o.n = (int)f.size(); o.one = -1; memset(o.len, 0, sizeof o.len); std::vector<int> u; for (int i = 0; i < o.n; i++) if (f[i]) u.push_back(i); if (u.size() < 2) { o.one = u.empty() ? 0 : u[0]; return; }
        for (;; ) { struct N { long w; int a, b; }; std::vector<N> t; std::vector<int> q; for (int i : u) { q.push_back((int)t.size()); t.push_back({f[i], -1, i}); }
            while (q.size() > 1) { std::stable_sort(q.begin(), q.end(), [&](int a, int b) { return t[a].w > t[b].w; }); const int a = q.back(); q.pop_back(); const int b = q.back(); q.pop_back(); q.push_back((int)t.size()); t.push_back({t[a].w + t[b].w, a, b}); }
            int m = 0; std::vector<std::pair<int, int>> s{{q[0], 0}}; while (!s.empty()) { auto [k, d] = s.back(); s.pop_back(); if (t[k].a < 0) { o.len[t[k].b] = (uint8_t)std::min(d, 255); m = std::max(m, d); } else { s.push_back({t[k].a, d + 1}); s.push_back({t[k].b, d + 1}); } }
            if (m <= 16) break; for (int& v : f) if (v) v = (v >> 1) + 1; }
        o.build(); }
    void small(const Codes& h, int max, int nbit, int sp) { if (h.one >= 0) { w(0, nbit); w(h.one, nbit); return; } int c = max; while (c && !h.len[c - 1]) c--; w(c, nbit); for (int i = 0; i < c;) { const int k = h.len[i++]; if (k < 7) w(k, 3); else w((1u << (k - 3)) - 2, k - 3); if (i == sp) { int z = 0; while (z < 3 && i < 6 && !h.len[i]) { i++; z++; } w(z, 2); } } }
    struct Tok { uint16_t c, d; };
    static std::vector<Tok> tokens(const Bytes& s) {
        const int n = (int)s.size(); std::vector<int> head(65536, -1), prev(n); std::vector<Tok> T; auto key = [&](int i) { return (s[i] << 8 ^ s[i + 1] << 4 ^ s[i + 2] * 157) & 65535; }; auto put = [&](int i) { if (i + 2 < n) { const int k = key(i); prev[i] = head[k]; head[k] = i; } };
        struct M { int l, d; }; auto best = [&](int i) { int L = 0, D = 0; if (i + 2 < n) { int c = 4096; for (int j = head[key(i)]; j >= 0 && i - j <= 8192 && c--; j = prev[j]) { if (i + L < n && s[j + L] != s[i + L]) continue; int l = 0; while (l < 256 && i + l < n && s[j + l] == s[i + l]) l++; if (l > L) { L = l; D = i - j - 1; if (l == 256) break; } } } return L < 3 || (L == 3 && D > 2048) ? M{0, 0} : M{L, D}; };
        int i = 0; M cur = best(0); while (i < n) { put(i); const M nx = i + 1 < n ? best(i + 1) : M{0, 0}; if (cur.l && nx.l <= cur.l) { T.push_back({(uint16_t)(cur.l + 253), (uint16_t)cur.d}); const int e = i + cur.l; for (i++; i < e; i++) put(i); cur = i < n ? best(i) : M{0, 0}; } else { T.push_back({s[i], 0}); i++; cur = nx; } }
        return T; }
    void run(const std::vector<Tok>& T, size_t per) {
        for (size_t b = 0; b < T.size(); b += per) {
            const size_t e = std::min(T.size(), b + per); std::vector<int> fc(510), fp(14); for (size_t i = b; i < e; i++) { fc[T[i].c]++; if (T[i].c > 255) fp[plen(T[i].d)]++; } Codes C, P; lens(fc, C); lens(fp, P); w((e - b) & 65535, 16);
            if (C.one >= 0) { w(0, 5); w(0, 5); w(0, 9); w(C.one, 9); } else {
                int c = 510; while (!C.len[c - 1]) c--; std::vector<std::array<int, 3>> R; std::vector<int> ft(19);
                for (int i = 0; i < c;) { const int k = C.len[i++]; if (k) { R.push_back({k + 2, 0, 0}); continue; } int z = 1; while (i < c && !C.len[i]) { i++; z++; } while (z) { if (z < 3 || z == 19) { R.push_back({0, 0, 0}); z--; } else if (z <= 18) { R.push_back({1, z - 3, 4}); z = 0; } else { R.push_back({2, z - 20, 9}); z = 0; } } }
                for (auto& r : R) ft[r[0]]++; Codes t; lens(ft, t); small(t, 19, 5, 3); w(c, 9); for (auto& r : R) { if (t.one < 0) w(t.code[r[0]], t.len[r[0]]); if (r[2]) w(r[1], r[2]); } }
            small(P, 14, 4, -1); for (size_t i = b; i < e; i++) { if (C.one < 0) w(C.code[T[i].c], C.len[T[i].c]); if (T[i].c > 255) { const int k = plen(T[i].d); if (P.one < 0) w(P.code[k], P.len[k]); if (k > 1) w(T[i].d & ((1u << (k - 1)) - 1), k - 1); } } }
        w(0, 7 + 16); }
};
}
int ob_title_clean(uint8_t* rom, size_t n) {   // 지운 점 수. 그림이 예상과 다르면 -1 (아무것도 바꾸지 않는다)
    if (n < AT + 0x20000) return -1; const uint8_t* h = rom + AT; auto u = [&](int i) { return (uint32_t)h[i] | h[i + 1] << 8 | h[i + 2] << 16 | (uint32_t)h[i + 3] << 24; }; if (memcmp(h + 2, "-lh5-", 5) || u(11) != 8 + W * H * 4) return -1;
    const size_t at = AT + (h[0] | h[1] << 8), size = u(7); if (at + size > n) return -1; Bytes img(u(11)); Unpack r{rom + at, size}; if (!r.run(img) || (img[4] << 8 | img[5]) != W || (img[6] << 8 | img[7]) != H) return -1;
    int k = 0; for (int y = Y; y < H; y++) for (int x = X; x < W; x++) { uint8_t* p = &img[8 + (y * W + x) * 4]; if (p[3]) k++; memset(p, 0, 4); } if (!k) return 0;
    const auto T = Pack::tokens(img); Bytes best; for (size_t per : {65535, 16384, 12000, 8192, 6000, 4096}) { Pack p; p.run(T, per); if (best.empty() || p.out.size() < best.size()) best = std::move(p.out); } if (best.size() > size) return -1;
    Bytes v(img.size()); Unpack c{best.data(), best.size()}; if (!c.run(v) || v != img) return -1; memset(rom + at, 0, size); memcpy(rom + at, best.data(), best.size()); return k;
}
