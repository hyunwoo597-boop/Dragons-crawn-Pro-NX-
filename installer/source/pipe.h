/* Three stages side by side over a ring of buffers: one thread reads chunk after chunk, several decode and hash them, and
 * the calling thread writes them in order. Every buffer is made once and used again. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <zlib.h>

struct px_pkg;

/* A stretch of a PKG's outer image to be read into the slot's raw buffer. */
typedef struct {
    struct px_pkg *pkg;
    uint64_t start, end;      /* offsets in the PFS image, whole XTS sectors */
    size_t raw;               /* where it goes in the raw buffer */
} px_extent;

/* What a decoding thread does for one stretch of the chunk: unpack PKG blocks, or copy from memory (src). */
typedef struct {
    uint8_t *dst;
    size_t len;
    const uint8_t *src;
    struct px_pkg *pkg;
    uint64_t block; size_t within;
    int extent;
} px_part;

typedef struct {
    uint8_t *out; size_t out_cap;
    uint8_t *raw; size_t raw_cap, raw_used;
    px_extent *ext; int next, ext_cap;
    px_part *part; int nparts, part_cap;
    size_t len;               /* bytes of `out` in use, for the stages' own use */
    int state;
} px_slot;

/* One decoding thread's own things. */
typedef struct { z_stream z; int z_ready; uint8_t *block; size_t block_size; } px_worker;

typedef struct {
    uint64_t chunks;
    size_t out_size, raw_size; /* raw_size 0: no raw buffer */
    void *user;
    int (*read)(void *user, uint64_t index, px_slot *s);                 /* reading thread, in order */
    int (*work)(void *user, uint64_t index, px_slot *s, px_worker *w);   /* any decoding thread; NULL: no such stage */
    int (*write)(void *user, uint64_t index, px_slot *s);                /* the calling thread, in order */
} px_pipe_job;

/* 0 when every chunk went through; PX_PIPE_UNAVAILABLE when there is not enough memory or no threads (nothing was done
 * yet: do it one after the other); otherwise the first non-zero result of a stage. */
#define PX_PIPE_UNAVAILABLE (-1000)
int px_pipe_run(const px_pipe_job *j);
/* Decoding threads the last run used, 0 when it did not run. */
int px_pipe_workers(void);

/* Room for one more; NULL when out of memory. */
px_part *px_slot_part(px_slot *s);
px_extent *px_slot_extent(px_slot *s);
int px_slot_copy(px_slot *s, uint8_t *dst, const uint8_t *src, size_t len);
/* Reads what px_pkg_plan noted, neighbouring blocks together, up to 1 MiB at a time (pkg.c). */
int px_slot_fetch(px_slot *s);
/* Decrypts and unpacks it into place, then does the slot's copies; on any thread (pkg.c). */
int px_slot_decode(px_slot *s, px_worker *w);
