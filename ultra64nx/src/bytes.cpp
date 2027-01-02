#include "bytes.hpp"
std::string hex(const uint8_t* d, size_t n) { static const char* t = "0123456789abcdef"; std::string s; for (size_t i = 0; i < n; i++) { s += t[d[i] >> 4]; s += t[d[i] & 15]; } return s; }
uint32_t crc32_of(const uint8_t* d, size_t n) {
    static const auto T = [] { struct { uint32_t v[256]; } t; for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? c >> 1 ^ 0xEDB88320u : c >> 1; t.v[i] = c; } return t; }();
    uint32_t c = ~0u; for (size_t i = 0; i < n; i++) c = c >> 8 ^ T.v[(c ^ d[i]) & 255]; return ~c;
}
// ---- SHA-256 ----
static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
static inline uint32_t ror(uint32_t v, int n) { return v >> n | v << (32 - n); }
static void blocks(uint32_t* h, const uint8_t* d, size_t count) {
    uint32_t w[64];
    for (; count--; d += 64) {
        for (int i = 0; i < 16; i++) w[i] = be32(d + i * 4);
        for (int i = 16; i < 64; i++) { const uint32_t a = w[i - 15], b = w[i - 2]; w[i] = w[i - 16] + w[i - 7] + (ror(a, 7) ^ ror(a, 18) ^ a >> 3) + (ror(b, 17) ^ ror(b, 19) ^ b >> 10); }
        uint32_t a = h[0], b = h[1], c = h[2], e4 = h[3], e = h[4], f = h[5], g = h[6], z = h[7];
        for (int i = 0; i < 64; i++) {
            const uint32_t t1 = z + (ror(e, 6) ^ ror(e, 11) ^ ror(e, 25)) + (g ^ (e & (f ^ g))) + K[i] + w[i], t2 = (ror(a, 2) ^ ror(a, 13) ^ ror(a, 22)) + ((a & b) | (c & (a | b)));
            z = g; g = f; f = e; e = e4 + t1; e4 = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += e4; h[4] += e; h[5] += f; h[6] += g; h[7] += z;
    }
}
Sha::Sha() { static const uint32_t H[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19}; memcpy(h, H, 32); }
void Sha::update(const uint8_t* d, size_t m) {
    n += m; if (k) { const size_t t = m < 64 - k ? m : 64 - k; memcpy(tail + k, d, t); k += t; d += t; m -= t; if (k < 64) return; blocks(h, tail, 1); k = 0; }
    blocks(h, d, m / 64); k = m % 64; if (k) memcpy(tail, d + m - k, k);
}
void Sha::digest(uint8_t out[32]) {
    uint8_t p[128] = {}; memcpy(p, tail, k); p[k] = 0x80; const size_t e = k < 56 ? 64 : 128; pbe32(p + e - 8, uint32_t(n >> 29)); pbe32(p + e - 4, uint32_t(n << 3)); blocks(h, p, e / 64); for (int i = 0; i < 8; i++) pbe32(out + i * 4, h[i]);
}
void sha256(const uint8_t* d, size_t n, uint8_t out[32]) { Sha s; s.update(d, n); s.digest(out); }
// ---- AES-128 ----
static uint8_t S[256]; static uint32_t T[4][256];
static const bool aes_ready = [] {
    uint8_t p = 1, q = 1; auto rl = [](uint8_t v, int n) { return uint8_t(v << n | v >> (8 - n)); };
    do { p = uint8_t(p ^ p << 1 ^ (p & 128 ? 27 : 0)); q ^= q << 1; q ^= q << 2; q ^= q << 4; if (q & 128) q ^= 9; S[p] = uint8_t(q ^ rl(q, 1) ^ rl(q, 2) ^ rl(q, 3) ^ rl(q, 4) ^ 99); } while (p != 1);
    S[0] = 99;
    for (int i = 0; i < 256; i++) { const uint32_t s = S[i], x = uint8_t(s << 1 ^ (s & 128 ? 27 : 0)), v = x << 24 | s << 16 | s << 8 | (x ^ s); for (int k = 0; k < 4; k++) T[k][i] = k ? ror(v, k * 8) : v; }
    return true; }();
Aes::Aes(const uint8_t key[16]) {
    for (int i = 0; i < 4; i++) w[i] = be32(key + i * 4); uint32_t r = 1;
    for (int i = 4; i < 44; i++) { uint32_t t = w[i - 1]; if (i % 4 == 0) { t = uint32_t(S[t >> 16 & 255]) << 24 | S[t >> 8 & 255] << 16 | S[t & 255] << 8 | S[t >> 24]; t ^= r << 24; r = r << 1 ^ (r & 128 ? 0x11b : 0); } w[i] = w[i - 4] ^ t; }
}
static inline void rounds(const uint32_t* w, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t o[4]) {
    a ^= w[0]; b ^= w[1]; c ^= w[2]; d ^= w[3];
    for (int r = 1; r < 10; r++) { w += 4; const uint32_t e = T[0][a >> 24] ^ T[1][b >> 16 & 255] ^ T[2][c >> 8 & 255] ^ T[3][d & 255] ^ w[0], f = T[0][b >> 24] ^ T[1][c >> 16 & 255] ^ T[2][d >> 8 & 255] ^ T[3][a & 255] ^ w[1], g = T[0][c >> 24] ^ T[1][d >> 16 & 255] ^ T[2][a >> 8 & 255] ^ T[3][b & 255] ^ w[2], h = T[0][d >> 24] ^ T[1][a >> 16 & 255] ^ T[2][b >> 8 & 255] ^ T[3][c & 255] ^ w[3]; a = e; b = f; c = g; d = h; }
    w += 4; auto last = [](uint32_t x, uint32_t y, uint32_t z, uint32_t v) { return uint32_t(S[x >> 24]) << 24 | S[y >> 16 & 255] << 16 | S[z >> 8 & 255] << 8 | S[v & 255]; };
    o[0] = last(a, b, c, d) ^ w[0]; o[1] = last(b, c, d, a) ^ w[1]; o[2] = last(c, d, a, b) ^ w[2]; o[3] = last(d, a, b, c) ^ w[3];
}
void Aes::block(const uint8_t in[16], uint8_t out[16]) const { uint32_t o[4]; rounds(w, be32(in), be32(in + 4), be32(in + 8), be32(in + 12), o); for (int i = 0; i < 4; i++) pbe32(out + i * 4, o[i]); }
void aes_ctr(const Aes& a, uint64_t at, uint8_t* d, size_t n) {
    uint64_t c = at / 16; uint8_t x[16];
    for (; n; c++) { uint32_t o[4]; rounds(a.w, 0, 0, uint32_t(c >> 32), uint32_t(c), o); for (int i = 0; i < 4; i++) pbe32(x + i * 4, o[i]); const size_t k = n < 16 ? n : 16; if (k == 16) { uint64_t u[2], v[2]; memcpy(u, d, 16); memcpy(v, x, 16); u[0] ^= v[0]; u[1] ^= v[1]; memcpy(d, u, 16); } else for (size_t i = 0; i < k; i++) d[i] ^= x[i]; d += k; n -= k; }
}
void aes_xts(const uint8_t key[32], uint8_t* d, size_t n) {
    const Aes a(key), b(key + 16);
    for (size_t s = 0; s * 512 < n; s++) { uint8_t t[16] = {}; pbe32(t + 12, uint32_t(s)); b.block(t, t);
        for (size_t o = s * 512; o < s * 512 + 512; o += 16) { for (int i = 0; i < 16; i++) d[o + i] ^= t[i]; a.block(d + o, d + o); for (int i = 0; i < 16; i++) d[o + i] ^= t[i]; int c = 0; for (int i = 0; i < 16; i++) { const int m = t[i] >> 7; t[i] = uint8_t(t[i] << 1 | c); c = m; } if (c) t[0] ^= 0x87; } }
}
