// 소리·그림 처리기(RSP) 프로그램을 롬에서 읽어 기계어로 바꾼다. 벡터 명령은 정해진 함수를 부른다.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "librecomp/rsp.hpp"
#include "librecomp/rsp_vu_impl.hpp"
#include "live.hpp"
#include "game.hpp"
#ifdef __SWITCH__
#define SLJIT_HAVE_CONFIG_PRE 1
#endif
#include "sljitLir.h"
namespace {
typedef RSP::r128 V;
struct alignas(16) State { RSP rsp; uint32_t r[32]; uint32_t mem, dram, jt, junk; };
typedef void (*F3)(RSP*, V*, V*, V*); typedef void (*FM)(RSP*, V*, uint32_t, int32_t);
#define E16(X) {X<0>, X<1>, X<2>, X<3>, X<4>, X<5>, X<6>, X<7>, X<8>, X<9>, X<10>, X<11>, X<12>, X<13>, X<14>, X<15>}
#define ARITH(N) template <int e> void a_##N(RSP* p, V* d, V* s, V* t) { p->N<e>(*d, *s, *t); }
#define ONED(N) template <int e> void a_##N(RSP* p, V* d, V* s, V* t) { p->N<e>(*d, (u8)(uintptr_t)s, *t); }
#define MEMV(N) template <int e> void m_##N(RSP* p, V* t, uint32_t a, int32_t i) { p->N<e>(*t, a, (s8)i); }
#define MEMI(N) template <int e> void m_##N(RSP* p, V* t, uint32_t a, int32_t i) { p->N<e>((u8)(uintptr_t)t, a, (s8)i); }
ARITH(VMULF) ARITH(VMULU) ARITH(VMULQ) ARITH(VMUDL) ARITH(VMUDM) ARITH(VMUDN) ARITH(VMUDH) ARITH(VMACF) ARITH(VMACU) ARITH(VMADL) ARITH(VMADM) ARITH(VMADN) ARITH(VMADH)
ARITH(VADD) ARITH(VSUB) ARITH(VABS) ARITH(VADDC) ARITH(VSUBC) ARITH(VLT) ARITH(VEQ) ARITH(VNE) ARITH(VGE) ARITH(VCL) ARITH(VCH) ARITH(VCR) ARITH(VMRG) ARITH(VAND) ARITH(VNAND) ARITH(VOR) ARITH(VNOR) ARITH(VXOR) ARITH(VNXOR)
ONED(VRNDP) ONED(VRNDN) ONED(VRCP) ONED(VRCPL) ONED(VRCPH) ONED(VMOV) ONED(VRSQ) ONED(VRSQL) ONED(VRSQH)
template <int e> void a_VSAR(RSP* p, V* d, V* s, V*) { p->VSAR<e>(*d, *s); }
template <int e> void a_VMACQ(RSP* p, V* d, V*, V*) { p->VMACQ(*d); }
MEMV(LBV) MEMV(LSV) MEMV(LLV) MEMV(LDV) MEMV(LQV) MEMV(LRV) MEMV(LPV) MEMV(LUV) MEMV(LHV) MEMV(LFV) MEMI(LTV)
MEMV(SBV) MEMV(SSV) MEMV(SLV) MEMV(SDV) MEMV(SQV) MEMV(SRV) MEMV(SPV) MEMV(SUV) MEMV(SHV) MEMV(SFV) MEMV(SWV) MEMI(STV)
template <int e> void t_MFC2(RSP* p, uint32_t* rt, V* s) { p->MFC2<e>(*rt, *s); }
template <int e> void t_MTC2(RSP* p, uint32_t rt, V* s) { p->MTC2<e>(rt, *s); }
struct Ar { int fn; F3 f[16]; bool index; };
#define A(n, N) {n, E16(a_##N), false}
#define I(n, N) {n, E16(a_##N), true}
const Ar arith[] = {A(0x00, VMULF), A(0x01, VMULU), I(0x02, VRNDP), A(0x03, VMULQ), A(0x04, VMUDL), A(0x05, VMUDM), A(0x06, VMUDN), A(0x07, VMUDH), A(0x08, VMACF), A(0x09, VMACU), I(0x0A, VRNDN), A(0x0B, VMACQ),
    A(0x0C, VMADL), A(0x0D, VMADM), A(0x0E, VMADN), A(0x0F, VMADH), A(0x10, VADD), A(0x11, VSUB), A(0x13, VABS), A(0x14, VADDC), A(0x15, VSUBC), A(0x1D, VSAR), A(0x20, VLT), A(0x21, VEQ), A(0x22, VNE), A(0x23, VGE),
    A(0x24, VCL), A(0x25, VCH), A(0x26, VCR), A(0x27, VMRG), A(0x28, VAND), A(0x29, VNAND), A(0x2A, VOR), A(0x2B, VNOR), A(0x2C, VXOR), A(0x2D, VNXOR), I(0x30, VRCP), I(0x31, VRCPL), I(0x32, VRCPH), I(0x33, VMOV), I(0x34, VRSQ), I(0x35, VRSQL), I(0x36, VRSQH)};
#undef A
#undef I
struct Mv { FM f[16]; bool index; };
#define M(N) {E16(m_##N), false}
const Mv lwc2[12] = {M(LBV), M(LSV), M(LLV), M(LDV), M(LQV), M(LRV), M(LPV), M(LUV), M(LHV), M(LFV), {{}, false}, {E16(m_LTV), true}};
const Mv swc2[12] = {M(SBV), M(SSV), M(SLV), M(SDV), M(SQV), M(SRV), M(SPV), M(SUV), M(SHV), M(SFV), M(SWV), {E16(m_STV), true}};
#undef M
void (*const mfc2[16])(RSP*, uint32_t*, V*) = E16(t_MFC2);
void (*const mtc2[16])(RSP*, uint32_t, V*) = E16(t_MTC2);
uint32_t h_lw(uint32_t a) { return RSP_MEM_W_LOAD(0, a); }
uint32_t h_lh(uint32_t a) { return RSP_MEM_H_LOAD(0, a); }
uint32_t h_lhu(uint32_t a) { return RSP_MEM_HU_LOAD(0, a); }
uint32_t h_lb(uint32_t a) { return (uint32_t)(int32_t)RSP_MEM_B(0, a); }
uint32_t h_lbu(uint32_t a) { return RSP_MEM_BU(0, a); }
void h_sw(uint32_t a, uint32_t v) { RSP_MEM_W_STORE(0, a, v); }
void h_sh(uint32_t a, uint32_t v) { RSP_MEM_H_STORE(0, a, v); }
void h_sb(uint32_t a, uint32_t v) { RSP_MEM_B(0, a) = (int8_t)v; }
void h_dma(State* s, uint8_t* rdram, uint32_t len, uint32_t write) {
    uint32_t n = len + 1, d = s->dram & 0xFFFFF8, m = s->mem;
    if (!(n & 3) && !(m & 3) && m + n <= 0x1000 && d + n <= 0x800000) { if (write) memcpy(rdram + d, dmem + m, n); else memcpy(dmem + m, rdram + d, n); return; }
    if (write) dma_dmem_to_rdram(rdram, m, s->dram, len); else dma_rdram_to_dmem(rdram, m, s->dram, len);
}
typedef sljit_sw (*Code)(State*, uint8_t*);
struct Asm {
    sljit_compiler* c; const uint8_t* text; int n; uint32_t base; std::vector<sljit_label*> lab; std::vector<std::pair<sljit_jump*, int>> jumps; std::vector<sljit_jump*> ind; std::string* err; bool ok = true; int H[32] = {}; int nsv = 0;
    static constexpr int S = SLJIT_S0, RAM = SLJIT_S1, R0 = SLJIT_R0, R1 = SLJIT_R1, R2 = SLJIT_R2, R3 = SLJIT_R3;
    uint32_t w(int i) { const uint8_t* p = text + i * 4; return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
    static int off(int r) { return offsetof(State, r) + 4 * r; }
    void get(int d, int r) { if (H[r]) sljit_emit_op1(c, SLJIT_MOV_U32, d, 0, H[r], 0); else if (r) sljit_emit_op1(c, SLJIT_MOV_U32, d, 0, SLJIT_MEM1(S), off(r)); else sljit_emit_op1(c, SLJIT_MOV, d, 0, SLJIT_IMM, 0); }
    void set(int r, int s) { if (H[r]) sljit_emit_op1(c, SLJIT_MOV_U32, H[r], 0, s, 0); else if (r) sljit_emit_op1(c, SLJIT_MOV_U32, SLJIT_MEM1(S), off(r), s, 0); }
    // 자주 쓰는 정수 레지스터는 부르기에도 남는 기계 레지스터에 둔다
    void pick() {
        int cnt[32] = {}; for (int i = 0; i < n; i++) { uint32_t x = w(i); int op = x >> 26; if (op == 18 && (x >> 25 & 1)) continue; cnt[x >> 21 & 31]++; if (op != 50 && op != 58) cnt[x >> 16 & 31]++; if (!op) cnt[x >> 11 & 31]++; }
        cnt[0] = 0; int most = SLJIT_NUMBER_OF_SAVED_REGISTERS - 2;
#ifdef LIVE_TEST
        if (getenv("RSP_REGS")) most = std::min(most, atoi(getenv("RSP_REGS")));
#endif
        for (int k = 0; k < most; k++) { int b = 0; for (int i = 1; i < 32; i++) if (cnt[i] > cnt[b]) b = i; if (!b) break; cnt[b] = 0; H[b] = SLJIT_S(2 + k); nsv++; } }
    int reg(int r, int t) { if (r && H[r]) return H[r]; get(t, r); return t; }
    int out(int r) { return H[r] ? H[r] : R0; }
    void ptr(int d, size_t o) { sljit_emit_op2(c, SLJIT_ADD, d, 0, S, 0, SLJIT_IMM, (sljit_sw)o); }
    void imm(int d, sljit_sw v) { sljit_emit_op1(c, SLJIT_MOV, d, 0, SLJIT_IMM, v); }
    static size_t vr(int i) { return offsetof(State, rsp) + offsetof(RSP, vpu) + offsetof(RSP::VU, r) + 16 * i; }
    void call(const void* f, sljit_s32 a) { sljit_emit_icall(c, SLJIT_CALL, a, SLJIT_IMM, (sljit_sw)f); }
    void ret(RspExitReason r) { sljit_emit_return(c, SLJIT_MOV, SLJIT_IMM, (int)r); }
    void bin(int op, int d, int s, int t) { if (!d) return; int a = reg(s, R0), b = reg(t, R1), o = out(d); sljit_emit_op2(c, op, o, 0, a, 0, b, 0); if (!H[d]) set(d, R0); }
    void bini(int op, int d, int s, sljit_sw v) { if (!d) return; int a = reg(s, R0), o = out(d); sljit_emit_op2(c, op, o, 0, a, 0, SLJIT_IMM, v); if (!H[d]) set(d, R0); }
    void less(int d, bool sg, int s, int t, bool im, sljit_sw v) { if (!d) return; get(R0, s); if (!im) get(R1, t); int f = sg ? SLJIT_SIG_LESS : SLJIT_LESS;
        sljit_emit_op2u(c, SLJIT_SUB32 | (sg ? SLJIT_SET_SIG_LESS : SLJIT_SET_LESS), R0, 0, im ? SLJIT_IMM : R1, im ? v : 0); sljit_emit_op_flags(c, SLJIT_MOV, R0, 0, f); set(d, R0); }
    void bad(int i) { if (ok) { char t[96]; snprintf(t, sizeof t, "소리 처리기의 모르는 명령 %X: %08X", base + i * 4, w(i)); *err = t; } ok = false; }
    void go(uint32_t t) { t = (t | 0x1000) & 0x1FFC; int k = ((int)t - (int)base) / 4; if (t < base || k >= n) { ret(RspExitReason::UnhandledJumpTarget); return; } jumps.push_back({sljit_emit_jump(c, SLJIT_JUMP), k}); }
    void one(int i, bool delay);
};
void Asm::one(int i, bool delay) {
    const uint32_t x = w(i), pc = base + i * 4; const int op = x >> 26, rs = x >> 21 & 31, rt = x >> 16 & 31, rd = x >> 11 & 31, sa = x >> 6 & 31, fn = x & 63; const sljit_sw si = (int16_t)x, ui = (uint16_t)x;
    auto slot = [&] { if (i + 1 < n) one(i + 1, true); };
    auto ldst = [&](const void* f, bool st) { get(R0, rs); sljit_emit_op2(c, SLJIT_ADD32, R0, 0, R0, 0, SLJIT_IMM, si); if (st) { get(R1, rt); call(f, SLJIT_ARGS2V(32, 32)); } else { call(f, SLJIT_ARGS1(32, 32)); set(rt, R0); } };
    auto br = [&](int t, bool two) { int a = reg(rs, R0), b = two ? reg(rt, R1) : SLJIT_IMM; sljit_jump* sk = sljit_emit_cmp(c, (t ^ 1) | SLJIT_32, a, 0, b, 0); slot(); go(pc + 4 + ((int32_t)si << 2)); sljit_set_label(sk, sljit_emit_label(c)); };
    if (delay && (op == 1 || op == 2 || op == 3 || (op >= 4 && op <= 7) || (!op && (fn == 8 || fn == 9)))) return bad(i);
    switch (op) {
    case 0: switch (fn) {
        case 0: if (rd) { get(R0, rt); sljit_emit_op2(c, SLJIT_SHL32, R0, 0, R0, 0, SLJIT_IMM, sa); set(rd, R0); } return;
        case 2: bini(SLJIT_LSHR32, rd, rt, sa); return; case 3: bini(SLJIT_ASHR32, rd, rt, sa); return;
        case 4: bin(SLJIT_MSHL32, rd, rt, rs); return; case 6: bin(SLJIT_MLSHR32, rd, rt, rs); return; case 7: bin(SLJIT_MASHR32, rd, rt, rs); return;
        case 8: case 9: get(R0, rs); sljit_emit_op1(c, SLJIT_MOV_U32, SLJIT_MEM1(S), offsetof(State, jt), R0, 0); if (fn == 9 && rd) { imm(R0, pc + 8); set(rd, R0); } slot(); ind.push_back(sljit_emit_jump(c, SLJIT_JUMP)); return;
        case 13: ret(RspExitReason::Broke); return;
        case 32: case 33: bin(SLJIT_ADD32, rd, rs, rt); return; case 34: case 35: bin(SLJIT_SUB32, rd, rs, rt); return;
        case 36: bin(SLJIT_AND32, rd, rs, rt); return; case 37: bin(SLJIT_OR32, rd, rs, rt); return; case 38: bin(SLJIT_XOR32, rd, rs, rt); return;
        case 39: if (rd) { get(R0, rs); get(R1, rt); sljit_emit_op2(c, SLJIT_OR32, R0, 0, R0, 0, R1, 0); sljit_emit_op2(c, SLJIT_XOR32, R0, 0, R0, 0, SLJIT_IMM, -1); set(rd, R0); } return;
        case 42: less(rd, true, rs, rt, false, 0); return; case 43: less(rd, false, rs, rt, false, 0); return; }
        return bad(i);
    case 1: if (rt == 0) { br(SLJIT_SIG_LESS, false); return; } if (rt == 1) { br(SLJIT_SIG_GREATER_EQUAL, false); return; } return bad(i);
    case 3: imm(R0, pc + 8); set(31, R0); [[fallthrough]];
    case 2: slot(); go(x << 2); return;
    case 4: br(SLJIT_EQUAL, true); return; case 5: br(SLJIT_NOT_EQUAL, true); return; case 6: br(SLJIT_SIG_LESS_EQUAL, false); return; case 7: br(SLJIT_SIG_GREATER, false); return;
    case 8: case 9: bini(SLJIT_ADD32, rt, rs, si); return; case 10: less(rt, true, rs, 0, true, si); return; case 11: less(rt, false, rs, 0, true, si); return;
    case 12: bini(SLJIT_AND32, rt, rs, ui); return; case 13: bini(SLJIT_OR32, rt, rs, ui); return; case 14: bini(SLJIT_XOR32, rt, rs, ui); return;
    case 15: if (rt) { imm(R0, ui << 16); set(rt, R0); } return;
    case 16:
        if (rs == 0) { if (rt) { imm(R0, 0); set(rt, R0); } return; }
        if (rs != 4) return bad(i);
        if (rd == 0 || rd == 1) { get(R0, rt); sljit_emit_op1(c, SLJIT_MOV_U32, SLJIT_MEM1(S), rd == 0 ? offsetof(State, mem) : offsetof(State, dram), R0, 0); return; }
        if (rd == 2 || rd == 3) { sljit_emit_op1(c, SLJIT_MOV, R0, 0, S, 0); sljit_emit_op1(c, SLJIT_MOV, R1, 0, RAM, 0); get(R2, rt); imm(R3, rd == 3); call((void*)h_dma, SLJIT_ARGS4V(P, P, 32, 32)); return; }
        return;
    case 18: {
        if (x >> 25 & 1) {
            const int e = x >> 21 & 15; if (fn == 0x37 || fn == 0x3F) return;
            for (auto& a : arith) if (a.fn == fn) { ptr(R0, offsetof(State, rsp)); ptr(R1, vr(sa)); if (a.index) imm(R2, fn == 2 || fn == 10 ? rd : rd & 7); else ptr(R2, vr(rd)); ptr(R3, vr(rt)); call((void*)a.f[e], SLJIT_ARGS4V(P, P, P, P)); return; }
            return bad(i); }
        const int e = x >> 7 & 15;
        if (rs == 0) { ptr(R0, offsetof(State, rsp)); ptr(R1, offsetof(State, junk)); ptr(R2, vr(rd)); call((void*)mfc2[e], SLJIT_ARGS3V(P, P, P)); if (rt) { sljit_emit_op1(c, SLJIT_MOV_U32, R0, 0, SLJIT_MEM1(S), offsetof(State, junk)); set(rt, R0); } return; }
        if (rs == 4) { ptr(R0, offsetof(State, rsp)); get(R1, rt); ptr(R2, vr(rd)); call((void*)mtc2[e], SLJIT_ARGS3V(P, 32, P)); return; }
        return bad(i); }
    case 32: ldst((void*)h_lb, false); return; case 33: ldst((void*)h_lh, false); return; case 35: case 39: ldst((void*)h_lw, false); return; case 36: ldst((void*)h_lbu, false); return; case 37: ldst((void*)h_lhu, false); return;
    case 40: ldst((void*)h_sb, true); return; case 41: ldst((void*)h_sh, true); return; case 43: ldst((void*)h_sw, true); return;
    case 50: case 58: {
        const int e = x >> 7 & 15; if (rd > 11) return bad(i); const Mv& m = op == 50 ? lwc2[rd] : swc2[rd]; if (!m.f[e]) return bad(i);
        ptr(R0, offsetof(State, rsp)); if (m.index) imm(R1, rt); else ptr(R1, vr(rt)); get(R2, rs); imm(R3, ((int8_t)(x << 1)) >> 1); call((void*)m.f[e], SLJIT_ARGS4V(P, P, 32, 32)); return; }
    }
    bad(i);
}
Code build(const uint8_t* text, int size, uint32_t base, std::string& err) {
    Asm a; a.c = sljit_create_compiler(nullptr); a.text = text; a.n = size / 4; a.base = base; a.err = &err; a.lab.resize(a.n);
    a.pick(); sljit_emit_enter(a.c, 0, SLJIT_ARGS2(W, P, P), 4, 2 + a.nsv, 0); for (int i = 1; i < 32; i++) if (a.H[i]) a.imm(a.H[i], i == 1 ? 0xFC0 : 0);
    for (int i = 0; i < a.n && a.ok; i++) { a.lab[i] = sljit_emit_label(a.c); a.one(i, false); }
    a.ret(RspExitReason::ImemOverrun); void** tab = new void*[a.n];
    if (!a.ind.empty()) {
        sljit_label* l = sljit_emit_label(a.c); for (auto* j : a.ind) sljit_set_label(j, l);
        sljit_emit_op1(a.c, SLJIT_MOV_U32, Asm::R0, 0, SLJIT_MEM1(Asm::S), offsetof(State, jt)); sljit_emit_op2(a.c, SLJIT_OR, Asm::R0, 0, Asm::R0, 0, SLJIT_IMM, 0x1000); sljit_emit_op2(a.c, SLJIT_AND, Asm::R0, 0, Asm::R0, 0, SLJIT_IMM, 0x1FFC); sljit_emit_op2(a.c, SLJIT_SUB, Asm::R0, 0, Asm::R0, 0, SLJIT_IMM, base);
        sljit_jump* o = sljit_emit_cmp(a.c, SLJIT_GREATER_EQUAL, Asm::R0, 0, SLJIT_IMM, a.n * 4); a.imm(Asm::R1, (sljit_sw)tab); sljit_emit_op1(a.c, SLJIT_MOV_P, Asm::R0, 0, SLJIT_MEM2(Asm::R1, Asm::R0), 1); sljit_emit_ijump(a.c, SLJIT_JUMP, Asm::R0, 0);
        sljit_set_label(o, sljit_emit_label(a.c)); a.ret(RspExitReason::UnhandledJumpTarget);
    }
    void* code = nullptr; for (auto& j : a.jumps) sljit_set_label(j.first, a.lab[j.second]);
    if (a.ok) { code = sljit_generate_code(a.c, 0, nullptr); if (!code && err.empty()) err = "소리 처리기 변환 실패"; }
    if (code) { for (int i = 0; i < a.n; i++) tab[i] = (void*)sljit_get_label_addr(a.lab[i]); }
    sljit_free_compiler(a.c); return (Code)code;
}
Code g_audio, g_jpeg; State g_state;     // run_task가 한 번에 하나만 부른다
RspExitReason run(Code f, uint8_t* rdram) { memset((void*)&g_state, 0, sizeof g_state); g_state.r[1] = 0xFC0; int r = (int)f(&g_state, rdram); if (r != (int)RspExitReason::Broke) printf("[rsp] 이상 종료 %d 목적지 %04X\n", r, g_state.jt); return (RspExitReason)r; }
RspExitReason run_audio(uint8_t* rdram, uint32_t) { return run(g_audio, rdram); }
RspExitReason run_jpeg(uint8_t* rdram, uint32_t) { return run(g_jpeg, rdram); }
}
bool live_build_rsp(const uint8_t* rom, void*& audio, void*& jpeg, std::string& err) {
    g_audio = build(rom + game.audio_rom, game.audio_size, 0x1080, err); if (!g_audio) return false;
    if (game.extra_rom) { g_jpeg = build(rom + game.extra_rom, game.extra_size, 0x1080, err); if (!g_jpeg) return false; }
    audio = (void*)run_audio; jpeg = g_jpeg ? (void*)run_jpeg : nullptr; return true;
}
#ifdef LIVE_TEST
#ifdef TEST_DUAL
void test_jit_finish();
#else
static void test_jit_finish() {}
#endif
int live_rsp_test(const uint8_t* text, int size, uint8_t* rdram, uint8_t* state_out, size_t& state_size, std::string& err) { Code f = build(text, size, 0x1080, err); if (!f) return -1; test_jit_finish(); static uint8_t init[sizeof(State)]; memcpy(init, state_out, sizeof init < state_size ? sizeof init : state_size); memcpy((void*)&g_state, init, sizeof g_state); memset(g_state.r, 0, sizeof g_state.r); g_state.r[1] = 0xFC0; int r = (int)f(&g_state, rdram); memcpy(state_out, (void*)&g_state, sizeof g_state); state_size = sizeof g_state; return r; }
#endif
