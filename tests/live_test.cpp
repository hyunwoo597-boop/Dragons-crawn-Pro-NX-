// 변환기 시험: 무작위로 만든 MIPS 코드를 (1) 한 명령씩 흉내 낸 결과와 (2) 기계어로 바꿔 돌린 결과로 견준다. 게임 데이터는 쓰지 않는다.
#include <cmath>
#include <csetjmp>
#include <csignal>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "../src/live.hpp"
#include "recomp.h"
#ifdef TEST_DUAL
void test_jit_finish();
#else
static void test_jit_finish() {}
#endif
static uint64_t S; static uint32_t rnd() { S = S * 6364136223846793005ull + 1442695040888963407ull; return S >> 33; } static uint32_t R(uint32_t n) { return rnd() % n; }
static const uint32_t BASE = 0x80200000; static uint8_t *A, *Bm; static std::vector<recomp_context>* trace; static uint32_t pend; static uint64_t mseed; static int ncall;
static void mock(uint32_t id, recomp_context* c) {
    recomp_context s = *c; s.r0 = id; trace->push_back(s); uint64_t m = mseed + ++ncall * 7919; auto r = [&] { m = m * 6364136223846793005ull + 1442695040888963407ull; return (uint32_t)(m >> 33); };
    gpr* g = &c->r0; for (int i : {2, 3, 10, 11, 12, 13, 14, 15, 24, 25}) g[i] = (gpr)(int32_t)(r() % 3 ? r() * 2 : r() % 9); fpr* f = &c->f0; for (int i = 0; i < 20; i += 2) f[i].fl = (int)(r() % 2000 - 1000) / 8.f;
}
extern "C" {
static void mock_fn(uint8_t*, recomp_context* c) { mock(pend, c); }
void* t_get(int32_t a) { pend = a; return (void*)mock_fn; }
void t_break(uint32_t v) { pend = v; } void t_v() {}
gpr cop0_read(recomp_context*, int r) { return r * 3; } void cop0_write(recomp_context*, int, gpr) {} gpr cop0_status_read(recomp_context*) { return 7; } void cop0_status_write(recomp_context*, gpr) {} void eret(recomp_context*) {} void tlb_instruction(recomp_context*, int) {} void cache_instruction(recomp_context*, int, uint32_t) {}
}
static void* imp(const char* n) { if (!strcmp(n, "get_function")) return (void*)t_get; if (!strcmp(n, "do_break")) return (void*)t_break; return (void*)t_v; }

