// PC 시험용: 게임 코드가 화면 메모리를 직접 읽는지 찾는다 (OB_FBWATCH=1)
#ifndef __SWITCH__
#include <cstdio>
#include <cstdlib>
#include <csignal>
#include <map>
#include <atomic>
#include <mutex>
#include <sys/mman.h>
#include <sys/ucontext.h>
#include <unistd.h>
#include "module_loader.hpp"
extern uint8_t* ob_rdram; double ob_now(); uint16_t ob_scene();
static uintptr_t R[4][2]; static int rn; static std::atomic<int> n_hit; static pid_t gfx; static struct sigaction old; static bool on = getenv("OB_FBWATCH");
struct Hit { uintptr_t pc; uint32_t addr; bool wr; uint16_t scene; float t; int tid; }; static Hit hits[4096]; static int printed;
static void h(int s, siginfo_t* i, void* c) {
    uintptr_t a = (uintptr_t)i->si_addr; auto* u = (ucontext_t*)c;
    if (a < (uintptr_t)ob_rdram || a >= (uintptr_t)ob_rdram + 0x800000) { sigaction(SIGSEGV, &old, nullptr); return; }
    mprotect((void*)(a & ~4095ul), 4096, PROT_READ | PROT_WRITE);
    int k = n_hit++; if (k < 4096) hits[k] = {(uintptr_t)u->uc_mcontext.gregs[REG_RIP], (uint32_t)(a - (uintptr_t)ob_rdram), bool(u->uc_mcontext.gregs[REG_ERR] & 2), ob_scene(), (float)ob_now(), (int)gettid()};
}
extern uintptr_t ob_module_base;
void ob_fbwatch_begin() { if (on) for (auto& r : R) if (r[1]) mprotect((void*)r[0], r[1] - r[0], PROT_READ | PROT_WRITE); }
void ob_fbwatch_end(uint32_t addr, uint32_t size) {
    if (!on) return; if (!gfx) { gfx = gettid(); struct sigaction sa{}; sa.sa_sigaction = h; sa.sa_flags = SA_SIGINFO | SA_NODEFER; sigaction(SIGSEGV, &sa, &old); }
    int m = n_hit < 4096 ? n_hit.load() : 4096; static std::map<uintptr_t, int> seen;
    for (; printed < m; printed++) { auto& x = hits[printed]; if (x.tid == gfx) continue; if (seen[x.pc * 2 + x.wr]++ < 4) printf("[fb%s] %.2f 장면 %04X 모듈+%lX 주소 %06X\n", x.wr ? "쓰기" : "읽기", x.t, x.scene, x.pc - ob_module_base, x.addr); }
    if (m == 4096) { n_hit = 0; printed = 0; }
    if (size && addr < 0x71000) { uintptr_t lo = ((uintptr_t)ob_rdram + addr + 4095) & ~4095ul, hi = ((uintptr_t)ob_rdram + addr + size) & ~4095ul; bool f = false; for (auto& r : R) f |= r[0] == lo && r[1] == hi;
        if (!f) { printf("[fb주소] %.2f 장면 %04X %06X +%X\n", ob_now(), ob_scene(), addr, size); R[rn][0] = lo; R[rn][1] = hi; rn = (rn + 1) & 3; } }
    for (auto& r : R) if (r[1]) mprotect((void*)r[0], r[1] - r[0], PROT_NONE);
}
#endif
