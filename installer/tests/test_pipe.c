/* The staged writer (pipe.h) against the plain one: the same NSP to the last byte, from a base PKG with an update PKG over
 * it, with a patched archive, memory files, and files from a folder; and what happens on a damaged PKG, a full disk, a
 * cancel, and too little memory.   test_pipe base.pkg update.pkg outdir */
#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
#include "../source/nsp.h"
#include "../source/prompts.h"
#include "../source/px_crypto.h"
#include <malloc.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* the NCA keys the same each time; buffers can be made to run out */
void px_random(void *b, size_t n) { memset(b, 0x5A, n); }
static int g_allow = -1;
void *__real_memalign(size_t a, size_t n);
void *__wrap_memalign(size_t a, size_t n) { if (!g_allow) return NULL; if (g_allow > 0) --g_allow; return __real_memalign(a, n); }

typedef struct { px_game *g; const px_gfile *f; } gctx;
static int gread(void *c, uint64_t o, void *b, size_t n) { gctx *x = c; return px_game_read(x->g, x->f, o, b, n); }
static int gplan(void *c, uint64_t o, uint8_t *d, size_t n, px_slot *s) { gctx *x = c; return px_game_plan(x->g, x->f, o, d, n, s); }
static volatile int g_cancel; static uint64_t g_cancel_at, g_last; static int g_order;
static void prog(void *u, int ph, uint64_t d, uint64_t t) {
    (void)u; (void)t; static int last = -1; if (ph != last) { g_last = 0; last = ph; }
    if (d < g_last) g_order = 1; g_last = d;
    if (g_cancel_at && ph == 0 && d >= g_cancel_at) g_cancel = 1;
}
static void hash_file(const char *p, uint8_t h[32], uint64_t *size) {
    FILE *f = fopen(p, "rb"); static uint8_t b[1 << 20]; px_sha256_ctx c; px_sha256_init(&c); size_t n; *size = 0;
    memset(h, 0, 32); if (!f) return;
    while ((n = fread(b, 1, sizeof b, f))) { px_sha256_update(&c, b, n); *size += n; }
    fclose(f); px_sha256_final(&c, h);
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static int bad;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); ++bad; } } while (0)

