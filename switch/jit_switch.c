// 변환한 코드를 둘 메모리. 같은 메모리를 쓰는 주소(RW)와 실행하는 주소(RX)로 두 번 붙인다.
// 변환기는 도우미 함수를 짧은 점프(앞뒤 128MB)로 부르므로 실행하는 주소는 이 프로그램 가까이에 잡는다. 못 잡으면 아무 데나 잡는다 (그때는 변환기가 긴 점프를 쓴다).
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <switch.h>
static Result map_rx(Handle h, u64 at, size_t size) { return svcControlCodeMemory(h, CodeMapOperation_MapSlave, (void*)at, size, Perm_Rx); }
static u64 near_rx(Handle h, size_t size) {
    MemoryInfo m; u32 pi; if (R_FAILED(svcQueryMemory(&m, &pi, (u64)(uintptr_t)&near_rx))) return 0; const u64 base = m.addr, reach = 0x7000000 - size, page = 0x10000;
    for (u64 a = base + m.size; a < base + reach;) { if (R_FAILED(svcQueryMemory(&m, &pi, a))) break; const u64 end = m.addr + m.size; if ((m.type & 0xFF) == MemType_Unmapped) for (u64 t = (a + 2 * page - 1) & ~(page - 1); t + size + page <= end && t < base + reach; t += 0x200000) if (R_SUCCEEDED(map_rx(h, t, size))) return t; if (end <= a) break; a = end; }
    for (u64 a = base - 1; a > base - reach && a < base;) { if (R_FAILED(svcQueryMemory(&m, &pi, a))) break; if ((m.type & 0xFF) == MemType_Unmapped) for (u64 t = ((a + 1) - size - page) & ~(page - 1); t >= m.addr + page && t > base - reach && t < base; t -= 0x200000) if (R_SUCCEEDED(map_rx(h, t, size))) return t; if (m.addr == 0 || m.addr > a) break; a = m.addr - 1; }
    return 0;
}
void nx_no_code(unsigned rc);   // 오류 창을 띄우고 끝낸다
static int get(size_t size, void** rw, void** rx, Result* why) {
    void* src = memalign(0x200000, size); if (!src) { *why = 1; printf("[변환] 메모리 부족\n"); return 0; } Handle h = INVALID_HANDLE; Result rc = svcCreateCodeMemory(&h, src, size); *why = rc; if (R_FAILED(rc)) { printf("[변환] 코드 메모리를 만들지 못함 0x%x\n", rc); return 0; }
    virtmemLock(); void* w = virtmemFindCodeMemory(size, 0x1000); rc = w ? svcControlCodeMemory(h, CodeMapOperation_MapOwner, w, size, Perm_Rw) : 1; virtmemUnlock(); *why = rc; if (R_FAILED(rc)) { printf("[변환] 쓰는 주소를 못 붙임 0x%x\n", rc); return 0; }
    virtmemLock(); u64 x = near_rx(h, size); const int close = x != 0; if (!x) { void* a = virtmemFindCodeMemory(size, 0x1000); rc = a ? map_rx(h, (u64)(uintptr_t)a, size) : 1; if (R_SUCCEEDED(rc)) x = (u64)(uintptr_t)a; } virtmemUnlock(); *why = rc; if (!x) { printf("[변환] 실행 주소를 못 붙임 0x%x\n", rc); return 0; }
    printf("[변환] 코드 메모리 %zuMB, 쓰기 %p, 실행 0x%lx (%s, 프로그램에서 %ldMB)\n", size >> 20, w, x, close ? "가까이" : "멀리", (long)((s64)(x - (u64)(uintptr_t)&near_rx) >> 20)); *rw = w; *rx = (void*)(uintptr_t)x; return 1;
}
int nx_code_memory(size_t size, void** rw, void** rx) { Result rc = 0; if (get(size, rw, rx, &rc)) return 1; nx_no_code(rc); return 0; }
long sysconf(int name) { (void)name; return 0x1000; }   // 변환기가 페이지 크기를 물을 때만 쓴다
