// PC 시험용 표본 측정기 (OB_PROF=파일). CPU 시간 1ms마다 실행 위치를 기록한다.
#ifndef __SWITCH__
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <csignal>
#include <ctime>
#include <atomic>
#include <sys/time.h>
#include <sys/ucontext.h>
#include <sys/prctl.h>
#include <unistd.h>
struct S { uintptr_t pc, lr; char th[16]; float t; uint16_t scene; };
static S* buf; static std::atomic<uint32_t> n; static const uint32_t N = 1 << 20; static const char* out;
double ob_now(); uint16_t ob_scene();
static void h(int, siginfo_t*, void* c) {
    uint32_t i = n++; if (i >= N) return; auto* u = (ucontext_t*)c; S& s = buf[i]; s.pc = u->uc_mcontext.gregs[REG_RIP]; uintptr_t sp = u->uc_mcontext.gregs[REG_RSP]; s.lr = *(uintptr_t*)sp; prctl(PR_GET_NAME, s.th); s.t = (float)ob_now(); s.scene = ob_scene();
}
void ob_prof_start() {
    out = getenv("OB_PROF"); if (!out) return; buf = (S*)calloc(N, sizeof(S));
    struct sigaction sa{}; sa.sa_sigaction = h; sa.sa_flags = SA_SIGINFO | SA_RESTART; sigaction(SIGPROF, &sa, nullptr);
    itimerval it{{0, 1000}, {0, 1000}}; setitimer(ITIMER_PROF, &it, nullptr);
}
void ob_prof_stop() {
    if (!out) return; itimerval it{}; setitimer(ITIMER_PROF, &it, nullptr);
    FILE* f = fopen(out, "w"); FILE* m = fopen("/proc/self/maps", "r"); char l[512]; while (fgets(l, sizeof l, m)) if (strstr(l, " r-x") || strstr(l, "rwx") || strstr(l, "r--p 00000000")) fprintf(f, "M %s", l); fclose(m);
    uint32_t k = n < N ? n.load() : N; for (uint32_t i = 0; i < k; i++) { S& s = buf[i]; for (char* p = s.th; *p; p++) if (*p == ' ') *p = '_'; fprintf(f, "S %lx %lx %s %.2f %x\n", s.pc, s.lr, s.th, s.t, s.scene); } fclose(f);
}
#endif