int main(int argc, char **argv) {
    px_game g; char err[256] = "";
    if (argc < 4 || px_game_open_pkg(&g, argv[1], argv[2], err, sizeof err)) { printf("open: %s\n", err); return 1; }
    int n = g.file_count + 4, k = 0;
    px_vfile *vf = calloc(n, sizeof *vf); gctx *cx = calloc(n, sizeof *cx);
    /* one archive goes through a patch: two changed regions and a new tail, like the Switch button pictures */
    static px_prompt_patch pp; const px_gfile *arc = px_game_find(&g, "data/big.bin");
    if (!arc) { puts("no archive"); return 1; }
    static uint8_t r0[4096], r1[300000]; memset(r0, 0xA1, sizeof r0); memset(r1, 0xB2, sizeof r1);
    pp.game = &g; pp.src = arc; pp.orig_size = arc->size; pp.append_pos = (arc->size + 2047) & ~2047ull; pp.extract = 5000001;
    pp.patched = malloc(pp.extract); for (uint32_t i = 0; i < pp.extract; ++i) pp.patched[i] = (uint8_t)(i * 7 >> 3);
    pp.regions[0].pos = 100; pp.regions[0].len = sizeof r0; pp.regions[0].bytes = r0;
    pp.regions[1].pos = (4u << 20) - 1234; pp.regions[1].len = sizeof r1; pp.regions[1].bytes = r1; pp.nregions = 2;
    for (int i = 0; i < g.file_count; ++i, ++k) {
        snprintf(vf[k].path, sizeof vf[k].path, "game/%s", g.files[i].rel); vf[k].size = g.files[i].size;
        cx[k].g = &g; cx[k].f = &g.files[i]; vf[k].read = gread; vf[k].plan = gplan; vf[k].ctx = &cx[k];
        if (&g.files[i] == arc) { vf[k].size = px_prompts_size(&pp); vf[k].read = px_prompts_read; vf[k].plan = px_prompts_plan; vf[k].ctx = &pp; }
    }
    static uint8_t mem[3000000]; for (size_t i = 0; i < sizeof mem; ++i) mem[i] = (uint8_t)(i ^ i >> 9);
    snprintf(vf[k].path, 512, "game/boot.bin"); vf[k].data = mem; vf[k++].size = sizeof mem;
    snprintf(vf[k].path, 512, "nx.ini"); vf[k].data = mem; vf[k++].size = 77;
    px_nsp_job j; memset(&j, 0, sizeof j); memset(&j.keys, 0x33, sizeof j.keys);
    for (size_t i = 0; i < sizeof j.keys; ++i) ((uint8_t *)&j.keys)[i] = (uint8_t)(i * 37 + 1);
    j.title_id = 0x0100C99A0000A000ull; j.title = "시험"; j.publisher = "PS4NX"; j.version = "1.00";
    j.exefs_main = mem; j.exefs_main_size = 700001; j.exefs_npdm = mem; j.exefs_npdm_size = 0x400; j.romfs = vf; j.romfs_count = k; j.progress = prog; j.cancel = &g_cancel;
    char a[600], b[600]; snprintf(a, 600, "%s/serial.nsp", argv[3]); snprintf(b, 600, "%s/pipe.nsp", argv[3]);
    uint8_t ha[32], hb[32]; uint64_t sa, sb; double t0 = now();
    j.serial = 1; CHECK(!px_nsp_write(&j, a, err, sizeof err)); double t1 = now();
    hash_file(a, ha, &sa); unlink(a);
    for (int round = 0; round < 6; ++round) {
        j.serial = 0; double t2 = now(); CHECK(!px_nsp_write(&j, b, err, sizeof err)); double t3 = now();
        hash_file(b, hb, &sb); CHECK(sa == sb && !memcmp(ha, hb, 32)); CHECK(px_pipe_workers() > 0);
        if (!round) printf("same %llu bytes: one by one %.2f s, in stages %.2f s with %d threads\n", (unsigned long long)sb, t1 - t0, t3 - t2, px_pipe_workers());
    }
    CHECK(!g_order);
    /* memory for 0, 2 and 3 buffers: fewer than needed goes one by one, the result stays the same */
    int allow[] = {0, 1, 4, 5, 8, 9, 11}, used[7];
    for (int i = 0; i < 7; ++i) { g_allow = allow[i]; CHECK(!px_nsp_write(&j, b, err, sizeof err)); used[i] = px_pipe_workers(); g_allow = -1; hash_file(b, hb, &sb); CHECK(sa == sb && !memcmp(ha, hb, 32)); }
    printf("little memory: threads used %d %d %d %d %d %d %d\n", used[0], used[1], used[2], used[3], used[4], used[5], used[6]);
    CHECK(used[0] == 0 && used[2] == 0 && used[6] > 0);
    /* cancel half way */
    g_cancel_at = 5u << 20; CHECK(px_nsp_write(&j, b, err, sizeof err)); printf("cancel: %s\n", err); CHECK(access(b, F_OK)); g_cancel = 0; g_cancel_at = 0;
    /* no room */
    if (!access("/dev/full", W_OK)) { CHECK(px_nsp_write(&j, "/dev/full", err, sizeof err)); printf("full disk: %s\n", err); }
    /* a damaged block */
    { px_pkg *p = &g.layers[arc->layer]; uint64_t blk = p->inodes[arc->inode].loc + 9; uint64_t keep = p->sector_map[blk + 1];
      p->sector_map[blk + 1] = p->sector_map[blk] + 3; p->cache_block = -1; CHECK(px_nsp_write(&j, b, err, sizeof err)); printf("damaged: %s\n", err); p->sector_map[blk + 1] = keep; }
    CHECK(!px_nsp_write(&j, b, err, sizeof err)); hash_file(b, hb, &sb); CHECK(!memcmp(ha, hb, 32)); unlink(b);
    free(pp.patched); free(vf); free(cx); px_game_close(&g);
    puts(bad ? "FAILED" : "all passed"); return bad != 0;
}
