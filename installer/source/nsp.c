#define _FILE_OFFSET_BITS 64
#include "nsp.h"
#include "lang.h"
#include "px_crypto.h"
#include "px_io.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stddef.h>
#ifdef __SWITCH__
#include <switch.h>
#endif

#define IVFC_BS 0x4000ull
#define PFS0_BS 0x8000ull
#define CHUNK (4u << 20)

static uint64_t al(uint64_t v, uint64_t a) { return (v + a - 1) & ~(a - 1); }
static void p32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (8 * i)); }
static void p64(uint8_t *p, uint64_t v) { for (int i = 0; i < 8; ++i) p[i] = (uint8_t)(v >> (8 * i)); }
static uint32_t g32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

#define FAIL(...) do { if (err) px_errf(err, errsz, __VA_ARGS__); goto fail; } while (0)

/* ---------------- keys ---------------- */
static int hexval(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
static int find_key(const char *text, const char *name, uint8_t *out, size_t n) {
    size_t nl = strlen(name);
    for (const char *p = text; (p = strstr(p, name)); p += nl) {
        if (p != text && p[-1] != '\n' && p[-1] != '\r' && p[-1] != ' ') continue;
        const char *q = p + nl;
        while (*q == ' ' || *q == '\t') ++q;
        if (*q != '=') continue;
        ++q;
        while (*q == ' ' || *q == '\t') ++q;
        size_t i = 0;
        for (; i < n; ++i) {
            int a = hexval(q[2 * i]), b = a < 0 ? -1 : hexval(q[2 * i + 1]);
            if (a < 0 || b < 0) break;
            out[i] = (uint8_t)(a << 4 | b);
        }
        if (i == n) return 0;
    }
    return -1;
}
int px_keys_parse(const char *text, px_nca_keys *out) {
    if (find_key(text, "header_key", out->header_key, 32)) return -1;
    if (find_key(text, "key_area_key_application_00", out->key_area_key, 16)) return -1;
    return 0;
}

/* ---------------- npdm ---------------- */
int px_npdm_set_title(uint8_t *n, size_t size, uint64_t tid) {
    if (size < 0x80 || memcmp(n, "META", 4)) return -1;
    uint32_t aci = g32(n + 0x70), aci_size = g32(n + 0x74), acid = g32(n + 0x78), acid_size = g32(n + 0x7C);
    if (aci + 0x18 > size || memcmp(n + aci, "ACI0", 4) || acid + 0x220 > size || memcmp(n + acid + 0x200, "ACID", 4)) return -1;
    (void)aci_size; (void)acid_size;
    p64(n + aci + 0x10, tid);
    uint64_t lo = tid, hi = tid;
    /* keep a wider range if the template already has one */
    uint64_t cur_lo = (uint64_t)g32(n + acid + 0x210) | (uint64_t)g32(n + acid + 0x214) << 32;
    uint64_t cur_hi = (uint64_t)g32(n + acid + 0x218) | (uint64_t)g32(n + acid + 0x21C) << 32;
    if (cur_lo <= tid && tid <= cur_hi) { lo = cur_lo; hi = cur_hi; }
    p64(n + acid + 0x210, lo); p64(n + acid + 0x218, hi);
    return 0;
}

/* ---------------- output: an NSP file, or (Switch) the three NCAs straight into content storage ---------------- */
typedef struct {
    FILE *f;
#ifdef __SWITCH__
    int install;                   /* NcmStorageId, 0 = file */
    NcmContentStorage cs;
    int cs_open;
    uint64_t base[3], size[3];     /* each NCA's range in NSP offsets */
    NcmContentId id[3];
    NcmPlaceHolderId ph[3];
    int state[3];                  /* 0 none, 1 placeholder, 2 registered */
#endif
} px_out;
#ifdef __SWITCH__
#define IO_PIECE (1u << 20)
static int nca_of(px_out *o, uint64_t off, size_t len) {
    for (int i = 0; i < 3; ++i)
        if (off >= o->base[i] && off + len <= o->base[i] + o->size[i]) return i;
    return -1;
}
/* Creates NCA i's placeholder under content id `id` (removing an old content or placeholder of that id). */
static int inst_begin(px_out *o, int i, const uint8_t id[16]) {
    memcpy(o->id[i].c, id, 16);
    bool has = false;
    if (R_SUCCEEDED(ncmContentStorageHas(&o->cs, &has, &o->id[i])) && has) ncmContentStorageDelete(&o->cs, &o->id[i]);
    if (R_FAILED(ncmContentStorageGeneratePlaceHolderId(&o->cs, &o->ph[i]))) return -1;
    if (R_FAILED(ncmContentStorageCreatePlaceHolder(&o->cs, &o->id[i], &o->ph[i], (s64)o->size[i]))) return -1;
    o->state[i] = 1;
    return 0;
}
static int inst_register(px_out *o, int i) {
    if (o->state[i] != 1) return -1;
    if (R_FAILED(ncmContentStorageRegister(&o->cs, &o->id[i], &o->ph[i]))) return -1;
    o->state[i] = 2;
    return 0;
}
/* Gives registered NCA i its final content id (the program NCA's id is its hash, known only after it is written). */
static int inst_rename(px_out *o, int i, const uint8_t id[16]) {
    if (o->state[i] != 2) return -1;
    if (!memcmp(o->id[i].c, id, 16)) return 0;
    NcmContentId nid; memcpy(nid.c, id, 16);
    bool has = false;
    if (R_SUCCEEDED(ncmContentStorageHas(&o->cs, &has, &nid)) && has) ncmContentStorageDelete(&o->cs, &nid);
    if (R_FAILED(ncmContentStorageGeneratePlaceHolderId(&o->cs, &o->ph[i]))) return -1;
    if (R_FAILED(ncmContentStorageRevertToPlaceHolder(&o->cs, &o->ph[i], &o->id[i], &nid))) return -1;
    o->id[i] = nid; o->state[i] = 1;
    return inst_register(o, i);
}
static int inst_open(px_out *o, int storage, const uint64_t base[3], const uint64_t size[3], char *err, size_t errsz) {
    o->install = storage;
    memcpy(o->base, base, sizeof o->base); memcpy(o->size, size, sizeof o->size);
    if (R_FAILED(ncmInitialize())) { px_errf(err, errsz, "설치 서비스(ncm)를 열 수 없어요"); return -1; }
    if (R_FAILED(ncmOpenContentStorage(&o->cs, (NcmStorageId)storage))) {
        ncmExit(); px_errf(err, errsz, "%s 저장소를 열 수 없어요", px_tr(storage == NcmStorageId_SdCard ? "SD카드" : "본체"));
        return -1;
    }
    o->cs_open = 1;
    s64 free_sz = 0;
    uint64_t need = size[0] + size[1] + size[2] + (64ull << 20);
    if (R_SUCCEEDED(ncmContentStorageGetFreeSpaceSize(&o->cs, &free_sz)) && (uint64_t)free_sz < need) {
        px_errf(err, errsz, "저장 공간이 부족해요 (필요 %llu MB, 남은 %llu MB)",
                 (unsigned long long)(need >> 20), (unsigned long long)((uint64_t)free_sz >> 20));
        return -1;
    }
    return 0;
}
/* Rolls back on failure: drops placeholders and anything registered in this run. */
static void inst_close(px_out *o, int ok) {
    if (!o->cs_open) return;
    if (!ok)
        for (int i = 0; i < 3; ++i) {
            if (o->state[i] == 1) ncmContentStorageDeletePlaceHolder(&o->cs, &o->ph[i]);
            else if (o->state[i] == 2) ncmContentStorageDelete(&o->cs, &o->id[i]);
        }
    ncmContentStorageClose(&o->cs);
    ncmExit();
    o->cs_open = 0;
}

typedef struct { NcmContentMetaKey key; u8 storage_id; u8 pad[7]; } px_cs_meta_key;
/* IApplicationManagerInterface::PushApplicationRecord (cmd 16) — not wrapped by libnx. */
static Result push_application_record(u64 tid, const px_cs_meta_key *k) {
    Result rc = nsInitialize();
    if (R_FAILED(rc)) return rc;
    Service am;
    rc = nsGetApplicationManagerInterface(&am);
    if (R_FAILED(rc)) { nsExit(); return rc; }
    const struct { u8 last_event; u8 pad[7]; u64 app_id; } in = {3 /* Installed */, {0}, tid};
    rc = serviceDispatchIn(&am, 16, in,
        .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_In },
        .buffers = { { k, sizeof *k } });
    serviceClose(&am);
    nsExit();
    return rc;
}
/* Registers the three installed NCAs as application `tid` v0 and adds it to the home menu. */
static int inst_finish(px_out *o, uint64_t tid, const uint64_t sizes[3], char *err, size_t errsz) {
    NcmContentMetaDatabase db;
    if (R_FAILED(ncmOpenContentMetaDatabase(&db, (NcmStorageId)o->install))) { px_errf(err, errsz, "메타 DB를 열 수 없어요"); return -1; }
    NcmContentMetaKey key; memset(&key, 0, sizeof key);
    key.id = tid; key.version = 0; key.type = NcmContentMetaType_Application; key.install_type = NcmContentInstallType_Full;
    struct {
        NcmContentMetaHeader h;
        NcmApplicationMetaExtendedHeader ext;
        NcmContentInfo info[3];
    } v;
    memset(&v, 0, sizeof v);
    v.h.extended_header_size = sizeof v.ext;
    v.h.content_count = 3;
    v.ext.patch_id = tid + 0x800;
    static const u8 types[3] = {NcmContentType_Program, NcmContentType_Control, NcmContentType_Meta};
    for (int i = 0; i < 3; ++i) {
        v.info[i].content_id = o->id[i];
        v.info[i].size_low = (u32)sizes[i];
        v.info[i].size_high = (u8)(sizes[i] >> 32);
        v.info[i].content_type = types[i];
    }
    Result rc = ncmContentMetaDatabaseSet(&db, &key, &v, sizeof v);
    if (R_SUCCEEDED(rc)) rc = ncmContentMetaDatabaseCommit(&db);
    ncmContentMetaDatabaseClose(&db);
    if (R_FAILED(rc)) { px_errf(err, errsz, "메타 등록 실패 (0x%X)", rc); return -1; }
    px_cs_meta_key k; memset(&k, 0, sizeof k);
    k.key = key; k.storage_id = (u8)o->install;
    rc = push_application_record(tid, &k);
    if (R_FAILED(rc)) { px_errf(err, errsz, "홈 메뉴 등록 실패 (0x%X)", rc); return -1; }
    return 0;
}
/* Removes a previous install of `tid` (contents + record; save data is kept). */
static void inst_remove_old(uint64_t tid) {
    if (R_SUCCEEDED(nsInitialize())) { nsDeleteApplicationEntity(tid); nsExit(); }
}
#endif
static int out_open(px_out *o, const char *path, uint64_t size) {
#ifdef __SWITCH__
    if (!strncmp(path, "sdmc:/", 6)) {
        FsFileSystem *fs = fsdevGetDeviceFileSystem("sdmc");
        if (fs) {
            char p[FS_MAX_PATH];
            snprintf(p, sizeof p, "%s", path + 5);
            fsFsDeleteFile(fs, p);
            if (R_FAILED(fsFsCreateFile(fs, p, (s64)size, FsCreateOption_BigFile))) return -1;
        }
    }
    o->f = fopen(path, "r+b");
#else
    o->f = px_fopen(path, "w+b");
    (void)size;
#endif
    if (!o->f) return -1;
    setvbuf(o->f, NULL, _IOFBF, 1 << 20);
    return 0;
}
static int out_pwrite(px_out *o, uint64_t off, const void *buf, size_t len) {
#ifdef __SWITCH__
    if (o->install) {
        int i = nca_of(o, off, len);
        if (i < 0 || o->state[i] != 1) return -1;
        for (size_t d = 0; d < len; d += IO_PIECE) {
            size_t n = len - d < IO_PIECE ? len - d : IO_PIECE;
            if (R_FAILED(ncmContentStorageWritePlaceHolder(&o->cs, &o->ph[i], off - o->base[i] + d, (const uint8_t *)buf + d, n))) return -1;
        }
        return 0;
    }
#endif
    if (fseeko(o->f, (int64_t)off, SEEK_SET)) return -1;
    return fwrite(buf, 1, len, o->f) == len ? 0 : -1;
}
static int out_pread(px_out *o, uint64_t off, void *buf, size_t len) {
#ifdef __SWITCH__
    if (o->install) {
        int i = nca_of(o, off, len);
        if (i < 0 || o->state[i] != 2) return -1;
        for (size_t d = 0; d < len; d += IO_PIECE) {
            size_t n = len - d < IO_PIECE ? len - d : IO_PIECE;
            if (R_FAILED(ncmContentStorageReadContentIdFile(&o->cs, (uint8_t *)buf + d, n, &o->id[i], (s64)(off - o->base[i] + d)))) return -1;
        }
        return 0;
    }
#endif
    fflush(o->f);
    if (fseeko(o->f, (int64_t)off, SEEK_SET)) return -1;
    return fread(buf, 1, len, o->f) == len ? 0 : -1;
}

