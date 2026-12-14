#include "null_unit_guard.h"

#include <stdio.h>
#include <string.h>

/* push rbp; mov rbp,rsp; push r15; push r14; push rbx; push rax; mov rbx,rdi; mov r14d,esi; cmp byte [rbx+0x8dd],0;
 * jne +0x58; lea eax,[r14-0x29]; cmp eax,2 */
static const unsigned char kEntry[] = {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x53, 0x50, 0x48, 0x89, 0xfb, 0x41, 0x89, 0xf6,
                                       0x80, 0xbb, 0xdd, 0x08, 0x00, 0x00, 0x00, 0x75, 0x58, 0x41, 0x8d, 0x46, 0xd7, 0x83, 0xf8, 0x02};
enum { REPLACED = 6 }; /* push rbp; mov rbp,rsp; push r15: whole instructions, no relative operand */

size_t null_unit_guard_stub_bytes(void) {
    return NULL_UNIT_GUARD_SITES * NULL_UNIT_GUARD_STUB;
}

static void put_rel32(unsigned char *at, const unsigned char *from_end, const unsigned char *to) {
    const int32_t rel = (int32_t)(to - from_end);
    memcpy(at, &rel, sizeof(rel));
}

int null_unit_guard_install(unsigned char *image, uint64_t size, unsigned char *stubs, size_t stubs_size) {
    if (!stubs || stubs_size < null_unit_guard_stub_bytes()) {
        printf("Null unit guard: unavailable (no stub space)\n");
        return 0;
    }
    uint64_t sites[NULL_UNIT_GUARD_SITES];
    int found = 0;
    for (uint64_t at = 0; at + sizeof kEntry <= size; ++at) {
        if (image[at] != 0x55 || memcmp(image + at, kEntry, sizeof kEntry)) continue;
        if (found < NULL_UNIT_GUARD_SITES) sites[found] = at;
        ++found;
    }
    if (found != NULL_UNIT_GUARD_SITES) {
        printf("Null unit guard: unavailable (%d functions found, %d expected)\n", found, NULL_UNIT_GUARD_SITES);
        return 0;
    }
    for (int i = 0; i < NULL_UNIT_GUARD_SITES; ++i) {
        unsigned char *fn = image + sites[i];
        unsigned char *s = stubs + (size_t)i * NULL_UNIT_GUARD_STUB;
        const int64_t reach = (int64_t)(s - (fn + 5));
        if (reach > INT32_MAX || reach < INT32_MIN) {
            printf("Null unit guard: unavailable (stub out of reach)\n");
            return 0;
        }
    }
    for (int i = 0; i < NULL_UNIT_GUARD_SITES; ++i) {
        unsigned char *fn = image + sites[i];
        unsigned char *s = stubs + (size_t)i * NULL_UNIT_GUARD_STUB;
        memset(s, 0xcc, NULL_UNIT_GUARD_STUB);
        size_t n = 0;
        s[n++] = 0x48; s[n++] = 0x85; s[n++] = 0xff;  /* test rdi,rdi */
        s[n++] = 0x74; s[n++] = 0x0b;                 /* jz null (+11) */
        memcpy(s + n, kEntry, REPLACED); n += REPLACED; /* the replaced prologue */
        s[n++] = 0xe9;                                /* jmp back after it */
        put_rel32(s + n, s + n + 4, fn + REPLACED); n += 4;
        s[n++] = 0x31; s[n++] = 0xc0;                 /* null: xor eax,eax */
        s[n++] = 0xc3;                                /* ret */
        fn[0] = 0xe9;                                 /* the entry jumps to the stub */
        put_rel32(fn + 1, fn + 5, s);
        fn[5] = 0x90;
    }
    printf("Null unit guard: on (0x%llx, 0x%llx)\n", (unsigned long long)sites[0], (unsigned long long)sites[1]);
    return NULL_UNIT_GUARD_SITES;
}
