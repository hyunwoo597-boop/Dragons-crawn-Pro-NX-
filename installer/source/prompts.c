#define _FILE_OFFSET_BITS 64
#include "prompts.h"
#include "lang.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

static uint16_t g16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t g32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t g64(const uint8_t *p) { return (uint64_t)g32(p) | (uint64_t)g32(p + 4) << 32; }

#define FAIL(...) do { if (err) px_errf(err, errsz, __VA_ARGS__); return -1; } while (0)

int px_prompts_load(px_prompt_patch *p, const char *path) {
    memset(p, 0, sizeof *p);
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
    p->blob = malloc((size_t)n);
    if (!p->blob || fread(p->blob, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(p->blob); p->blob = NULL; return -1; }
    fclose(f);
    const uint8_t *b = p->blob, *end = b + n, *q = b + 8;
    if (n < 32 || memcmp(b, "PXCPK1\0\0", 8)) goto bad;
    uint16_t nl = g16(q); q += 2;
    if (nl >= sizeof p->archive || q + nl > end) goto bad;
    memcpy(p->archive, q, nl); p->archive[nl] = 0; q += nl;
    p->orig_size = g64(q); q += 8;
    p->nregions = (int)g32(q); q += 4;
    if (p->nregions > 4) goto bad;
    for (int i = 0; i < p->nregions; ++i) {
        px_cpk_region *r = &p->regions[i];
        if (q + 24 > end) goto bad;
        r->pos = g64(q); r->len = g32(q + 8); r->crc0 = g32(q + 12); r->crc1 = g32(q + 16); r->nruns = g32(q + 20); q += 24;
        r->runs = q; q += (size_t)r->nruns * 20;
        if (q > end) goto bad;
    }
    if (q + 36 > end) goto bad;
    p->entry_off = g64(q); p->stored = g32(q + 8); p->extract = g32(q + 12); p->append_pos = g64(q + 16); q += 24;
    p->t_size = g32(q); p->t_crc0 = g32(q + 4); p->t_crc1 = g32(q + 8); p->t_nruns = g32(q + 12); q += 16;
    p->t_runs = q;
    if (q + (size_t)p->t_nruns * 20 > end || p->t_size != p->extract) goto bad;
    return 0;
bad:
    free(p->blob); memset(p, 0, sizeof *p);
    return -1;
}

/* CRILAYLA: the stream is read backwards, MSB first; the output is filled from its end; the first 0x100 bytes are
 * stored raw after the compressed stream. Port of scripts/prompts/cpk.py crilayla_decompress. */
int px_crilayla_decompress(const uint8_t *in, size_t in_size, uint8_t *out, size_t out_size) {
    if (in_size < 0x10 || memcmp(in, "CRILAYLA", 8)) return -1;
    uint32_t usize = g32(in + 8), hoff = g32(in + 12);
    if ((size_t)usize + 0x100 != out_size || 0x10 + (size_t)hoff + 0x100 > in_size) return -1;
    memcpy(out, in + 0x10 + hoff, 0x100);
    const uint8_t *src = in + 0x10;
    int64_t in_pos = (int64_t)hoff - 1, out_pos = (int64_t)out_size - 1;
    uint32_t bits_left = 0, bit_buf = 0;
    uint64_t written = 0;
#define GETBITS(n, v) do { uint32_t _n = (n); v = 0; \
        while (_n) { if (!bits_left) { if (in_pos < 0) return -1; bit_buf = src[in_pos--]; bits_left = 8; } \
            uint32_t _t = bits_left < _n ? bits_left : _n; \
            v = (v << _t) | ((bit_buf >> (bits_left - _t)) & ((1u << _t) - 1)); bits_left -= _t; _n -= _t; } } while (0)
    static const uint32_t levels[4] = {2, 3, 5, 8};
    while (written < usize) {
        uint32_t flag; GETBITS(1, flag);
        if (flag) {
            uint32_t off; GETBITS(13, off); off += 3;
            uint32_t length = 3;
            int level = 0;
            for (;;) {
                uint32_t nb = level < 4 ? levels[level] : 8, v;
                GETBITS(nb, v);
                length += v;
                if (v != (1u << nb) - 1) break;
                if (level < 4) ++level;
            }
            for (uint32_t k = 0; k < length; ++k) {
                if (out_pos < 0 || out_pos + off >= out_size) return -1;
                out[out_pos] = out[out_pos + off];
                --out_pos;
            }
            written += length;
        } else {
            uint32_t v; GETBITS(8, v);
            if (out_pos < 0) return -1;
            out[out_pos--] = (uint8_t)v;
            ++written;
        }
    }
#undef GETBITS
    return 0;
}

static void apply_runs(uint8_t *buf, size_t size, const uint8_t *runs, uint32_t n) {
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t off = g32(runs + i * 20);
        size_t len = off + 16 <= size ? 16 : size - off;
        if (off < size) memcpy(buf + off, runs + i * 20 + 4, len);
    }
}