/* ---------------- RomFS (level 6) ---------------- */
typedef struct { char *name; int parent; uint32_t off; int first_child, next_sib, first_file; char *full; } rdir;
typedef struct { char *name; int dir; uint32_t off; uint64_t data; uint64_t size; int next_sib; int vf; char *full; } rfile;
typedef struct {
    rdir *d; int nd; rfile *f; int nf;
    uint8_t header[0x50];
    uint8_t *tables; uint64_t tables_off, tables_size;
    uint64_t size, part_size;
    const px_vfile *vf;
    int cur;   /* last file index for sequential reads */
} romfs_t;

static uint32_t path_hash(uint32_t parent, const char *name) {
    uint32_t h = parent ^ 123456789u;
    for (const unsigned char *p = (const unsigned char *)name; *p; ++p) { h = (h >> 5) | (h << 27); h ^= *p; }
    return h;
}
static uint32_t hash_count(uint32_t n) {
    if (n < 3) return 3;
    if (n < 19) return n | 1;
    uint32_t c = n;
    while (c % 2 == 0 || c % 3 == 0 || c % 5 == 0 || c % 7 == 0 || c % 11 == 0 || c % 13 == 0 || c % 17 == 0) ++c;
    return c;
}
static int cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static int romfs_find_dir(romfs_t *r, const char *full) {
    /* files arrive sorted, so the previous hit is almost always the answer */
    if (r->cur >= 0 && r->cur < r->nd && !strcmp(r->d[r->cur].full, full)) return r->cur;
    for (int i = r->nd - 1; i >= 0; --i) if (!strcmp(r->d[i].full, full)) return r->cur = i;
    return -1;
}
static int romfs_add_dir(romfs_t *r, const char *full) {
    int i = romfs_find_dir(r, full);
    if (i >= 0) return i;
    const char *slash = strrchr(full, '/');
    int parent = 0;
    if (slash) { char *pp = strndup(full, (size_t)(slash - full)); parent = romfs_add_dir(r, pp); free(pp); }
    r->d = realloc(r->d, (r->nd + 1) * sizeof *r->d);
    r->cur = r->nd;
    rdir *d = &r->d[r->nd];
    memset(d, 0, sizeof *d);
    d->full = strdup(full); d->name = strdup(slash ? slash + 1 : full); d->parent = parent;
    d->first_child = d->next_sib = d->first_file = -1;
    return r->nd++;
}

