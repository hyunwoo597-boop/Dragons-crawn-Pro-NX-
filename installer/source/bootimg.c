#include "bootimg.h"
#include "lang.h"
#include "ps4mod.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KIND_CODE 1
#define KIND_DATA 2

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static void put64(uint8_t *p, uint64_t v) { for (int i = 0; i < 8; ++i) p[i] = (uint8_t)(v >> (8 * i)); }

int px_sfo_get(const uint8_t *d, size_t size, const char *key, char *str, size_t strsz, uint32_t *num) {
    if (size < 20 || memcmp(d, "\0PSF", 4)) return 0;
    uint32_t keys = le32(d + 8), vals = le32(d + 12), count = le32(d + 16);
    for (uint32_t i = 0; i < count && 20 + (i + 1) * 16 <= size; ++i) {
        const uint8_t *e = d + 20 + i * 16;
        uint16_t ko = le16(e), fmt = le16(e + 2);
        uint32_t len = le32(e + 4), off = le32(e + 12);
        if (keys + ko >= size || vals + off + len > size) continue;
        if (strncmp((const char *)d + keys + ko, key, size - keys - ko)) continue;
        if (fmt == 0x404) { if (num) *num = le32(d + vals + off); if (str && strsz) snprintf(str, strsz, "%u", le32(d + vals + off)); }
        else if (str && strsz) {
            size_t n = len < strsz - 1 ? len : strsz - 1;
            memcpy(str, d + vals + off, n); str[n] = 0;
        }
        return 1;
    }
    return 0;
}

int px_content_build(const uint8_t *sfo, size_t sfo_size, uint8_t out[28]) {
    memcpy(out, "DCPCONT1", 8);
    uint32_t v = 3;
    memcpy(out + 8, &v, 4);
    for (int i = 1; i <= 4; ++i) {
        char k[32]; uint32_t n = 0;
        snprintf(k, sizeof k, "USER_DEFINED_PARAM_%d", i);
        px_sfo_get(sfo, sfo_size, k, NULL, 0, &n);
        memcpy(out + 8 + 4 * i, &n, 4);
    }
    return 0;
}

/* ---- dynamic arrays ---- */
typedef struct { uint64_t a, b, c; } seg3;
typedef struct { uint64_t target; uint64_t kind; int64_t idx_or_value; int64_t addend; } reloc4;
typedef struct { char nid[16], lib[64], mod[64]; uint32_t ver; } ident;
typedef struct { ident id; uint64_t value; int kind; } export_t;
typedef struct { uint64_t base, size, init, tls_address, tls_memsz, tls_filesz, tls_module; } modrow;

#define VEC(T) struct { T *v; size_t n, cap; }
#define PUSH(vec, x) do { if ((vec).n == (vec).cap) { (vec).cap = (vec).cap ? (vec).cap * 2 : 256; (vec).v = realloc((vec).v, (vec).cap * sizeof *(vec).v); } (vec).v[(vec).n++] = (x); } while (0)

static int ident_eq(const ident *a, const ident *b) {
    return !strcmp(a->nid, b->nid) && !strcmp(a->lib, b->lib) && a->ver == b->ver && !strcmp(a->mod, b->mod);
}
static ident make_ident(const px_sym *s) {
    ident i; memset(&i, 0, sizeof i);
    snprintf(i.nid, sizeof i.nid, "%s", s->nid); snprintf(i.lib, sizeof i.lib, "%s", s->lib);
    snprintf(i.mod, sizeof i.mod, "%s", s->mod); i.ver = s->lib_ver;
    return i;
}

typedef struct {
    VEC(ident) imported;
    /* simple open hash over imported identities */
    int32_t *slots; size_t nslots;
} imports_t;

static uint64_t ident_hash(const ident *i) {
    uint64_t h = 1469598103934665603ull;
    for (const char *s = i->nid; *s; ++s) h = (h ^ (uint8_t)*s) * 1099511628211ull;
    for (const char *s = i->lib; *s; ++s) h = (h ^ (uint8_t)*s) * 1099511628211ull;
    for (const char *s = i->mod; *s; ++s) h = (h ^ (uint8_t)*s) * 1099511628211ull;
    return h ^ i->ver;
}
static size_t import_index(imports_t *t, const ident *id) {
    if (!t->slots) { t->nslots = 1 << 16; t->slots = malloc(t->nslots * sizeof *t->slots); memset(t->slots, -1, t->nslots * sizeof *t->slots); }
    size_t h = (size_t)ident_hash(id) & (t->nslots - 1);
    while (t->slots[h] >= 0) {
        if (ident_eq(&t->imported.v[t->slots[h]], id)) return (size_t)t->slots[h];
        h = (h + 1) & (t->nslots - 1);
    }
    if (t->imported.n >= t->nslots / 2) return (size_t)-1;
    t->slots[h] = (int32_t)t->imported.n;
    PUSH(t->imported, *id);
    return t->imported.n - 1;
}

