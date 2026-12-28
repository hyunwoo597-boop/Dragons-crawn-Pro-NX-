#include "pipe.h"
#include <stdlib.h>
#include <string.h>

static int g_workers;
int px_pipe_workers(void) { return g_workers; }

px_part *px_slot_part(px_slot *s) {
    if (s->nparts == s->part_cap) {
        int cap = s->part_cap ? s->part_cap * 2 : 64;
        px_part *p = realloc(s->part, (size_t)cap * sizeof *p);
        if (!p) return NULL;
        s->part = p; s->part_cap = cap;
    }
    px_part *p = &s->part[s->nparts++];
    memset(p, 0, sizeof *p);
    return p;
}
px_extent *px_slot_extent(px_slot *s) {
    if (s->next == s->ext_cap) {
        int cap = s->ext_cap ? s->ext_cap * 2 : 64;
        px_extent *e = realloc(s->ext, (size_t)cap * sizeof *e);
        if (!e) return NULL;
        s->ext = e; s->ext_cap = cap;
    }
    return &s->ext[s->next++];
}
int px_slot_copy(px_slot *s, uint8_t *dst, const uint8_t *src, size_t len) {
    if (!len) return 0;
    px_part *p = px_slot_part(s);
    if (!p) return -1;
    p->dst = dst; p->src = src; p->len = len;
    return 0;
}

#ifdef _WIN32
int px_pipe_run(const px_pipe_job *j) { (void)j; g_workers = 0; return PX_PIPE_UNAVAILABLE; }
#else
#include <malloc.h>
#include <pthread.h>
#ifdef __SWITCH__
#include <switch.h>
#else
#include <unistd.h>
#endif

enum { SLOTS_MOST = 8, SLOTS_FEWEST = 3, WORKERS_MOST = 4 };
enum { EMPTY, FILLED, DECODING, READY };

typedef struct {
    const px_pipe_job *j;
    px_slot slot[SLOTS_MOST];
    int slots;
    pthread_mutex_t lock;
    pthread_cond_t change;
    uint64_t next_work;
    int stop, result;
    int cores[WORKERS_MOST + 1];
} pipe_t_;

typedef struct { pipe_t_ *p; px_worker w; int core; } worker_arg;

/* The game's reader and the decoders each on a core this program may use; decoding gives way to the screen. */
static void take_core(int core, int priority) {
#ifdef __SWITCH__
    if (core >= 0) svcSetThreadCoreMask(CUR_THREAD_HANDLE, core, 1u << core);
    svcSetThreadPriority(CUR_THREAD_HANDLE, (u32)priority);
    svcSleepThread(-1);
#else
    (void)core; (void)priority;
#endif
}

static int usable_cores(int out[WORKERS_MOST]) {
    int n = 0;
#ifdef __SWITCH__
    u64 mask = 0;
    if (R_FAILED(svcGetInfo(&mask, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0)) || !mask) mask = 0x7;
    for (int c = 0; c < 3; ++c) if (mask >> c & 1) out[n++] = c; /* core 3 is the system's */
#else
    long have = sysconf(_SC_NPROCESSORS_ONLN);
    for (; n < WORKERS_MOST && (n < have || n < 2); ++n) out[n] = -1;
#endif
    return n;
}

static void fail(pipe_t_ *p, int result) { /* with the lock */
    if (!p->stop) { p->stop = 1; p->result = result; }
    pthread_cond_broadcast(&p->change);
}

static void *read_thread(void *arg) {
    pipe_t_ *p = arg;
    take_core(p->cores[WORKERS_MOST], 0x2D);
    for (uint64_t i = 0; i < p->j->chunks; ++i) {
        px_slot *s = &p->slot[i % (uint64_t)p->slots];
        pthread_mutex_lock(&p->lock);
        while (!p->stop && s->state != EMPTY) pthread_cond_wait(&p->change, &p->lock);
        int stop = p->stop;
        pthread_mutex_unlock(&p->lock);
        if (stop) break;
        s->raw_used = 0; s->next = 0; s->nparts = 0; s->len = 0;
        int rc = p->j->read(p->j->user, i, s);
        pthread_mutex_lock(&p->lock);
        if (rc) fail(p, rc);
        else {
            s->state = p->j->work ? FILLED : READY;
            pthread_cond_broadcast(&p->change);
        }
        pthread_mutex_unlock(&p->lock);
        if (rc) break;
    }
    return NULL;
}

