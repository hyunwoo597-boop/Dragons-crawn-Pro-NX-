// MIPS → 기계어 변환기 (ARM64, x86-64). 자세한 설명은 live.hpp
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include "live.hpp"
#include "game.hpp"
#include "recomp.h"
#ifdef __SWITCH__
#define SLJIT_HAVE_CONFIG_PRE 1
#endif
#include "sljitLir.h"

static uint16_t code_sum(const uint8_t* rom, uint32_t at, uint32_t n) {
    uint32_t h = 2166136261u; size_t k = 0; while (k < live_patched_count && live_patched[k] < at) k++;
    for (uint32_t i = at; i < at + n; i++) { uint8_t v = rom[i]; if (k < live_patched_count && live_patched[k] == i) { v = 0; k++; } h = (h ^ v) * 16777619u; }
    uint16_t r = (uint16_t)(h ^ h >> 16); return r ? r : 1;
}
int live_check(const uint8_t* rom, size_t size, int& total, std::string& where) {
    int bad = 0; total = 0;
    for (size_t i = 0; i < live_bank_count; i++) { const LiveBank& b = live_banks[i]; for (int k = 0; k < b.nfn; k++) { const LiveFn& f = b.fn[k]; if (!f.size || !f.sum) continue; total++; const uint32_t at = b.rom + f.ram - b.ram, n = f.size & ~3u;
        if ((size_t)at + n <= size && code_sum(rom, at, n) == f.sum) continue; if (bad++ < 12) { char t[48]; snprintf(t, sizeof t, " %s:%08X", b.name, f.ram); where += t; } } }
    return bad;
}


static size_t g_rom_size = ~size_t(0);
std::vector<LiveCave> live_caves;
namespace {
typedef unsigned __int128 M;
constexpr int HI = 32, LO = 33, CC = 34, F0 = 35, NR = 67;
constexpr M B(int r) { return (M)1 << r; }
constexpr M GP = (((M)1) << 32) - 2;            // r1..r31
constexpr M FP = (((M)1 << 32) - 1) << F0;
constexpr M LOCAL = B(HI) | B(LO) | B(CC);      // 함수 밖으로 나가지 않는 값
constexpr M OUT = (GP | FP) & ~B(1);            // 부르거나 돌아갈 때 살아 있는 값 (at 제외)

#if defined(__aarch64__) || defined(_M_ARM64) || defined(LIVE_ARM)
constexpr bool ARM = true;
constexpr int NHP = 3;
const int kInt[] = {SLJIT_R5, SLJIT_R6, SLJIT_R7, SLJIT_R8, SLJIT_R9, SLJIT_R(10), SLJIT_R(11), SLJIT_R(12), SLJIT_R(13), SLJIT_R(14), SLJIT_R(15)};
const int kSav[] = {SLJIT_S3, SLJIT_S4, SLJIT_S5, SLJIT_S6, SLJIT_S7, SLJIT_S8, SLJIT_S9};
constexpr int NSCR = 16, NFLT = 22;
#else
constexpr bool ARM = false;
constexpr int NHP = 2;
const int kInt[] = {SLJIT_R4, SLJIT_R5, SLJIT_R6};
const int kSav[] = {SLJIT_S3, SLJIT_S4, SLJIT_S5};
constexpr int NSCR = 7, NFLT = 15;
#endif
constexpr int RD = SLJIT_S0, CX = SLJIT_S1, SPH = SLJIT_S2, T0 = SLJIT_R0, T1 = SLJIT_R1;
constexpr int HPR[3] = {SLJIT_R2, SLJIT_R3, SLJIT_R4};
constexpr int FT0 = SLJIT_FR0, FT1 = SLJIT_FR1;
constexpr sljit_s32 AVV = SLJIT_ARGS2V(P, P);
constexpr uint32_t K0 = 0x80000000u;
constexpr int SPILL = offsetof(recomp_context, cop0_regs) + 4 * 28;

int home(int r) {
    if (r < 32) return offsetof(recomp_context, r0) + 8 * r;
    if (r == HI) return offsetof(recomp_context, hi);
    if (r == LO) return offsetof(recomp_context, lo);
    if (r == CC) return offsetof(recomp_context, cop0_regs) + 4 * 30;
    return offsetof(recomp_context, f0) + 8 * (r - F0);
}
uint32_t host_off(uint32_t a) { return (uint32_t)recomp_mem_addr((gpr)(int32_t)a); }

// ---------------------------------------------------------------- 명령 해석
enum Kind : uint8_t { ALU, LOADG, STOREG, UNAL, FPU, BR, J, JAL, JR, JALR, BRK, RARE, NOP, BAD };
struct In {
    uint32_t w; Kind k; uint8_t op, fn, rs, rt, rd, sa; bool likely, link, m64;
    int32_t imm; M ru, rdm, mu, md; uint32_t target;
};
M f1(int n) { return B(F0 + n); }
M fodd(int n) { return n & 1 ? f1(n) | f1(n - 1) : 0; }

void decode(uint32_t w, uint32_t pc, In& i) {
    i = {}; i.w = w; i.op = w >> 26; i.fn = w & 63; i.rs = w >> 21 & 31; i.rt = w >> 16 & 31; i.rd = w >> 11 & 31; i.sa = w >> 6 & 31; i.imm = (int16_t)w;
    auto g = [](int r) -> M { return r ? B(r) : 0; };
    M s = g(i.rs), t = g(i.rt), d = g(i.rd);
    auto br = [&](M use, bool lk, bool link = false) { i.k = BR; i.ru = use; i.likely = lk; i.link = link; i.target = pc + 4 + (i.imm << 2); };
    auto rare = [&] { i.k = RARE; };
    i.k = ALU;
    if (!w) { i.k = NOP; return; }
    switch (i.op) {
    case 0:
        switch (i.fn) {
        case 0: case 2: case 3: i.ru = t; i.rdm = d; break;
        case 4: case 6: case 7: i.ru = s | t; i.rdm = d; break;
        case 8: i.k = JR; i.ru = i.rs == 31 ? 0 : s; break;
        case 9: i.k = JALR; i.ru = s; break;
        case 13: i.k = BRK; break;
        case 15: i.k = NOP; break;
        case 16: i.ru = B(HI); i.rdm = d; break;
        case 17: i.ru = s; i.rdm = B(HI); break;
        case 18: i.ru = B(LO); i.rdm = d; break;
        case 19: i.ru = s; i.rdm = B(LO); break;
        case 24: case 25: case 26: case 27: i.ru = s | t; i.rdm = B(HI) | B(LO); break;
        case 28: case 29: case 30: case 31: rare(); i.m64 = true; break;
        case 32: case 33: case 34: case 35: case 36: case 37: case 38: case 39: case 42: case 43: i.ru = s | t; i.rdm = d; break;
        case 44: case 45: case 46: case 47: case 20: case 22: case 23: i.ru = s | t; i.rdm = d; i.m64 = true; break;
        case 56: case 58: case 59: case 60: case 62: case 63: i.ru = t; i.rdm = d; i.m64 = true; break;
        default: i.k = BAD; }
        break;
    case 1:
        switch (i.rt) {
        case 0: case 1: br(s, false); break; case 2: case 3: br(s, true); break;
        case 16: case 17: br(s, false, true); break; case 18: case 19: br(s, true, true); break;
        default: i.k = BAD; }
        break;
    case 2: case 3: i.k = i.op == 2 ? J : JAL; i.target = ((pc + 4) & 0xF0000000) | (w & 0x3FFFFFF) << 2; break;
    case 4: case 5: br(s | t, false); break;
    case 6: case 7: br(s, false); break;
    case 20: case 21: br(s | t, true); break;
    case 22: case 23: br(s, true); break;
    case 8: case 9: case 10: case 11: case 12: case 13: case 14: i.ru = s; i.rdm = t; break;
    case 15: i.rdm = t; break;
    case 24: case 25: i.ru = s; i.rdm = t; i.m64 = true; break;
    case 16: rare(); break;
    case 17: {
        i.k = FPU; int ft = i.rt, fs = i.rd, fd = i.sa;
        switch (i.rs) {
        case 0: i.rdm = t; if (fs & 1) i.mu = fodd(fs); else i.ru = f1(fs); break;            // mfc1
        case 4: i.ru = t; if (fs & 1) i.mu = i.md = fodd(fs); else i.rdm = f1(fs); break;     // mtc1
        case 1: i.rdm = t; i.mu = f1(fs); i.m64 = true; break;                                // dmfc1
        case 5: i.ru = t; i.md = f1(fs); i.m64 = true; break;                                 // dmtc1
        case 2: case 6: rare(); break;
        case 8: i.k = BR; i.ru = B(CC); i.likely = w >> 17 & 1; i.target = pc + 4 + (i.imm << 2); break;
        case 16: case 20: {
            bool W = i.rs == 20;
            if (W) { if (i.fn != 32 && i.fn != 33) { i.k = BAD; break; }
                if (fs & 1) i.mu = fodd(fs); else i.ru = f1(fs);
                if (i.fn == 32) i.rdm = f1(fd); else i.md = f1(fd); break; }
            if (i.fn < 4) { i.ru = f1(fs) | f1(ft); i.rdm = f1(fd); }
            else if (i.fn == 5 || i.fn == 6 || i.fn == 7 || i.fn == 4) { i.ru = f1(fs); i.rdm = f1(fd); }
            else if (i.fn == 13) { i.ru = f1(fs); if (fd & 1) i.mu = i.md = fodd(fd); else i.rdm = f1(fd); }
            else if (i.fn == 33) { i.ru = f1(fs); i.md = f1(fd); }
            else if (i.fn >= 48) { i.ru = f1(fs) | f1(ft); i.rdm = B(CC); }
            else rare();
            break; }
        case 17:
            if (i.fn < 4) { i.mu = f1(fs) | f1(ft); i.md = f1(fd); }
            else if (i.fn == 5 || i.fn == 6 || i.fn == 7 || i.fn == 4) { i.mu = f1(fs); i.md = f1(fd); }
            else if (i.fn == 13) { i.mu = f1(fs) | fodd(fd); if (fd & 1) i.md = fodd(fd); else i.rdm = f1(fd); }
            else if (i.fn == 32) { i.mu = f1(fs); i.rdm = f1(fd); }
            else if (i.fn >= 48) { i.mu = f1(fs) | f1(ft); i.rdm = B(CC); }
            else rare();
            break;
        case 21: rare(); break;
        default: i.k = BAD; }
        break; }
    case 32: case 33: case 35: case 36: case 37: i.k = LOADG; i.ru = s; i.rdm = t; break;
    case 39: case 55: i.k = LOADG; i.ru = s; i.rdm = t; i.m64 = true; break;
    case 34: case 38: i.k = UNAL; i.ru = s | t; i.rdm = t; break;
    case 42: case 46: i.k = UNAL; i.ru = s | t; break;
    case 26: case 27: case 44: case 45: rare(); i.m64 = true; break;
    case 40: case 41: case 43: i.k = STOREG; i.ru = s | t; break;
    case 63: i.k = STOREG; i.ru = s | t; i.m64 = true; break;
    case 47: rare(); break;
    case 49: i.k = LOADG; i.ru = s; if (i.rt & 1) i.mu = i.md = fodd(i.rt); else i.rdm = f1(i.rt); break;
    case 57: i.k = STOREG; i.ru = s; if (i.rt & 1) i.mu = fodd(i.rt); else i.ru |= f1(i.rt); break;
    case 53: i.k = LOADG; i.ru = s; i.md = f1(i.rt); break;
    case 61: i.k = STOREG; i.ru = s; i.mu = f1(i.rt); break;
    default: i.k = BAD; }
}

// ---------------------------------------------------------------- 상태
struct St {
    M V = 0, D = 0;             // 기계 레지스터에 있음 / 메모리보다 새로움
    uint32_t K = 0, S = 0;      // 값을 아는 상수 / 위 32비트까지 맞음
    int32_t k[32];
    int8_t hp[3] = {-1, -1, -1}; uint8_t age[3] = {0, 0, 0}, clock = 0;
};
struct Block { int s, e; int fall = -1, taken = -1; int pred = -1, npred = 0; bool reach = false, merge = false, table = false, loop = false, cold = false, call = false, exit = false;
    M use = 0, def = 0, need = 0, live = 0, vin = 0, din = 0, vout = 0, dout = 0; sljit_label* label = nullptr; };
struct Call { sljit_jump* j; int fn; };

struct Gen {
    const LiveBank& b; const uint8_t* rom; const LiveOptions& o; LiveFind find_main; std::string& err;
    sljit_compiler* c = nullptr;
    std::vector<sljit_label*> flabel; std::vector<Call> calls; std::vector<sljit_jump*> slow_jumps;
    struct Tab { sljit_label* base; std::vector<sljit_label*> l; void** out; }; std::vector<Tab> tabs;
    void *i_getfn = nullptr, *i_break = nullptr, *i_pause = nullptr, *i_swerr = nullptr, *i_yield = nullptr, *i_pre = nullptr; int nwait = 0;
    // 함수 하나
    std::vector<In> in; std::vector<Block> bl; std::vector<int> bat; std::vector<M> liveaft; std::vector<uint8_t> lead;
    int H[NR]; M A = 0; uint32_t ram = 0; int n = 0; bool useSP = false, m64 = false; St st; int nsav = 0, nflt = 2; int idx = 0; int cur = 0; int fidx = 0;
    struct Slow { sljit_jump* j; sljit_label* back; int h; int off; }; std::vector<Slow> slow;
    struct Stub { sljit_jump* j; St st; int delay; int target; }; std::vector<Stub> stubs;
    struct Err { sljit_jump* j; uint32_t jr, tab; int t; }; std::vector<Err> errs; struct JtRef { int tab; const LiveJt* jt; uint32_t lo; }; std::vector<JtRef> jts; bool leaving = false;
    std::vector<std::unique_ptr<St>> inherit;
    int ccfuse = -1;