// ------------------------------------------------ 한 명령씩 흉내 내기
struct Interp {
    uint8_t* rdram; recomp_context* ctx; int cc = 0; long steps = 0;
    bool cond(uint32_t w) { gpr* g = &ctx->r0; int op = w >> 26, rs = w >> 21 & 31, rt = w >> 16 & 31; int64_t a = g[rs], b = g[rt]; switch (op) { case 4: case 20: return a == b; case 5: case 21: return a != b; case 6: case 22: return a <= 0; case 7: case 23: return a > 0; case 1: return rt & 1 ? a >= 0 : a < 0; case 17: return (w >> 16 & 1) ? cc : !cc; } return false; }
    void one(uint32_t w) {
        gpr* g = &ctx->r0; fpr* f = &ctx->f0; int op = w >> 26, fn = w & 63, rs = w >> 21 & 31, rt = w >> 16 & 31, rd = w >> 11 & 31, sa = w >> 6 & 31; gpr i = (gpr)(int64_t)(int16_t)w, u = (uint16_t)w; gpr s = g[rs], t = g[rt]; int64_t D = 0; bool wd = false, wt = false; if (!w) return;
        switch (op) {
        case 0: wd = true; switch (fn) {
            case 0: D = S32(t << sa); break; case 2: D = S32(U32(t) >> sa); break; case 3: D = S32(SIGNED(t) >> sa); break; case 4: D = S32(t << (s & 31)); break; case 6: D = S32(U32(t) >> (s & 31)); break; case 7: D = S32(SIGNED(t) >> (s & 31)); break;
            case 16: D = ctx->hi; break; case 18: D = ctx->lo; break; case 17: ctx->hi = s; wd = false; break; case 19: ctx->lo = s; wd = false; break;
            case 24: { int64_t r = S64(S32(s)) * S64(S32(t)); ctx->lo = S32(r); ctx->hi = S32(r >> 32); wd = false; break; } case 25: { uint64_t r = U64(U32(s)) * U64(U32(t)); ctx->lo = S32(r); ctx->hi = S32(r >> 32); wd = false; break; }
            case 26: if (!S32(t)) { steps = 1 << 20; wd = false; break; } ctx->lo = S32(S64(S32(s)) / S64(S32(t))); ctx->hi = S32(S64(S32(s)) % S64(S32(t))); wd = false; break; case 27: if (!S32(t)) { steps = 1 << 20; wd = false; break; } ctx->lo = S32(U64(U32(s)) / U64(U32(t))); ctx->hi = S32(U64(U32(s)) % U64(U32(t))); wd = false; break;
            case 33: D = ADD32(s, t); break; case 35: D = SUB32(s, t); break; case 36: D = s & t; break; case 37: D = s | t; break; case 38: D = s ^ t; break; case 39: D = ~(s | t); break; case 42: D = SIGNED(s) < SIGNED(t); break; case 43: D = s < t; break;
            case 45: D = s + t; break; case 47: D = s - t; break; case 20: D = t << (s & 63); break; case 22: D = t >> (s & 63); break; case 23: D = SIGNED(t) >> (s & 63); break; case 56: D = t << sa; break; case 58: D = t >> sa; break; case 59: D = SIGNED(t) >> sa; break; case 60: D = t << (sa + 32); break; case 62: D = t >> (sa + 32); break; case 63: D = SIGNED(t) >> (sa + 32); break;
            default: wd = false; live_rare(rdram, ctx, w); } break;
        case 9: wt = true; D = ADD32(s, i); break; case 10: wt = true; D = SIGNED(s) < SIGNED(i); break; case 11: wt = true; D = s < i; break; case 12: wt = true; D = s & u; break; case 13: wt = true; D = s | u; break; case 14: wt = true; D = s ^ u; break; case 15: wt = true; D = S32((uint32_t)u << 16); break; case 25: wt = true; D = s + i; break;
        case 32: wt = true; D = MEM_B(i, s); break; case 33: wt = true; D = MEM_H(i, s); break; case 35: wt = true; D = MEM_W(i, s); break; case 36: wt = true; D = MEM_BU(i, s); break; case 37: wt = true; D = MEM_HU(i, s); break; case 39: wt = true; D = (uint32_t)MEM_W(i, s); break; case 55: wt = true; D = LD(i, s); break;
        case 34: wt = true; D = do_lwl(rdram, t, i, s); break; case 38: wt = true; D = do_lwr(rdram, t, i, s); break; case 42: do_swl(rdram, i, s, t); break; case 46: do_swr(rdram, i, s, t); break;
        case 40: MEM_B(i, s) = t; break; case 41: MEM_H(i, s) = t; break; case 43: MEM_W(i, s) = t; break; case 63: SD(t, i, s); break;
        case 49: if (rt & 1) ctx->f_odd[(rt - 1) * 2] = MEM_W(i, s); else f[rt].u32l = MEM_W(i, s); break; case 57: MEM_W(i, s) = rt & 1 ? ctx->f_odd[(rt - 1) * 2] : f[rt].u32l; break; case 53: f[rt].u64 = LD(i, s); break; case 61: SD(f[rt].u64, i, s); break;
        case 17: { int ft = rt, fs = rd, fd = sa; auto rw = [&](int n) { return n & 1 ? ctx->f_odd[(n - 1) * 2] : f[n].u32l; }; auto ww = [&](int n, uint32_t v) { if (n & 1) ctx->f_odd[(n - 1) * 2] = v; else f[n].u32l = v; };
            if (rs == 0) { wt = true; D = (int32_t)rw(fs); break; } if (rs == 4) { ww(fs, t); break; } if (rs == 1) { wt = true; D = f[fs].u64; break; } if (rs == 5) { f[fs].u64 = t; break; }
            if (rs == 20) { int32_t v = rw(fs); if (fn == 32) f[fd].fl = v; else f[fd].d = v; break; }
            if (rs == 16) { float a = f[fs].fl, b = f[ft].fl; if (fn < 4 && std::isnan(a) && std::isnan(b)) steps = 1 << 20; switch (fn) { case 0: f[fd].fl = a + b; break; case 1: f[fd].fl = a - b; break; case 2: f[fd].fl = a * b; break; case 3: f[fd].fl = a / b; break; case 4: f[fd].fl = sqrtf(a); break; case 5: f[fd].fl = fabsf(a); break; case 6: f[fd].fl = a; break; case 7: f[fd].fl = -a; break; case 13: { volatile float q = a; ww(fd, (int32_t)q); break; } case 33: f[fd].d = a; break; case 50: cc = a == b; break; case 60: cc = a < b; break; case 62: cc = a <= b; break; default: live_rare(rdram, ctx, w); } break; }
            { double a = f[fs].d, b = f[ft].d; if (fn < 4 && std::isnan(a) && std::isnan(b)) steps = 1 << 20;   /* 둘 다 NaN이면 결과 비트가 기계마다 달라 견줄 수 없다 */ switch (fn) { case 0: f[fd].d = a + b; break; case 1: f[fd].d = a - b; break; case 2: f[fd].d = a * b; break; case 3: f[fd].d = a / b; break; case 4: f[fd].d = sqrt(a); break; case 5: f[fd].d = fabs(a); break; case 6: f[fd].d = a; break; case 7: f[fd].d = -a; break; case 13: { volatile double q = a; ww(fd, (int32_t)q); break; } case 32: f[fd].fl = (float)a; break; case 50: cc = a == b; break; case 60: cc = a < b; break; case 62: cc = a <= b; break; default: live_rare(rdram, ctx, w); } break; } }
        default: live_rare(rdram, ctx, w); }
        if (wd && rd) g[rd] = D; if (wt && rt) g[rt] = D;
    }
    bool run(const std::vector<uint32_t>& c, uint32_t ram) {
        size_t p = 0; gpr* g = &ctx->r0;
        while (p < c.size()) {
            if (++steps > 20000) return false; uint32_t w = c[p]; int op = w >> 26, fn = w & 63; uint32_t d = p + 1 < c.size() ? c[p + 1] : 0;
            if (op == 0 && fn == 8) { one(d); return true; }
            if (op == 0 && fn == 13) { p++; continue; }
            if (op == 0 && fn == 9) { one(d); pend = (uint32_t)g[w >> 21 & 31]; mock(pend, ctx); p += 2; continue; }
            if (op == 3) { one(d); mock((ram & 0xF0000000) | (w & 0x3FFFFFF) << 2, ctx); p += 2; continue; }
            if (op == 2) { one(d); p = (((ram & 0xF0000000) | (w & 0x3FFFFFF) << 2) - ram) / 4; continue; }
            if ((op >= 4 && op <= 7) || (op >= 20 && op <= 23) || op == 1 || (op == 17 && (w >> 21 & 31) == 8)) { bool t = cond(w), lk = op >= 20 || (op == 1 && (w >> 16 & 2)) || (op == 17 && (w >> 17 & 1)); if (t || !lk) one(d); p = t ? p + 1 + (int16_t)w : p + 2; continue; }
            one(w); p++;
        }
        return true;
    }
};
// ------------------------------------------------ 무작위 코드
static const int ptrs[] = {4, 5, 6, 7, 16, 29};
struct G { std::vector<uint32_t> c; bool m64; int loops = 0, fn = 0; std::vector<int> cut;
    int src() { static const int t[] = {0, 2, 3, 10, 11, 12, 13, 14, 15, 17, 18, 19, 20, 21, 22, 23, 24, 25, 4, 16, 8}; return t[R(21)]; } int dst() { static const int t[] = {2, 3, 10, 11, 12, 13, 14, 15, 17, 18, 19, 20, 21, 22, 23, 24, 25}; return t[R(17)]; } int fr() { return R(10) * 2; }
    static uint32_t rt(int s, int t, int d, int sa, int fn) { return s << 21 | t << 16 | d << 11 | sa << 6 | fn; } static uint32_t im(int op, int s, int t, int i) { return (uint32_t)op << 26 | s << 21 | t << 16 | (uint16_t)i; } static uint32_t fp(int fmt, int t, int s, int d, int fn) { return 17u << 26 | fmt << 21 | t << 16 | s << 11 | d << 6 | fn; }
    uint32_t simple() {
        switch (R(m64 ? 34 : 28)) {
        case 0: { static const int f[] = {33, 35, 36, 37, 38, 39, 42, 43}; return rt(src(), src(), dst(), 0, f[R(8)]); } case 1: return rt(0, src(), dst(), R(32), (int[]){0, 2, 3}[R(3)]); case 2: return rt(src(), src(), dst(), 0, (int[]){4, 6, 7}[R(3)]);
        case 3: return im((int[]){9, 9, 9, 10, 11, 12, 13, 14}[R(8)], src(), dst(), (int16_t)rnd()); case 4: return im(9, 0, dst(), R(200) - 100); case 5: return im(15, 0, dst(), rnd());
        case 6: case 7: { int op = (int[]){32, 33, 35, 36, 37}[R(5)]; int o = (int)R(256) - 128; if (op == 33 || op == 37) o &= ~1; if (op == 35) o &= ~3; return im(op, ptrs[R(6)], dst(), o); } case 8: case 9: { int op = (int[]){40, 41, 43}[R(3)]; int o = (int)R(256) - 128; if (op == 41) o &= ~1; if (op == 43) o &= ~3; return im(op, ptrs[R(6)], src(), o); }
        case 10: return im((int[]){34, 38}[R(2)], ptrs[R(6)], dst(), R(256) - 128); case 11: return im((int[]){42, 46}[R(2)], ptrs[R(6)], src(), R(256) - 128);
        case 12: return im(49, ptrs[R(6)], R(8) ? fr() : fr() + 1, (R(64) - 32) * 4); case 13: return im(57, ptrs[R(6)], R(8) ? fr() : fr() + 1, (R(64) - 32) * 4); case 14: return im(R(2) ? 53 : 61, ptrs[R(6)], fr(), (R(32) - 16) * 8);
        case 15: case 16: return fp(16, fr(), fr(), fr(), R(4)); case 17: return fp(16, 0, fr(), fr(), (int[]){4, 5, 6, 7}[R(4)]); case 18: return fp(17, fr(), fr(), fr(), R(4)); case 19: return fp(17, 0, fr(), fr(), (int[]){4, 5, 6, 7}[R(4)]);
        case 20: return fp(20, 0, R(8) ? fr() : fr() + 1, fr(), 32 + R(2)); case 21: return fp(16, 0, fr(), R(8) ? fr() : fr() + 1, 13); case 22: return R(2) ? fp(16, 0, fr(), fr(), 33) : fp(17, 0, fr(), fr(), 32); case 23: return fp(17, 0, fr(), fr(), 13);
        case 24: return 17u << 26 | (R(2) ? 4 : 0) << 21 | dst() << 16 | (R(8) ? fr() : fr() + 1) << 11; case 25: return rt(0, 0, dst(), 0, R(2) ? 16 : 18); case 26: return rt(src(), src(), 0, 0, 24 + R(2)); case 27: return 0;
        case 28: return rt(src(), src(), dst(), 0, (int[]){45, 47, 20, 22, 23}[R(5)]); case 29: return rt(0, src(), dst(), R(32), (int[]){56, 58, 59, 60, 62, 63}[R(6)]); case 30: return im(R(2) ? 55 : 63, ptrs[R(6)], dst(), (R(32) - 16) * 8); case 31: return im((int[]){25, 39, 26, 27, 44, 45}[R(6)] , ptrs[R(6)], dst(), (R(64) - 32) * 4); case 32: return rt(src(), src(), 0, 0, 28 + R(2)); default: return 17u << 26 | (R(2) ? 5 : 1) << 21 | dst() << 16 | fr() << 11; }
    }
    uint32_t cbr(int off) { int k = R(5); bool lk = R(3) == 0; if (k == 0) return im(lk ? 20 : 4, src(), src(), off); if (k == 1) return im(lk ? 21 : 5, src(), src(), off); if (k == 2) return im(lk ? 22 : 6, src(), 0, off); if (k == 3) return im(lk ? 23 : 7, src(), 0, off); return im(1, src(), (lk ? 2 : 0) + R(2), off); }
    // 한글 패치처럼 함수 중간의 두 명령을 떼어 먼 곳의 조각으로 옮기고 j로 오간다
    void caves(uint32_t ram) {
        auto jmp = [](uint32_t w) { const int op = w >> 26, f = w & 63; return (op == 0 && (f == 8 || f == 9)) || (op >= 1 && op <= 7) || (op >= 20 && op <= 23) || (op == 17 && (w >> 21 & 31) == 8); };
        fn = (int)c.size(); const int far = fn + (getenv("CUTS") ? 0x120 : 0x1100); std::vector<uint32_t> q; std::vector<uint8_t> used(fn, 0); auto j = [&](int at) { return 2u << 26 | (ram + at * 4) >> 2 & 0x3FFFFFF; };
        for (int k = 1 + R(4); k--;) { const int i = R(fn - 2); if (jmp(c[i]) || jmp(c[i + 1]) || (i && jmp(c[i - 1])) || used[i] || used[i + 1] || used[i + 2]) continue;
            const uint32_t a = c[i], b = c[i + 1]; const int at = far + (int)q.size(); c[i] = j(at); const bool ds = R(2); if (!ds) c[i + 1] = 0; used[i] = used[i + 1] = 1; if (!ds) q.push_back(a); if (R(3)) q.push_back(simple());
            if (R(2)) { int z = std::min(fn - 2, i + 2 + (int)R(6)); if (z && jmp(c[z - 1])) z = i + 2; q.push_back(cbr(R(2) ? 3 : 4) & ~0u); q.push_back(R(2) ? 0 : simple()); q.push_back(j(z)); q.push_back(b); } else q.push_back(b);
            q.push_back(simple()); q.push_back(j(i + 2)); q.push_back(R(2) ? 0 : simple()); }
        if (q.empty()) { fn = 0; return; } c.resize(far, 0); c.insert(c.end(), q.begin(), q.end());
    }
    void block(int n, int depth) {
        while (n-- > 0) switch (R(24)) {
            case 0: case 1: { int k = 1 + R(8); size_t at = c.size(); c.push_back(0); c.push_back(R(3) ? simple() : 0); block(k, depth); int o = (int)(c.size() - at - 1); if (R(12) == 0) o = 1; c[at] = cbr(o); break; }      // 앞으로 건너뛰기 (가끔 지연 자리로)
            case 2: if (depth < 2) { int r = 8 + depth; c.push_back(im(9, 0, r, 1 + R(6))); size_t at = c.size(); block(2 + R(8), depth + 1); if (R(2)) c.push_back(im(9, 4, 4, 8)); c.push_back(im(9, r, r, -1)); c.push_back(im(R(4) ? 5 : 21, r, 0, (int)at - (int)c.size() - 1)); c.push_back(simple()); } break;
            case 3: c.push_back(3u << 26 | (0x80071000 + R(64) * 16) >> 2 & 0x3FFFFFF); c.push_back(simple()); break;
            case 4: c.push_back(im(15, 0, 25, 0x8007)); c.push_back(rt(25, 0, 31, 0, 9)); c.push_back(R(2) ? 0 : simple()); break;
            case 5: { int s = src(), t = dst(); c.push_back(im(13, t, t, 1 + R(99))); c.push_back(rt(s, t, 0, 0, 26 + R(2))); c.push_back(rt(0, 0, dst(), 0, R(2) ? 16 : 18)); if (R(2)) c.push_back(rt(0, 0, dst(), 0, 18)); break; }
            case 6: case 7: { int k = 1 + R(5); int fmt = 16 + R(2); c.push_back(fp(fmt, fr(), fr(), 0, (int[]){50, 60, 62}[R(3)])); if (R(3)) c.push_back(0); size_t at = c.size(); c.push_back(0); c.push_back(R(2) ? simple() : 0); block(k, depth); c[at] = 17u << 26 | 8 << 21 | R(4) << 16 | (uint16_t)(c.size() - at - 1); break; }
            case 8: { uint32_t a = BASE + R(64) * 8 + (R(3) == 0 ? 0x20000000u : R(3) == 0 ? 0x80000000u : 0); int r = dst(); c.push_back(im(15, 0, r, (a + 0x8000) >> 16)); if (R(2)) c.push_back(im(35, r, r, (int16_t)a)); else c.push_back(im(R(2) ? 43 : 41, r, src(), (int16_t)a)); break; }
            case 9: { int r = 17; c.push_back(im(15, 0, r, 0x8020)); c.push_back(rt(r, 0, r, 0, 33)); c.push_back(im(35, r, dst(), 4 * R(64))); c.push_back(im(9, r, r, 4)); c.push_back(im(43, r, src(), 4 * R(64))); break; }
            case 10: c.push_back(im(9, 29, 29, -16)); c.push_back(im(43, 29, src(), 4)); c.push_back(simple()); c.push_back(im(9, 29, 29, 16)); break;
            default: { uint32_t w = simple(); c.push_back(w); } }
    }
};
static int bad, total, skipped; static sigjmp_buf jb; static volatile int inrun; static void onsig(int s) { if (!inrun) { signal(s, SIG_DFL); raise(s); return; } siglongjmp(jb, 1); }
static bool sameF(const fpr& a, const fpr& b) { if (a.u64 == b.u64) return true; if (std::isnan(a.d) && std::isnan(b.d)) return true; if (a.u32h == b.u32h && std::isnan(a.fl) && std::isnan(b.fl)) return true; if (a.u32l == b.u32l && std::isnan(a.fh) && std::isnan(b.fh)) return true; return std::isnan(a.fl) && std::isnan(b.fl) && std::isnan(a.fh) && std::isnan(b.fh); }
static uint64_t H; static bool quiet;
static bool test(int k, G& g) { const uint32_t ram = 0x80100000; const int bad0 = bad; S = k * 77771ull + 5; for (int i = 0; i < 3; i++) rnd(); do {
        std::string err; LiveOptions o; o.import = imp; o.hooks = false; o.direct_main = false; o.strict = getenv("STRICT") != nullptr; void* f = live_compile_words(g.c.data(), g.c.size(), ram, o, err, g.fn, g.cut); test_jit_finish(); if (!f) { if (!quiet) printf("#%d 변환 실패 %s\n", k, err.c_str()); bad++; break; }
        for (int s = 0; s < 4; s++) {
            total++; recomp_context a{}; gpr* q = &a.r0; for (int i = 1; i < 32; i++) q[i] = (gpr)(int32_t)(R(3) ? rnd() * 2 + R(2) : R(20) - 5); for (int p : ptrs) q[p] = (gpr)(int32_t)(BASE + 0x800 + R(256) * 8); fpr* z = &a.f0; for (int i = 0; i < 32; i++) z[i].d = i & 1 ? 0 : R(2) ? (R(2000) - 1000.0) / 16 : 0; for (int i = 0; i < 32; i += 2) if (R(2)) z[i].fl = (int)(R(2000) - 1000) / 8.f; a.mips3_float_mode = 1;
            uint32_t* w = (uint32_t*)(A + (BASE & 0x3FFFFFF)); for (int i = 0; i < 2048; i++) w[i] = R(3) ? (R(2) ? 0x41000000 + R(0x2000000) : rnd() * 2 + 1) : R(300); memset(A + 0x3800000 + (BASE & 0x7FFFFF), 0x11, 1024); memset(A, 0x22, 4096);
            memcpy(Bm + (BASE & 0x3FFFFFF), A + (BASE & 0x3FFFFFF), 8192); memcpy(Bm + 0x3800000 + (BASE & 0x7FFFFF), A + 0x3800000 + (BASE & 0x7FFFFF), 1024); memcpy(Bm, A, 4096);
            recomp_context b = a; a.f_odd = &a.f1.u32l; b.f_odd = &b.f1.u32l; std::vector<recomp_context> ta, tb; mseed = rnd(); ncall = 0; trace = &ta; Interp I{A, &a}; if (!I.run(g.c, ram)) { skipped++; continue; }
            ncall = 0; trace = &tb; std::string why; char t[200]; if (sigsetjmp(jb, 1)) why = "멈춤"; else { inrun = 1; alarm(2); ((void (*)(uint8_t*, recomp_context*))f)(Bm, &b); } alarm(0); inrun = 0;
            auto cmp = [&](recomp_context& x, recomp_context& y, const char* n, int at) { for (int i = 2; i < 32; i++) if ((&x.r0)[i] != (&y.r0)[i]) { snprintf(t, sizeof t, "%s%d r%d %llX / %llX", n, at, i, (long long)(&x.r0)[i], (long long)(&y.r0)[i]); why = t; return; } for (int i = 0; i < 32; i++) if (!sameF((&x.f0)[i], (&y.f0)[i])) { snprintf(t, sizeof t, "%s%d f%d %llX / %llX", n, at, i, (long long)(&x.f0)[i].u64, (long long)(&y.f0)[i].u64); why = t; return; } };
            if (why.empty() && ta.size() != tb.size()) { snprintf(t, sizeof t, "부른 횟수 %zu/%zu", ta.size(), tb.size()); why = t; } for (size_t i = 0; i < ta.size() && why.empty(); i++) { if (ta[i].r0 != tb[i].r0) why = "부른 곳"; else cmp(ta[i], tb[i], "호출", (int)i); } if (why.empty()) cmp(a, b, "끝", 0);
            bool nanrun = false; auto mem = [&](size_t off, size_t len) { for (size_t i = 0; i < len && why.empty(); i += 4) { uint32_t x = *(uint32_t*)(A + off + i), y = *(uint32_t*)(Bm + off + i); if (x != y) { float fx, fy; memcpy(&fx, &x, 4); memcpy(&fy, &y, 4); if (std::isnan(fx) && std::isnan(fy)) { nanrun = true; continue; } snprintf(t, sizeof t, "메모리 %zX %08X / %08X", off + i, x, y); why = t; } } };
            mem(BASE & 0x3FFFFFF, 8192); mem(0x3800000 + (BASE & 0x7FFFFF), 1024); mem(0, 4096);
            if (!why.empty()) { bad++; if (!quiet && bad < 20) { printf("#%d.%d (%zu명령%s) %s\n", k, s, g.fn ? (size_t)g.fn : g.c.size(), g.m64 ? ", 64" : "", why.c_str()); } break; }
            for (int i = 2; i < 32; i++) H = H * 1099511628211ull + (&b.r0)[i];
        }
    } while (0); return bad == bad0; }
