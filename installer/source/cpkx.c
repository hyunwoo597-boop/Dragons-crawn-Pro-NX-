/* CRI CPK reader (see cpkx.h). Port of scripts/prompts/cpk.py. */
#define _FILE_OFFSET_BITS 64
#include "cpkx.h"
#include "lang.h"
#include "prompts.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint64_t be64(const uint8_t *p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }
static uint64_t le64(const uint8_t *p) { uint64_t v = 0; for (int i = 7; i >= 0; --i) v = v << 8 | p[i]; return v; }

enum { ST_MASK = 0xF0, ST_ZERO = 0x10, ST_CONST = 0x30, ST_ROW = 0x50, T_STRING = 0x0A, T_DATA = 0x0B };
static const int k_tsize[16] = {1, 1, 2, 2, 4, 4, 8, 8, 4, 0, 4, 8};

typedef struct {
    uint8_t *p; uint32_t len;
    uint32_t rows_off, strings_off, data_off, row_len, nrows;
    int ncols;
    struct { const char *name; uint8_t flags; uint32_t const_pos; uint32_t row_pos; } col[64];
} utf;

static const char *utf_str(const utf *u, uint32_t off) {
    return u->strings_off + off < u->len ? (const char *)u->p + u->strings_off + off : "";
}

static int utf_parse(utf *u, uint8_t *p, uint32_t len) {
    memset(u, 0, sizeof *u);
    if (len < 32) return -1;
    if (memcmp(p, "@UTF", 4)) {   /* encrypted packet */
        uint8_t m = 0x5F;
        for (uint32_t i = 0; i < len; ++i) { p[i] ^= m; m = (uint8_t)(m * 0x15); }
        if (memcmp(p, "@UTF", 4)) return -1;
    }
    u->p = p; u->len = len;
    u->rows_off = 8 + be32(p + 8); u->strings_off = 8 + be32(p + 12); u->data_off = 8 + be32(p + 16);
    u->ncols = be16(p + 24); u->row_len = be16(p + 26); u->nrows = be32(p + 28);
    if (u->ncols > 64 || u->strings_off > len) return -1;
    uint32_t pos = 32, row_pos = 0;
    for (int i = 0; i < u->ncols; ++i) {
        if (pos + 5 > len) return -1;
        uint8_t flags = p[pos]; int typ = flags & 0x0F;
        u->col[i].flags = flags; u->col[i].name = utf_str(u, be32(p + pos + 1)); pos += 5;
        int sz = k_tsize[typ];
        if ((flags & ST_MASK) == ST_CONST) { u->col[i].const_pos = pos; pos += sz; }
        else if ((flags & ST_MASK) == ST_ROW) { u->col[i].row_pos = row_pos; row_pos += sz; }
    }
    return 0;
}

static int utf_col(const utf *u, const char *name) {
    for (int i = 0; i < u->ncols; ++i) if (!strcmp(u->col[i].name, name)) return i;
    return -1;
}

static const uint8_t *utf_field(const utf *u, int row, int c) {
    if (c < 0) return NULL;
    uint8_t st = u->col[c].flags & ST_MASK;
    if (st == ST_CONST) return u->p + u->col[c].const_pos;
    if (st == ST_ROW) {
        uint64_t at = (uint64_t)u->rows_off + (uint64_t)row * u->row_len + u->col[c].row_pos;
        return at + 8 <= u->len ? u->p + at : NULL;
    }
    return NULL;
}

static uint64_t utf_num(const utf *u, int row, const char *name) {
    int c = utf_col(u, name);
    const uint8_t *f = utf_field(u, row, c);
    if (!f) return 0;
    switch (u->col[c].flags & 0x0F) {
    case 0: case 1: return f[0];
    case 2: case 3: return be16(f);
    case 4: case 5: return be32(f);
    case 6: case 7: return be64(f);
    default: return 0;
    }
}

static const char *utf_string(const utf *u, int row, const char *name) {
    int c = utf_col(u, name);
    const uint8_t *f = utf_field(u, row, c);
    if (!f || (u->col[c].flags & 0x0F) != T_STRING) return "";
    return utf_str(u, be32(f));
}

static int read_archive(px_cpk *c, uint64_t off, void *buf, size_t len) {
    return c->read ? c->read(c->read_ctx, off, buf, len) : px_game_read(c->g, c->f, off, buf, len);
}