static int romfs_layout(romfs_t *r, const px_vfile *vf, int n) {
    memset(r, 0, sizeof *r);
    r->vf = vf;
    r->d = calloc(1, sizeof *r->d); r->nd = 1;
    r->d[0].full = strdup(""); r->d[0].name = strdup(""); r->d[0].parent = 0;
    r->d[0].first_child = r->d[0].next_sib = r->d[0].first_file = -1;
    /* files sorted by full path */
    char **paths = malloc(n * sizeof *paths);
    for (int i = 0; i < n; ++i) paths[i] = (char *)vf[i].path;
    qsort(paths, n, sizeof *paths, cmp_str);
    r->f = calloc(n ? n : 1, sizeof *r->f); r->nf = n;
    for (int i = 0; i < n; ++i) {
        int vi = (int)(((const px_vfile *)((const char *)paths[i] - offsetof(px_vfile, path))) - vf);
        const char *full = paths[i], *slash = strrchr(full, '/');
        int dir = 0;
        if (slash) { char *pp = strndup(full, (size_t)(slash - full)); dir = romfs_add_dir(r, pp); free(pp); }
        rfile *f = &r->f[i];
        f->full = strdup(full); f->name = strdup(slash ? slash + 1 : full); f->dir = dir; f->size = vf[vi].size; f->vf = vi; f->next_sib = -1;
        if (i && !strcmp(full, r->f[i - 1].full)) { free(paths); return -1; }
    }
    free(paths);
    /* dirs sorted by full path (root "" first) */
    int *order = malloc(r->nd * sizeof *order);
    for (int i = 0; i < r->nd; ++i) order[i] = i;
    for (int i = 1; i < r->nd; ++i) for (int j = i; j > 1 && strcmp(r->d[order[j]].full, r->d[order[j - 1]].full) < 0; --j) { int t = order[j]; order[j] = order[j - 1]; order[j - 1] = t; }
    uint32_t off = 0;
    for (int k = 0; k < r->nd; ++k) { rdir *d = &r->d[order[k]]; d->off = off; off += 0x18 + (uint32_t)al(strlen(d->name), 4); }
    uint32_t dir_table_size = off;
    /* children links in sorted order (iterate reversed to prepend) */
    for (int k = r->nd - 1; k >= 1; --k) { rdir *d = &r->d[order[k]]; d->next_sib = r->d[d->parent].first_child; r->d[d->parent].first_child = order[k]; }
    off = 0;
    uint64_t data = 0;
    for (int i = 0; i < r->nf; ++i) {
        rfile *f = &r->f[i];
        data = al(data, 0x10); f->data = data; data += f->size;
        f->off = off; off += 0x20 + (uint32_t)al(strlen(f->name), 4);
    }
    uint32_t file_table_size = off;
    for (int i = r->nf - 1; i >= 0; --i) { rfile *f = &r->f[i]; f->next_sib = r->d[f->dir].first_file; r->d[f->dir].first_file = i; }
    r->part_size = data;
    uint32_t dhc = hash_count((uint32_t)r->nd), fhc = hash_count((uint32_t)r->nf);
    uint64_t dir_hash_ofs = al(data + 0x200, 4);
    r->tables_off = dir_hash_ofs;
    r->tables_size = (uint64_t)dhc * 4 + dir_table_size + (uint64_t)fhc * 4 + file_table_size;
    r->tables = calloc(1, r->tables_size);
    uint8_t *dh = r->tables, *dt = dh + dhc * 4, *fh = dt + dir_table_size, *ft = fh + fhc * 4;
    memset(dh, 0xff, dhc * 4); memset(fh, 0xff, fhc * 4);
    for (int i = 0; i < r->nf; ++i) {
        rfile *f = &r->f[i]; uint8_t *e = ft + f->off;
        uint32_t parent = r->d[f->dir].off;
        p32(e, parent); p32(e + 4, f->next_sib < 0 ? 0xffffffffu : r->f[f->next_sib].off);
        p64(e + 8, f->data); p64(e + 16, f->size);
        uint32_t h = path_hash(parent, f->name) % fhc;
        memcpy(e + 24, fh + h * 4, 4); p32(fh + h * 4, f->off);
        size_t nl = strlen(f->name); p32(e + 28, (uint32_t)nl); memcpy(e + 32, f->name, nl);
    }
    for (int k = 0; k < r->nd; ++k) {
        rdir *d = &r->d[order[k]]; uint8_t *e = dt + d->off;
        uint32_t parent = r->d[d->parent].off;
        p32(e, parent); p32(e + 4, d->next_sib < 0 ? 0xffffffffu : r->d[d->next_sib].off);
        p32(e + 8, d->first_child < 0 ? 0xffffffffu : r->d[d->first_child].off);
        p32(e + 12, d->first_file < 0 ? 0xffffffffu : r->f[d->first_file].off);
        uint32_t h = path_hash(order[k] == 0 ? 0 : parent, d->name) % dhc;
        memcpy(e + 16, dh + h * 4, 4); p32(dh + h * 4, d->off);
        size_t nl = strlen(d->name); p32(e + 20, (uint32_t)nl); memcpy(e + 24, d->name, nl);
    }
    free(order);
    uint8_t *h = r->header;
    p64(h, 0x50);
    p64(h + 8, dir_hash_ofs); p64(h + 16, (uint64_t)dhc * 4);
    p64(h + 24, dir_hash_ofs + dhc * 4); p64(h + 32, dir_table_size);
    p64(h + 40, dir_hash_ofs + dhc * 4 + dir_table_size); p64(h + 48, (uint64_t)fhc * 4);
    p64(h + 56, dir_hash_ofs + dhc * 4 + dir_table_size + fhc * 4); p64(h + 64, file_table_size);
    p64(h + 72, 0x200);
    r->size = r->tables_off + r->tables_size;
    return 0;
}
static void romfs_free(romfs_t *r) {
    for (int i = 0; i < r->nd; ++i) { free(r->d[i].name); free(r->d[i].full); }
    for (int i = 0; i < r->nf; ++i) { free(r->f[i].name); free(r->f[i].full); }
    free(r->d); free(r->f); free(r->tables);
    memset(r, 0, sizeof *r);
}
/* Synthesizes RomFS bytes [off, off+len) (len may run past the end: zero fill). */
/* With a slot, what a file can do in stages is only noted in it (px_slot_fetch and px_slot_decode finish it). */
static int romfs_get(romfs_t *r, uint64_t off, uint8_t *buf, size_t len, px_slot *slot) {
    memset(buf, 0, len);
    uint64_t end = off + len;
    if (off < 0x50) memcpy(buf, r->header + off, (size_t)((end < 0x50 ? end : 0x50) - off));
    uint64_t ps = 0x200, pe = 0x200 + r->part_size;
    if (end > ps && off < pe) {
        /* find first file overlapping */
        int lo = 0, hi = r->nf - 1, first = r->nf;
        while (lo <= hi) { int mid = (lo + hi) / 2; if (ps + r->f[mid].data + r->f[mid].size > off) { first = mid; hi = mid - 1; } else lo = mid + 1; }
        for (int i = first; i < r->nf; ++i) {
            rfile *f = &r->f[i];
            uint64_t fs = ps + f->data, fe = fs + f->size;
            if (fs >= end) break;
            uint64_t a = fs > off ? fs : off, b = fe < end ? fe : end;
            if (a >= b) continue;
            const px_vfile *v = &r->vf[f->vf];
            uint8_t *dst = buf + (a - off);
            if (slot && v->plan && !v->data) {
                const int rc = v->plan(v->ctx, a - fs, dst, (size_t)(b - a), slot);
                if (rc < 0) return -1;
                if (!rc) continue;
            }
            if (v->data) memcpy(dst, v->data + (a - fs), (size_t)(b - a));
            else if (v->read(v->ctx, a - fs, dst, (size_t)(b - a))) return -1;
        }
    }
    if (end > r->tables_off && off < r->size) {
        uint64_t a = off > r->tables_off ? off : r->tables_off, b = end < r->size ? end : r->size;
        memcpy(buf + (a - off), r->tables + (a - r->tables_off), (size_t)(b - a));
    }
    return 0;
}