    Gen(const LiveBank& b_, const uint8_t* r, const LiveOptions& o_, LiveFind f, std::string& e) : b(b_), rom(r), o(o_), find_main(f), err(e) {}
    uint32_t word(uint32_t a) const { const LiveCave* v = in_bank(a) ? nullptr : cave(a); const uint8_t* p = v ? rom + v->rom + (a - v->ram) : rom + b.rom + (a - b.ram); return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
    int find(uint32_t a) const { int l = 0, h = b.nfn; while (l < h) { int m = (l + h) / 2; if (b.fn[m].ram < a) l = m + 1; else h = m; } if (l < b.nfn && b.fn[l].ram == a) return l; for (size_t i = 0; i < extra.size(); i++) if (extra[i].ram == a) return b.nfn + (int)i; return -1; }
    // 기준과 코드가 다른 롬: 표에 없는 함수와 점프표를 스스로 찾는다
    std::vector<LiveFn> extra; std::vector<std::unique_ptr<LiveJt>> xjt; bool mod = false; int changed = 0;
    const LiveFn& fnat(int f) const { return f < b.nfn ? b.fn[f] : extra[f - b.nfn]; }
    uint32_t next_known(uint32_t a) const { for (int i = 0; i < b.nfn; i++) if (b.fn[i].ram > a && !(b.fn[i].size & 1)) return b.fn[i].ram; return b.ram + b.size; }
    // 패치가 덧붙인 코드: 함수 중간에서 j로 나갔다가 다른 중간으로 돌아온다. 그런 조각은 부르지 않고 함수 뒤에 이어 붙여 한 함수로 바꾼다
    const LiveCave* cave(uint32_t a) const { if (!(a & 3)) for (const std::vector<LiveCave>* l : {(const std::vector<LiveCave>*)&live_caves, &o.fixed}) for (auto& v : *l) if (a >= v.ram && a < v.ram + v.size) return &v; return nullptr; }
    bool known(uint32_t a) const { if (find_main && find_main(a)) return true; for (size_t i = 0; i < live_sys_count; i++) if (live_sys[i].ram == a) return true; return false; }      // 다른 묶음에 이미 있는 함수
    struct Piece { uint32_t ram; int at, cnt; }; std::vector<Piece> pieces; int nm = 0;     // nm: 함수 본래의 명령 수
    int T(uint32_t a) const { if (a >= ram && a < ram + nm * 4) return (int)((a - ram) / 4); for (auto& q : pieces) if (a >= q.ram && a < q.ram + q.cnt * 4) return q.at + (int)((a - q.ram) / 4); return -1; }
    uint32_t pc(int i) const { if (i < nm) return ram + i * 4; for (auto& q : pieces) if (i >= q.at && i < q.at + q.cnt) return q.ram + (i - q.at) * 4; return 1; }
    int run_len(uint32_t t) const {     // t부터 되돌아갈 수 없는 점프까지 (그 너머로 건너뛰는 분기가 있으면 거기까지)
        uint32_t far = t; for (int k = 0; k < 2048; k++) { const uint32_t a = t + k * 4; if (!in_bank(a) && !cave(a)) return k; In x; decode(word(a), a, x);
            if (x.k == BAD) return k + 1; if (x.k == BR && x.target > far && x.target < t + 0x2000) far = x.target; if ((x.k == J || x.k == JR || (x.k == BR && !x.link && x.op == 4 && !x.rs && !x.rt)) && a + 4 >= far) return k + 2; }
        return 2048; }
    int add_extra(uint32_t t) { if (!in_bank(t) && cave(t)) { extra.push_back({t, (uint32_t)run_len(t) * 4, 0}); flabel.push_back(nullptr); return b.nfn + (int)extra.size() - 1; } if ((t & 3) || t < b.ram || t >= b.ram + b.size) return -1; extra.push_back({t, next_known(t) - t, 0}); flabel.push_back(nullptr); return b.nfn + (int)extra.size() - 1; }
    M out() const { return mod ? GP | FP | LOCAL : OUT; }       // 번역 패치의 함수는 기준 함수의 경계에 걸쳐 있을 수 있어 아무 값도 버리지 않는다
    bool in_bank(uint32_t a) const { return !(a & 3) && a >= b.ram && a < b.ram + b.size; }
    const LiveJt* jtab(int i);
    bool fail(const char* m) { char t[160]; snprintf(t, sizeof t, "%s %08X+%X: %s", b.name, ram, idx * 4, m); err = t; return false; }

    // -------- 짧은 이름
    void op1(int op, sljit_s32 d, sljit_sw dw, sljit_s32 s, sljit_sw sw) { sljit_emit_op1(c, op, d, dw, s, sw); }
    void op2(int op, sljit_s32 d, sljit_s32 a, sljit_sw aw, sljit_s32 b, sljit_sw bw) { sljit_emit_op2(c, op, d, 0, a, aw, b, bw); }
    struct Op { sljit_s32 a; sljit_sw w; };
    Op ctx(int r) { return {SLJIT_MEM1(CX), home(r)}; }

    // -------- 레지스터 값
    void hp_drop(int r) { for (int i = 0; i < NHP; i++) if (st.hp[i] == r) st.hp[i] = -1; }
    void load(int r) {      // 기계 레지스터에 올린다
        if (!H[r] || (st.V & B(r))) return;
        if (r >= F0) sljit_emit_fop1(c, SLJIT_MOV_F32, H[r], 0, SLJIT_MEM1(CX), home(r));
        else if (r < 32 && (st.K >> r & 1)) { op1(SLJIT_MOV, H[r], 0, SLJIT_IMM, st.k[r]); st.S |= 1u << r; }
        else { op1(SLJIT_MOV, H[r], 0, SLJIT_MEM1(CX), home(r)); if (r < 32) st.S |= 1u << r; }
        st.V |= B(r);
    }
    Op src(int r) {         // 정수 읽기 (아래 32비트가 맞음; m64 함수에서는 전체가 맞음)
        if (r == 0) return {SLJIT_IMM, 0};
        if (r < 32 && (st.K >> r & 1)) return {SLJIT_IMM, st.k[r]};
        if (H[r]) { load(r); return {H[r], 0}; }
        return ctx(r);
    }
    void ext(int r) { if (r < 32 && H[r] && (st.V & B(r)) && !(st.S >> r & 1)) { op1(SLJIT_MOV_S32, H[r], 0, H[r], 0); st.S |= 1u << r; } }
    Op src64(int r) { Op x = src(r); if (r && r < 32 && !(st.K >> r & 1)) ext(r); return x; }
    int dst(int r) { return H[r] ? H[r] : T0; }
    bool full(int r) const { return r == 0 || r >= 32 || (st.K >> r & 1) || !H[r] || (st.S >> r & 1); }
    // 결과 기록. full = 위쪽 32비트까지 맞음
    void put(int r, bool full) {
        if (r == 0) return;
        if (r < 32) { hp_drop(r); st.K &= ~(1u << r); }
        if (H[r]) { st.V |= B(r); st.D |= B(r); if (r < 32) { if (full) st.S |= 1u << r; else st.S &= ~(1u << r); if (m64 && !full) ext(r); } else if (m64 && !full && r <= LO) op1(SLJIT_MOV_S32, H[r], 0, H[r], 0); }
        else { if (!full) op1(SLJIT_MOV_S32, T0, 0, T0, 0); op1(SLJIT_MOV, SLJIT_MEM1(CX), home(r), T0, 0); st.D &= ~B(r); }
        if (r == 29 && useSP) sp_host();
    }
    void setk(int r, int32_t v) {
        if (r == 0) return;
        hp_drop(r); st.K |= 1u << r; st.k[r] = v; st.V &= ~B(r); st.D |= B(r);
        if (r == 29 && useSP) sp_host();
    }
    void sp_host() {
        Op s = src(29);
        op2(SLJIT_XOR32, SPH, s.a, s.w, SLJIT_IMM, (sljit_sw)(int32_t)K0); op2(SLJIT_ADD, SPH, SPH, 0, RD, 0);
    }
    void store(int r) {     // 새 값을 메모리에
        if (r >= F0) sljit_emit_fop1(c, SLJIT_MOV_F32, SLJIT_MEM1(CX), home(r), H[r], 0);
        else if (st.V & B(r)) { ext(r); if ((r == HI || r == LO) && !m64) op1(SLJIT_MOV_S32, H[r], 0, H[r], 0); op1(SLJIT_MOV, SLJIT_MEM1(CX), home(r), H[r], 0); }
        else if (r < 32 && (st.K >> r & 1)) op1(SLJIT_MOV, SLJIT_MEM1(CX), home(r), SLJIT_IMM, st.k[r]);
    }
    template <class F> static void each(M m, F f) { while (m) { uint64_t lo = (uint64_t)m; int i = lo ? __builtin_ctzll(lo) : 64 + __builtin_ctzll((uint64_t)(m >> 64)); f(i); m &= m - 1; } }
    void flush(M live) { each(st.D, [&](int r) { if (live >> r & 1) store(r); }); st.D = 0; }
    void forget() { st.V = 0; st.D = 0; st.K = 0; st.S = 0; st.hp[0] = st.hp[1] = st.hp[2] = -1; }
    void fflush1(M m) { each(m & st.D, [&](int r) { store(r); st.D &= ~B(r); }); }     // 메모리로 읽힐 값
    void fkill(M m) { st.V &= ~m; st.D &= ~m; }

    // -------- 게임 메모리 주소
    int hp_slot(int avoid = -1) { int best = -1; for (int i = 0; i < NHP; i++) { if (i == avoid) continue; if (st.hp[i] < 0) return i; if (best < 0 || (uint8_t)(st.clock - st.age[i]) > (uint8_t)(st.clock - st.age[best])) best = i; } return best; }
    int hostptr(int base, int off) {        // base의 실제 메모리 위치를 담은 레지스터
        for (int i = 0; i < NHP; i++) if (st.hp[i] == base) { st.age[i] = ++st.clock; return i; }
        Op s = src(base); int i = hp_slot(), h = HPR[i];
        op2(SLJIT_XOR32, h, s.a, s.w, SLJIT_IMM, (sljit_sw)(int32_t)K0);
        sljit_emit_op2u(c, SLJIT_AND32 | SLJIT_SET_Z, h, 0, SLJIT_IMM, (sljit_sw)(int32_t)0xFC000000);
        sljit_jump* j = sljit_emit_jump(c, SLJIT_NOT_ZERO); sljit_label* back = sljit_emit_label(c);
        op2(SLJIT_ADD, h, h, 0, RD, 0);
        slow.push_back({j, back, h, off}); st.hp[i] = o.strict ? -1 : base; st.age[i] = ++st.clock; return i;
    }
    // 읽고 쓸 자리. x = 0(4바이트), 2, 3 : 바이트 순서 보정. T1을 쓸 수 있다
    Op mem(int base, int off, int x) {
        if (base == 0 || (st.K >> base & 1)) return {SLJIT_MEM1(RD), (sljit_sw)(host_off((base ? (uint32_t)st.k[base] : 0u) + off) ^ x)};
        if (base == 29) return {SLJIT_MEM1(SPH), off ^ x};
        int h = HPR[hostptr(base, off)];
        if (!x) return {SLJIT_MEM1(h), off};
        if (off) { op2(SLJIT_ADD, T1, h, 0, SLJIT_IMM, off); op2(SLJIT_XOR, T1, T1, 0, SLJIT_IMM, x); }
        else op2(SLJIT_XOR, T1, h, 0, SLJIT_IMM, x);
        return {SLJIT_MEM1(T1), 0};
    }
    void addr(int base, int off, int d) {   // 정확한 위치를 d에
        if (base == 0 || (st.K >> base & 1)) op2(SLJIT_ADD, d, RD, 0, SLJIT_IMM, (sljit_sw)host_off((base ? (uint32_t)st.k[base] : 0u) + off));
        else if (base == 29) op2(SLJIT_ADD, d, SPH, 0, SLJIT_IMM, off);
        else { int h = HPR[hostptr(base, off)]; op2(SLJIT_ADD, d, h, 0, SLJIT_IMM, off); }
    }

    // -------- 부르기
    void icall(void* f, sljit_s32 args) { sljit_emit_icall(c, SLJIT_CALL, args, SLJIT_IMM, (sljit_sw)f); }
    void args() { op1(SLJIT_MOV, T0, 0, RD, 0); op1(SLJIT_MOV, T1, 0, CX, 0); }
    void check_sp() {
        if (!o.check_sp || !useSP) return;
        op2(SLJIT_XOR32, T0, SLJIT_MEM1(CX), home(29), SLJIT_IMM, (sljit_sw)(int32_t)K0); op2(SLJIT_ADD, T0, T0, 0, RD, 0);
        sljit_jump* ok = sljit_emit_cmp(c, SLJIT_EQUAL, T0, 0, SPH, 0); sljit_emit_op0(c, SLJIT_BREAKPOINT); sljit_set_label(ok, sljit_emit_label(c));
    }
    bool call_addr(uint32_t t, bool tail, M liveafter) {
        flush(tail ? GP | FP | out() : out() | (liveafter & LOCAL)); forget();
        if (((t >= b.ram && t < b.ram + b.size) || (cave(t) && !known(t))) && b.nfn) {
            int f = find(t); if (f < 0) f = add_extra(t); if (f < 0) return fail("모르는 함수를 부름");
            if (fnat(f).size) { args(); calls.push_back({sljit_emit_call(c, SLJIT_CALL, AVV), f}); return true; }
        }
        void* d = nullptr;
        for (size_t i = 0; i < live_sys_count && !d; i++) if (live_sys[i].ram == t && (o.direct_main || (t >= b.ram && t < b.ram + b.size))) d = o.import(live_sys[i].name);
        if (!d && o.direct_main && find_main) d = find_main(t);
        if (d) { args(); icall(d, AVV); return true; }
        op1(SLJIT_MOV, T0, 0, SLJIT_IMM, (int32_t)t); icall(i_getfn, SLJIT_ARGS1(P, W));
        lookup_go(); return true;
    }
    void lookup_go() { op1(SLJIT_MOV, SLJIT_R4, 0, T0, 0); args(); sljit_emit_icall(c, SLJIT_CALL, AVV, SLJIT_R4, 0); }
    void call_reg(int r, bool tail, M liveafter) {
        // 부를 주소는 메모리에 저장한 뒤 다시 읽는다 (레지스터가 바뀌기 전에 T0로)
        M l = tail ? GP | FP | out() : out() | (liveafter & LOCAL);
        flush(l | (r ? B(r) : 0)); forget();
        if (r) op1(SLJIT_MOV_S32, T0, 0, SLJIT_MEM1(CX), home(r)); else op1(SLJIT_MOV, T0, 0, SLJIT_IMM, 0);
        icall(i_getfn, SLJIT_ARGS1(P, W)); lookup_go();
    }
    void leave() { flush(out()); sljit_emit_return_void(c); }
    bool off_end() { uint32_t t = ram + n * 4; if (pieces.empty() && t < b.ram + b.size && (find(t) >= 0 || (mod && in_bank(t))) && !call_addr(t, true, 0)) return false; leave(); return true; }   // 끝까지 흘러가면 다음 함수로 이어진다

    // -------- 명령 하나
    int fkind(int r) { return H[r]; }
    Op fsrc(int f) { int r = F0 + f; if (H[r]) { load(r); return {H[r], 0}; } return ctx(r); }
    Op fdst(int f) { int r = F0 + f; if (H[r]) return {H[r], 0}; return ctx(r); }
    void fput(int f) { int r = F0 + f; if (H[r]) { st.V |= B(r); st.D |= B(r); } }
    Op dbl(int f) { return {SLJIT_MEM1(CX), home(F0 + f)}; }
    void odd_ptr() { op1(SLJIT_MOV_P, T1, 0, SLJIT_MEM1(CX), offsetof(recomp_context, f_odd)); }
    void fsqrt(bool d) {    // FT0 = sqrt(FT0)
        int r = sljit_get_register_index(d ? SLJIT_FLOAT_REGISTER : SLJIT_FLOAT_REGISTER, FT0);
        if (ARM) { uint32_t w = (d ? 0x1E61C000u : 0x1E21C000u) | r << 5 | r; sljit_emit_op_custom(c, &w, 4); }
        else { uint8_t w[4] = {(uint8_t)(d ? 0xF2 : 0xF3), 0x0F, 0x51, (uint8_t)(0xC0 | r << 3 | r)}; sljit_emit_op_custom(c, w, 4); }
    }
    static int fcond(int fn, bool dbl, bool set) {
        int f = fn & 7, base = dbl ? 0 : SLJIT_32; int t;
        if (f == 0 || f == 1) return -1;                         // 항상 거짓 (지금 엔진과 같은 규칙)
        if (f == 2 || f == 3) t = set ? SLJIT_ORDERED_EQUAL : SLJIT_UNORDERED_OR_NOT_EQUAL;
        else if (f == 4 || f == 5) t = set ? SLJIT_ORDERED_LESS : SLJIT_UNORDERED_OR_GREATER_EQUAL;
        else t = set ? SLJIT_ORDERED_LESS_EQUAL : SLJIT_UNORDERED_OR_GREATER;
        return t | base;
    }
    bool cc_dead_after(int i) const { return !(liveaft[i] >> CC & 1); }

    bool one(int i) {
        const In& x = in[i]; idx = i; if (sljit_get_compiler_error(c)) return fail("변환기 오류");
        if (o.hooks) hook(pc(i));
        switch (x.k) {
        case NOP: return true;
        case RARE: rare(x.w); return true;
        case BAD: return fail("모르는 명령");
        case BRK: flush(~(M)0); forget(); op1(SLJIT_MOV, T0, 0, SLJIT_IMM, (int32_t)pc(i)); icall(i_break, SLJIT_ARGS1V(W)); return true;
        case ALU: return alu(i, x);
        case LOADG: case STOREG: loadstore(x); return true;
        case UNAL: unal(x); return true;
        case FPU: fpu(i, x); return true;
        default: return fail("자리가 잘못된 분기"); }
    }
    void rare(uint32_t w) { flush(~(M)0); forget(); args(); op1(SLJIT_MOV, SLJIT_R2, 0, SLJIT_IMM, (sljit_sw)(uint32_t)w); icall((void*)live_rare, SLJIT_ARGS3V(P, P, W)); if (useSP) sp_host(); }
    void hook(uint32_t pc) {
        for (size_t i = 0; i < live_hook_count; i++) if (live_hooks[i].pc == pc && !strcmp(live_hooks[i].bank, b.name)) {
            void* f = o.import(live_hooks[i].name); if (!f) continue;
            flush(~(M)0); forget(); args(); icall(f, AVV); if (useSP) sp_host(); }
    }

    bool alu(int i, const In& x) {
        if (x.op == 0) {
            int d = x.rd; bool kt = !x.rt || (st.K >> x.rt & 1), ks = !x.rs || (st.K >> x.rs & 1); int32_t vt = x.rt ? st.k[x.rt] : 0, vs = x.rs ? st.k[x.rs] : 0;
            auto o2 = [&](int op, int a, int b_, bool full) { Op p = src(a), q = src(b_); op2(op, dst(d), p.a, p.w, q.a, q.w); put(d, full); };
            auto o264 = [&](int op, int a, int b_) { Op p = src(a), q = src(b_); bool f = full(a) && full(b_); op2(op, dst(d), p.a, p.w, q.a, q.w); put(d, f); };
            auto sh = [&](int op, int a, int n, bool full) { Op p = src(a); op2(op, dst(d), p.a, p.w, SLJIT_IMM, n); put(d, full); };
            switch (x.fn) {
            case 0: if (!d) return true; if (kt) { setk(d, (int32_t)((uint32_t)vt << x.sa)); return true; } if (!x.sa) { copy(d, x.rt, true); return true; } sh(SLJIT_SHL32, x.rt, x.sa, false); return true;
            case 2: if (!d) return true; if (kt) { setk(d, (int32_t)((uint32_t)vt >> x.sa)); return true; } sh(SLJIT_LSHR32, x.rt, x.sa, false); return true;
            case 3: if (!d) return true; if (kt) { setk(d, vt >> x.sa); return true; }
                if (m64) { Op p = src(x.rt); op2(SLJIT_ASHR, dst(d), p.a, p.w, SLJIT_IMM, x.sa); put(d, false); } else sh(SLJIT_ASHR32, x.rt, x.sa, false); return true;
            case 4: case 6: case 7: { if (!d) return true; Op p = src(x.rt), q = src(x.rs);
                if (x.fn == 7 && m64) { op2(SLJIT_AND32, T1, q.a, q.w, SLJIT_IMM, 31); op2(SLJIT_MASHR, dst(d), p.a, p.w, T1, 0); put(d, false); return true; }
                op2(x.fn == 4 ? SLJIT_MSHL32 : x.fn == 6 ? SLJIT_MLSHR32 : SLJIT_MASHR32, dst(d), p.a, p.w, q.a, q.w); put(d, false); return true; }
            case 16: case 18: { if (!d) return true; int s = x.fn == 16 ? HI : LO; Op p = src(s); op1(SLJIT_MOV, dst(d), 0, p.a, p.w); put(d, !H[s] || m64); return true; }
            case 17: case 19: { int t = x.fn == 17 ? HI : LO; Op p = src64(x.rs); op1(SLJIT_MOV, dst(t), 0, p.a, p.w); put(t, true); return true; }
            case 24: case 25: {
                bool hi = liveaft[i] >> HI & 1, lo = liveaft[i] >> LO & 1;
                if (!hi) { if (!lo) return true; Op p = src(x.rs), q = src(x.rt); op2(SLJIT_MUL32, dst(LO), p.a, p.w, q.a, q.w); put(LO, false); return true; }
                Op p = src(x.rs), q = src(x.rt); int mv = x.fn == 24 ? SLJIT_MOV_S32 : SLJIT_MOV_U32;
                ext32(mv, T0, p); ext32(mv, T1, q); op2(SLJIT_MUL, T1, T0, 0, T1, 0);
                if (lo) { op1(SLJIT_MOV32, dst(LO), 0, T1, 0); put(LO, false); }
                op2(SLJIT_LSHR, dst(HI), T1, 0, SLJIT_IMM, 32); put(HI, false); return true; }
            case 26: case 27: {
                bool hi = liveaft[i] >> HI & 1, lo = liveaft[i] >> LO & 1; if (!hi && !lo) return true; bool sg = x.fn == 26;
                Op p = src(x.rs), q = src(x.rt); int mv = sg ? SLJIT_MOV_S32 : SLJIT_MOV_U32; ext32(mv, T0, p); ext32(mv, T1, q);
                if (ARM) { if (hi) sljit_emit_op0(c, sg ? SLJIT_DIVMOD_S32 : SLJIT_DIVMOD_U32); else sljit_emit_op0(c, sg ? SLJIT_DIV_S32 : SLJIT_DIV_U32); }
                else sljit_emit_op0(c, sg ? SLJIT_DIVMOD_SW : SLJIT_DIVMOD_UW);
                if (hi) { op1(SLJIT_MOV32, H[HI] ? H[HI] : T1, 0, T1, 0); if (H[HI]) put(HI, false); }
                if (lo) { op1(SLJIT_MOV32, dst(LO), 0, T0, 0); put(LO, false); }
                if (hi && !H[HI]) { op1(SLJIT_MOV_S32, T0, 0, T1, 0); put(HI, true); }
                return true; }
            case 32: case 33: if (!d) return true; if (ks && kt) { setk(d, (int32_t)((uint32_t)vs + vt)); return true; }
                if (kt && !vt) { copy(d, x.rs, true); return true; } if (ks && !vs) { copy(d, x.rt, true); return true; }
                if (ks) o2(SLJIT_ADD32, x.rt, x.rs, false); else o2(SLJIT_ADD32, x.rs, x.rt, false); return true;
            case 34: case 35: if (!d) return true; if (ks && kt) { setk(d, (int32_t)((uint32_t)vs - vt)); return true; } o2(SLJIT_SUB32, x.rs, x.rt, false); return true;
            case 36: case 37: case 38: {
                if (!d) return true; if (ks && kt) { setk(d, x.fn == 36 ? vs & vt : x.fn == 37 ? vs | vt : vs ^ vt); return true; }
                if (x.fn != 36 && kt && !vt) { copy(d, x.rs, false); return true; } if (x.fn != 36 && ks && !vs) { copy(d, x.rt, false); return true; }
                o264(x.fn == 36 ? SLJIT_AND : x.fn == 37 ? SLJIT_OR : SLJIT_XOR, ks ? x.rt : x.rs, ks ? x.rs : x.rt); return true; }
            case 39: if (!d) return true; if (ks && kt) { setk(d, ~(vs | vt)); return true; }
                if (kt || ks) { int a = ks ? x.rt : x.rs; int32_t v = ks ? vs : vt; Op p = src(a); bool f = full(a); if (v) { op2(SLJIT_OR, dst(d), p.a, p.w, SLJIT_IMM, v); p = {dst(d), 0}; } op2(SLJIT_XOR, dst(d), p.a, p.w, SLJIT_IMM, -1); put(d, f); return true; }
                { Op p = src(x.rs), q = src(x.rt); bool f = full(x.rs) && full(x.rt); op2(SLJIT_OR, dst(d), p.a, p.w, q.a, q.w); op2(SLJIT_XOR, dst(d), dst(d), 0, SLJIT_IMM, -1); put(d, f); } return true;
            case 42: case 43: { if (!d) return true; if (ks && kt) { setk(d, x.fn == 42 ? vs < vt : (uint32_t)vs < (uint32_t)vt); return true; } Op p = src(x.rs), q = src(x.rt); less(d, x.fn == 42, p, q); return true; }
            case 44: case 45: if (d) o264(SLJIT_ADD, x.rs, x.rt); return true;
            case 46: case 47: if (d) o264(SLJIT_SUB, x.rs, x.rt); return true;
            case 20: case 22: case 23: { if (!d) return true; Op p = src64(x.rt); Op q = src64(x.rs); op2(x.fn == 20 ? SLJIT_MSHL : x.fn == 22 ? SLJIT_MLSHR : SLJIT_MASHR, dst(d), p.a, p.w, q.a, q.w); put(d, true); return true; }
            case 56: case 58: case 59: case 60: case 62: case 63: { if (!d) return true; Op p = src64(x.rt); int f = x.fn & 3; op2(f == 0 ? SLJIT_SHL : f == 2 ? SLJIT_LSHR : SLJIT_ASHR, dst(d), p.a, p.w, SLJIT_IMM, x.sa + (x.fn >= 60 ? 32 : 0)); put(d, true); return true; }
            }
            return fail("ALU");
        }
        int t = x.rt, s = x.rs; if (!t) return true; bool ks = !s || (st.K >> s & 1); int32_t v = s ? st.k[s] : 0; uint32_t u = (uint16_t)x.imm;
        switch (x.op) {
        case 15: setk(t, (int32_t)(u << 16)); return true;
        case 8: case 9: if (ks) { setk(t, (int32_t)((uint32_t)v + x.imm)); return true; } if (!x.imm) { copy(t, s, true); return true; }
            if (t == 29 && s == 29) {       // 스택 이동
                Op p = src(29); op2(SLJIT_ADD32, dst(29), p.a, p.w, SLJIT_IMM, x.imm); bool u2 = useSP; useSP = false; put(29, false); useSP = u2; if (u2 && !leaving) op2(SLJIT_ADD, SPH, SPH, 0, SLJIT_IMM, x.imm); return true; }
            { int h = -1; if (t == s) for (int q = 0; q < NHP; q++) if (st.hp[q] == s && base_later(i, s)) h = q;
              Op p = src(s); op2(SLJIT_ADD32, dst(t), p.a, p.w, SLJIT_IMM, x.imm); put(t, false);
              if (h >= 0) { op2(SLJIT_ADD, HPR[h], HPR[h], 0, SLJIT_IMM, x.imm); st.hp[h] = s; } } return true;
        case 10: case 11: { if (ks) { setk(t, x.op == 10 ? v < x.imm : (uint32_t)v < (uint32_t)x.imm); return true; } Op p = src(s); less(t, x.op == 10, p, {SLJIT_IMM, x.imm}); return true; }
        case 12: { if (ks) { setk(t, v & u); return true; } Op p = src(s); op2(m64 ? SLJIT_AND : SLJIT_AND32, dst(t), p.a, p.w, SLJIT_IMM, u); put(t, true); return true; }
        case 13: case 14: { if (ks) { setk(t, x.op == 13 ? v | u : v ^ u); return true; } if (!u) { copy(t, s, false); return true; } Op p = src(s); bool f = !H[s] || (st.S >> s & 1); op2(x.op == 13 ? SLJIT_OR : SLJIT_XOR, dst(t), p.a, p.w, SLJIT_IMM, u); put(t, f); return true; }
        case 24: case 25: { Op p = src64(s); op2(SLJIT_ADD, dst(t), p.a, p.w, SLJIT_IMM, x.imm); put(t, true); return true; }
        }
        return fail("ALU");
    }
    bool base_later(int i, int r) { for (int q = i + 1; q < bl[cur].e; q++) { const In& y = in[q]; if ((y.k == LOADG || y.k == STOREG || y.k == UNAL) && y.rs == r) return true; if (y.rdm >> r & 1) return y.op == 9 && y.rs == r ? base_later(q, r) : false; if (y.k == RARE || y.k == BRK || y.k == JAL || y.k == JALR) return false; } return false; }
    void ext32(int mv, int d, Op p) { if (p.a == SLJIT_IMM) op1(SLJIT_MOV, d, 0, SLJIT_IMM, mv == SLJIT_MOV_S32 ? (sljit_sw)(int32_t)p.w : (sljit_sw)(uint32_t)p.w); else op1(mv, d, 0, p.a, p.w); }
    void copy(int d, int s, bool is32) {
        if (st.K >> s & 1) { setk(d, st.k[s]); return; }
        if (d == s && !(m64 && is32)) return;
        Op p = src(s); bool f = !H[s] || (st.S >> s & 1);
        if (m64 && is32) { op1(SLJIT_MOV_S32, dst(d), 0, p.a, p.w); put(d, true); return; }
        op1(SLJIT_MOV, dst(d), 0, p.a, p.w); put(d, f);
    }
    void less(int d, bool sg, Op p, Op q) {
        int f = sg ? SLJIT_SIG_LESS : SLJIT_LESS;
        if (p.a == SLJIT_IMM) { op1(SLJIT_MOV, T1, 0, p.a, p.w); p = {T1, 0}; }
        sljit_emit_op2u(c, (m64 ? SLJIT_SUB : SLJIT_SUB32) | (sg ? SLJIT_SET_SIG_LESS : SLJIT_SET_LESS), p.a, p.w, q.a, q.w);
        sljit_emit_op_flags(c, SLJIT_MOV, dst(d), 0, f); put(d, true);
    }

    void loadstore(const In& x) {
        int t = x.rt, s = x.rs, off = x.imm;
        switch (x.op) {
        case 32: case 33: case 35: case 36: case 37: case 39: {
            if (x.op == 35 && !t) return;
            int xr = x.op == 32 || x.op == 36 ? 3 : x.op == 33 || x.op == 37 ? 2 : 0; if (!t) return;
            Op a = mem(s, off, xr); int op = x.op == 32 ? SLJIT_MOV_S8 : x.op == 33 ? SLJIT_MOV_S16 : x.op == 35 ? SLJIT_MOV_S32 : x.op == 36 ? SLJIT_MOV_U8 : x.op == 37 ? SLJIT_MOV_U16 : SLJIT_MOV_U32;
            op1(op, dst(t), 0, a.a, a.w); put(t, true); return; }
        case 55: { if (!t) return; Op a = mem(s, off, 0); op1(SLJIT_MOV, T0, 0, a.a, a.w); op2(SLJIT_ROTL, dst(t), T0, 0, SLJIT_IMM, 32); put(t, true); return; }
        case 40: case 41: case 43: {
            Op v = src(t); if (v.a & SLJIT_MEM) { op1(SLJIT_MOV, T0, 0, v.a, v.w); v = {T0, 0}; }
            Op a = mem(s, off, x.op == 40 ? 3 : x.op == 41 ? 2 : 0); op1(x.op == 40 ? SLJIT_MOV_U8 : x.op == 41 ? SLJIT_MOV_U16 : SLJIT_MOV_S32, a.a, a.w, v.a, x.op == 40 ? (uint8_t)v.w : x.op == 41 ? (uint16_t)v.w : v.w); return; }
        case 63: { Op v = src64(t); op2(SLJIT_ROTL, T0, v.a, v.w, SLJIT_IMM, 32); Op a = mem(s, off, 0); op1(SLJIT_MOV, a.a, a.w, T0, 0); return; }
        case 49:
            if (t & 1) { fflush1(fodd(t)); Op a = mem(s, off, 0); op1(SLJIT_MOV_S32, T0, 0, a.a, a.w); odd_ptr(); op1(SLJIT_MOV_S32, SLJIT_MEM1(T1), (t - 1) * 8, T0, 0); fkill(fodd(t)); return; }
            { Op a = mem(s, off, 0); if (H[F0 + t]) { sljit_emit_fop1(c, SLJIT_MOV_F32, H[F0 + t], 0, a.a, a.w); fput(t); } else { op1(SLJIT_MOV_S32, T0, 0, a.a, a.w); op1(SLJIT_MOV_S32, SLJIT_MEM1(CX), home(F0 + t), T0, 0); } } return;
        case 57:
            if (t & 1) { fflush1(fodd(t)); odd_ptr(); op1(SLJIT_MOV_S32, T0, 0, SLJIT_MEM1(T1), (t - 1) * 8); Op a = mem(s, off, 0); op1(SLJIT_MOV_S32, a.a, a.w, T0, 0); return; }
            if (H[F0 + t]) { load(F0 + t); Op a = mem(s, off, 0); sljit_emit_fop1(c, SLJIT_MOV_F32, a.a, a.w, H[F0 + t], 0); }
            else { op1(SLJIT_MOV_S32, T0, 0, SLJIT_MEM1(CX), home(F0 + t)); Op a = mem(s, off, 0); op1(SLJIT_MOV_S32, a.a, a.w, T0, 0); } return;
        case 53: { Op a = mem(s, off, 0); op1(SLJIT_MOV, T0, 0, a.a, a.w); op2(SLJIT_ROTL, T0, T0, 0, SLJIT_IMM, 32); op1(SLJIT_MOV, SLJIT_MEM1(CX), home(F0 + t), T0, 0); fkill(f1(t)); return; }
        case 61: { fflush1(f1(t)); op1(SLJIT_MOV, T0, 0, SLJIT_MEM1(CX), home(F0 + t)); op2(SLJIT_ROTL, T0, T0, 0, SLJIT_IMM, 32); Op a = mem(s, off, 0); op1(SLJIT_MOV, a.a, a.w, T0, 0); return; }
        }
    }
    void unal(const In& x) {        // lwl lwr swl swr
        bool ld = x.op == 34 || x.op == 38, left = x.op == 34 || x.op == 42; if (ld && !x.rt) return;
        load_any(x.rt); addr(x.rs, x.imm, T1);
        op2(SLJIT_SHL32, T0, T1, 0, SLJIT_IMM, 3); op2(SLJIT_AND32, T0, T0, 0, SLJIT_IMM, 24); if (!left) op2(SLJIT_SUB32, T0, SLJIT_IMM, 24, T0, 0);
        op2(SLJIT_AND, T1, T1, 0, SLJIT_IMM, ~(sljit_sw)3);
        int a = HPR[0], q = HPR[1]; st.hp[0] = st.hp[1] = -1; Op r = src(x.rt); int sh = left == ld ? SLJIT_MSHL32 : SLJIT_MLSHR32;     // lwl·swr은 왼쪽, lwr·swl은 오른쪽
        op1(SLJIT_MOV_S32, a, 0, SLJIT_MEM1(T1), 0);
        op1(SLJIT_MOV32, q, 0, SLJIT_IMM, -1); op2(sh, q, q, 0, T0, 0); op2(SLJIT_XOR32, q, q, 0, SLJIT_IMM, -1);     // 남길 자리
        if (ld) { op2(sh, a, a, 0, T0, 0); op2(SLJIT_AND32, q, q, 0, r.a, r.w); op2(SLJIT_OR32, dst(x.rt), a, 0, q, 0); put(x.rt, false); }
        else { op2(SLJIT_AND32, a, a, 0, q, 0); op2(sh, q, r.a, r.w, T0, 0); op2(SLJIT_OR32, a, a, 0, q, 0); op1(SLJIT_MOV_S32, SLJIT_MEM1(T1), 0, a, 0); }
    }
    void load_any(int r) { if (r && r < 32 && !(st.K >> r & 1)) load(r); }

    void fpu(int i, const In& x) {
        int ft = x.rt, fs = x.rd, fd = x.sa, t = x.rt;
        auto oddload = [&](int f) { fflush1(fodd(f)); odd_ptr(); op1(SLJIT_MOV_S32, T0, 0, SLJIT_MEM1(T1), (f - 1) * 8); };
        auto oddstore = [&](int f) { fflush1(fodd(f)); odd_ptr(); op1(SLJIT_MOV_S32, SLJIT_MEM1(T1), (f - 1) * 8, T0, 0); fkill(fodd(f)); };
        auto intdst = [&](int f) { if (f & 1) oddstore(f); else if (H[F0 + f]) { sljit_emit_fcopy(c, SLJIT_COPY32_TO_F32, H[F0 + f], T0); fput(f); } else op1(SLJIT_MOV_S32, SLJIT_MEM1(CX), home(F0 + f), T0, 0); };
        if (x.rs == 0) { if (!t) return; if (fs & 1) { oddload(fs); if (H[t]) op1(SLJIT_MOV, H[t], 0, T0, 0); put(t, true); return; }
            if (H[F0 + fs]) { load(F0 + fs); sljit_emit_fcopy(c, SLJIT_COPY32_FROM_F32, H[F0 + fs], dst(t)); put(t, false); } else { op1(SLJIT_MOV_S32, dst(t), 0, SLJIT_MEM1(CX), home(F0 + fs)); put(t, true); } return; }
        if (x.rs == 4) {
            if (!(fs & 1) && H[F0 + fs]) { Op p = src(t); if (p.a == SLJIT_IMM && (uint32_t)p.w == 0) { sljit_emit_fset32(c, H[F0 + fs], 0.0f); fput(fs); return; } if (p.a != H[t] || !H[t]) { op1(SLJIT_MOV32, T0, 0, p.a, p.w); p.a = T0; } sljit_emit_fcopy(c, SLJIT_COPY32_TO_F32, H[F0 + fs], p.a); fput(fs); return; }
            Op p = src(t); op1(SLJIT_MOV_S32, T0, 0, p.a, p.w); intdst(fs); return; }
        if (x.rs == 1) { if (!t) return; fflush1(f1(fs)); op1(SLJIT_MOV, dst(t), 0, SLJIT_MEM1(CX), home(F0 + fs)); put(t, true); return; }
        if (x.rs == 5) { Op p = src64(t); op1(SLJIT_MOV, T0, 0, p.a, p.w); op1(SLJIT_MOV, SLJIT_MEM1(CX), home(F0 + fs), T0, 0); fkill(f1(fs)); return; }
        auto fop1 = [&](int op, Op d, Op s) { sljit_emit_fop1(c, op, d.a, d.w, s.a, s.w); };
        if (x.rs == 20) {   // 정수 → 실수
            Op s; if (fs & 1) { oddload(fs); s = {T0, 0}; } else if (H[F0 + fs]) { load(F0 + fs); sljit_emit_fcopy(c, SLJIT_COPY32_FROM_F32, H[F0 + fs], T0); s = {T0, 0}; } else s = ctx(F0 + fs);
            if (x.fn == 32) { fop1(SLJIT_CONV_F32_FROM_S32, fdst(fd), s); fput(fd); } else { fop1(SLJIT_CONV_F64_FROM_S32, dbl(fd), s); fkill(f1(fd)); } return; }
        bool d = x.rs == 17; Op a, bb{0, 0};
        if (d) { fflush1(x.mu); a = dbl(fs); bb = dbl(ft); } else { a = fsrc(fs); if (x.fn < 4 || x.fn >= 48) bb = fsrc(ft); }
        if (x.fn < 4) { int op = (x.fn == 0 ? SLJIT_ADD_F64 : x.fn == 1 ? SLJIT_SUB_F64 : x.fn == 2 ? SLJIT_MUL_F64 : SLJIT_DIV_F64) | (d ? 0 : SLJIT_32); Op q = d ? dbl(fd) : fdst(fd); sljit_emit_fop2(c, op, q.a, q.w, a.a, a.w, bb.a, bb.w); if (d) fkill(f1(fd)); else fput(fd); return; }
        if (x.fn == 4) { fop1(d ? SLJIT_MOV_F64 : SLJIT_MOV_F32, {FT0, 0}, a); fsqrt(d); fop1(d ? SLJIT_MOV_F64 : SLJIT_MOV_F32, d ? dbl(fd) : fdst(fd), {FT0, 0}); if (d) fkill(f1(fd)); else fput(fd); return; }
        if (x.fn == 6 && d) { op1(SLJIT_MOV, T0, 0, a.a, a.w); op1(SLJIT_MOV, SLJIT_MEM1(CX), home(F0 + fd), T0, 0); fkill(f1(fd)); return; }
        if (x.fn >= 5 && x.fn <= 7) { int op = (x.fn == 5 ? SLJIT_ABS_F64 : x.fn == 6 ? SLJIT_MOV_F64 : SLJIT_NEG_F64) | (d ? 0 : SLJIT_32); fop1(op, d ? dbl(fd) : fdst(fd), a); if (d) fkill(f1(fd)); else fput(fd); return; }
        if (x.fn == 13) { fop1(d ? SLJIT_CONV_S32_FROM_F64 : SLJIT_CONV_S32_FROM_F32, {T0, 0}, a); intdst(fd); return; }
        if (x.fn == 33) { fop1(SLJIT_CONV_F64_FROM_F32, dbl(fd), a); fkill(f1(fd)); return; }
        if (x.fn == 32) { fop1(SLJIT_CONV_F32_FROM_F64, fdst(fd), a); fput(fd); return; }
        // 비교
        if (fuse_at(i) >= 0) return;
        int t2 = fcond(x.fn, d, true);
        if (t2 < 0) { op1(SLJIT_MOV, dst(CC), 0, SLJIT_IMM, 0); put(CC, true); return; }
        sljit_emit_fop1(c, (d ? SLJIT_CMP_F64 : SLJIT_CMP_F32) | SLJIT_SET(t2 & 0xFE), a.a, a.w, bb.a, bb.w); sljit_emit_op_flags(c, SLJIT_MOV, dst(CC), 0, t2 & 0xFF); put(CC, true);
    }
    // 비교 바로 뒤가 그 결과를 쓰는 분기면 한 번에 처리
    int fuse_at(int i) const {
        int e = bl[cur].e; int j = i + 1; if (j < e && in[j].k == NOP) j++;
        if (j >= e || in[j].k != BR || in[j].op != 17) return -1;
        if ((in[i].fn & 7) < 2) return -1;
        if (liveaft[j] >> CC & 1) return -1;
        return j;
    }

    // -------- 분기
    struct Cond { bool fp; int type; Op a, b; bool always = false, never = false; };
    M cond_regs(int i) const {
        const In& x = in[i]; if (x.op != 17) return x.ru;
        for (int q = i - 1; q >= bl[cur].s && q >= i - 2; q--) if (in[q].k == FPU && (in[q].rdm >> CC & 1)) { if (fuse_at(q) == i) return in[q].ru | in[q].mu; break; }
        return x.ru;
    }
    sljit_jump* cond_jump(int i, bool inv) {
        const In& x = in[i]; int f = m64 ? 0 : SLJIT_32;
        if (x.op == 17) {
            bool want = (x.w >> 16 & 1) != inv;
            for (int q = i - 1; q >= bl[cur].s && q >= i - 2; q--) if (in[q].k == FPU && (in[q].rdm >> CC & 1)) {
                if (fuse_at(q) != i) break;
                bool d = in[q].rs == 17; Op a, bb; if (d) { fflush1(in[q].mu); a = dbl(in[q].rd); bb = dbl(in[q].rt); } else { a = fsrc(in[q].rd); bb = fsrc(in[q].rt); }
                return sljit_emit_fcmp(c, fcond(in[q].fn, d, want), a.a, a.w, bb.a, bb.w);
            }
            Op p = src(CC); return sljit_emit_cmp(c, (want ? SLJIT_NOT_EQUAL : SLJIT_EQUAL) | SLJIT_32, p.a, p.w, SLJIT_IMM, 0);
        }
        int t; Op a = src(x.rs), bb{SLJIT_IMM, 0};
        if (x.op == 4 || x.op == 20) { t = SLJIT_EQUAL; bb = src(x.rt); } else if (x.op == 5 || x.op == 21) { t = SLJIT_NOT_EQUAL; bb = src(x.rt); }
        else if (x.op == 6 || x.op == 22) t = SLJIT_SIG_LESS_EQUAL; else if (x.op == 7 || x.op == 23) t = SLJIT_SIG_GREATER;
        else t = x.rt & 1 ? SLJIT_SIG_GREATER_EQUAL : SLJIT_SIG_LESS;
        if (inv) t ^= 1;
        if (a.a == SLJIT_IMM && bb.a == SLJIT_IMM) {
            int32_t p = (int32_t)a.w, q = (int32_t)bb.w; bool r = t == SLJIT_EQUAL ? p == q : t == SLJIT_NOT_EQUAL ? p != q : t == SLJIT_SIG_LESS_EQUAL ? p <= q : t == SLJIT_SIG_GREATER ? p > q : t == SLJIT_SIG_GREATER_EQUAL ? p >= q : p < q;
            if (r) return sljit_emit_jump(c, SLJIT_JUMP); return nullptr; }
        if (a.a == SLJIT_IMM) { std::swap(a, bb); if (t > 1) t = t == SLJIT_SIG_LESS_EQUAL ? SLJIT_SIG_GREATER_EQUAL : t == SLJIT_SIG_GREATER ? SLJIT_SIG_LESS : t == SLJIT_SIG_GREATER_EQUAL ? SLJIT_SIG_LESS_EQUAL : SLJIT_SIG_GREATER; }
        return sljit_emit_cmp(c, t | f, a.a, a.w, bb.a, bb.w);
    }

    // 다른 스레드나 장치를 기다리며 도는 짧은 반복문인가 (메모리만 되풀이해 읽고 아무것도 바뀌지 않는 것)
    bool wait_loop(int i) const {
        int t = T(in[i].target); if (t < 0 || t > i || i - t > 10 || i + 1 >= n) return false; M mod = 0, def = 0; bool ld = false;
        const In& y = in[i + 1]; auto load = [](const In& x) { return x.k == LOADG && x.op != 49 && x.op != 53; };
        for (int q = t; q <= i + 1; q++) mod |= in[q].rdm;
        if (load(y)) { if (y.ru & mod) return false; ld = true; def = y.rdm; }      // 지연 자리에서 다시 읽는 꼴: 읽기부터 시작하는 반복문으로 본다
        else if (y.k != ALU && y.k != NOP) return false;
        for (int q = t; q <= i; q++) { const In& x = in[q]; if (load(x)) ld = true; else if (x.k == BR) { if (x.link || x.op == 17) return false; if (q != i && (x.target != in[i].target)) return false; } else if (x.k != ALU && x.k != NOP) return false;
            if (x.ru & mod & ~def) return false; def |= x.rdm; }
        return ld && !(y.ru & mod & ~def); }

    // 안에서 다른 함수를 부르는 반복문: 되돌아갈 때마다 바깥 소식(화면 신호, 처리기 끝남)이 왔는지 본다. N64의 끼어들기를 대신한다
    bool call_loop(int t, int i) const { if (!live_preempt || t < 0 || t > i) return false; for (int q = t; q <= i; q++) if (in[q].k == JAL || in[q].k == JALR) return true; return false; }
    void preempt() { flush(~(M)0); forget(); op1(SLJIT_MOV, T0, 0, RD, 0); icall(i_pre, SLJIT_ARGS1V(P)); }

    // 다음 묶음이 바라는 상태로 맞추는 데 할 일이 있는가
    bool edge_needed(const St& s, int t) {
        const Block& q = bl[t]; if (!q.merge) return false;
        if (s.D & ~q.din & q.live) return true;
        M miss = q.vin & ~s.V; if (miss) return true;
        if (m64) return false;
        return false;
    }
    void edge(int t) {      // st를 t에 맞춘다 (st가 바뀐다)
        const Block& q = bl[t]; if (!q.merge) return;
        M fl = st.D & ~q.din; each(fl, [&](int r) { if (q.live >> r & 1) store(r); }); st.D &= ~fl;
        each(q.vin & ~st.V, [&](int r) { load(r); });
    }
    void enter_state(int t) {
        Block& q = bl[t];
        if (q.merge) { forget(); st.V = q.vin; st.D = q.din; if (m64) st.S = (uint32_t)(q.vin); }
        else if (inherit[t]) st = *inherit[t];
        // 그 밖에는 바로 앞에서 이어진 상태 그대로
    }
    std::vector<std::pair<sljit_jump*, int>> todo;
    void jump_to(sljit_jump* j, int t) { todo.push_back({j, t}); }
    void go(int t, bool next_ok) {      // 상태를 맞추고 t로. 바로 다음에 나올 묶음이면 그냥 흘러간다
        edge(t); if (!bl[t].merge) { if (next_ok) return; inherit[t] = std::make_unique<St>(st); }
        if (!next_ok) jump_to(sljit_emit_jump(c, SLJIT_JUMP), t);
    }

    bool function(int fi, sljit_label*& lab);
    bool analyze();
    void allocate();
    bool run(LiveCode& out);
};

// 점프표를 찾는다. 표에 있으면 그것을, 기준과 다른 함수면 명령을 거슬러 올라가 (lui + addu + lw + jr) 표의 자리를 알아낸다
const LiveJt* Gen::jtab(int i) {
    const uint32_t pc = this->pc(i); for (auto& q : xjt) if (q->jr == pc) return q->count ? q.get() : nullptr;
    if (!mod) { for (int q = 0; q < b.njt; q++) if (b.jt[q].jr == pc) return &b.jt[q]; return nullptr; }
    auto T = [&](uint32_t a) { return in_bank(a) && a >= ram && a < ram + nm * 4; };
    auto def = [&](int at, int r) { for (int k = at - 1; k >= 0; k--) if (in[k].rdm >> r & 1) return k; return -1; };       // 반복문 밖에서 미리 구해 두기도 한다
    auto konst = [&](int at, int r, uint32_t& v) { int k = def(at, r); if (k < 0) return false; if (in[k].op == 15) { v = (uint32_t)in[k].imm << 16; return true; } if (in[k].op == 9 || in[k].op == 13) { int m = def(k, in[k].rs); if (m >= 0 && in[m].op == 15) { v = ((uint32_t)in[m].imm << 16) + (in[k].op == 9 ? (uint32_t)in[k].imm : (uint32_t)(uint16_t)in[k].imm); return true; } } return false; };
    auto q = std::make_unique<LiveJt>(LiveJt{pc, 0, 0}); int l = def(i, in[i].rs); uint32_t base = 0;
    if (l >= 0 && in[l].op == 35) {
        int a = def(l, in[l].rs); bool ok = false; if (a >= 0 && in[a].op == 0 && in[a].fn == 33) ok = konst(a, in[a].rs, base) || konst(a, in[a].rt, base);
        if (ok) { q->table = base + in[l].imm; if (q->table < b.ram || (q->table & 3)) ok = false; auto tin = [&](uint32_t a) { return (size_t)a - b.ram + b.rom + 4 <= g_rom_size; };       // 넘치게 읽어도 해가 없다 (갈 수 있는 곳이 늘 뿐)
            while (ok && q->count < 1024 && tin(q->table + q->count * 4) && T(word(q->table + q->count * 4))) q->count++; } }
    if (!q->count) for (int z = 0; z < b.njt; z++) if (b.jt[z].jr == pc) { *q = b.jt[z]; while (q->count && !T(word(q->table + (q->count - 1) * 4))) q->count--; }     // 못 찾으면 기준 표의 같은 자리
    xjt.push_back(std::move(q)); return xjt.back()->count ? xjt.back().get() : nullptr;
}

bool Gen::analyze() {
    // 분기 목적지 모으기
    lead.assign(n + 2, 0); lead[0] = 1; liveaft.assign(n + 1, 0);
    for (int i = 0; i < n; i++) {
        const In& x = in[i];
        if (x.k == BR || x.k == J) { int t = T(x.target); if (t >= 0) lead[t] = 1; }
        if (x.k == JR && x.rs != 31) if (const LiveJt* q = jtab(i)) for (int e = 0; e < q->count; e++) { int t = T(word(q->table + e * 4)); if (t >= 0) lead[t] = 2; }
    }
    // 묶음 나누기
    bl.clear(); bat.assign(n + 2, -1);
    auto block_at = [&](int s) { if (bat[s] < 0) { bat[s] = (int)bl.size(); Block q; q.s = s; q.e = s; bl.push_back(q); } return bat[s]; };
    std::vector<int> work{block_at(0)};
    while (!work.empty()) {
        int bi = work.back(); work.pop_back(); if (bl[bi].reach) continue; bl[bi].reach = true;
        int i = bl[bi].s; auto push = [&](int s) { int q = block_at(s); work.push_back(q); return q; };
        bool cold = false, call = false; int fall = -1, taken = -1; bool ex = false;
        for (;;) {
            if (i >= n) { ex = true; break; }
            const In& x = in[i];
            if (x.k == BRK) cold = true;
            if (x.k == RARE) call = true;
            if (x.k == JAL || x.k == JALR || (x.k == BR && x.link)) {
                call = true; int nx = i + 2;
                if (x.k == BR) { fall = nx <= n ? (nx < n ? push(nx) : -1) : -1; ex = nx >= n; i = std::min(nx, n); break; }
                if (i + 1 < n && lead[i + 1]) { if (nx >= n) ex = true; else fall = push(nx); i = nx; break; }
                i = nx; if (i < n && lead[i]) { fall = push(i); break; } continue;
            }
            if (x.k == BR) {
                int t = T(x.target); if (t >= 0) taken = push(t); else { call = true; ex = true; }
                int nx = !x.likely && i + 1 < n && lead[i + 1] ? i + 1 : i + 2; if (nx < n) fall = push(nx); else ex = true; i = std::min(i + 2, n); break; }
            if (x.k == J) { if (x.target == pc(i)) { i++; if (i < n && lead[i]) { fall = push(i); break; } continue; }    // 제자리 무한 반복 = 스레드 쉬기
                int t = T(x.target); if (t >= 0) taken = push(t); else { call = true; ex = true; } i = std::min(i + 2, n); break; }
            if (x.k == BR || x.k == JR) {
                ex = true; if (x.rs != 31) { bool tab = false; if (const LiveJt* q = jtab(i)) { tab = true; for (int e = 0; e < q->count; e++) { int z = T(word(q->table + e * 4)); if (z < 0) continue; int t = push(z); bl[t].table = true; } } if (tab) ex = false; else call = true; }
                i = std::min(i + 2, n); break; }
            i++; if (i < n && lead[i]) { fall = push(i); break; }
        }
        Block& q = bl[bi]; q.e = i; q.fall = fall; q.taken = taken; q.cold = cold; q.call = call; q.exit = ex;
    }
    // 들어오는 길 세기
    for (size_t i = 0; i < bl.size(); i++) for (int t : {bl[i].fall, bl[i].taken}) if (t >= 0) { bl[t].npred++; bl[t].pred = (int)i; if (bl[t].s <= bl[i].s) bl[t].loop = true; }
    for (size_t i = 0; i < bl.size(); i++) { Block& q = bl[i]; q.merge = q.table || q.loop || q.npred > 1 || (q.s == 0 && q.npred > 0) || (q.npred == 1 && bl[q.pred].s >= q.s); }
    return true;
}

void Gen::allocate() {
    // 많이 쓰는 값에 기계 레지스터를 준다 (반복문 안쪽일수록 무겁게)
    std::vector<int> depth(n + 1, 0);
    for (auto& q : bl) for (int t : {q.fall, q.taken}) if (t >= 0 && bl[t].s <= q.s) for (int i = bl[t].s; i < q.e; i++) if (depth[i] < 4) depth[i]++;
    double w[NR] = {}; bool hascall = false;
    for (auto& q : bl) { hascall |= q.call; for (int i = q.s; i < q.e && i < n; i++) { double z = std::pow(6.0, depth[i]); const In& x = in[i]; if (x.k == NOP) continue; each(x.ru, [&](int r) { w[r] += z; }); each(x.rdm, [&](int r) { w[r] += z; }); } }
    memset(H, 0, sizeof H); A = 0; nsav = 0; nflt = 2;
    std::vector<int> g, f; for (int r = 1; r < NR; r++) if (w[r] > 0) (r < F0 ? g : f).push_back(r);
    auto by = [&](int a, int b) { return w[a] > w[b]; }; std::stable_sort(g.begin(), g.end(), by); std::stable_sort(f.begin(), f.end(), by);
    size_t k = 0; for (int h : kInt) { if (k >= g.size()) break; H[g[k]] = h; A |= B(g[k]); k++; }
    for (int h : kSav) { if (k >= g.size() || w[g[k]] < (ARM ? 12 : 3)) break; H[g[k]] = h; A |= B(g[k]); k++; nsav++; }
    int fr = 2; for (int r : f) { if (fr >= NFLT) break; H[r] = SLJIT_FR(fr); A |= B(r); fr++; } nflt = fr;
    // 뒤로: 어떤 값이 살아 있나, 레지스터에 있으면 좋은가
    bool ch = true; M tabs_live = 0;
    auto step = [&](const In& x, M l) {
        if (x.k == JAL || x.k == JALR) l = out() | (l & LOCAL);
        if (x.k == RARE || x.k == BRK) l |= out() | B(1);
        return (l & ~x.rdm & ~(x.md & ~x.mu)) | x.ru | x.mu; };
    // 지연 자리로 들어오는 길이 따로 있으면 한 명령이 두 묶음에 든다. 그래서 liveaft는 덮어쓰지 않고 모은다
    auto live = [&](Block& q, bool rec) {
        M ex = q.exit ? out() | B(1) : 0, lt = q.taken >= 0 ? bl[q.taken].live : ex, lf = q.fall >= 0 ? bl[q.fall].live : ex, l; int i = q.e - 1;
        const int k = q.e - 2 >= q.s ? q.e - 2 : -1; const In* z = k >= 0 ? &in[k] : nullptr; const In* z1 = q.e - 1 >= q.s && q.e <= n ? &in[q.e - 1] : nullptr;
        if (z && (z->k == BR || z->k == JR || z->k == J) && !(z->k == J && z->target == pc(k))) {
            if (z->k == JR) lt = lf = z->rs != 31 && !q.exit ? tabs_live : out() | B(1); if (z->k == J) lf = lt;
            bool split = z->k == BR && (z->likely || lead[k + 1]); M d = step(in[k + 1], split ? lt : lt | lf); if (rec) liveaft[k + 1] |= lt | lf;
            l = split ? d | lf : d; if (rec) liveaft[k] |= l; l = step(*z, l); i = k - 1;
        } else if (z1 && (z1->k == BR || z1->k == JR || z1->k == J)) { l = lt | lf | out() | B(1); }     // 끝에 걸친 분기
        else l = q.taken >= 0 ? lt | lf : lf;
        for (; i >= q.s; i--) {
            if (i >= n) continue;
            if (i > q.s && (in[i - 1].k == JAL || in[i - 1].k == JALR)) {     // 부르기의 지연 자리는 부르기보다 먼저 실행된다
                if (rec) liveaft[i - 1] |= l; l = out() | in[i - 1].ru | (l & LOCAL); if (rec) liveaft[i] |= l; l = step(in[i], l); i--; continue; }
            if (rec) liveaft[i] |= l; l = step(in[i], l); }
        return l; };
    while (ch) { ch = false; tabs_live = 0; for (auto& z : bl) if (z.table) tabs_live |= z.live;
        for (int i = (int)bl.size() - 1; i >= 0; i--) { Block& q = bl[i]; M l = live(q, false); if (l != q.live) { q.live = l; ch = true; } } }
    for (auto& q : bl) live(q, true);
    auto iscall = [&](const In& x) { return x.k == JAL || x.k == JALR || x.k == RARE || x.k == BRK || (x.k == BR && x.link); };
    auto need = [&](const Block& q, M l) {
        for (int i = q.e - 1; i >= q.s; i--) { const In& x = in[i]; if (iscall(x) && i + 1 < q.e && x.k != RARE && x.k != BRK) { l = 0; const In& y = in[i + 1]; l |= y.ru; l |= x.ru; continue; } if (iscall(x)) { l = 0; continue; } l = (l & ~x.rdm & ~x.md) | x.ru; }
        return l; };
    ch = true; while (ch) { ch = false; for (int i = (int)bl.size() - 1; i >= 0; i--) { Block& q = bl[i]; M l = 0; for (int t : {q.fall, q.taken}) if (t >= 0) l |= bl[t].need; l = need(q, l) & A; if (l != q.need) { q.need = l; ch = true; } } }
    // 앞으로: 레지스터에 이미 있나
    auto valid = [&](const Block& q, M v) { for (int i = q.s; i < q.e; i++) { const In& x = in[i]; if (iscall(x)) { if (x.k != RARE && x.k != BRK) i++; v = 0; continue; } v = (v | x.ru | x.rdm) & ~x.md; } return v & A; };
    for (auto& q : bl) { q.vin = q.merge ? q.need : A; q.vout = A; if (q.table) q.vin = 0; }
    bl[0].vin = bl[0].merge ? bl[0].need : 0;
    std::vector<std::vector<int>> pr(bl.size()); for (size_t i = 0; i < bl.size(); i++) for (int t : {bl[i].fall, bl[i].taken}) if (t >= 0) pr[t].push_back((int)i);
    ch = true; while (ch) { ch = false; for (size_t i = 0; i < bl.size(); i++) { Block& q = bl[i]; M v = q.vin;
        if (!q.table && !(q.loop && q.merge)) { M a = A; bool any = false; for (int p : pr[i]) if (!bl[p].cold) { a &= bl[p].vout; any = true; } if (i == 0) a = 0; else if (!any) a = q.merge ? 0 : A; v = q.merge ? a & q.need : a; }
        M w2 = valid(q, v); if (v != q.vin || w2 != q.vout) { q.vin = v; q.vout = w2; ch = true; } } }
    auto dirty = [&](const Block& q, M d) { for (int i = q.s; i < q.e; i++) { const In& x = in[i]; if (iscall(x)) { if (x.k != RARE && x.k != BRK) i++; d = 0; continue; } d = (d | x.rdm) & ~x.md & ~x.mu; } return d & A; };
    for (auto& q : bl) q.din = q.dout = 0;
    ch = true; while (ch) { ch = false; for (size_t i = 0; i < bl.size(); i++) { Block& q = bl[i]; M d = 0; for (int p : pr[i]) d |= bl[p].dout; d &= q.vin & q.live; if (q.table) d = 0; M e = dirty(q, d); if (d != q.din || e != q.dout) { q.din = d; q.dout = e; ch = true; } } }
}

bool Gen::function(int fi, sljit_label*& lab) {
    fidx = fi; const LiveFn F = fnat(fi); ram = F.ram; nm = n = F.size / 4; idx = 0; xjt.clear(); pieces.clear();
    mod = fi >= b.nfn || (F.sum && code_sum(rom, b.rom + ram - b.ram, n * 4) != F.sum); changed += mod;
    for (;;) {
        in.resize(n); m64 = mod; useSP = false; const uint32_t end = ram + nm * 4;
        for (int i = 0; i < n; i++) { const uint32_t a = pc(i); if (a != 1) decode(word(a), a, in[i]); else { in[i] = In{}; in[i].k = NOP; } }
        if (!pieces.empty()) { in[nm + 1].k = J; in[nm + 1].target = end; }     // 본래의 끝이나 조각의 끝을 지나면 (지연 자리로 바로 들어온 길) 뒤에 붙인 조각이 아니라 원래 그다음 자리로 간다
        for (auto& q : pieces) { in[q.at + q.cnt + 1].k = J; in[q.at + q.cnt + 1].target = q.ram + q.cnt * 4; }
        // 표의 끝을 넘어가면 자료를 명령으로 읽을 수 있다. 말이 안 되는 자리는 실제로 닿았을 때 멈추게 한다
        if (mod) for (int i = n - 1; i >= 0; i--) { auto jmp = [&](int k) { return in[k].k >= BR && in[k].k <= JALR; };
            if (in[i].k == BAD || (in[i].k == BR && in[i].link) || (jmp(i) && i && jmp(i - 1))) { const uint32_t w = in[i].w; in[i] = In{}; in[i].k = BRK; in[i].w = w; } }
        // 새 함수가 기준 함수의 경계에 걸쳐 있으면 마지막 점프의 지연 자리가 다음 함수의 첫 명령이 된다. 그것까지 이 함수에 넣는다
        if (mod && pieces.empty() && nm && in[nm - 1].k >= BR && in[nm - 1].k <= JALR && (in_bank(end) || cave(end))) { n = ++nm; xjt.clear(); continue; }
        if (!analyze()) return false;
        if (!mod) break;
        if (pieces.empty() && in_bank(ram) && end < b.ram + b.size) {
        // 기준과 다른 함수가 표의 끝을 넘어 이어지면 다음 함수 앞까지 늘린다
        uint32_t to = end; for (auto& q : bl) { if (q.reach && q.e >= n && q.exit && q.s < n) { const In& z = in[n >= 2 ? n - 2 : 0]; if (!(z.k == JR || z.k == J) || q.s > n - 2) to = std::max(to, end + 4); }
            for (int i = q.s; i < q.e && i < n; i++) if (in[i].k == BR || in[i].k == J) { uint32_t t = in[i].target; if (t >= end && t < end + 0x4000 && in_bank(t) && find(t) < 0) to = std::max(to, t + 4); } }
        if (to != end) { nm = n = (int)(next_known(to - 4) - ram) / 4; xjt.clear(); continue; } }
        const size_t had = pieces.size();
        for (size_t z = 0; z < bl.size(); z++) { const Block q = bl[z]; if (!q.reach) continue;
            for (int i = q.s; i < q.e && i < n; i++) if ((in[i].k == BR || in[i].k == J) && !in[i].link) { const uint32_t t = in[i].target; if (T(t) >= 0 || t == end || (!in_bank(t) && (!cave(t) || known(t))) || find(t) >= 0) continue;
                const int k = run_len(t); if (k < 2 || n + k > 6000) continue; if (pieces.empty()) n = nm + 3; pieces.push_back({t, n, k}); n += k + 3; } }
        if (pieces.size() == had) break; xjt.clear();
    }
    for (auto& q : bl) for (int i = q.s; i < q.e && i < n; i++) { const In& x = in[i]; m64 |= x.m64; if ((x.k == LOADG || x.k == STOREG || x.k == UNAL) && x.rs == 29) useSP = true; }
    allocate();
    slow.clear(); stubs.clear(); errs.clear(); todo.clear(); inherit.clear(); inherit.resize(bl.size());
    lab = sljit_emit_label(c);
    int sav = nsav ? 3 + nsav : useSP ? 3 : 2;
    sljit_emit_enter(c, 0, AVV, NSCR | SLJIT_ENTER_FLOAT(nflt), sav, 0);
    st = St{}; forget(); if (useSP) { op1(SLJIT_MOV32, SPH, 0, SLJIT_MEM1(CX), home(29)); op2(SLJIT_XOR32, SPH, SPH, 0, SLJIT_IMM, (sljit_sw)(int32_t)K0); op2(SLJIT_ADD, SPH, SPH, 0, RD, 0); }
    std::vector<int> ord; for (size_t i = 0; i < bl.size(); i++) if (bl[i].reach) ord.push_back((int)i);
    std::sort(ord.begin(), ord.end(), [&](int x, int y) { return bl[x].s < bl[y].s; });
    bool dead = false; edge(ord[0]);
    for (size_t oi = 0; oi < ord.size(); oi++) {
        cur = ord[oi]; Block& q = bl[cur]; int nxt = oi + 1 < ord.size() ? ord[oi + 1] : -1;
        q.label = sljit_emit_label(c); enter_state(cur); (void)dead;
        int i = q.s; bool done = false;
        auto fallto = [&](int t) { if (t < 0) return off_end(); go(t, t == nxt); return true; };
        while (!done) {
            if (i >= n) { if (!off_end()) return false; break; }
            if (i >= q.e) { if (!fallto(q.fall)) return false; break; }
            const In& x = in[i]; idx = i;
            if (o.hooks && x.k >= BR && x.k <= JALR) hook(pc(i));
            bool hasd = i + 1 < n;
            switch (x.k) {
            case JAL: case JALR:
                if (hasd && !one(i + 1)) return false; idx = i;
                if (x.k == JAL) { if (!call_addr(x.target, false, liveaft[i])) return false; } else call_reg(x.rs, false, liveaft[i]);
                check_sp(); i += 2; if (i >= n) { if (!off_end()) return false; done = true; } else if (i >= q.e || lead[i - 1]) { if (!fallto(q.fall)) return false; done = true; }
                break;
            case J:
                if (x.target == pc(i)) { flush(~(M)0); forget(); op1(SLJIT_MOV, T0, 0, RD, 0); icall(i_pause, SLJIT_ARGS1V(P)); i++; break; }
                if (hasd && !one(i + 1)) return false; idx = i;
                if (q.taken >= 0) { if (call_loop(T(x.target), i)) preempt(); go(q.taken, q.taken == nxt); }
                else { if (!call_addr(x.target, true, 0)) return false; leave(); }
                done = true; break;
            case JR: {
                if (x.rs == 31) { leaving = true; bool k = !hasd || one(i + 1); leaving = false; if (!k) return false; leave(); done = true; break; }
                const LiveJt* jt = jtab(i);
                if (hasd && !one(i + 1)) return false; idx = i;
                if (!jt) { call_reg(x.rs, true, 0); leave(); done = true; break; }
                // 점프표: 읽은 주소가 실제 목적지다. 표의 범위 안인지 보고 그 자리로 뛴다
                uint32_t lo = ~0u, hi = 0; for (int e = 0; e < jt->count; e++) { uint32_t t = word(jt->table + e * 4); if (T(t) < 0) continue; lo = std::min(lo, t); hi = std::max(hi, t); }
                if (lo > hi) return fail("점프표가 비어 있음");
                { Op p = src(x.rs); op2(SLJIT_SUB32, T0, p.a, p.w, SLJIT_IMM, (sljit_sw)(int32_t)lo); }
                { M l = 0; for (auto& z : bl) if (z.table) l |= z.live; flush(l); }
                errs.push_back({sljit_emit_cmp(c, SLJIT_GREATER | SLJIT_32, T0, 0, SLJIT_IMM, (sljit_sw)(hi - lo)), pc(i), jt->table, (int)tabs.size()});
                Tab tb; tb.l.assign((hi - lo) / 4 + 1, nullptr); tb.out = new void*[tb.l.size()]; tb.base = nullptr;
                op1(SLJIT_MOV_U32, T0, 0, T0, 0); op1(SLJIT_MOV, T1, 0, SLJIT_IMM, (sljit_sw)tb.out); op1(SLJIT_MOV_P, T0, 0, SLJIT_MEM2(T1, T0), 1); sljit_emit_ijump(c, SLJIT_JUMP, T0, 0);
                tabs.push_back(std::move(tb)); jts.push_back({(int)tabs.size() - 1, jt, lo}); done = true; break; }
            case BR: {
                int t = T(x.target);
                if (x.link) return fail("bal");
                if (x.target == pc(i) && hasd && in[i + 1].k == NOP && word(x.target) >> 16 == 0x1000) { flush(~(M)0); forget(); op1(SLJIT_MOV, T0, 0, RD, 0); icall(i_pause, SLJIT_ARGS1V(P)); i += 2; done = i >= n; if (done && !off_end()) return false; break; }   // 영원히 도는 빈 반복문: 쉬는 스레드
                M cr = cond_regs(i); bool dl = hasd && in[i + 1].k != NOP; const In* y = hasd ? &in[i + 1] : nullptr;
                bool split = !x.likely && hasd && lead[i + 1];        // 지연 자리로 들어오는 길이 따로 있음
                bool hoist = !x.likely && !split && dl && y->k != RARE && y->k != BRK && !((y->rdm | y->md) & cr);
                if (hoist) { if (!one(i + 1)) return false; idx = i; dl = false; }
                const bool wait = t >= 0 && t <= i && wait_loop(i), pre = !wait && call_loop(t, i); nwait += wait;
                if (t < 0) {    // 함수 밖으로 나가는 분기: 부르고 돌아간다
                    sljit_jump* sk = cond_jump(i, true); St keep = st;
                    if (dl && !one(i + 1)) return false; idx = i; if (!call_addr(x.target, true, 0)) return false; leave();
                    st = keep; if (sk) sljit_set_label(sk, sljit_emit_label(c)); else { done = true; break; }
                } else if (!dl && !wait && !pre && !edge_needed(st, q.taken)) {
                    sljit_jump* j = cond_jump(i, false); if (j) { jump_to(j, q.taken); if (!bl[q.taken].merge) inherit[q.taken] = std::make_unique<St>(st); }
                } else if (t <= i || x.likely) {        // 반복문의 되돌이: 그 자리에서 처리
                    sljit_jump* sk = cond_jump(i, true); St keep = st;
                    const bool late = wait && dl && in[i + 1].k == LOADG;      // 기다린 다음에 읽어야 새 값을 본다
                    if (!late && dl && !one(i + 1)) return false; idx = i; if (pre) preempt(); if (wait) { flush(~(M)0); forget(); op1(SLJIT_MOV, T0, 0, RD, 0); icall(i_yield, SLJIT_ARGS1V(P)); if (getenv("OB_WAITS")) printf("[live] 기다림 %s %08X\n", b.name, pc(i)); } if (late && !one(i + 1)) return false; idx = i;
                    go(q.taken, false);
                    st = keep; if (sk) sljit_set_label(sk, sljit_emit_label(c)); else { done = true; break; }
                } else {
                    sljit_jump* j = cond_jump(i, false); Block& g = bl[q.taken]; if (!g.merge) { g.merge = true; g.vin &= g.need; g.din &= g.vin & g.live; }
                    if (j) stubs.push_back({j, st, dl ? i + 1 : -1, q.taken});
                }
                if (!x.likely && !split && dl && !hoist) { if (!one(i + 1)) return false; }
                if (!fallto(q.fall)) return false; done = true; break; }
            default: if (!one(i)) return false; i++; }
        }
    }
    // 드물게 가는 길은 뒤쪽에
    for (size_t k = 0; k < stubs.size(); k++) { Stub s = stubs[k]; sljit_set_label(s.j, sljit_emit_label(c)); st = s.st; if (s.delay >= 0 && !one(s.delay)) return false; go(s.target, false); }
    for (auto& s : slow) { sljit_set_label(s.j, sljit_emit_label(c)); op1(SLJIT_MOV, SLJIT_MEM1(CX), SPILL, T0, 0); op2(SLJIT_ADD32, T1, s.h, 0, SLJIT_IMM, s.off); slow_jumps.push_back(sljit_emit_jump(c, SLJIT_FAST_CALL)); op2(SLJIT_SUB, s.h, T1, 0, SLJIT_IMM, s.off); op1(SLJIT_MOV, T0, 0, SLJIT_MEM1(CX), SPILL); sljit_set_label(sljit_emit_jump(c, SLJIT_JUMP), s.back); }
    for (auto& e : errs) { tabs[e.t].base = sljit_emit_label(c); sljit_set_label(e.j, tabs[e.t].base); op1(SLJIT_MOV, T0, 0, SLJIT_IMM, (sljit_sw)b.name); op1(SLJIT_MOV, T1, 0, SLJIT_IMM, (sljit_sw)e.jr); op1(SLJIT_MOV, SLJIT_R2, 0, SLJIT_IMM, (sljit_sw)e.tab); icall(i_swerr, SLJIT_ARGS3V(P, 32, 32)); sljit_emit_return_void(c); }
    for (auto& p : todo) { if (!bl[p.second].label) return fail("갈 곳이 없는 분기"); sljit_set_label(p.first, bl[p.second].label); }
    for (auto& z : jts) { Tab& tb = tabs[z.tab]; for (int e = 0; e < z.jt->count; e++) { uint32_t t = word(z.jt->table + e * 4); if (T(t) >= 0) tb.l[(t - z.lo) / 4] = bl[bat[T(t)]].label; } }
    jts.clear();
    if (sljit_get_compiler_error(c)) return fail("변환기 오류");
    return true;
}

bool Gen::run(LiveCode& out) {
    i_getfn = o.import("get_function"); i_break = o.import("do_break"); i_pause = o.import("pause_self"); i_swerr = o.import("switch_error");
    i_yield = o.import("yield_self"); i_pre = o.import("ob_preempt");
    c = sljit_create_compiler(nullptr); if (!c) { err = "메모리가 모자랍니다"; return false; }
    flabel.assign(b.nfn, nullptr); bool ok = true;
    auto conv = [&](int i) { sljit_label* l = nullptr; bool r = function(i, l); flabel[i] = l; return r; };
    for (int i = 0; i < b.nfn && ok; i++) if (b.fn[i].size) ok = conv(i);
    // 기준과 다른 함수 자리에는 새 함수가 들어 있을 수 있다. 되돌아가는 명령 뒤를 새 함수의 시작으로 본다 (주소로 불리는 함수까지 찾으려고)
    for (int i = 0; i < b.nfn && ok && changed; i++) { const LiveFn& f = b.fn[i]; if (!f.size || !f.sum || code_sum(rom, b.rom + f.ram - b.ram, f.size & ~3u) == f.sum) continue;
        for (uint32_t a = f.ram; a < f.ram + (f.size & ~3u); a += 4) if (word(a) == 0x03E00008) { uint32_t z = a + 8; while (z < b.ram + b.size && !word(z)) z += 4; if (in_bank(z) && find(z) < 0) add_extra(z); } }
    for (size_t i = 0; i < extra.size() && ok; i++) ok = extra.size() < 2000 ? conv(b.nfn + (int)i) : fail("모르는 함수가 너무 많음");
    if (ok) {
        if (!slow_jumps.empty()) {      // 보통 메모리가 아닌 주소 (레코드가 쓰는 규칙은 recomp_mem_addr와 같다)
            sljit_label* l = sljit_emit_label(c); sljit_set_context(c, 0, AVV, NSCR, 3, 0); sljit_emit_op_dst(c, SLJIT_FAST_ENTER, T0, 0);
            sljit_jump* j1 = sljit_emit_cmp(c, SLJIT_SIG_GREATER_EQUAL | SLJIT_32, T1, 0, SLJIT_IMM, 0);
            op2(SLJIT_AND32, T1, T1, 0, SLJIT_IMM, 0x3FFFFF); sljit_emit_op_src(c, SLJIT_FAST_RETURN, T0, 0);
            sljit_set_label(j1, sljit_emit_label(c)); sljit_jump* j2 = sljit_emit_cmp(c, SLJIT_LESS | SLJIT_32, T1, 0, SLJIT_IMM, 0x20800000); sljit_jump* j3 = sljit_emit_cmp(c, SLJIT_GREATER_EQUAL | SLJIT_32, T1, 0, SLJIT_IMM, 0x40000000);
            op2(SLJIT_AND32, T1, T1, 0, SLJIT_IMM, 0x7FFFFF); op2(SLJIT_OR32, T1, T1, 0, SLJIT_IMM, MMIO_SCRATCH_OFFSET); sljit_emit_op_src(c, SLJIT_FAST_RETURN, T0, 0);
            sljit_label* m = sljit_emit_label(c); sljit_set_label(j2, m); sljit_set_label(j3, m); op2(SLJIT_AND32, T1, T1, 0, SLJIT_IMM, 0x3FFFFFF); sljit_emit_op_src(c, SLJIT_FAST_RETURN, T0, 0);
            for (auto* j : slow_jumps) sljit_set_label(j, l);
        }
        for (auto& k : calls) sljit_set_label(k.j, flabel[k.fn]);
        out.code = sljit_generate_code(c, 0, nullptr); out.size = sljit_get_generated_code_size(c);
        if (!out.code) { char t[96]; snprintf(t, sizeof t, "%s: 기계어 만들기 실패 (%d)", b.name, sljit_get_compiler_error(c)); err = t; ok = false; }
    }
    if (ok) {
        out.fn = new void*[b.nfn](); for (int i = 0; i < b.nfn; i++) if (flabel[i]) out.fn[i] = (void*)sljit_get_label_addr(flabel[i]);
        for (size_t i = 0; i < extra.size(); i++) out.extra.push_back({extra[i].ram, (void*)sljit_get_label_addr(flabel[b.nfn + i])}); out.changed = changed;
        for (auto& t : tabs) for (size_t i = 0; i < t.l.size(); i++) t.out[i] = (void*)sljit_get_label_addr(t.l[i] ? t.l[i] : t.base);
    }
    sljit_free_compiler(c); c = nullptr; return ok;
}
} // namespace

bool live_compile_bank(const LiveBank& b, const uint8_t* rom, const LiveOptions& o, LiveFind f, LiveCode& out) { Gen g(b, rom, o, f, out.error); return g.run(out); }
void* live_compile_words(const uint32_t* w, int n, uint32_t ram, const LiveOptions& o, std::string& err, int fn, const std::vector<int>& cut) {
    std::vector<uint8_t> r(n * 4); for (int i = 0; i < n; i++) for (int k = 0; k < 4; k++) r[i * 4 + k] = w[i] >> (24 - 8 * k);
    std::vector<LiveFn> f{{ram, (uint32_t)(fn ? fn : n) * 4, (uint16_t)(fn ? 1 : 0)}}; for (int c : cut) { const uint32_t e = f.back().ram + f.back().size; f.back().size = ram + c * 4 - f.back().ram; f.push_back({ram + c * 4, e - ram - c * 4, 1}); } LiveBank b{"test", 0, ram, (uint32_t)n * 4, ram + n * 4, f.data(), (int)f.size(), nullptr, 0}; LiveCode c;
    if (!live_compile_bank(b, r.data(), o, nullptr, c)) { err = c.error; return nullptr; }
#if defined(LIVE_TEST) && !defined(TEST_DUAL)
    static void* old = nullptr; if (old) sljit_free_code(old, nullptr); old = c.code;      // 수만 번 시험하는 동안 메모리가 차지 않게
#endif
    return c.fn[0];
}

// 거의 쓰이지 않는 명령은 그대로 흉내 낸다
extern "C" void live_rare(uint8_t* rdram, void* cv, uint32_t w) {
    recomp_context* ctx = (recomp_context*)cv; gpr* g = &ctx->r0; fpr* f = &ctx->f0;
    const int op = w >> 26, fn = w & 63, rs = w >> 21 & 31, rt = w >> 16 & 31, rd = w >> 11 & 31, sa = w >> 6 & 31; const gpr off = (gpr)(int64_t)(int16_t)w;
    auto set = [&](int r, gpr v) { if (r) g[r] = v; }; auto setw = [&](int n, uint32_t v) { if (n & 1) ctx->f_odd[(n - 1) * 2] = v; else f[n].u32l = v; };
    switch (op) {
    case 0: switch (fn) {
        case 28: { int64_t l, h; DMULT(g[rs], g[rt], &l, &h); ctx->lo = l; ctx->hi = h; return; }
        case 29: { uint64_t l, h; DMULTU(g[rs], g[rt], &l, &h); ctx->lo = l; ctx->hi = h; return; }
        case 30: if (g[rt]) { int64_t q, m; DDIV(g[rs], g[rt], &q, &m); ctx->lo = q; ctx->hi = m; } return;
        case 31: if (g[rt]) { uint64_t q, m; DDIVU(g[rs], g[rt], &q, &m); ctx->lo = q; ctx->hi = m; } return; } break;
    case 16:
        if (rs == 0) { set(rt, rd == 12 ? cop0_status_read(ctx) : cop0_read(ctx, rd)); return; }
        if (rs == 4) { if (rd == 12) cop0_status_write(ctx, g[rt]); else cop0_write(ctx, rd, g[rt]); return; }
        if (rs >= 16) { if (fn == 24) eret(ctx); else tlb_instruction(ctx, fn); return; } break;
    case 17:
        if (rs == 2) { set(rt, (gpr)(int32_t)get_cop1_cs()); return; } if (rs == 6) { set_cop1_cs((uint32_t)g[rt]); return; }
        if (rs == 16 || rs == 17) {
            const bool d = rs == 17; const double v = d ? f[rd].d : (double)f[rd].fl; 
            switch (fn) {
            case 8: f[sa].u64 = (uint64_t)llrint(v); return; case 9: f[sa].u64 = (uint64_t)(int64_t)v; return; case 10: f[sa].u64 = (uint64_t)(int64_t)ceil(v); return; case 11: f[sa].u64 = (uint64_t)(int64_t)floor(v); return;
            case 12: setw(sa, (uint32_t)(int32_t)lrint(v)); return; case 14: setw(sa, (uint32_t)(int32_t)ceil(v)); return; case 15: setw(sa, (uint32_t)(int32_t)floor(v)); return;
            case 36: setw(sa, (uint32_t)(int32_t)(d ? lrint(f[rd].d) : lrintf(f[rd].fl))); return; case 37: f[sa].u64 = (uint64_t)(d ? llrint(f[rd].d) : llrintf(f[rd].fl)); return; } }
        if (rs == 21) { if (fn == 32) { f[sa].fl = (float)(int64_t)f[rd].u64; return; } if (fn == 33) { f[sa].d = (double)(int64_t)f[rd].u64; return; } } break;
    case 26: set(rt, do_ldl(rdram, g[rt], off, g[rs])); return; case 27: set(rt, do_ldr(rdram, g[rt], off, g[rs])); return;
    case 44: do_sdl(rdram, off, g[rs], g[rt]); return; case 45: do_sdr(rdram, off, g[rs], g[rt]); return;
    case 47: cache_instruction(ctx, rt, (uint32_t)(g[rs] + off)); return; }
    printf("[live] 처리하지 못한 명령 %08X\n", w);
}

#ifndef LIVE_TEST
#ifdef __SWITCH__
#include <switch.h>
extern "C" unsigned ob_jit_finish(size_t* used);
static void on_core(int k) { svcSetThreadCoreMask(CUR_THREAD_HANDLE, k, 1u << k); }
#else
static void on_core(int) {}
#endif
// ---------------------------------------------------------------- 게임 전체
static std::vector<std::pair<uint32_t, void*>> g_main;
static void* find_main(uint32_t a) { auto i = std::lower_bound(g_main.begin(), g_main.end(), a, [](const auto& p, uint32_t x) { return p.first < x; }); return i != g_main.end() && i->first == a ? i->second : nullptr; }
const ObModule* live_build(const uint8_t* rom, size_t rom_size, LiveImport import, void (*progress)(int, int), std::string& err) {
    static ObModule m; static std::vector<ObFn> mf; static std::vector<ObBank> bk; static std::vector<std::vector<ObBankFn>> bf;
    g_rom_size = rom_size; LiveOptions o; o.import = import; o.check_sp = getenv("OB_CHECKSP") != nullptr; std::vector<LiveCode> code(live_bank_count); size_t total = 0;
    for (size_t i = 0; i < live_bank_count; i++) if ((size_t)live_banks[i].rom + live_banks[i].size > rom_size) { err = "롬이 너무 작습니다"; return nullptr; }
    // 본체를 먼저 바꿔 두면 나머지 묶음에서 본체 함수를 곧바로 부를 수 있다
    int done = 0; const int all = (int)live_bank_count, fixed = (int)live_fixed; std::atomic<int> next{1 + fixed}, fin{0}; std::atomic<bool> bad{false}; std::mutex mx;
    auto one = [&](int i) { if (!live_compile_bank(live_banks[i], rom, o, find_main, code[i])) { std::lock_guard l{mx}; err = code[i].error; bad = true; } };
    g_main.clear();
    for (int i = 1; i <= fixed; i++) {
        one(i); if (bad) return nullptr; o.fixed.push_back({live_banks[i].ram, live_banks[i].rom, live_banks[i].size});      // 뒤에 바꾸는 묶음이 이 안의 조각으로 드나들 수 있다
        for (int k = 0; k < live_banks[i].nfn; k++) if (code[i].fn[k] && !(live_banks[i].fn[k].size & 1)) g_main.push_back({live_banks[i].fn[k].ram, code[i].fn[k]});
        for (auto& x : code[i].extra) g_main.push_back(x); std::sort(g_main.begin(), g_main.end());
    }
    one(0); done = 1 + fixed; if (progress) progress(done, all);
    auto work = [&] { for (int i; !bad && (i = next++) < all;) { one(i); fin++; } };
    std::vector<std::thread> th; for (int k = 1; k < 3; k++) th.emplace_back([&, k] { on_core(k); work(); });
    if (!progress) work();
    while (fin < all - 1 - fixed && !bad) { std::this_thread::sleep_for(std::chrono::milliseconds(10)); if (progress) progress(1 + fixed + fin, all); }
    for (auto& t : th) t.join(); if (bad) return nullptr;
    for (auto& c : code) total += c.size;
    auto sys = [&](uint32_t a) -> void* { for (size_t i = 0; i < live_sys_count; i++) if (live_sys[i].ram == a) return import(live_sys[i].name); return nullptr; };
    memcpy(m.magic, "OB64KRM", 8); m.version = OB_MODULE_VERSION; m.rom_hash = 0; m.entrypoint = code[0].fn[0];
    const LiveBank& M1 = live_banks[1]; m.main_rom = M1.rom; m.main_ram = M1.ram; m.main_size = M1.size;
    for (int k = 0; k < M1.nfn; k++) { if (M1.fn[k].size & 1) continue; void* f = M1.fn[k].size ? code[1].fn[k] : sys(M1.fn[k].ram); if (!f) { err = "시스템 함수가 없습니다"; return nullptr; } mf.push_back({f, M1.fn[k].ram - M1.ram, M1.fn[k].size}); }
    for (auto& x : code[1].extra) mf.push_back({x.second, x.first - M1.ram, 4});
    m.main_funcs = mf.data(); m.main_count = mf.size();
    for (size_t i = 2; i < live_bank_count; i++) { const LiveBank& b = live_banks[i]; auto& v = bf.emplace_back(); for (int k = 0; k < b.nfn; k++) if (b.fn[k].size && !(b.fn[k].size & 1)) v.push_back({(int32_t)b.fn[k].ram, code[i].fn[k], b.fn[k].size}); for (auto& x : code[i].extra) v.push_back({(int32_t)x.first, x.second, 4}); }
    { int ch = 0, ex = 0; for (auto& c : code) { ch += c.changed; ex += (int)c.extra.size(); } if (ch) printf("[live] 기준과 다른 함수 %d개, 스스로 찾은 함수 %d개\n", ch, ex); }
    for (size_t i = 2; i < live_bank_count; i++) { const LiveBank& b = live_banks[i]; bk.push_back({b.name, b.rom, (int32_t)b.ram, b.size, (int32_t)b.ram_end, bf[i - 2].data(), bf[i - 2].size()}); }
    m.banks = bk.data(); m.bank_count = bk.size();
    if (!live_build_rsp(rom, m.audio_ucode, m.njpeg_ucode, err)) return nullptr;
#ifndef __SWITCH__
    if (const char* p = getenv("OB_MAP")) if (FILE* f = fopen(p, "w")) { for (size_t i = 0; i < live_bank_count; i++) { const LiveBank& b = live_banks[i]; for (int k = 0; k < b.nfn; k++) if (code[i].fn[k]) fprintf(f, "%lx %s %08X\n", (unsigned long)code[i].fn[k], b.name, b.fn[k].ram); for (auto& x : code[i].extra) fprintf(f, "%lx %s %08X\n", (unsigned long)x.second, b.name, x.first); fprintf(f, "%lx %s end\n", (unsigned long)code[i].code + code[i].size, b.name); } fclose(f); }   // 시험용: 기계어 자리 → 게임 함수
#endif
#ifdef __SWITCH__
    { size_t used = 0; if (unsigned rc = ob_jit_finish(&used)) { char t[96]; snprintf(t, sizeof t, "실행 메모리 전환 실패 (0x%x)", rc); err = t; return nullptr; } printf("[live] 실행 메모리 %zuKB 사용\n", used >> 10); }
#endif
    printf("[live] 게임 코드 %d묶음을 기기에서 변환: %zuKB\n", all, total >> 10);
    return &m;
}
#endif
