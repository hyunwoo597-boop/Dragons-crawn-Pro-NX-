// SPDX-License-Identifier: MIT
// Host-callable thunks for guest (x86-64) functions. Runtime code written for the PC build calls game functions
// through plain function pointers (resource loads, menu widgets, NP callbacks...). On Switch those addresses hold
// x86 code in non-executable pages, so the call faults. Each thunk is 32 bytes in the Box64 JIT pool:
//     ldr x16, guest ; ldr x17, entry ; br x17 ; nop ; .quad guest ; .quad entry
// and nx_guest_fn_entry runs the guest function through nx_x64_call_regs.
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#include "x64_exec.h"

void *nx_jit_rw(void *p);
void nx_jit_flush(void *rx_start, size_t len);
extern void nx_guest_fn_entry(void);

enum { THUNK_SIZE = 32, PAGE = 4096, TABLE = 4096 }; /* table: open addressing, power of two */

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
    uint64_t guest;
    void *thunk;
} g_table[TABLE];
static int g_count;
static uint8_t *g_page; /* RX */
static size_t g_page_used = PAGE;

static void *make_thunk(uint64_t guest) {
    if (g_page_used + THUNK_SIZE > PAGE) {
        void *page = mmap(NULL, PAGE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (page == MAP_FAILED || !page) return NULL;
        g_page = (uint8_t *)page;
        g_page_used = 0;
    }
    uint8_t *rx = g_page + g_page_used;
    g_page_used += THUNK_SIZE;
    uint32_t code[4] = {
        0x58000090u, /* ldr x16, #16 */
        0x580000b1u, /* ldr x17, #20 (pc+4+20 = +24) */
        0xd61f0220u, /* br x17 */
        0xd503201fu, /* nop */
    };
    const uint64_t entry = (uint64_t)(uintptr_t)&nx_guest_fn_entry;
    uint8_t *rw = (uint8_t *)nx_jit_rw(rx);
    memcpy(rw, code, sizeof(code));
    memcpy(rw + 16, &guest, 8);
    memcpy(rw + 24, &entry, 8);
    nx_jit_flush(rx, THUNK_SIZE);
    return rx;
}

void *nx_guest_fn(uint64_t guest) {
    if (!guest) return NULL;
    unsigned h = (unsigned)((guest >> 2) * 2654435761u) & (TABLE - 1);
    pthread_mutex_lock(&g_lock);
    for (int probe = 0; probe < TABLE; ++probe, h = (h + 1) & (TABLE - 1)) {
        if (g_table[h].guest == guest) {
            void *found = g_table[h].thunk;
            pthread_mutex_unlock(&g_lock);
            return found;
        }
        if (!g_table[h].guest) break;
    }
    void *thunk = make_thunk(guest);
    if (thunk && g_count < TABLE - TABLE / 8) { /* keep the table sparse; past that, thunks are just not cached */
        g_table[h].guest = guest;
        g_table[h].thunk = thunk;
        ++g_count;
    }
    pthread_mutex_unlock(&g_lock);
    if (!thunk) fprintf(stderr, "nx_guest_fn: no thunk for 0x%llx\n", (unsigned long long)guest);
    return thunk;
}
