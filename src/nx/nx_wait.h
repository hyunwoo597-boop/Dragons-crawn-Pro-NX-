/* PS4NX (Odin Sphere): time guest threads spend blocked, by kind, for the Wait: census line.
 * Off (two branches per wait) unless the census is on. */
#ifndef NX_WAIT_H
#define NX_WAIT_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { NXW_GPU, NXW_COND, NXW_SEMA, NXW_FLAG, NXW_SLEEP, NXW_MUTEX, NXW_SUBMIT, NXW_YIELD, NXW_VBLANK, NXW_KINDS };
#ifdef __SWITCH__
uint64_t nx_wait_begin(void);
void nx_wait_end(int kind, uint64_t t0);
#define NXW_BEGIN() const uint64_t nxw_t0 = nx_wait_begin()
#define NXW_END(kind) nx_wait_end((kind), nxw_t0)
#else
#define NXW_BEGIN() ((void)0)
#define NXW_END(kind) ((void)0)
#endif
#ifdef __cplusplus
}
#endif
#endif