static int romfs_read(romfs_t *r, uint64_t off, uint8_t *buf, size_t len) { return romfs_get(r, off, buf, len, NULL); }

/* ---------------- NCA helpers ---------------- */
typedef struct {
    uint8_t h[0xC00];
    uint8_t key[16];      /* plaintext CTR key */
} nca_t;

static void nca_init(nca_t *n, int content_type, uint64_t tid) {
    memset(n, 0, sizeof *n);
    memcpy(n->h + 0x200, "NCA3", 4);
    n->h[0x205] = (uint8_t)content_type;
    p64(n->h + 0x210, tid);
    n->h[0x21D] = 17; n->h[0x21E] = 12;   /* SDK 0.12.17.0, as hacBrewPack */
    px_random(n->key, 16);
}
static void nca_ctr(uint64_t abs_off, uint8_t ctr[16]) {
    memset(ctr, 0, 16);
    uint64_t o = abs_off >> 4;
    for (int j = 0; j < 8; ++j) { ctr[15 - j] = (uint8_t)o; o >>= 8; }
}
static void nca_section(nca_t *n, int idx, uint64_t start, uint64_t end) {
    uint8_t *e = n->h + 0x240 + idx * 0x10;
    p32(e, (uint32_t)(start / 0x200)); p32(e + 4, (uint32_t)(end / 0x200)); e[8] = 1;
}
static uint8_t *fsh(nca_t *n, int idx) { return n->h + 0x400 + idx * 0x200; }
static void nca_finish(nca_t *n, const px_nca_keys *k, uint64_t nca_size, int sections) {
    p64(n->h + 0x208, nca_size);
    for (int i = 0; i < sections; ++i) px_sha256(fsh(n, i), 0x200, n->h + 0x280 + i * 0x20);
    uint8_t area[64] = {0};
    memcpy(area + 32, n->key, 16);
    for (int i = 0; i < 4; ++i) px_aes128_ecb_encrypt_block(k->key_area_key, area + i * 16, n->h + 0x300 + i * 16);
    px_aes128_xts(k->header_key, k->header_key + 16, 0, 0x200, n->h, 0xC00, 1, 1);
}

