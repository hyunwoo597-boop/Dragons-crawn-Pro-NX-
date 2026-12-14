#include "ps4mod.h"
#include "lang.h"
#include "px_crypto.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FAIL(...) do { if (err) px_errf(err, errsz, __VA_ARGS__); px_module_free(m); return -1; } while (0)

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t le64(const uint8_t *p) { return (uint64_t)le32(p) | (uint64_t)le32(p + 4) << 32; }

static const char k_alpha[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-";

static void encode_id(uint64_t v, char *out) {
    char tmp[16]; int n = 0;
    tmp[n++] = k_alpha[v & 63]; v >>= 6;
    while (v) { tmp[n++] = k_alpha[v & 63]; v >>= 6; }
    for (int i = 0; i < n; ++i) out[i] = tmp[n - 1 - i];
    out[n] = 0;
}

/* Minimal SHA-1 for NIDs. */
static void sha1(const uint8_t *msg, size_t len, uint8_t out[20]) {
    uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    size_t total = ((len + 8) / 64 + 1) * 64;
    uint8_t *b = calloc(1, total);
    memcpy(b, msg, len); b[len] = 0x80;
    uint64_t bits = (uint64_t)len * 8;
    for (int i = 0; i < 8; ++i) b[total - 1 - i] = (uint8_t)(bits >> (8 * i));
    for (size_t c = 0; c < total; c += 64) {
        uint32_t w[80];
        for (int i = 0; i < 16; ++i) w[i] = (uint32_t)b[c + 4 * i] << 24 | (uint32_t)b[c + 4 * i + 1] << 16 | (uint32_t)b[c + 4 * i + 2] << 8 | b[c + 4 * i + 3];
        for (int i = 16; i < 80; ++i) { uint32_t x = w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16]; w[i] = x << 1 | x >> 31; }
        uint32_t a = h[0], bb = h[1], cc = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            uint32_t f, k;
            if (i < 20) { f = (bb & cc) | (~bb & d); k = 0x5A827999; }
            else if (i < 40) { f = bb ^ cc ^ d; k = 0x6ED9EBA1; }
            else if (i < 60) { f = (bb & cc) | (bb & d) | (cc & d); k = 0x8F1BBCDC; }
            else { f = bb ^ cc ^ d; k = 0xCA62C1D6; }
            uint32_t t = (a << 5 | a >> 27) + f + e + k + w[i];
            e = d; d = cc; cc = bb << 30 | bb >> 2; bb = a; a = t;
        }
        h[0] += a; h[1] += bb; h[2] += cc; h[3] += d; h[4] += e;
    }
    free(b);
    for (int i = 0; i < 5; ++i) for (int j = 0; j < 4; ++j) out[4 * i + j] = (uint8_t)(h[i] >> (24 - 8 * j));
}

void px_nid(const char *name, char out[12]) {
    static const uint8_t salt[16] = {0x51,0x8d,0x64,0xa6,0x35,0xde,0xd8,0xc1,0xe6,0xb0,0x39,0xb1,0xc3,0xe5,0x52,0x30};
    size_t n = strlen(name);
    uint8_t *buf = malloc(n + 16), dg[20], b[9] = {0};
    memcpy(buf, name, n); memcpy(buf + n, salt, 16);
    sha1(buf, n + 16, dg); free(buf);
    for (int i = 0; i < 8; ++i) b[i] = dg[7 - i];
    /* base64 of 8 bytes -> 11 chars, alphabet with '+' and '-' */
    uint64_t v = 0; int bits = 0, o = 0;
    for (int i = 0; i < 8; ++i) {
        v = v << 8 | b[i]; bits += 8;
        while (bits >= 6) { bits -= 6; out[o++] = k_alpha[(v >> bits) & 63]; }
    }
    if (bits) out[o++] = k_alpha[(v << (6 - bits)) & 63];
    out[o] = 0;
}

void px_module_free(px_module *m) {
    free(m->elf); free(m->ph); free(m->dyn); free(m->syms); free(m->relocs);
    memset(m, 0, sizeof *m);
}

uint64_t px_module_tag(const px_module *m, uint64_t tag, uint64_t fallback) {
    for (int i = 0; i < m->dyn_count; ++i) if (m->dyn[i].tag == tag) return m->dyn[i].value;
    return fallback;
}

const px_phdr *px_module_find_ph(const px_module *m, uint32_t type) {
    for (int i = 0; i < m->phnum; ++i) if (m->ph[i].type == type) return &m->ph[i];
    return NULL;
}

typedef struct { char key[16]; char name[64]; uint32_t ver; } idrec;

