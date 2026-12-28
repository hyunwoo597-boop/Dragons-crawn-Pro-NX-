#define _FILE_OFFSET_BITS 64
#include "pkg.h"
#include "lang.h"
#include "pkg_keys.h"
#include "px_io.h"
#include "px_crypto.h"
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

#define PKG_MAGIC 0x7F434E54u
#define XTS_SECTOR 0x1000u
#define INODE_SIZE 0xA8u

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint64_t be64(const uint8_t *p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t le64(const uint8_t *p) { return (uint64_t)le32(p) | (uint64_t)le32(p + 4) << 32; }

#define FAIL(...) do { if (err) px_errf(err, errsz, __VA_ARGS__); return -1; } while (0)

static int read_raw(px_pkg *p, uint64_t off, void *buf, size_t size) {
    if (fseeko(p->f, (int64_t)off, SEEK_SET)) return -1;
    return fread(buf, 1, size, p->f) == size ? 0 : -1;
}

static const struct { uint32_t id; const char *name; } k_names[] = {
    {0x0400, "license.dat"}, {0x0401, "license.info"}, {0x0402, "nptitle.dat"}, {0x0403, "npbind.dat"},
    {0x0404, "selfinfo.dat"}, {0x0406, "imageinfo.dat"}, {0x0407, "target-deltainfo.dat"},
    {0x0408, "origin-deltainfo.dat"}, {0x0409, "psreserved.dat"}, {0x1000, "param.sfo"},
    {0x1001, "playgo-chunk.dat"}, {0x1002, "playgo-chunk.sha"}, {0x1003, "playgo-manifest.xml"},
    {0x1004, "pronunciation.xml"}, {0x1005, "pronunciation.sig"}, {0x1006, "pic1.png"},
    {0x1007, "pubtoolinfo.dat"}, {0x1008, "app/playgo-chunk.dat"}, {0x1009, "app/playgo-chunk.sha"},
    {0x100A, "app/playgo-manifest.xml"}, {0x100B, "shareparam.json"}, {0x100C, "shareoverlayimage.png"},
    {0x100D, "save_data.png"}, {0x100E, "shareprivacyguardimage.png"}, {0x1200, "icon0.png"},
    {0x1220, "pic0.png"}, {0x1240, "snd0.at9"}, {0x1280, "icon0.dds"}, {0x12A0, "pic0.dds"},
    {0x12C0, "pic1.dds"}, {0x1400, "trophy/trophy00.trp"},
};
const char *px_pkg_entry_name(uint32_t id) {
    for (size_t i = 0; i < sizeof k_names / sizeof *k_names; ++i) if (k_names[i].id == id) return k_names[i].name;
    return NULL;
}

static px_pkg_entry *find_entry(px_pkg *p, uint32_t id) {
    for (uint32_t i = 0; i < p->entry_count; ++i) if (p->entries[i].id == id) return &p->entries[i];
    return NULL;
}

static void entry_ivkey(px_pkg *p, const px_pkg_entry *e, uint8_t out[32]) {
    uint8_t buf[64];
    memcpy(buf, e->raw, 32);
    memcpy(buf + 32, p->dk3, 32);
    px_sha256(buf, 64, out);
}

uint8_t *px_pkg_entry_data(px_pkg *p, uint32_t id, uint32_t *size) {
    px_pkg_entry *e = find_entry(p, id);
    if (!e) return NULL;
    uint8_t *d = malloc(e->size ? e->size : 1);
    if (!d || read_raw(p, e->offset, d, e->size)) { free(d); return NULL; }
    if (e->flags1 & 0x80000000u) {
        uint8_t ivkey[32];
        entry_ivkey(p, e, ivkey);
        px_aes128_cbc_decrypt(ivkey + 16, ivkey, d, e->size & ~15u);
    }
    if (size) *size = e->size;
    return d;
}

/* Outer PFS image: AES-XTS, 0x1000-byte sectors numbered from the image start. */
static int read_pfs(px_pkg *p, uint64_t off, void *out, size_t size) {
    uint64_t start = off & ~(uint64_t)(XTS_SECTOR - 1);
    uint64_t end = (off + size + XTS_SECTOR - 1) & ~(uint64_t)(XTS_SECTOR - 1);
    size_t n = (size_t)(end - start);
    if (n > p->tmp_size) {
        uint8_t *t = realloc(p->tmp, n);
        if (!t) return -1;
        p->tmp = t; p->tmp_size = n;
    }
    if (read_raw(p, p->pfs_offset + start, p->tmp, n)) return -1;
    px_aes128_xts(p->data_key, p->tweak_key, start / XTS_SECTOR, XTS_SECTOR, p->tmp, n, 0, 0);
    memcpy(out, p->tmp + (off - start), size);
    return 0;
}

int px_pkg_open(px_pkg *p, const char *path, char *err, size_t errsz) {
    memset(p, 0, sizeof *p);
    p->cache_block = -1;
    p->raw_fd = -1;
    p->f = px_fopen(path, "rb");
    if (!p->f) FAIL("PKG 파일을 열 수 없어요");
    setvbuf(p->f, NULL, _IOFBF, 1 << 20);
#ifdef __SWITCH__
    p->raw_fd = open(path, O_RDONLY);
#elif !defined(_WIN32)
    p->raw_fd = dup(fileno(p->f)); /* read with pread: the shared position does not matter */
#endif
    uint8_t h[0x1000];
    if (read_raw(p, 0, h, sizeof h) || be32(h) != PKG_MAGIC) FAIL("PS4 PKG 파일이 아니에요");
    memcpy(p->content_id, h + 0x40, 0x24);
    p->entry_count = be32(h + 0x10);
    p->table_offset = be32(h + 0x18);
    p->pfs_offset = be64(h + 0x410);
    p->pfs_size = be64(h + 0x418);
    if (!p->entry_count || p->entry_count > 4096) FAIL("PKG 항목 수가 이상해요");
    p->entries = calloc(p->entry_count, sizeof *p->entries);
    uint8_t *t = malloc(p->entry_count * 32u);
    if (!p->entries || !t || read_raw(p, p->table_offset, t, p->entry_count * 32u)) { free(t); FAIL("PKG 항목 표를 읽지 못했어요"); }
    for (uint32_t i = 0; i < p->entry_count; ++i) {
        const uint8_t *r = t + i * 32;
        px_pkg_entry *e = &p->entries[i];
        e->id = be32(r); e->flags1 = be32(r + 8); e->flags2 = be32(r + 12); e->offset = be32(r + 16); e->size = be32(r + 20);
        memcpy(e->raw, r, 32);
    }
    free(t);

    /* ENTRY_KEYS[3] --RSA(PkgDerivedKey3)--> dk3 */
    px_pkg_entry *ek = find_entry(p, 0x10), *ik = find_entry(p, 0x20);
    if (!ek || !ik) FAIL("PKG 키 항목이 없어요");
    if (((ik->flags2 >> 12) & 0xF) != 3) FAIL("복호화된 PKG(fPKG)만 지원해요. 정품 PKG는 콘솔 키가 필요해요");
    uint8_t *ekd = malloc(ek->size);
    if (!ekd || read_raw(p, ek->offset, ekd, ek->size) || ek->size < 32 + 7 * 32 + 4 * 256) { free(ekd); FAIL("PKG 키를 읽지 못했어요"); }
    uint8_t dk3[256];
    size_t n = px_rsa_decrypt_pkcs1(ekd + 32 + 7 * 32 + 3 * 256, PX_PKGDERIVEDKEY3KEYSET_N, PX_PKGDERIVEDKEY3KEYSET_D, dk3, sizeof dk3);
    free(ekd);
    if (n < 32) FAIL("PKG 키 복호화 실패 (fPKG가 아닐 수 있어요)");
    memcpy(p->dk3, dk3, 32);
    /* IMAGE_KEY: AES-CBC with sha256(entry || dk3), then RSA(Fake) -> ekpfs */
    uint8_t ivkey[32], img[256], ekpfs[256];
    if (ik->size < 256 || read_raw(p, ik->offset, img, 256)) FAIL("이미지 키를 읽지 못했어요");
    entry_ivkey(p, ik, ivkey);
    px_aes128_cbc_decrypt(ivkey + 16, ivkey, img, 256);
    n = px_rsa_decrypt_pkcs1(img, PX_FAKEKEYSET_N, PX_FAKEKEYSET_D, ekpfs, sizeof ekpfs);
    if (n < 32) FAIL("이미지 키 복호화 실패");
    uint8_t seed[20], d[32];
    d[0] = 1; d[1] = d[2] = d[3] = 0;
    memcpy(seed, d, 4);
    if (read_raw(p, p->pfs_offset + 0x370, seed + 4, 16)) FAIL("PFS 시드를 읽지 못했어요");
    px_hmac_sha256(ekpfs, 32, seed, 20, d);
    memcpy(p->tweak_key, d, 16);
    memcpy(p->data_key, d + 16, 16);

    /* Find the PFSC (compressed inner PFS) inside the outer image. */
    p->pfsc_offset = 0;
    uint64_t limit = p->pfs_size < 0x4000000 ? p->pfs_size : 0x4000000;
    for (uint64_t o = 0x20000; o < limit; o += 0x10000) {
        uint8_t m[4];
        if (read_pfs(p, o, m, 4)) break;
        if (!memcmp(m, "PFSC", 4)) { p->pfsc_offset = o; break; }
    }
    if (!p->pfsc_offset) FAIL("PFSC를 찾지 못했어요 (키가 맞지 않음)");
    uint8_t hdr[0x30];
    if (read_pfs(p, p->pfsc_offset, hdr, sizeof hdr)) FAIL("PFSC 헤더를 읽지 못했어요");
    p->block_size = le64(hdr + 0x10);
    uint64_t block_offsets = le64(hdr + 0x18), data_length = le64(hdr + 0x28);
    if (p->block_size != 0x10000) FAIL("지원하지 않는 PFSC 블록 크기");
    p->num_blocks = data_length / p->block_size;
    p->sector_map = malloc((p->num_blocks + 1) * 8);
    if (!p->sector_map) FAIL("메모리가 부족해요");
    uint8_t *raw = malloc((p->num_blocks + 1) * 8);
    if (!raw || read_pfs(p, p->pfsc_offset + block_offsets, raw, (p->num_blocks + 1) * 8)) { free(raw); FAIL("블록 표를 읽지 못했어요"); }
    for (uint64_t i = 0; i <= p->num_blocks; ++i) p->sector_map[i] = le64(raw + i * 8);
    free(raw);
    p->cache = malloc(p->block_size);
    if (!p->cache) FAIL("메모리가 부족해요");
    return 0;
}

void px_pkg_close(px_pkg *p) {
    if (p->f) {
        fclose(p->f);
#ifndef _WIN32
        if (p->raw_fd >= 0) close(p->raw_fd);
#endif
    }
    free(p->entries); free(p->sector_map); free(p->inodes); free(p->items); free(p->cache); free(p->tmp);
    memset(p, 0, sizeof *p);
}

/* One inner PFS block (block_size bytes, zero padded), decompressed. */
static int read_block(px_pkg *p, uint64_t b, uint8_t *out) {
    if (b >= p->num_blocks) return -1;
    uint64_t lo = p->sector_map[b], hi = p->sector_map[b + 1];
    size_t clen = (size_t)(hi - lo);
    if (clen > p->block_size) return -1;
    if (clen == p->block_size) return read_pfs(p, p->pfsc_offset + lo, out, clen);
    uint8_t *comp = malloc(clen ? clen : 1);
    if (!comp || read_pfs(p, p->pfsc_offset + lo, comp, clen)) { free(comp); return -1; }
    uLongf dl = (uLongf)p->block_size;
    int z = uncompress(out, &dl, comp, (uLong)clen);
    free(comp);
    if (z != Z_OK) return -1;
    if (dl < p->block_size) memset(out + dl, 0, p->block_size - dl);
    return 0;
}

static int read_blocks(px_pkg *p, uint64_t first, uint64_t count, uint8_t **out) {
    *out = malloc(count * p->block_size);
    if (!*out) return -1;
    for (uint64_t i = 0; i < count; ++i)
        if (read_block(p, first + i, *out + i * p->block_size)) { free(*out); *out = NULL; return -1; }
    return 0;
}

typedef struct { char name[256]; int32_t ino, type; } dent;

static int read_dir(px_pkg *p, uint32_t ino, dent **out, int *count) {
    *out = NULL; *count = 0;
    if (ino >= p->inode_count) return -1;
    px_pfs_inode *node = &p->inodes[ino];
    uint8_t *data;
    if (read_blocks(p, node->loc, node->blocks, &data)) return -1;
    int cap = 0;
    for (uint64_t b = 0; b < (uint64_t)node->blocks * p->block_size; b += p->block_size) {
        uint64_t pos = b;
        while (pos + 16 <= b + p->block_size) {
            int32_t d_ino = (int32_t)le32(data + pos), d_type = (int32_t)le32(data + pos + 4);
            int32_t nlen = (int32_t)le32(data + pos + 8), esize = (int32_t)le32(data + pos + 12);
            if (d_ino == 0 || esize <= 0) break;
            if (*count == cap) { cap = cap ? cap * 2 : 32; *out = realloc(*out, cap * sizeof(dent)); }
            dent *d = &(*out)[(*count)++];
            int l = nlen < 255 ? nlen : 255;
            memcpy(d->name, data + pos + 16, l); d->name[l] = 0;
            d->ino = d_ino; d->type = d_type;
            pos += esize;
        }
    }
    free(data);
    return 0;
}

static void add_item(px_pkg *p, const char *path, uint32_t ino, int type) {
    static uint32_t cap;
    if (!p->items) cap = 0;
    if (p->item_count == cap) { cap = cap ? cap * 2 : 256; p->items = realloc(p->items, cap * sizeof *p->items); }
    px_pkg_item *it = &p->items[p->item_count++];
    snprintf(it->path, sizeof it->path, "%s", path);
    it->inode = ino; it->type = type;
    it->size = type == PX_PFS_FILE && ino < p->inode_count ? p->inodes[ino].size : 0;
}

static int walk(px_pkg *p, uint32_t ino, const char *prefix, int depth) {
    if (depth > 32) return -1;
    dent *d; int n;
    if (read_dir(p, ino, &d, &n)) return -1;
    for (int i = 0; i < n; ++i) {
        if (d[i].type == 4 || d[i].type == 5) continue;
        char rel[512];
        if (*prefix) snprintf(rel, sizeof rel, "%s/%s", prefix, d[i].name); else snprintf(rel, sizeof rel, "%s", d[i].name);
        add_item(p, rel, (uint32_t)d[i].ino, d[i].type);
        if (d[i].type == PX_PFS_DIR && walk(p, (uint32_t)d[i].ino, rel, depth + 1)) { free(d); return -1; }
    }
    free(d);
    return 0;
}

int px_pkg_load_fs(px_pkg *p, char *err, size_t errsz) {
    uint8_t *h;
    if (read_blocks(p, 0, 1, &h)) FAIL("내부 PFS를 읽지 못했어요");
    uint16_t mode = le16(h + 0x1C);
    int32_t fs_block = (int32_t)le32(h + 0x20);
    int64_t dinode_count = (int64_t)le64(h + 0x30), dinode_blocks = (int64_t)le64(h + 0x40);
    p->superroot = (int64_t)le64(h + 0x48);
    free(h);
    if ((uint64_t)fs_block != p->block_size) FAIL("PFS 블록 크기가 달라요");
    if (mode & 3) FAIL("지원하지 않는 PFS 형식");
    if (dinode_blocks <= 0 || dinode_blocks > 4096) FAIL("PFS inode 정보가 이상해요");
    uint8_t *data;
    if (read_blocks(p, 1, (uint64_t)dinode_blocks, &data)) FAIL("PFS inode를 읽지 못했어요");
    uint32_t cap = 0;
    for (int64_t b = 0; b < dinode_blocks; ++b) {
        const uint8_t *blk = data + b * p->block_size;
        for (uint64_t pos = 0; pos + INODE_SIZE <= p->block_size; pos += INODE_SIZE) {
            uint16_t m = le16(blk + pos);
            if (!m) break;
            if (p->inode_count == cap) { cap = cap ? cap * 2 : 1024; p->inodes = realloc(p->inodes, cap * sizeof *p->inodes); }
            px_pfs_inode *in = &p->inodes[p->inode_count++];
            in->mode = m; in->flags = le32(blk + pos + 4); in->size = le64(blk + pos + 8);
            in->blocks = le32(blk + pos + 0x60); in->loc = le32(blk + pos + 0x64);
        }
    }
    free(data);
    if ((int64_t)p->inode_count < dinode_count) FAIL("inode 수가 모자라요");
    dent *root; int n;
    if (p->superroot < 0 || read_dir(p, (uint32_t)p->superroot, &root, &n)) FAIL("PFS 루트를 읽지 못했어요");
    int32_t uroot = -1;
    for (int i = 0; i < n; ++i) if (!strcmp(root[i].name, "uroot")) uroot = root[i].ino;
    free(root);
    if (uroot < 0) FAIL("PFS에 uroot가 없어요");
    p->item_count = 0;
    if (walk(p, (uint32_t)uroot, "", 0)) FAIL("폴더 목록을 읽지 못했어요");
    for (uint32_t i = 0; i < p->item_count; ++i)
        if (p->items[i].type == PX_PFS_FILE && (p->inodes[p->items[i].inode].flags & 1))
            FAIL("PFS 압축 파일은 아직 지원하지 않아요: %s", p->items[i].path);
    return 0;
}

int px_pkg_read_file(px_pkg *p, uint32_t inode, uint64_t offset, void *buf, size_t len) {
    if (inode >= p->inode_count) return -1;
    px_pfs_inode *n = &p->inodes[inode];
    if (offset + len > n->size) return -1;
    uint8_t *out = buf;
    while (len) {
        uint64_t rel = offset / p->block_size, within = offset % p->block_size;
        int64_t b = (int64_t)n->loc + (int64_t)rel;
        size_t take = (size_t)(p->block_size - within);
        if (take > len) take = len;
        if (within == 0 && take == p->block_size) {
            if (read_block(p, (uint64_t)b, out)) return -1;
        } else {
            if (p->cache_block != b) {
                if (read_block(p, (uint64_t)b, p->cache)) { p->cache_block = -1; return -1; }
                p->cache_block = b;
            }
            memcpy(out, p->cache + within, take);
        }
        out += take; offset += take; len -= take;
    }
    return 0;
}

/* ---------------- the same reads in stages (pipe.h) ---------------- */
int px_pkg_plan(px_pkg *p, uint32_t inode, uint64_t offset, uint8_t *dst, size_t len, px_slot *s) {
    if (!len) return 0;
    if (inode >= p->inode_count) return -1;
    const px_pfs_inode *n = &p->inodes[inode];
    if (offset + len > n->size) return -1;
    if (p->raw_fd < 0) return 1;
    const uint64_t first = (uint64_t)n->loc + offset / p->block_size, last = (uint64_t)n->loc + (offset + len - 1) / p->block_size;
    if (last >= p->num_blocks) return -1;
    for (uint64_t b = first; b <= last; ++b)
        if (p->sector_map[b + 1] < p->sector_map[b] || p->sector_map[b + 1] - p->sector_map[b] > p->block_size) return -1;
    const uint64_t start = (p->pfsc_offset + p->sector_map[first]) & ~(uint64_t)(XTS_SECTOR - 1);
    const uint64_t end = (p->pfsc_offset + p->sector_map[last + 1] + XTS_SECTOR - 1) & ~(uint64_t)(XTS_SECTOR - 1);
    /* right behind, or sharing a sector with, what is already to be read: one stretch */
    px_extent *e = s->next ? &s->ext[s->next - 1] : NULL;
    if (e && e->pkg == p && start >= e->start && start <= e->end) {
        const uint64_t more = end > e->end ? end - e->end : 0;
        if (more > s->raw_cap - s->raw_used) return 1;
        e->end += more; s->raw_used += (size_t)more;
    } else {
        if (end - start > s->raw_cap - s->raw_used) return 1;
        e = px_slot_extent(s);
        if (!e) return 1;
        e->pkg = p; e->start = start; e->end = end; e->raw = s->raw_used;
        s->raw_used += (size_t)(end - start);
    }
    px_part *t = px_slot_part(s);
    if (!t) return 1; /* read for nothing, then read the other way: right all the same */
    t->pkg = p; t->dst = dst; t->len = len; t->block = first; t->within = (size_t)(offset % p->block_size); t->extent = s->next - 1;
    return 0;
}

int px_slot_fetch(px_slot *s) {
#ifdef _WIN32
    return s->next ? -1 : 0;
#else
    for (int i = 0; i < s->next; ++i) {
        const px_extent *e = &s->ext[i];
        uint64_t at = e->pkg->pfs_offset + e->start;
        size_t left = (size_t)(e->end - e->start);
        uint8_t *to = s->raw + e->raw;
#ifdef __SWITCH__
        if (lseek(e->pkg->raw_fd, (off_t)at, SEEK_SET) < 0) return -1;
#endif
        while (left) {
            const size_t want = left < (1u << 20) ? left : 1u << 20;
#ifdef __SWITCH__
            const ssize_t got = read(e->pkg->raw_fd, to, want);
#else
            const ssize_t got = pread(e->pkg->raw_fd, to, want, (off_t)at);
#endif
            if (got <= 0) return -1;
            to += got; at += (uint64_t)got; left -= (size_t)got;
        }
    }
    return 0;
#endif
}

/* One block into `out` (a whole block, zero padded). */
static int unpack_block(const px_pkg *p, uint64_t b, const uint8_t *in, uint8_t *out, px_worker *w) {
    const size_t clen = (size_t)(p->sector_map[b + 1] - p->sector_map[b]);
    if (clen == p->block_size) { memcpy(out, in, clen); return 0; }
    z_stream *z = &w->z;
    if (inflateReset(z) != Z_OK) return -1;
    z->next_in = (Bytef *)in; z->avail_in = (uInt)clen;
    z->next_out = out; z->avail_out = (uInt)p->block_size;
    if (inflate(z, Z_FINISH) != Z_STREAM_END) return -1;
    memset(out + (p->block_size - z->avail_out), 0, z->avail_out);
    return 0;
}

int px_slot_decode(px_slot *s, px_worker *w) {
    for (int i = 0; i < s->next; ++i) {
        const px_extent *e = &s->ext[i];
        px_aes128_xts(e->pkg->data_key, e->pkg->tweak_key, e->start / XTS_SECTOR, XTS_SECTOR, s->raw + e->raw,
                      (size_t)(e->end - e->start), 0, 0);
    }
    for (int i = 0; i < s->nparts; ++i) {
        const px_part *t = &s->part[i];
        if (t->src) { memcpy(t->dst, t->src, t->len); continue; }
        const px_pkg *p = t->pkg;
        const px_extent *e = &s->ext[t->extent];
        uint8_t *dst = t->dst;
        size_t left = t->len, within = t->within;
        for (uint64_t b = t->block; left; ++b, within = 0) {
            const uint8_t *in = s->raw + e->raw + (size_t)(p->pfsc_offset + p->sector_map[b] - e->start);
            const size_t whole = (size_t)p->block_size, take = whole - within < left ? whole - within : left;
            if (take == whole) {
                if (unpack_block(p, b, in, dst, w)) return -1;
            } else {
                if (w->block_size < whole) {
                    uint8_t *n = realloc(w->block, whole);
                    if (!n) return -1;
                    w->block = n; w->block_size = whole;
                }
                if (unpack_block(p, b, in, w->block, w)) return -1;
                memcpy(dst, w->block + within, take);
            }
            dst += take; left -= take;
        }
    }
    return 0;
}