static void *work_thread(void *arg) {
    worker_arg *a = arg;
    pipe_t_ *p = a->p;
    take_core(a->core, 0x3B);
    pthread_mutex_lock(&p->lock);
    while (!p->stop && p->next_work < p->j->chunks) {
        const uint64_t i = p->next_work;
        px_slot *s = &p->slot[i % (uint64_t)p->slots];
        /* chunks are filled in order: when this one is not, no later one is */
        if (s->state != FILLED) { pthread_cond_wait(&p->change, &p->lock); continue; }
        s->state = DECODING;
        ++p->next_work;
        pthread_mutex_unlock(&p->lock);
        int rc = p->j->work(p->j->user, i, s, &a->w);
        pthread_mutex_lock(&p->lock);
        if (rc) fail(p, rc);
        else { s->state = READY; pthread_cond_broadcast(&p->change); }
    }
    pthread_mutex_unlock(&p->lock);
    return NULL;
}

int px_pipe_run(const px_pipe_job *j) {
    static pipe_t_ p; /* one conversion at a time */
    static worker_arg wa[WORKERS_MOST];
    pthread_t reader, worker[WORKERS_MOST];
    int nw = 0, started = 0, rc = PX_PIPE_UNAVAILABLE;
    if (j->work) g_workers = 0;
    if (!j->chunks) return 0;
    memset(&p, 0, sizeof p); memset(wa, 0, sizeof wa);
    p.j = j;
    /* as many buffers as there is memory for */
    for (; p.slots < SLOTS_MOST; ++p.slots) {
        px_slot *s = &p.slot[p.slots];
        s->out = memalign(0x1000, j->out_size); s->out_cap = j->out_size;
        s->raw = j->raw_size ? memalign(0x1000, j->raw_size) : NULL; s->raw_cap = j->raw_size;
        if (!s->out || (j->raw_size && !s->raw)) { free(s->out); free(s->raw); s->out = s->raw = NULL; break; }
    }
    /* full or nearly full: leave the last buffer to the rest of the program */
    if (p.slots < SLOTS_MOST && p.slots > 0) { --p.slots; free(p.slot[p.slots].out); free(p.slot[p.slots].raw); p.slot[p.slots].out = p.slot[p.slots].raw = NULL; }
    if (p.slots < SLOTS_FEWEST) goto out;

    pthread_mutex_init(&p.lock, NULL); pthread_cond_init(&p.change, NULL);
    pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 256u << 10);
    int cores[WORKERS_MOST];
    const int nc = usable_cores(cores);
    p.cores[WORKERS_MOST] = nc ? cores[nc - 1] : -1;
    if (j->work)
        for (int i = 0; i < nc && i < WORKERS_MOST; ++i) {
            wa[nw].p = &p; wa[nw].core = cores[i];
            if (inflateInit(&wa[nw].w.z) != Z_OK) break;
            wa[nw].w.z_ready = 1;
            if (pthread_create(&worker[nw], &at, work_thread, &wa[nw])) { inflateEnd(&wa[nw].w.z); break; }
            ++nw;
        }
    if (!j->work || nw) started = !pthread_create(&reader, &at, read_thread, &p);
    pthread_attr_destroy(&at);
    if (!started) {
        pthread_mutex_lock(&p.lock); fail(&p, PX_PIPE_UNAVAILABLE); pthread_mutex_unlock(&p.lock);
    } else {
        if (j->work) g_workers = nw;
        for (uint64_t i = 0; i < j->chunks; ++i) {
            px_slot *s = &p.slot[i % (uint64_t)p.slots];
            pthread_mutex_lock(&p.lock);
            while (!p.stop && s->state != READY) pthread_cond_wait(&p.change, &p.lock);
            int stop = p.stop;
            pthread_mutex_unlock(&p.lock);
            if (stop) break;
            int w = j->write(j->user, i, s);
            pthread_mutex_lock(&p.lock);
            if (w) fail(&p, w);
            else { s->state = EMPTY; pthread_cond_broadcast(&p.change); }
            pthread_mutex_unlock(&p.lock);
            if (w) break;
        }
    }
    if (started) pthread_join(reader, NULL);
    for (int i = 0; i < nw; ++i) { pthread_join(worker[i], NULL); inflateEnd(&wa[i].w.z); free(wa[i].w.block); }
    rc = p.result;
    pthread_cond_destroy(&p.change); pthread_mutex_destroy(&p.lock);
out:
    for (int i = 0; i < SLOTS_MOST; ++i) { free(p.slot[i].out); free(p.slot[i].raw); free(p.slot[i].ext); free(p.slot[i].part); }
    return rc;
}
#endif