int px_module_load(px_module *m, const uint8_t *data, size_t size, char *err, size_t errsz) {
    memset(m, 0, sizeof *m);
    px_sha256(data, size, m->sha256);
    if (size < 32 || memcmp(data, "O\x15=\x1d", 4)) FAIL("PS4 SELF 파일이 아니에요");
    uint16_t count = le16(data + 24);
    size_t base = 32 + (size_t)count * 32;
    if (base + 64 > size) FAIL("SELF 헤더가 잘렸어요");
    const uint8_t *eh = data + base;
    if (memcmp(eh, "\x7f" "ELF\x02\x01\x01", 7) || le16(eh + 18) != 62) FAIL("x86-64 ELF가 아니에요");
    m->entry = le64(eh + 24);
    uint64_t phoff = le64(eh + 32);
    uint16_t phentsize = le16(eh + 54), phnum = le16(eh + 56);
    if (phentsize != 56 || !phnum) FAIL("프로그램 헤더가 이상해요");
    if (base + phoff + (size_t)phnum * 56 > size) FAIL("프로그램 헤더가 잘렸어요");
    m->phnum = phnum;
    m->ph = calloc(phnum, sizeof *m->ph);
    uint64_t end = 0;
    for (int i = 0; i < phnum; ++i) {
        const uint8_t *q = eh + phoff + (size_t)i * 56;
        px_phdr *p = &m->ph[i];
        p->type = le32(q); p->flags = le32(q + 4); p->offset = le64(q + 8); p->vaddr = le64(q + 16);
        p->paddr = le64(q + 24); p->filesz = le64(q + 32); p->memsz = le64(q + 40); p->align = le64(q + 48);
        if (p->offset + p->filesz > end) end = p->offset + p->filesz;
    }
    if (end > PX_MAX_IMAGE) FAIL("이미지가 512MiB를 넘어요");
    size_t header_end = (size_t)(phoff + (uint64_t)phnum * 56);
    if (end < header_end) end = header_end;
    m->elf_size = (size_t)end;
    m->elf = calloc(1, m->elf_size);
    if (!m->elf) FAIL("메모리가 부족해요");
    memcpy(m->elf, eh, header_end);
    uint64_t (*cov)[2] = calloc(count + 1, sizeof *cov);
    int ncov = 0;
    cov[ncov][0] = 0; cov[ncov][1] = header_end; ++ncov;
    for (int i = 0; i < count; ++i) {
        const uint8_t *s = data + 32 + (size_t)i * 32;
        uint64_t flags = le64(s), off = le64(s + 8), sz = le64(s + 16), mem = le64(s + 24);
        if (!(flags & 0x800)) continue;
        if (flags & 10) { free(cov); FAIL("암호화된 SELF예요. 복호화 덤프가 필요해요"); }
        uint32_t index = (uint32_t)(flags >> 20) & 4095;
        if (index >= phnum) { free(cov); FAIL("SELF 세그먼트 번호가 이상해요"); }
        px_phdr *p = &m->ph[index];
        if (sz != p->filesz || sz != mem || off + sz > size || p->offset + sz > m->elf_size) { free(cov); FAIL("SELF 세그먼트 배치가 이상해요"); }
        memcpy(m->elf + p->offset, data + off, sz);
        cov[ncov][0] = p->offset; cov[ncov][1] = p->offset + sz; ++ncov;
    }
    for (int i = 0; i < phnum; ++i) {
        px_phdr *p = &m->ph[i];
        if (!p->filesz) continue;
        int ok = 0;
        for (int c = 0; c < ncov; ++c) if (cov[c][0] <= p->offset && p->offset + p->filesz <= cov[c][1]) ok = 1;
        if (!ok && (p->type == PX_PT_LOAD || p->type == PX_PT_DYNAMIC || p->type == PX_PT_SCE_PROCPARAM || p->type == PX_PT_SCE_RELRO)) {
            free(cov); FAIL("필수 세그먼트 %d가 없어요", i);
        }
    }
    free(cov);

    const px_phdr *dp = px_module_find_ph(m, PX_PT_DYNAMIC), *lp = px_module_find_ph(m, PX_PT_SCE_DYNLIBDATA);
    if (!dp || !lp) FAIL("동적 링크 정보가 없어요");
    int cap = (int)(dp->filesz / 16);
    m->dyn = calloc(cap ? cap : 1, sizeof *m->dyn);
    for (uint64_t pos = dp->offset; pos + 16 <= dp->offset + dp->filesz; pos += 16) {
        uint64_t tag = le64(m->elf + pos), val = le64(m->elf + pos + 8);
        if (!tag) break;
        m->dyn[m->dyn_count].tag = tag; m->dyn[m->dyn_count].value = val; ++m->dyn_count;
    }
    const uint8_t *blob = m->elf + lp->offset;
    uint64_t blen = lp->filesz;
    uint64_t stroff = px_module_tag(m, 0x61000035, ~0ull), strsz = px_module_tag(m, 0x61000037, 0);
    if (stroff == ~0ull || stroff + strsz > blen) FAIL("문자열 표가 없어요");
    const char *strings = (const char *)blob + stroff;
#define STR(o) ((o) < strsz && memchr(strings + (o), 0, strsz - (o)) ? strings + (o) : NULL)
    idrec libs[256], mods[256]; int nl = 0, nm = 0;
    for (int i = 0; i < m->dyn_count; ++i) {
        uint64_t t = m->dyn[i].tag, v = m->dyn[i].value;
        idrec *tab = NULL; int *n = NULL;
        if (t == 0x61000013 || t == 0x61000015) { tab = libs; n = &nl; }
        else if (t == 0x6100000d || t == 0x6100000f) { tab = mods; n = &nm; }
        if (!tab || *n >= 256) continue;
        const char *s = STR(v & 0xffffffff);
        if (!s) FAIL("모듈 이름을 읽지 못했어요");
        idrec r; encode_id(v >> 48, r.key);
        snprintf(r.name, sizeof r.name, "%s", s); r.ver = (uint32_t)((v >> 32) & 65535);
        int dup = 0;
        for (int k = 0; k < *n; ++k) if (!strcmp(tab[k].key, r.key)) {
            dup = 1;
            if (strcmp(tab[k].name, r.name) || tab[k].ver != r.ver) FAIL("모듈/라이브러리 ID가 충돌해요");
        }
        if (!dup) tab[(*n)++] = r;
    }
    uint64_t symoff = px_module_tag(m, 0x61000039, ~0ull), symsz = px_module_tag(m, 0x6100003f, 0);
    if (symoff == ~0ull || symoff + symsz > blen) FAIL("심볼 표가 없어요");
    m->sym_count = (int)(symsz / 24);
    m->syms = calloc(m->sym_count ? m->sym_count : 1, sizeof *m->syms);
    for (int i = 0; i < m->sym_count; ++i) {
        const uint8_t *q = blob + symoff + (size_t)i * 24;
        px_sym *s = &m->syms[i];
        const char *nm_ = STR(le32(q));
        if (!nm_) FAIL("심볼 이름을 읽지 못했어요");
        snprintf(s->name, sizeof s->name, "%s", nm_);
        s->type = q[4] & 15; s->binding = q[4] >> 4; s->section = le16(q + 6);
        s->value = le64(q + 8); s->size = le64(q + 16);
        char *h1 = strchr(s->name, '#'), *h2 = h1 ? strchr(h1 + 1, '#') : NULL;
        if (h1 && h2 && !strchr(h2 + 1, '#')) {
            char lk[16] = {0}, mk[16] = {0};
            size_t nl1 = (size_t)(h1 - s->name), ll = (size_t)(h2 - h1 - 1);
            if (nl1 < sizeof s->nid && ll < sizeof lk && strlen(h2 + 1) < sizeof mk) {
                memcpy(s->nid, s->name, nl1); s->nid[nl1] = 0;
                memcpy(lk, h1 + 1, ll); snprintf(mk, sizeof mk, "%s", h2 + 1);
                int li = -1, mi = -1;
                for (int k = 0; k < nl; ++k) if (!strcmp(libs[k].key, lk)) li = k;
                for (int k = 0; k < nm; ++k) if (!strcmp(mods[k].key, mk)) mi = k;
                if (li < 0 || mi < 0) FAIL("심볼의 라이브러리를 찾지 못했어요");
                snprintf(s->lib, sizeof s->lib, "%s", libs[li].name); s->lib_ver = libs[li].ver;
                snprintf(s->mod, sizeof s->mod, "%s", mods[mi].name);
                s->has_identity = 1;
            }
        }
    }
    static const uint64_t rt[2][2] = {{0x61000029, 0x6100002d}, {0x6100002f, 0x61000031}};
    int rcap = 0;
    for (int t = 0; t < 2; ++t) {
        uint64_t ro = px_module_tag(m, rt[t][0], ~0ull), rs = px_module_tag(m, rt[t][1], 0);
        if (ro == ~0ull) { if (rs) FAIL("재배치 표가 없어요"); continue; }
        if (ro + rs > blen || rs % 24) FAIL("재배치 표 크기가 이상해요");
        rcap += (int)(rs / 24);
        m->relocs = realloc(m->relocs, (rcap ? rcap : 1) * sizeof *m->relocs);
        for (uint64_t pos = 0; pos < rs; pos += 24) {
            const uint8_t *q = blob + ro + pos;
            px_reloc *r = &m->relocs[m->reloc_count++];
            uint64_t info = le64(q + 8);
            r->target = le64(q); r->kind = (uint32_t)(info & 0xffffffff); r->sym = (uint32_t)(info >> 32);
            r->addend = (int64_t)le64(q + 16);
        }
    }
    for (int i = 0; i < m->dyn_count && m->needed_count < 32; ++i)
        if (m->dyn[i].tag == 1) {
            const char *s = STR(m->dyn[i].value);
            if (s) snprintf(m->needed[m->needed_count++], 64, "%s", s);
        }
#undef STR
    return 0;
}