/* Small PFS0 image in memory. */
static uint8_t *pfs0_build(const char **names, const uint8_t **datas, const size_t *sizes, int n, size_t *out_size) {
    size_t st = 0;
    for (int i = 0; i < n; ++i) st += strlen(names[i]) + 1;
    size_t st_al = (size_t)al(st, 0x20);
    size_t hdr = 0x10 + (size_t)n * 0x18 + st_al, total = hdr;
    for (int i = 0; i < n; ++i) total += sizes[i];
    uint8_t *b = calloc(1, total);
    memcpy(b, "PFS0", 4); p32(b + 4, (uint32_t)n); p32(b + 8, (uint32_t)st_al);
    uint64_t data = 0; size_t so = 0;
    for (int i = 0; i < n; ++i) {
        uint8_t *e = b + 0x10 + i * 0x18;
        p64(e, data); p64(e + 8, sizes[i]); p32(e + 16, (uint32_t)so);
        strcpy((char *)b + 0x10 + n * 0x18 + so, names[i]);
        so += strlen(names[i]) + 1;
        memcpy(b + hdr + data, datas[i], sizes[i]);
        data += sizes[i];
    }
    *out_size = total;
    return b;
}

/* PFS0 section (hierarchical SHA-256) in memory: returns section bytes (plaintext) and fills fs header. */
static uint8_t *pfs0_section(nca_t *n, int idx, const uint8_t *pfs0, size_t pfs0_size, size_t *sec_size) {
    size_t blocks = (size_t)((pfs0_size + PFS0_BS - 1) / PFS0_BS);
    size_t ht = blocks * 32;
    size_t pfs_off = (size_t)al(ht, 0x4000);
    size_t total = (size_t)al(pfs_off + pfs0_size, 0x200);
    uint8_t *s = calloc(1, total);
    for (size_t i = 0; i < blocks; ++i) {
        size_t o = i * PFS0_BS, l = pfs0_size - o < PFS0_BS ? pfs0_size - o : PFS0_BS;
        px_sha256(pfs0 + o, l, s + i * 32);
    }
    memcpy(s + pfs_off, pfs0, pfs0_size);
    uint8_t *f = fsh(n, idx);
    f[0] = 2; f[2] = 1; f[3] = 2; f[4] = 3;
    uint8_t *sb = f + 8;
    px_sha256(s, ht, sb);
    p32(sb + 0x20, (uint32_t)PFS0_BS); p32(sb + 0x24, 2);
    p64(sb + 0x28, 0); p64(sb + 0x30, ht); p64(sb + 0x38, pfs_off); p64(sb + 0x40, pfs0_size);
    *sec_size = total;
    return s;
}

/* IVFC geometry for a RomFS of `size` bytes. */
typedef struct { uint64_t lo[6], hds[6], padded[6], total; } ivfc_geo;
static void ivfc_geometry(uint64_t size, ivfc_geo *g) {
    g->padded[5] = al(size, IVFC_BS); g->hds[5] = size;
    for (int i = 4; i >= 0; --i) { g->hds[i] = al((g->padded[i + 1] / IVFC_BS) * 32, IVFC_BS); g->padded[i] = g->hds[i]; }
    g->lo[0] = 0;
    for (int i = 1; i < 6; ++i) g->lo[i] = g->lo[i - 1] + g->hds[i - 1];
    g->total = g->lo[5] + g->padded[5];
}
static void ivfc_header(nca_t *n, int idx, const ivfc_geo *g, const uint8_t master[32]) {
    uint8_t *f = fsh(n, idx);
    f[0] = 2; f[2] = 0; f[3] = 3; f[4] = 3;
    uint8_t *v = f + 8;
    memcpy(v, "IVFC", 4); p32(v + 4, 0x20000); p32(v + 8, 0x20); p32(v + 12, 7);
    for (int i = 0; i < 6; ++i) { uint8_t *l = v + 0x10 + i * 0x18; p64(l, g->lo[i]); p64(l + 8, g->hds[i]); p32(l + 16, 14); }
    memcpy(v + 0xC0, master, 32);
}
/* Builds levels 1..5 from level-5 hashes (already computed) in memory. levels[i] has padded[i] bytes. */
static void ivfc_upper(const ivfc_geo *g, uint8_t **levels) {
    for (int i = 3; i >= 0; --i) {
        levels[i] = calloc(1, g->padded[i]);
        for (uint64_t b = 0; b < g->padded[i + 1] / IVFC_BS; ++b) px_sha256(levels[i + 1] + b * IVFC_BS, IVFC_BS, levels[i] + b * 32);
    }
}

/* Small RomFS-only NCA in memory (control). */
static uint8_t *small_romfs_nca(const px_nca_keys *k, int ctype, uint64_t tid, const px_vfile *vf, int nvf, size_t *out_size) {
    romfs_t r;
    if (romfs_layout(&r, vf, nvf)) return NULL;
    ivfc_geo g; ivfc_geometry(r.size, &g);
    uint8_t *levels[6] = {0};
    levels[5] = calloc(1, g.padded[5]);
    romfs_read(&r, 0, levels[5], (size_t)g.padded[5]);
    levels[4] = calloc(1, g.padded[4]);
    for (uint64_t b = 0; b < g.padded[5] / IVFC_BS; ++b) px_sha256(levels[5] + b * IVFC_BS, IVFC_BS, levels[4] + b * 32);
    ivfc_upper(&g, levels);
    nca_t n; nca_init(&n, ctype, tid);
    uint8_t master[32]; px_sha256(levels[0], g.padded[0], master);
    ivfc_header(&n, 0, &g, master);
    size_t total = (size_t)(0xC00 + al(g.total, 0x200));
    uint8_t *o = calloc(1, total);
    for (int i = 0; i < 6; ++i) memcpy(o + 0xC00 + g.lo[i], levels[i], (size_t)(i == 5 ? g.padded[5] : g.hds[i]));
    uint8_t ctr[16]; nca_ctr(0xC00, ctr);
    px_aes128_ctr(n.key, ctr, o + 0xC00, total - 0xC00);
    nca_section(&n, 0, 0xC00, total);
    nca_finish(&n, k, total, 1);
    memcpy(o, n.h, 0xC00);
    for (int i = 0; i < 6; ++i) free(levels[i]);
    romfs_free(&r);
    *out_size = total;
    return o;
}

static uint8_t *pfs0_nca(const px_nca_keys *k, int ctype, uint64_t tid, const uint8_t *pfs0, size_t pfs0_size, size_t *out_size) {
    nca_t n; nca_init(&n, ctype, tid);
    size_t ss; uint8_t *s = pfs0_section(&n, 0, pfs0, pfs0_size, &ss);
    size_t total = 0xC00 + ss;
    uint8_t *o = calloc(1, total);
    memcpy(o + 0xC00, s, ss); free(s);
    uint8_t ctr[16]; nca_ctr(0xC00, ctr);
    px_aes128_ctr(n.key, ctr, o + 0xC00, ss);
    nca_section(&n, 0, 0xC00, total);
    nca_finish(&n, k, total, 1);
    memcpy(o, n.h, 0xC00);
    *out_size = total;
    return o;
}

