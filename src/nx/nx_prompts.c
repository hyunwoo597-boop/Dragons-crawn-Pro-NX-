/* PS4NX: switching the game's button icons between PlayStation and Switch at start (see nx_prompts.h). The patches are
 * the installer's own (the .pxcpk files in installer/romfs/prompts, made by scripts/prompts/make_pxcpk.py); they hold no game data. */
#define _FILE_OFFSET_BITS 64
#include "nx_prompts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define NXP_EMBED(symbol, path) \
    __asm__(".section .rodata\n.balign 16\n.hidden " #symbol "\n.global " #symbol "\n" #symbol ":\n.incbin \"" path "\"\n" \
            ".hidden " #symbol "_end\n.global " #symbol "_end\n" #symbol "_end:\n.previous\n")
NXP_EMBED(nxp_buttons, DCP_PROMPTS_BUTTONS_PATH);
NXP_EMBED(nxp_manual, DCP_PROMPTS_MANUAL_PATH);
extern const unsigned char nxp_buttons[], nxp_buttons_end[];
extern const unsigned char nxp_manual[], nxp_manual_end[];

typedef struct {
    uint64_t pos;
    uint32_t len, crc0, crc1, nruns;
    const uint8_t *runs; /* nruns x (u32 offset, 16 bytes) */
} Region;

typedef struct {
    char archive[64];
    uint64_t orig_size, append_pos, entry_off;
    uint32_t stored, extract;
    Region regions[4];
    int nregions;
    uint32_t t_crc0, t_crc1, t_nruns;
    const uint8_t *t_runs;
} Patch;

static uint16_t g16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t g32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t g64(const uint8_t *p) { return (uint64_t)g32(p) | (uint64_t)g32(p + 4) << 32; }
static uint32_t gb32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint64_t gb64(const uint8_t *p) { return (uint64_t)gb32(p) << 32 | gb32(p + 4); }
static void pb32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void pb64(uint8_t *p, uint64_t v) { pb32(p, (uint32_t)(v >> 32)); pb32(p + 4, (uint32_t)v); }

static uint32_t crc32_of(const uint8_t *data, size_t size) {
    static uint32_t table[256];
    static int ready;
    if (!ready) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        ready = 1;
    }
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < size; ++i) c = table[(c ^ data[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

static int parse(int index, Patch *p) {
    const uint8_t *b = index ? nxp_manual : nxp_buttons, *end = index ? nxp_manual_end : nxp_buttons_end;
    memset(p, 0, sizeof *p);
    if (end - b < 32 || memcmp(b, "PXCPK1\0\0", 8)) return -1;
    const uint8_t *q = b + 8;
    const uint16_t nl = g16(q);
    q += 2;
    if (nl >= sizeof p->archive || q + nl > end) return -1;
    memcpy(p->archive, q, nl);
    q += nl;
    if (q + 12 > end) return -1;
    p->orig_size = g64(q);
    p->nregions = (int)g32(q + 8);
    q += 12;
    if (p->nregions > 4) return -1;
    for (int i = 0; i < p->nregions; ++i) {
        Region *r = &p->regions[i];
        if (q + 24 > end) return -1;
        r->pos = g64(q); r->len = g32(q + 8); r->crc0 = g32(q + 12); r->crc1 = g32(q + 16); r->nruns = g32(q + 20);
        q += 24;
        r->runs = q;
        q += (size_t)r->nruns * 20;
        if (q > end) return -1;
    }
    if (q + 40 > end) return -1;
    p->entry_off = g64(q); p->stored = g32(q + 8); p->extract = g32(q + 12); p->append_pos = g64(q + 16);
    const uint32_t t_size = g32(q + 24);
    p->t_crc0 = g32(q + 28); p->t_crc1 = g32(q + 32); p->t_nruns = g32(q + 36);
    q += 40;
    p->t_runs = q;
    if (q + (size_t)p->t_nruns * 20 > end || t_size != p->extract || p->stored > p->extract) return -1;
    return 0;
}

static void apply_runs(uint8_t *buf, size_t size, const uint8_t *runs, uint32_t n) {
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t off = g32(runs + i * 20);
        if (off < size) memcpy(buf + off, runs + i * 20 + 4, off + 16 <= size ? 16 : size - off);
    }
}

/* CRILAYLA, as installer/source/prompts.c: read backwards, MSB first; the first 0x100 bytes stored raw at the end. */
static int crilayla(const uint8_t *in, size_t in_size, uint8_t *out, size_t out_size) {
    if (in_size < 0x10 || memcmp(in, "CRILAYLA", 8)) return -1;
    const uint32_t usize = g32(in + 8), hoff = g32(in + 12);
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
        uint32_t flag;
        GETBITS(1, flag);
        if (flag) {
            uint32_t off, length = 3;
            GETBITS(13, off);
            off += 3;
            for (int level = 0;;) {
                const uint32_t nb = level < 4 ? levels[level] : 8;
                uint32_t v;
                GETBITS(nb, v);
                length += v;
                if (v != (1u << nb) - 1) break;
                if (level < 4) ++level;
            }
            for (uint32_t k = 0; k < length; ++k) {
                if (out_pos < 0 || (uint64_t)out_pos + off >= out_size) return -1;
                out[out_pos] = out[out_pos + off];
                --out_pos;
            }
            written += length;
        } else {
            uint32_t v;
            GETBITS(8, v);
            if (out_pos < 0) return -1;
            out[out_pos--] = (uint8_t)v;
            ++written;
        }
    }
#undef GETBITS
    return 0;
}

static FILE *open_archive(const char *app0, const Patch *p, uint64_t *size) {
    char path[600];
    const size_t n = strlen(app0);
    snprintf(path, sizeof path, "%s%s%s", app0, n && app0[n - 1] == '/' ? "" : "/", p->archive);
    struct stat st;
    if (stat(path, &st)) return NULL;
    *size = (uint64_t)st.st_size;
    return fopen(path, "rb");
}

static int read_at(FILE *f, uint64_t pos, void *buf, size_t len) {
    return fseeko(f, (off_t)pos, SEEK_SET) || fread(buf, 1, len, f) != len ? -1 : 0;
}

/* Which icons the archive holds; `regions` (may be NULL) gets its table-of-contents regions as read. */
static int state_of(FILE *f, uint64_t size, const Patch *p, uint8_t **regions) {
    int ps = size == p->orig_size, sw = size == p->append_pos + p->extract;
    for (int i = 0; i < p->nregions && (ps || sw); ++i) {
        const Region *r = &p->regions[i];
        uint8_t *bytes = malloc(r->len ? r->len : 1);
        if (!bytes || read_at(f, r->pos, bytes, r->len)) { free(bytes); ps = sw = 0; break; }
        const uint32_t crc = crc32_of(bytes, r->len);
        ps = ps && crc == r->crc0;
        sw = sw && crc == r->crc1;
        if (regions) regions[i] = bytes; else free(bytes);
    }
    return ps ? NX_PROMPTS_PLAYSTATION : sw ? NX_PROMPTS_SWITCH : NX_PROMPTS_UNKNOWN;
}

int nx_prompts_state(const char *app0, int index) {
    Patch p;
    uint64_t size = 0;
    if (!app0 || index < 0 || index >= NX_PROMPT_PATCHES || parse(index, &p)) return NX_PROMPTS_UNKNOWN;
    FILE *f = open_archive(app0, &p, &size);
    if (!f) return NX_PROMPTS_UNKNOWN;
    const int state = state_of(f, size, &p, NULL);
    fclose(f);
    return state;
}

/* The patched region with the entry's row pointed back at the original: its size field and offset (relative to some
 * base the row shares with the appended copy) restored; right when the region's CRC is the original's. */
static int restore_region(uint8_t *bytes, const Region *r, const Patch *p) {
    if (!r->nruns) return crc32_of(bytes, r->len) == r->crc0 ? 0 : -1;
    for (uint32_t i = 0; i + 16 <= r->len; ++i) {
        if (gb32(bytes + i) != p->extract || gb32(bytes + i + 4) != p->extract) continue;
        const uint64_t offset = gb64(bytes + i + 8);
        if (offset > p->append_pos || p->append_pos - offset > p->entry_off) continue;
        uint8_t saved[16];
        memcpy(saved, bytes + i, 16);
        pb32(bytes + i, p->stored);
        pb64(bytes + i + 8, p->entry_off - (p->append_pos - offset));
        if (crc32_of(bytes, r->len) == r->crc0) return 0;
        memcpy(bytes + i, saved, 16);
    }
    return -1;
}

/* Whether the Switch copy appended to the archive holds these icons, not an older drawing of them (an archive the
 * installer patched before the icons were redrawn): a sample of the patch's runs is compared in place. */
static int appended_is_current(FILE *f, const Patch *p) {
    if (!p->t_nruns) return 1;
    const uint32_t samples = p->t_nruns < 64 ? p->t_nruns : 64;
    for (uint32_t k = 0; k < samples; ++k) {
        const uint8_t *run = p->t_runs + (size_t)(k * (uint64_t)p->t_nruns / samples) * 20;
        const uint32_t off = g32(run);
        if (off >= p->extract) continue;
        const size_t n = off + 16 <= p->extract ? 16 : p->extract - off;
        uint8_t now[16];
        if (read_at(f, p->append_pos + off, now, n) || memcmp(now, run + 4, n)) return 0;
    }
    return 1;
}

int nx_prompts_plan(const char *app0, int index, int want, NxPromptOverlay *out, char *message, size_t message_size) {
    Patch p;
    uint64_t size = 0;
    uint8_t *regions[4] = {0};
    int planned = 0;
    if (message_size) *message = '\0';
    memset(out, 0, sizeof *out);
    if (!app0 || index < 0 || index >= NX_PROMPT_PATCHES || parse(index, &p)) {
        snprintf(message, message_size, "patch %d unreadable", index);
        return 0;
    }
    FILE *f = open_archive(app0, &p, &size);
    if (!f) {
        snprintf(message, message_size, "%s not found", p.archive);
        return 0;
    }
    const int state = state_of(f, size, &p, regions);
    snprintf(out->archive, sizeof out->archive, "%s", p.archive);
    if (state == NX_PROMPTS_UNKNOWN) {
        snprintf(message, message_size, "%s is not the build the icons were made for", p.archive);
    } else if (state == want && (want == NX_PROMPTS_PLAYSTATION || appended_is_current(f, &p))) {
        snprintf(message, message_size, "%s already shows %s icons", p.archive, want ? "Switch" : "PlayStation");
    } else if (want == NX_PROMPTS_PLAYSTATION) {
        /* Switch archive: the rows point back at the original entry; the appended copy is cut off. */
        out->length = p.orig_size;
        planned = 1;
        for (int i = 0; i < p.nregions && planned; ++i) {
            if (!p.regions[i].nruns) continue;
            if (restore_region(regions[i], &p.regions[i], &p)) {
                snprintf(message, message_size, "%s: the original table could not be rebuilt", p.archive);
                planned = 0;
                break;
            }
            out->patches[out->count++] = (RuntimeFilePatch){p.regions[i].pos, p.regions[i].len, regions[i]};
            regions[i] = NULL;
        }
        if (planned) snprintf(message, message_size, "%s: PlayStation icons (the original entry)", p.archive);
    } else {
        /* PlayStation archive, or a Switch one with an older drawing of the icons: the installer's result, built here
         * from the original entry (still in the archive); the table runs are absolute, so applying them again to an
         * already patched table changes nothing. */
        uint8_t *stored = malloc(p.stored), *patched = malloc(p.extract);
        if (!stored || !patched) {
            snprintf(message, message_size, "%s: not enough memory", p.archive);
        } else if (read_at(f, p.entry_off, stored, p.stored)) {
            snprintf(message, message_size, "%s: the icon entry could not be read", p.archive);
        } else if (p.stored < p.extract ? crilayla(stored, p.stored, patched, p.extract)
                                        : (memcpy(patched, stored, p.extract), 0)) {
            snprintf(message, message_size, "%s: the icon entry could not be unpacked", p.archive);
        } else if (crc32_of(patched, p.extract) != p.t_crc0) {
            snprintf(message, message_size, "%s: the icon entry is not the one the patch was made for", p.archive);
        } else {
            apply_runs(patched, p.extract, p.t_runs, p.t_nruns);
            if (crc32_of(patched, p.extract) != p.t_crc1) {
                snprintf(message, message_size, "%s: the patched icons failed their check", p.archive);
            } else {
                planned = 1;
                out->length = p.append_pos + p.extract;
                for (int i = 0; i < p.nregions && planned; ++i) {
                    if (!p.regions[i].nruns) continue;
                    apply_runs(regions[i], p.regions[i].len, p.regions[i].runs, p.regions[i].nruns);
                    if (crc32_of(regions[i], p.regions[i].len) != p.regions[i].crc1) {
                        snprintf(message, message_size, "%s: the table patch failed its check", p.archive);
                        planned = 0;
                        break;
                    }
                    out->patches[out->count++] = (RuntimeFilePatch){p.regions[i].pos, p.regions[i].len, regions[i]};
                    regions[i] = NULL;
                }
                if (planned) {
                    out->patches[out->count++] = (RuntimeFilePatch){p.append_pos, p.extract, patched};
                    patched = NULL;
                    snprintf(message, message_size, "%s: Switch icons (%u bytes in memory)", p.archive, p.extract);
                }
            }
        }
        free(stored);
        free(patched);
    }
    if (!planned) {
        for (size_t i = 0; i < out->count; ++i) free((void *)out->patches[i].data);
        out->count = 0;
    }
    for (int i = 0; i < 4; ++i) free(regions[i]);
    fclose(f);
    return planned;
}