static int mapped(const px_module *m, uint64_t addr, uint64_t len) {
    for (int i = 0; i < m->phnum; ++i) {
        const px_phdr *p = &m->ph[i];
        if ((p->type == PX_PT_LOAD || p->type == PX_PT_SCE_RELRO) && p->vaddr <= addr && addr + len <= p->vaddr + p->memsz) return 1;
    }
    return 0;
}

static size_t patch_fs_loads(uint8_t *image, const px_module *m, uint64_t base) {
    static const uint8_t pat[9] = {0x64, 0x48, 0x8b, 0x04, 0x25, 0, 0, 0, 0};
    size_t patched = 0;
    for (int i = 0; i < m->phnum; ++i) {
        const px_phdr *p = &m->ph[i];
        if (p->type != PX_PT_LOAD || !(p->flags & 1) || p->filesz < 9) continue;
        uint8_t *s = image + base + p->vaddr, *e = s + p->filesz;
        for (uint8_t *q = s; q + 9 <= e; ) {
            if (*q == 0x64 && !memcmp(q, pat, 9)) { *q = 0x65; ++patched; q += 9; } else ++q;
        }
    }
    return patched;
}

static int libc_init_env_is_ret(const px_module *libc) {
    char want[12]; px_nid("_init_env", want);
    for (int i = 0; i < libc->sym_count; ++i) {
        const px_sym *s = &libc->syms[i];
        if (!s->has_identity || strcmp(s->nid, want) || !s->section || s->type != 2) continue;
        for (int k = 0; k < libc->phnum; ++k) {
            const px_phdr *p = &libc->ph[k];
            if (p->type == PX_PT_LOAD && (p->flags & 1) && p->vaddr <= s->value && s->value < p->vaddr + p->filesz) {
                uint64_t off = p->offset + s->value - p->vaddr;
                return s->size == 1 && off < libc->elf_size && libc->elf[off] == 0xc3;
            }
        }
    }
    return 0;
}

#define FAIL(...) do { if (err) px_errf(err, errsz, __VA_ARGS__); goto fail; } while (0)

