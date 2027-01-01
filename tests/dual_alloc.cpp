// 스위치처럼 '쓰는 주소'와 '실행하는 주소'가 다른 메모리를 리눅스에서 흉내 낸다 (실행 쪽은 쓰기 금지, 쓰는 쪽은 실행 금지)
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <sys/mman.h>
#include <unistd.h>
static const size_t SZ = 32 << 20; static uint8_t *rw, *rx; static size_t used, from;
extern "C" void* dk64nx_jit_alloc(size_t n) {
    if (!rw) { int fd = memfd_create("jit", 0); if (ftruncate(fd, SZ)) abort(); rw = (uint8_t*)mmap(nullptr, SZ, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); rx = (uint8_t*)mmap(nullptr, SZ, PROT_READ | PROT_EXEC, MAP_SHARED, fd, 0); if (rw == MAP_FAILED || rx == MAP_FAILED) { perror("mmap"); abort(); } }
    n = (n + 15) & ~size_t(15); if (used + n > SZ) used = from = 0; void* p = rw + used; used += n; return p;
}
extern "C" void dk64nx_jit_free(void*) {}
extern "C" long dk64nx_jit_exec_offset(void*) { return rx - rw; }
void test_jit_finish() { __builtin___clear_cache((char*)rw + from, (char*)rw + used); __builtin___clear_cache((char*)rx + from, (char*)rx + used); from = used; }