int px_prompts_prepare(px_prompt_patch *p, px_game *g, char *err, size_t errsz) {
    for (int i = 0; i < p->nregions; ++i) { free(p->regions[i].bytes); p->regions[i].bytes = NULL; }
    free(p->patched); p->patched = NULL;
    p->game = g;
    p->src = px_game_find(g, p->archive);
    if (!p->src) FAIL("%s가 없어요", p->archive);
    if (p->src->size != p->orig_size) FAIL("%s 크기가 패치를 만든 판과 달라요", p->archive);
    for (int i = 0; i < p->nregions; ++i) {
        px_cpk_region *r = &p->regions[i];
        r->bytes = malloc(r->len ? r->len : 1);
        if (!r->bytes || px_game_read(g, p->src, r->pos, r->bytes, r->len)) FAIL("%s 목차를 읽지 못했어요", p->archive);
        if ((uint32_t)crc32(0, r->bytes, r->len) != r->crc0) FAIL("%s 목차가 패치를 만든 판과 달라요", p->archive);
        apply_runs(r->bytes, r->len, r->runs, r->nruns);
        if ((uint32_t)crc32(0, r->bytes, r->len) != r->crc1) FAIL("목차 패치 검증 실패");
    }
    uint8_t *stored = malloc(p->stored);
    p->patched = malloc(p->extract);
    if (!stored || !p->patched) { free(stored); FAIL("메모리가 부족해요"); }
    if (px_game_read(g, p->src, p->entry_off, stored, p->stored)) { free(stored); FAIL("버튼 그림 파일을 읽지 못했어요"); }
    int rc = p->stored < p->extract ? px_crilayla_decompress(stored, p->stored, p->patched, p->extract)
                                    : (memcpy(p->patched, stored, p->extract), 0);
    free(stored);
    if (rc) FAIL("버튼 그림 파일 압축을 풀지 못했어요");
    if ((uint32_t)crc32(0, p->patched, p->extract) != p->t_crc0) FAIL("버튼 그림 파일이 패치를 만든 판과 달라요");
    apply_runs(p->patched, p->extract, p->t_runs, p->t_nruns);
    if ((uint32_t)crc32(0, p->patched, p->extract) != p->t_crc1) FAIL("버튼 그림 패치 검증 실패");
    return 0;
}

uint64_t px_prompts_size(const px_prompt_patch *p) { return p->append_pos + p->extract; }

int px_prompts_read(void *ctx, uint64_t off, void *buf, size_t len) {
    px_prompt_patch *p = ctx;
    uint8_t *out = buf;
    uint64_t end = off + len;
    /* original bytes */
    if (off < p->orig_size) {
        uint64_t e = end < p->orig_size ? end : p->orig_size;
        if (px_game_read(p->game, p->src, off, out, (size_t)(e - off))) return -1;
        for (int i = 0; i < p->nregions; ++i) {
            const px_cpk_region *r = &p->regions[i];
            uint64_t a = off > r->pos ? off : r->pos, b = e < r->pos + r->len ? e : r->pos + r->len;
            if (a < b) memcpy(out + (a - off), r->bytes + (a - r->pos), (size_t)(b - a));
        }
    }
    /* alignment padding */
    if (end > p->orig_size && off < p->append_pos) {
        uint64_t a = off > p->orig_size ? off : p->orig_size, b = end < p->append_pos ? end : p->append_pos;
        if (a < b) memset(out + (a - off), 0, (size_t)(b - a));
    }
    /* the patched entry, appended */
    if (end > p->append_pos) {
        uint64_t a = off > p->append_pos ? off : p->append_pos;
        memcpy(out + (a - off), p->patched + (a - p->append_pos), (size_t)(end - a));
    }
    return 0;
}

/* px_prompts_read in stages: the archive's own bytes from the PKG, then the patched ones copied over them. */
int px_prompts_plan(void *ctx, uint64_t off, uint8_t *out, size_t len, px_slot *s) {
    px_prompt_patch *p = ctx;
    const uint64_t end = off + len;
    if (off < p->orig_size) {
        const uint64_t e = end < p->orig_size ? end : p->orig_size;
        const int rc = px_game_plan(p->game, p->src, off, out, (size_t)(e - off), s);
        if (rc < 0 || (rc > 0 && px_game_read(p->game, p->src, off, out, (size_t)(e - off)))) return -1;
        for (int i = 0; i < p->nregions; ++i) {
            const px_cpk_region *r = &p->regions[i];
            const uint64_t a = off > r->pos ? off : r->pos, b = e < r->pos + r->len ? e : r->pos + r->len;
            if (a < b && px_slot_copy(s, out + (a - off), r->bytes + (a - r->pos), (size_t)(b - a))) return -1;
        }
    }
    if (end > p->orig_size && off < p->append_pos) {
        const uint64_t a = off > p->orig_size ? off : p->orig_size, b = end < p->append_pos ? end : p->append_pos;
        if (a < b) memset(out + (a - off), 0, (size_t)(b - a));
    }
    if (end > p->append_pos) {
        const uint64_t a = off > p->append_pos ? off : p->append_pos;
        if (px_slot_copy(s, out + (a - off), p->patched + (a - p->append_pos), (size_t)(end - a))) return -1;
    }
    return 0;
}

void px_prompts_free(px_prompt_patch *p) {
    for (int i = 0; i < p->nregions; ++i) free(p->regions[i].bytes);
    free(p->patched); free(p->blob);
    memset(p, 0, sizeof *p);
}