int px_boot_build(const uint8_t *eboot, size_t eboot_size, const px_module_file *mods, int mod_count,
                  uint8_t **out, size_t *out_size, px_boot_report *rep, char *err, size_t errsz) {
    px_module main; memset(&main, 0, sizeof main);
    px_module *ms = calloc(mod_count ? mod_count : 1, sizeof *ms);
    uint8_t *image = NULL; size_t image_cap = 0, image_len = 0;
    VEC(seg3) segs = {0}; VEC(reloc4) relocs = {0}; VEC(export_t) exports = {0}; VEC(modrow) table = {0};
    imports_t imp; memset(&imp, 0, sizeof imp);
    VEC(seg3) bindings = {0};
    char **unresolved = NULL; int nunres = 0;
    memset(rep, 0, sizeof *rep);
    *out = NULL; *out_size = 0;

    if (px_module_load(&main, eboot, eboot_size, err, errsz)) goto fail;
    if (mod_count < 1 || strcmp(mods[0].name, "libc.prx")) FAIL("sce_module/libc.prx가 필요해요");
    for (int i = 0; i < mod_count; ++i) {
        char e2[200];
        if (px_module_load(&ms[i], mods[i].data, mods[i].size, e2, sizeof e2)) FAIL("%s: %s", mods[i].name, e2);
    }
    int init_env_ret = libc_init_env_is_ret(&ms[0]);

    /* map eboot */
    uint64_t size = 0;
    for (int i = 0; i < main.phnum; ++i) {
        const px_phdr *p = &main.ph[i];
        if ((p->type == PX_PT_LOAD || p->type == PX_PT_SCE_RELRO) && p->vaddr + p->memsz > size) size = p->vaddr + p->memsz;
    }
    if (size > PX_MAX_IMAGE || !mapped(&main, main.entry, 1)) FAIL("메모리 이미지가 이상해요");
    image_cap = (size_t)size + (4u << 20);
    image = calloc(1, image_cap);
    if (!image) FAIL("메모리가 부족해요 (%llu MiB)", (unsigned long long)(image_cap >> 20));
    image_len = (size_t)size;
    for (int i = 0; i < main.phnum; ++i) {
        const px_phdr *p = &main.ph[i];
        if (p->type != PX_PT_LOAD && p->type != PX_PT_SCE_RELRO) continue;
        if (p->filesz > p->memsz || p->offset + p->filesz > main.elf_size) FAIL("세그먼트 크기가 이상해요");
        memcpy(image + p->vaddr, main.elf + p->offset, p->filesz);
        seg3 s = {p->vaddr, p->memsz, p->flags}; PUSH(segs, s);
    }
    for (int i = 0; i < main.reloc_count; ++i) {
        px_reloc *r = &main.relocs[i];
        if (!mapped(&main, r->target, 8)) FAIL("재배치 위치가 이미지 밖이에요: %#llx", (unsigned long long)r->target);
        if (r->kind == 8) { reloc4 x = {r->target, 0, r->addend, 0}; PUSH(relocs, x); }
        else if (r->kind == 1 || r->kind == 6 || r->kind == 7) {
            if (r->sym >= (uint32_t)main.sym_count) FAIL("재배치 심볼 번호가 이상해요");
            px_sym *s = &main.syms[r->sym];
            if (s->section) {
                if (s->section == 0xfff1) put64(image + r->target, s->value + (uint64_t)r->addend);
                else { reloc4 x = {r->target, 0, (int64_t)(s->value + (uint64_t)r->addend), 0}; PUSH(relocs, x); }
            } else {
                if (!s->has_identity) FAIL("연결할 수 없는 가져오기: %s", s->name);
                ident id = make_ident(s);
                size_t idx = import_index(&imp, &id);
                if (idx == (size_t)-1) FAIL("가져오기가 너무 많아요");
                int rk = s->type == 1 ? KIND_DATA : KIND_CODE;
                if ((rk == KIND_CODE && r->addend) || r->addend < 0 || r->addend >= 4096) FAIL("지원하지 않는 가져오기 addend");
                reloc4 x = {r->target, (uint64_t)rk, (int64_t)idx, r->addend}; PUSH(relocs, x);
            }
        } else FAIL("지원하지 않는 재배치 종류 %u", r->kind);
    }
    uint64_t eboot_image = image_len;

    /* link modules */
    uint64_t base = (image_len + 65535) & ~(uint64_t)65535;
    patch_fs_loads(image, &main, 0);
    uint64_t tls_module = 2;
    for (int mi = 0; mi < mod_count; ++mi) {
        px_module *m = &ms[mi];
        uint64_t modsize = 0;
        for (int i = 0; i < m->phnum; ++i) {
            const px_phdr *p = &m->ph[i];
            if ((p->type == PX_PT_LOAD || p->type == PX_PT_SCE_RELRO) && p->vaddr + p->memsz > modsize) modsize = p->vaddr + p->memsz;
        }
        if (base + modsize > PX_MAX_IMAGE) FAIL("연결된 이미지가 512MiB를 넘어요");
        if (base + modsize > image_cap) {
            size_t nc = (size_t)(base + modsize) + (4u << 20);
            uint8_t *ni = realloc(image, nc);
            if (!ni) FAIL("메모리가 부족해요");
            memset(ni + image_cap, 0, nc - image_cap);
            image = ni; image_cap = nc;
        }
        image_len = (size_t)(base + modsize);
        for (int i = 0; i < m->phnum; ++i) {
            const px_phdr *p = &m->ph[i];
            if (p->type != PX_PT_LOAD && p->type != PX_PT_SCE_RELRO) continue;
            if (p->filesz > p->memsz || p->offset + p->filesz > m->elf_size) FAIL("%s: 세그먼트 크기가 이상해요", mods[mi].name);
            memcpy(image + base + p->vaddr, m->elf + p->offset, p->filesz);
            seg3 s = {base + p->vaddr, p->memsz, p->flags}; PUSH(segs, s);
        }
        const px_phdr *tls = px_module_find_ph(m, PX_PT_TLS);
        uint64_t module_id = 0;
        if (tls) {
            if (tls->filesz > tls->memsz || !mapped(m, tls->vaddr, tls->memsz)) FAIL("%s: TLS 배치가 이상해요", mods[mi].name);
            module_id = tls_module++;
        }
        for (int i = 0; i < m->reloc_count; ++i) {
            px_reloc *r = &m->relocs[i];
            if (!mapped(m, r->target, 8)) FAIL("%s: 재배치 위치가 밖이에요", mods[mi].name);
            uint64_t target = r->target + base;
            if (r->kind == 8) { reloc4 x = {target, 0, (int64_t)(base + (uint64_t)r->addend), 0}; PUSH(relocs, x); }
            else if (r->kind == 16) {
                if (r->sym >= (uint32_t)m->sym_count) FAIL("%s: 심볼 번호", mods[mi].name);
                px_sym *s = &m->syms[r->sym];
                if (s->name[0] || s->type != 3 || r->addend || !module_id) FAIL("%s: 지원하지 않는 TLS 재배치", mods[mi].name);
                put64(image + target, module_id);
            } else if (r->kind == 1 || r->kind == 6 || r->kind == 7) {
                if (r->sym >= (uint32_t)m->sym_count) FAIL("%s: 심볼 번호", mods[mi].name);
                px_sym *s = &m->syms[r->sym];
                if (s->section) {
                    if (s->section == 0xfff1) put64(image + target, s->value + (uint64_t)r->addend);
                    else { reloc4 x = {target, 0, (int64_t)(base + s->value + (uint64_t)r->addend), 0}; PUSH(relocs, x); }
                } else if (!s->has_identity && s->binding == 2) {
                    put64(image + target, 0);
                } else {
                    if (!s->has_identity) FAIL("%s: 연결할 수 없는 가져오기 %s", mods[mi].name, s->name);
                    int rk = s->type == 1 ? KIND_DATA : KIND_CODE;
                    if ((rk == KIND_CODE && r->addend) || r->addend < 0 || r->addend >= 4096) FAIL("%s: addend", mods[mi].name);
                    ident id = make_ident(s);
                    size_t idx = import_index(&imp, &id);
                    if (idx == (size_t)-1) FAIL("가져오기가 너무 많아요");
                    reloc4 x = {target, (uint64_t)rk, (int64_t)idx, r->addend}; PUSH(relocs, x);
                }
            } else FAIL("%s: 재배치 종류 %u", mods[mi].name, r->kind);
        }
        for (int i = 0; i < m->sym_count; ++i) {
            px_sym *s = &m->syms[i];
            if (s->section && (s->binding == 1 || s->binding == 2) && s->has_identity && (s->type == 1 || s->type == 2)) {
                if (!mapped(m, s->value, s->size ? s->size : 1)) FAIL("%s: 내보내기 위치가 이상해요", mods[mi].name);
                ident id = make_ident(s);
                for (size_t k = 0; k < exports.n; ++k) if (ident_eq(&exports.v[k].id, &id)) FAIL("%s: 내보내기가 겹쳐요", mods[mi].name);
                export_t ex = {id, base + s->value, s->type == 1 ? KIND_DATA : KIND_CODE};
                PUSH(exports, ex);
            }
        }
        patch_fs_loads(image, m, base);
        modrow row = {base, modsize, base + px_module_tag(m, 12, 0), tls ? base + tls->vaddr : 0,
                      tls ? tls->memsz : 0, tls ? tls->filesz : 0, module_id};
        PUSH(table, row);
        base = (base + modsize + 65535) & ~(uint64_t)65535;
    }

    /* bind imports to bundled exports */
    for (size_t i = 0; i < imp.imported.n; ++i) {
        ident *id = &imp.imported.v[i];
        export_t *found = NULL;
        for (size_t k = 0; k < exports.n && !found; ++k) if (ident_eq(&exports.v[k].id, id)) found = &exports.v[k];
        if (!found && !strcmp(id->lib, "libSceLibcInternal")) {
            export_t *cand = NULL; int nc = 0;
            for (size_t k = 0; k < exports.n; ++k)
                if (!strcmp(exports.v[k].id.nid, id->nid) && !strcmp(exports.v[k].id.lib, "libc")) { cand = &exports.v[k]; ++nc; }
            if (nc == 1) found = cand;
        }
        if (found) { seg3 b = {i, found->value, (uint64_t)found->kind}; PUSH(bindings, b); }
        else {
            unresolved = realloc(unresolved, (nunres + 1) * sizeof *unresolved);
            char nm[96]; snprintf(nm, sizeof nm, "%s#%s", id->nid, id->lib);
            unresolved[nunres++] = strdup(nm);
        }
    }

    const px_phdr *mt = px_module_find_ph(&main, PX_PT_TLS);
    uint64_t tv[4] = {0, 0, 0, 0};
    if (mt) {
        if (mt->filesz > mt->memsz || mt->memsz > 1024 * 1024 || mt->vaddr + mt->filesz > eboot_image) FAIL("지원하지 않는 eboot TLS");
        tv[0] = mt->vaddr; tv[1] = mt->filesz; tv[2] = mt->memsz; tv[3] = mt->align;
    }
    const px_phdr *pp = px_module_find_ph(&main, PX_PT_SCE_PROCPARAM);
    if (!pp) FAIL("procparam이 없어요");

    size_t n_imp = imp.imported.n;
    size_t total = 8 + 6 * 8 + 8 + 32 + 8 + table.n * 56 + 8 + bindings.n * 24 + segs.n * 24 + n_imp * 128 + relocs.n * 32 + image_len;
    uint8_t *o = calloc(1, total), *w = o;
    if (!o) FAIL("메모리가 부족해요");
#define W64(v) do { put64(w, (uint64_t)(v)); w += 8; } while (0)
    memcpy(w, "DCPBOOT1", 8); w += 8;
    W64(image_len); W64(main.entry); W64(segs.n); W64(relocs.n); W64(n_imp); W64(init_env_ret);
    W64(pp->vaddr);
    W64(tv[0]); W64(tv[1]); W64(tv[2]); W64(tv[3]);
    W64(table.n);
    for (size_t i = 0; i < table.n; ++i) {
        W64(table.v[i].base); W64(table.v[i].size); W64(table.v[i].init); W64(table.v[i].tls_address);
        W64(table.v[i].tls_memsz); W64(table.v[i].tls_filesz); W64(table.v[i].tls_module);
    }
    W64(bindings.n);
    for (size_t i = 0; i < bindings.n; ++i) { W64(bindings.v[i].a); W64(bindings.v[i].b); W64(bindings.v[i].c); }
    for (size_t i = 0; i < segs.n; ++i) { W64(segs.v[i].a); W64(segs.v[i].b); W64(segs.v[i].c); }
    for (size_t i = 0; i < n_imp; ++i) {
        char nm[128];
        int l = snprintf(nm, sizeof nm, "%s#%s", imp.imported.v[i].nid, imp.imported.v[i].lib);
        if (l >= 128) { free(o); FAIL("가져오기 이름이 너무 길어요"); }
        memset(w, 0, 128); memcpy(w, nm, (size_t)l); w += 128;
    }
    for (size_t i = 0; i < relocs.n; ++i) { W64(relocs.v[i].target); W64(relocs.v[i].kind); W64(relocs.v[i].idx_or_value); W64(relocs.v[i].addend); }
    memcpy(w, image, image_len); w += image_len;
#undef W64
    *out = o; *out_size = (size_t)(w - o);
    rep->image_bytes = image_len; rep->entry = main.entry; rep->imports = (int)n_imp;
    rep->native_bindings = (int)bindings.n; rep->unresolved = nunres; rep->unresolved_names = unresolved;
    unresolved = NULL;
    free(image); px_module_free(&main);
    for (int i = 0; i < mod_count; ++i) px_module_free(&ms[i]);
    free(ms); free(segs.v); free(relocs.v); free(exports.v); free(table.v); free(imp.imported.v); free(imp.slots); free(bindings.v);
    return 0;
fail:
    free(image); px_module_free(&main);
    for (int i = 0; i < mod_count; ++i) px_module_free(&ms[i]);
    free(ms); free(segs.v); free(relocs.v); free(exports.v); free(table.v); free(imp.imported.v); free(imp.slots); free(bindings.v);
    for (int i = 0; i < nunres; ++i) free(unresolved[i]);
    free(unresolved);
    return -1;
}

void px_boot_report_free(px_boot_report *rep) {
    for (int i = 0; i < rep->unresolved; ++i) free(rep->unresolved_names[i]);
    free(rep->unresolved_names);
    memset(rep, 0, sizeof *rep);
}