int main(int argc, char** argv) {
    int n = argc > 1 ? atoi(argv[1]) : 3000, only = argc > 2 ? atoi(argv[2]) : -1; const size_t SZ = 64 << 20; setvbuf(stdout, nullptr, _IONBF, 0); for (int s : {SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGFPE, SIGALRM}) signal(s, onsig); A = (uint8_t*)calloc(SZ + (2 << 20), 1) + (1 << 20); Bm = (uint8_t*)calloc(SZ + (2 << 20), 1) + (1 << 20); A += -(uintptr_t)A & 4095; Bm += -(uintptr_t)Bm & 4095;
    if (only >= 0) n = only + 1; for (int k = 0; k < n; k++) {
        if (only >= 0 && k != only) continue; S = k * 1000003ull + 77; for (int i = 0; i < 5; i++) rnd(); G g; g.m64 = k % 4 == 3; g.block(6 + R(60), 0); g.c.push_back(0x03E00008); g.c.push_back(g.simple()); if (getenv("CAVES")) g.caves(0x80100000);
        if (getenv("CUTS")) { const int z = (int)g.c.size(); if (!g.fn) g.fn = z; for (int i = 1 + R(12); i < g.fn - 1; i += 1 + R(30)) g.cut.push_back(i); }     // 새 함수가 기준 함수의 경계에 걸친 꼴
        quiet = true; const uint64_t h0 = H; const int b0 = bad; bool ok = test(k, g); quiet = false;
        if (!ok) { memset(A, 0, SZ); memset(Bm, 0, SZ); H = h0; bad = b0; ok = test(k, g); }      // 앞 시험이 엉뚱한 자리에 남긴 값 때문인지 깨끗한 메모리에서 다시 확인
        if (ok || only < 0) continue; quiet = true; bool ch = true; while (ch) { ch = false; for (size_t i = 0; i < g.c.size(); i++) if (g.c[i] && g.c[i] != 0x03E00008) { uint32_t w = g.c[i]; g.c[i] = 0; if (test(k, g)) g.c[i] = w; else { memset(A, 0, SZ); memset(Bm, 0, SZ); if (test(k, g)) g.c[i] = w; else ch = true; } } }     // 틀리는 채로 줄이기
        quiet = false; bad = 0; test(k, g); FILE* f = fopen("/tmp/live_min.bin", "wb"); for (uint32_t w : g.c) { uint32_t b = __builtin_bswap32(w); fwrite(&b, 4, 1, f); } fclose(f);
    }
    printf("시험 %d 다름 %d 건너뜀 %d 요약 %016llX\n", total, bad, skipped, (unsigned long long)H); return bad != 0;
}
