// 프로그램이 비정상 종료될 때 어디서 멈췄는지 기록에 남긴다. 주소는 프로그램 시작에서 잰 거리라 n64nsp.elf로 찾아볼 수 있다.
#include <stdio.h>
#include <switch.h>
void ob_writer_crash(void);
__attribute__((aligned(16))) u8 __nx_exception_stack[0x4000]; u64 __nx_exception_stack_size = sizeof __nx_exception_stack;
void __libnx_exception_handler(ThreadExceptionDump* c) {
    MemoryInfo m; u32 p; const u64 base = R_SUCCEEDED(svcQueryMemory(&m, &p, (u64)(uintptr_t)&__libnx_exception_handler)) ? m.addr : 0;
    printf("\n[N64] 멈춤 종류 0x%x 주소 0x%lx, pc 0x%lx (+0x%lx) lr +0x%lx sp 0x%lx\n", c->error_desc, c->far.x, c->pc.x, c->pc.x - base, c->lr.x - base, c->sp.x);
    for (int i = 0; i < 29; i++) printf("x%02d=%016lx%s", i, c->cpu_gprs[i].x, i % 4 == 3 || i == 28 ? "\n" : " ");
    u64 f = c->fp.x; for (int i = 0; i < 24 && f >= c->sp.x && f - c->sp.x < 0x800000 && !(f & 15); i++) { const u64* r = (const u64*)(uintptr_t)f; printf("  <- +0x%lx\n", r[1] - base); f = r[0]; }
    fflush(stdout); ob_writer_crash(); svcSleepThread(1000000000ull); svcExitProcess();
}
