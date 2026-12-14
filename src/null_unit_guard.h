/* PS4NX: null unit guard. Two sibling game functions ("can this unit use action N", this = rdi) read the unit's fields
 * at once; after an online party change (a player dropping and coming back) the game can ask them about a unit that is
 * gone, with rdi = 0, and the host crashed on the read at +0x8dd. The guard answers such a call "no" (0), as the
 * function does for a unit that cannot; a real unit runs the function as before. The guard is plain guest code in the
 * hook stub area (no host call), so the functions cost what they did. */
#ifndef DCP_NULL_UNIT_GUARD_H
#define DCP_NULL_UNIT_GUARD_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { NULL_UNIT_GUARD_SITES = 2, NULL_UNIT_GUARD_STUB = 32 };

size_t null_unit_guard_stub_bytes(void);

/* Finds the two functions by their code and points each entry at its stub; returns the number guarded (0: the code
 * differs, nothing written). */
int null_unit_guard_install(unsigned char *image, uint64_t size, unsigned char *stubs, size_t stubs_size);

#ifdef __cplusplus
}
#endif

#endif