/* ---------------- NACP ---------------- */
/* Same layout as switch-tools nacptool (known to launch), plus hacBrewPack's automatic logo handling.
 * Korean is added to the supported languages. Nothing is written past 0x30F8 (BCAT passphrase area). */
static void build_nacp(uint8_t *nacp, const px_nsp_job *j) {
    memset(nacp, 0, 0x4000);
    for (int lang = 0; lang < 16; ++lang) {
        snprintf((char *)nacp + lang * 0x300, 0x200, "%s", j->title);
        snprintf((char *)nacp + lang * 0x300 + 0x200, 0x100, "%s", j->publisher ? j->publisher : "PS4NX");
    }
    static const uint8_t rating[0x20] = {0x0C, 0xFF, 0xFF, 0x0A, 0xFF, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0D, 0x0D, 0xFF, 0xFF, 0xFF, 0xFF,
                                         0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    p32(nacp + 0x3024, 0x100);                /* StartupUserAccount: required (as nacptool) */
    p32(nacp + 0x302C, 0xbff | (1u << 12));   /* supported languages + Korean */
    p32(nacp + 0x3034, 0x10000);              /* screenshots on, video capture off */
    p64(nacp + 0x3038, j->title_id);          /* presence group */
    memcpy(nacp + 0x3040, rating, sizeof rating);
    snprintf((char *)nacp + 0x3060, 0x10, "%s", j->version ? j->version : "1.0");
    p64(nacp + 0x3070, j->title_id + 0x1000); /* add-on base */
    p64(nacp + 0x3078, j->title_id);          /* save data owner */
    p32(nacp + 0x3080, 0x3e00000);            /* user account save data size */
    p32(nacp + 0x3088, 0x180000);             /* journal size */
    p64(nacp + 0x30B0, j->title_id);          /* local communication id */
    nacp[0x30F0] = 2;                         /* logo type */
    nacp[0x30F1] = 0;                         /* logo handling: auto (hacBrewPack) */
}

static const char *k_icon_langs[] = {"AmericanEnglish", "BritishEnglish", "Japanese", "French", "German", "LatinAmericanSpanish",
    "Spanish", "Italian", "Dutch", "CanadianFrench", "Portuguese", "Russian", "Korean", "TraditionalChinese",
    "SimplifiedChinese", "BrazilianPortuguese"};

/* ---------------- main writer ---------------- */
/* ---------------- the program NCA's data in three stages at once (pipe.h) ---------------- */
#ifndef PIPE_CHUNK /* tests try other sizes */
#define PIPE_CHUNK (2u << 20)
#define PIPE_RAW (3u << 20)
#endif
enum { E_READ = 1, E_WRITE, E_CANCEL };
typedef struct {
    const px_nsp_job *j; px_out *out; romfs_t *r;
    uint64_t total;       /* bytes to go through */
    uint64_t base;        /* where they start in the NCA */
    uint64_t file;        /* where the NCA starts in the output */
    const uint8_t *key; uint8_t *l5;
    px_sha256_ctx *sha;
} pipe_ctx;
static size_t pipe_len(const pipe_ctx *c, uint64_t i) {
    const uint64_t left = c->total - i * PIPE_CHUNK;
    return left < PIPE_CHUNK ? (size_t)left : PIPE_CHUNK;
}
static int data_read(void *u, uint64_t i, px_slot *s) {
    pipe_ctx *c = u;
    s->len = pipe_len(c, i);
    return romfs_get(c->r, i * PIPE_CHUNK, s->out, s->len, s) || px_slot_fetch(s) ? E_READ : 0;
}
static int data_work(void *u, uint64_t i, px_slot *s, px_worker *w) {
    pipe_ctx *c = u;
    const uint64_t pos = i * PIPE_CHUNK;
    if (px_slot_decode(s, w)) return E_READ;
    for (size_t b = 0; b < s->len; b += IVFC_BS) px_sha256(s->out + b, IVFC_BS, c->l5 + ((pos + b) / IVFC_BS) * 32);
    uint8_t ctr[16]; nca_ctr(c->base + pos, ctr);
    px_aes128_ctr(c->key, ctr, s->out, s->len);
    return 0;
}
static int data_write(void *u, uint64_t i, px_slot *s) {
    pipe_ctx *c = u;
    const uint64_t pos = i * PIPE_CHUNK;
    if (c->j->cancel && *c->j->cancel) return E_CANCEL;
    if (out_pwrite(c->out, c->file + c->base + pos, s->out, s->len)) return E_WRITE;
    if (c->j->progress) c->j->progress(c->j->user, 0, pos + s->len, c->total);
    return 0;
}
static int check_read(void *u, uint64_t i, px_slot *s) {
    pipe_ctx *c = u;
    s->len = pipe_len(c, i);
    return out_pread(c->out, c->file + i * PIPE_CHUNK, s->out, s->len) ? E_READ : 0;
}
static int check_hash(void *u, uint64_t i, px_slot *s) {
    pipe_ctx *c = u;
    if (c->j->cancel && *c->j->cancel) return E_CANCEL;
    px_sha256_update(c->sha, s->out, s->len);
    if (c->j->progress) c->j->progress(c->j->user, 1, i * PIPE_CHUNK + s->len, c->total);
    return 0;
}

int px_nsp_write(const px_nsp_job *j, const char *out_path, char *err, size_t errsz) {
    romfs_t r; memset(&r, 0, sizeof r);
    uint8_t *exefs_pfs = NULL, *exefs_sec = NULL, *chunk = NULL, *l5 = NULL, *levels[6] = {0};
    uint8_t *control = NULL, *meta = NULL, *cnmt_pfs = NULL;
    px_out out = {0};
    size_t control_size = 0, meta_size = 0;
    int rc = -1;

    /* ExeFS */
    const char *en[2] = {"main", "main.npdm"};
    const uint8_t *ed[2] = {j->exefs_main, j->exefs_npdm};
    size_t es[2] = {j->exefs_main_size, j->exefs_npdm_size};
    size_t exefs_size, exefs_sec_size;
    exefs_pfs = pfs0_build(en, ed, es, 2, &exefs_size);
    nca_t prog; nca_init(&prog, 0, j->title_id);
    exefs_sec = pfs0_section(&prog, 0, exefs_pfs, exefs_size, &exefs_sec_size);
    free(exefs_pfs); exefs_pfs = NULL;

    /* RomFS geometry */
    if (romfs_layout(&r, j->romfs, j->romfs_count)) FAIL("RomFS에 같은 경로가 두 번 있어요");
    ivfc_geo g; ivfc_geometry(r.size, &g);
    uint64_t sec1_start = 0xC00 + exefs_sec_size;
    uint64_t prog_size = sec1_start + al(g.total, 0x200);

    /* Control NCA (small) */
    uint8_t *nacp = calloc(1, 0x4000);
    build_nacp(nacp, j);
    px_vfile cv[17]; int ncv = 0;
    memset(cv, 0, sizeof cv);
    snprintf(cv[ncv].path, sizeof cv[ncv].path, "control.nacp"); cv[ncv].size = 0x4000; cv[ncv].data = nacp; ++ncv;
    if (j->icon_jpg && j->icon_jpg_size)
        for (int l = 0; l < 16; ++l) {
            if (!((0xbffu | (1u << 12)) & (1u << l))) continue;
            snprintf(cv[ncv].path, sizeof cv[ncv].path, "icon_%s.dat", k_icon_langs[l]);
            cv[ncv].size = j->icon_jpg_size; cv[ncv].data = j->icon_jpg; ++ncv;
        }
    control = small_romfs_nca(&j->keys, 2, j->title_id, cv, ncv, &control_size);
    free(nacp);
    if (!control) FAIL("control NCA를 만들지 못했어요");

    /* NSP layout: names are 32 hex chars; meta size is fixed for 2 records */
    char nprog[64], nctrl[64], nmeta[64];
    const size_t cnmt_size = 0x30 + 2 * 0x38 + 0x20;
    char cnmt_name[64]; snprintf(cnmt_name, sizeof cnmt_name, "Application_%016llx.cnmt", (unsigned long long)j->title_id);
    /* the meta NCA size depends only on the cnmt size */
    {
        uint8_t *dummy = calloc(1, cnmt_size); const char *nm[1] = {cnmt_name}; const uint8_t *dd[1] = {dummy}; size_t sz[1] = {cnmt_size};
        size_t ps; uint8_t *p = pfs0_build(nm, dd, sz, 1, &ps);
        nca_t tmp; nca_init(&tmp, 1, j->title_id);
        size_t ss; uint8_t *s = pfs0_section(&tmp, 0, p, ps, &ss);
        meta_size = 0xC00 + ss;
        free(s); free(p); free(dummy);
    }
    const int nfiles = 3;
    size_t names_len = 37 + 37 + 42;
    size_t nsp_hdr = (size_t)al(0x10 + nfiles * 0x18 + names_len, 0x20);
    uint64_t off_prog = nsp_hdr, off_ctrl = off_prog + prog_size, off_meta = off_ctrl + control_size;
    uint64_t nsp_size = off_meta + meta_size;
#ifdef __SWITCH__
    const int inst = j->install_storage;
    if (inst) {
        inst_remove_old(j->title_id);
        uint64_t b[3] = {off_prog, off_ctrl, off_meta}, z[3] = {prog_size, control_size, meta_size};
        if (inst_open(&out, inst, b, z, err, errsz)) goto fail;
        /* temporary id until the program NCA's hash is known */
        uint8_t tmp[16] = {'P','X','T','M','P'}; memcpy(tmp + 8, &j->title_id, 8);
        if (inst_begin(&out, 0, tmp)) FAIL("설치 공간을 만들 수 없어요 (program)");
    } else
#else
    const int inst = 0; (void)inst;
#endif
    if (out_open(&out, out_path, nsp_size)) FAIL("출력 파일을 만들 수 없어요 (용량 또는 경로 확인)");

    /* Program NCA section 0 (ExeFS) */
    {
        uint8_t ctr[16]; nca_ctr(0xC00, ctr);
        px_aes128_ctr(prog.key, ctr, exefs_sec, exefs_sec_size);
        if (out_pwrite(&out, off_prog + 0xC00, exefs_sec, exefs_sec_size)) FAIL("쓰기 실패 (ExeFS)");
        nca_section(&prog, 0, 0xC00, sec1_start);
        free(exefs_sec); exefs_sec = NULL;
    }
    /* Program NCA section 1 (RomFS): level 6 streamed, level-5 hashes as we go */
    l5 = calloc(1, g.padded[4]);
    if (!l5) FAIL("메모리가 부족해요");
    int piped = PX_PIPE_UNAVAILABLE;
    if (!j->serial) {
        pipe_ctx c = {.j = j, .out = &out, .r = &r, .total = g.padded[5], .base = sec1_start + g.lo[5], .file = off_prog, .key = prog.key, .l5 = l5};
        const px_pipe_job pj = {(c.total + PIPE_CHUNK - 1) / PIPE_CHUNK, PIPE_CHUNK, PIPE_RAW, &c, data_read, data_work, data_write};
        piped = px_pipe_run(&pj);
        if (piped == E_CANCEL) FAIL("취소했어요");
        if (piped == E_READ) FAIL("게임 파일을 읽지 못했어요");
        if (piped == E_WRITE) FAIL("쓰기 실패 (SD카드 용량을 확인해 주세요)");
    }
    /* Not enough memory for the stages: one chunk after the other. */
    if (piped && !(chunk = malloc(CHUNK))) FAIL("메모리가 부족해요");
    if (piped) for (uint64_t pos = 0; pos < g.padded[5]; pos += CHUNK) {
        if (j->cancel && *j->cancel) FAIL("취소했어요");
        size_t n = (size_t)(g.padded[5] - pos < CHUNK ? g.padded[5] - pos : CHUNK);
        if (romfs_read(&r, pos, chunk, n)) FAIL("게임 파일을 읽지 못했어요");
        for (size_t b = 0; b < n; b += IVFC_BS) px_sha256(chunk + b, IVFC_BS, l5 + ((pos + b) / IVFC_BS) * 32);
        uint64_t abs = sec1_start + g.lo[5] + pos;
        uint8_t ctr[16]; nca_ctr(abs, ctr);
        px_aes128_ctr(prog.key, ctr, chunk, n);
        if (out_pwrite(&out, off_prog + abs, chunk, n)) FAIL("쓰기 실패 (SD카드 용량을 확인해 주세요)");
        if (j->progress) j->progress(j->user, 0, pos + n, g.padded[5]);
    }
    levels[4] = l5; l5 = NULL;
    ivfc_upper(&g, levels);
    uint8_t master[32]; px_sha256(levels[0], g.padded[0], master);
    for (int i = 0; i < 5; ++i) {
        uint64_t abs = sec1_start + g.lo[i];
        uint8_t ctr[16]; nca_ctr(abs, ctr);
        px_aes128_ctr(prog.key, ctr, levels[i], g.hds[i]);
        if (out_pwrite(&out, off_prog + abs, levels[i], g.hds[i])) FAIL("쓰기 실패 (해시)");
    }
    ivfc_header(&prog, 1, &g, master);
    nca_section(&prog, 1, sec1_start, prog_size);
    nca_finish(&prog, &j->keys, prog_size, 2);
    if (out_pwrite(&out, off_prog, prog.h, 0xC00)) FAIL("쓰기 실패 (헤더)");
#ifdef __SWITCH__
    if (inst && inst_register(&out, 0)) FAIL("설치 등록 실패 (program)");
#endif

    /* Hash the program NCA (read back) */
    uint8_t hprog[32], hctrl[32];
    {
        px_sha256_ctx c; px_sha256_init(&c);
        int read_ahead = PX_PIPE_UNAVAILABLE;
        if (!j->serial) { /* read ahead while hashing */
            pipe_ctx pc = {.j = j, .out = &out, .total = prog_size, .file = off_prog, .sha = &c};
            const px_pipe_job pj = {(prog_size + PIPE_CHUNK - 1) / PIPE_CHUNK, PIPE_CHUNK, 0, &pc, check_read, NULL, check_hash};
            read_ahead = px_pipe_run(&pj);
            if (read_ahead == E_CANCEL) FAIL("취소했어요");
            if (read_ahead == E_READ) FAIL("검증 읽기 실패");
        }
        if (read_ahead && !chunk && !(chunk = malloc(CHUNK))) FAIL("메모리가 부족해요");
        if (read_ahead) for (uint64_t pos = 0; pos < prog_size; pos += CHUNK) {
            if (j->cancel && *j->cancel) FAIL("취소했어요");
            size_t n = (size_t)(prog_size - pos < CHUNK ? prog_size - pos : CHUNK);
            if (out_pread(&out, off_prog + pos, chunk, n)) FAIL("검증 읽기 실패");
            px_sha256_update(&c, chunk, n);
            if (j->progress) j->progress(j->user, 1, pos + n, prog_size);
        }
        px_sha256_final(&c, hprog);
    }
    px_sha256(control, control_size, hctrl);
#ifdef __SWITCH__
    if (inst) {
        if (inst_rename(&out, 0, hprog)) FAIL("설치 등록 실패 (program id)");
        if (inst_begin(&out, 1, hctrl)) FAIL("설치 공간을 만들 수 없어요 (control)");
    }
#endif
    if (out_pwrite(&out, off_ctrl, control, control_size)) FAIL("쓰기 실패 (control)");

    /* CNMT + meta NCA */
    {
        uint8_t cn[0x30 + 2 * 0x38 + 0x20]; memset(cn, 0, sizeof cn);
        p64(cn, j->title_id); cn[0xC] = 0x80; cn[0xE] = 0x10; cn[0x10] = 2;
        p64(cn + 0x20, j->title_id + 0x800);
        uint8_t *rec = cn + 0x30;
        memcpy(rec, hprog, 32); memcpy(rec + 32, hprog, 16);
        for (int i = 0; i < 6; ++i) rec[48 + i] = (uint8_t)(prog_size >> (8 * i));
        rec[54] = 1;
        rec += 0x38;
        memcpy(rec, hctrl, 32); memcpy(rec + 32, hctrl, 16);
        for (int i = 0; i < 6; ++i) rec[48 + i] = (uint8_t)((uint64_t)control_size >> (8 * i));
        rec[54] = 3;
        const char *nm[1] = {cnmt_name}; const uint8_t *dd[1] = {cn}; size_t sz[1] = {sizeof cn};
        size_t ps; cnmt_pfs = pfs0_build(nm, dd, sz, 1, &ps);
        size_t ms; meta = pfs0_nca(&j->keys, 1, j->title_id, cnmt_pfs, ps, &ms);
        if (ms != meta_size) FAIL("meta 크기가 맞지 않아요");
    }
    uint8_t hmeta[32]; px_sha256(meta, meta_size, hmeta);
#ifdef __SWITCH__
    if (inst) {
        if (inst_register(&out, 1)) FAIL("설치 등록 실패 (control)");
        if (inst_begin(&out, 2, hmeta)) FAIL("설치 공간을 만들 수 없어요 (meta)");
    }
#endif
    if (out_pwrite(&out, off_meta, meta, meta_size)) FAIL("쓰기 실패 (meta)");
#ifdef __SWITCH__
    if (inst) {
        if (inst_register(&out, 2)) FAIL("설치 등록 실패 (meta)");
        uint64_t z[3] = {prog_size, control_size, meta_size};
        if (inst_finish(&out, j->title_id, z, err, errsz)) goto fail;
        rc = 0;
        goto fail;
    }
#endif

    /* NSP PFS0 header */
    {
        static const char hexd[] = "0123456789abcdef";
        const uint8_t *hs[3] = {hprog, hctrl, hmeta};
        char *nms[3] = {nprog, nctrl, nmeta};
        for (int i = 0; i < 3; ++i) {
            for (int k = 0; k < 16; ++k) { nms[i][2 * k] = hexd[hs[i][k] >> 4]; nms[i][2 * k + 1] = hexd[hs[i][k] & 15]; }
            strcpy(nms[i] + 32, i == 2 ? ".cnmt.nca" : ".nca");
        }
        uint8_t *h = calloc(1, nsp_hdr);
        size_t st_size = nsp_hdr - 0x10 - nfiles * 0x18;
        memcpy(h, "PFS0", 4); p32(h + 4, nfiles); p32(h + 8, (uint32_t)st_size);
        uint64_t offs[3] = {0, prog_size, prog_size + control_size}, sizes[3] = {prog_size, control_size, meta_size};
        size_t so = 0;
        for (int i = 0; i < 3; ++i) {
            uint8_t *e = h + 0x10 + i * 0x18;
            p64(e, offs[i]); p64(e + 8, sizes[i]); p32(e + 16, (uint32_t)so);
            strcpy((char *)h + 0x10 + nfiles * 0x18 + so, nms[i]);
            so += strlen(nms[i]) + 1;
        }
        int bad = out_pwrite(&out, 0, h, nsp_hdr);
        free(h);
        if (bad) FAIL("쓰기 실패 (NSP 헤더)");
    }
    if (fflush(out.f)) FAIL("쓰기 실패 (마무리)");
    rc = 0;
fail:
#ifdef __SWITCH__
    inst_close(&out, rc == 0);
#endif
    if (out.f) fclose(out.f);
    if (rc && out.f) remove(out_path);
    for (int i = 0; i < 6; ++i) free(levels[i]);
    free(l5); free(chunk); free(exefs_sec); free(exefs_pfs); free(control); free(meta); free(cnmt_pfs);
    romfs_free(&r);
    return rc;
}