static uint8_t *read_packet(px_cpk *c, uint64_t off, const char *magic, uint32_t *len) {
    uint8_t head[16];
    if (read_archive(c, off, head, 16) || memcmp(head, magic, 4)) return NULL;
    uint64_t n = le64(head + 8);
    if (n < 32 || n > (256u << 20)) return NULL;
    uint8_t *p = malloc((size_t)n);
    if (!p || read_archive(c, off + 16, p, (size_t)n)) { free(p); return NULL; }
    *len = (uint32_t)n;
    return p;
}

int px_cpk_open(px_cpk *c, px_game *g, const px_gfile *f, char *err, size_t errsz) {
    return px_cpk_open_reader(c, g, f, NULL, NULL, err, errsz);
}

int px_cpk_open_reader(px_cpk *c, px_game *g, const px_gfile *f, px_read_fn read, void *ctx, char *err, size_t errsz) {
    memset(c, 0, sizeof *c);
    c->g = g; c->f = f; c->read = read; c->read_ctx = ctx;
    uint32_t hl = 0, tl = 0;
    uint8_t *hp = read_packet(c, 0, "CPK ", &hl);
    utf h, t;
    if (!hp || utf_parse(&h, hp, hl)) { free(hp); px_errf(err, errsz, "%s: CPK 헤더를 읽지 못했어요", f->rel); return -1; }
    uint64_t toc_off = utf_num(&h, 0, "TocOffset"), content_off = utf_num(&h, 0, "ContentOffset");
    free(hp);
    if (!toc_off) { px_errf(err, errsz, "%s: 파일 목록(TOC)이 없는 CPK예요", f->rel); return -1; }
    uint8_t *tp = read_packet(c, toc_off, "TOC ", &tl);
    if (!tp || utf_parse(&t, tp, tl)) { free(tp); px_errf(err, errsz, "%s: 파일 목록(TOC)을 읽지 못했어요", f->rel); return -1; }
    /* FileOffset counts from the lower of ContentOffset and TocOffset (TocOffset taken as at most 0x800). */
    uint64_t toc_base = toc_off < 0x800 ? toc_off : 0x800;
    uint64_t base = !content_off ? toc_base : (content_off < toc_base ? content_off : toc_base);
    c->entries = calloc(t.nrows ? t.nrows : 1, sizeof *c->entries);
    if (!c->entries) { free(tp); px_errf(err, errsz, "메모리가 부족해요"); return -1; }
    for (uint32_t r = 0; r < t.nrows; ++r) {
        px_cpk_entry *e = &c->entries[c->count++];
        const char *d = utf_string(&t, (int)r, "DirName"), *n = utf_string(&t, (int)r, "FileName");
        snprintf(e->path, sizeof e->path, "%s%s%s", d, *d ? "/" : "", n);
        e->size = utf_num(&t, (int)r, "FileSize");
        e->extract_size = utf_col(&t, "ExtractSize") >= 0 ? utf_num(&t, (int)r, "ExtractSize") : e->size;
        e->offset = base + utf_num(&t, (int)r, "FileOffset");
    }
    free(tp);
    return 0;
}

void px_cpk_close(px_cpk *c) { free(c->entries); memset(c, 0, sizeof *c); }

uint8_t *px_cpk_read(px_cpk *c, const px_cpk_entry *e, size_t *size) {
    if (e->size > (512u << 20) || e->extract_size > (512u << 20)) return NULL;
    uint8_t *raw = malloc(e->size ? (size_t)e->size : 1);
    if (!raw || read_archive(c, e->offset, raw, (size_t)e->size)) { free(raw); return NULL; }
    if (e->size >= 16 && !memcmp(raw, "CRILAYLA", 8)) {
        uint32_t usize = (uint32_t)raw[8] | (uint32_t)raw[9] << 8 | (uint32_t)raw[10] << 16 | (uint32_t)raw[11] << 24;
        size_t out_size = (size_t)usize + 0x100;
        uint8_t *out = malloc(out_size);
        if (!out || px_crilayla_decompress(raw, (size_t)e->size, out, out_size)) { free(out); free(raw); return NULL; }
        free(raw);
        *size = out_size;
        return out;
    }
    *size = (size_t)e->size;
    return raw;
}
