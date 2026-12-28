#define _FILE_OFFSET_BITS 64
#include "gamesrc.h"
#include "lang.h"
#include "bootimg.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define FAIL(...) do { if (err) px_errf(err, errsz, __VA_ARGS__); px_game_close(g); return -1; } while (0)

/* Files the old SD layout or the PC tools leave beside the game; the installer makes its own. */
static int skip_name(const char *rel) {
    static const char *skip[] = {"boot.bin", "content.bin", "image.json", ".dcp_view.json", ".pkg_extracted", NULL};
    for (int i = 0; skip[i]; ++i) if (!strcmp(rel, skip[i])) return 1;
    const char *dot = strrchr(rel, '.');
    if (dot && !strcmp(dot, ".part")) return 1;
    return 0;
}

/* case-insensitive path index (open addressing over file indexes) */
static uint32_t path_hash(const char *s) {
    uint32_t h = 2166136261u;
    for (; *s; ++s) { unsigned char c = (unsigned char)*s; if (c >= 'A' && c <= 'Z') c += 32; h = (h ^ c) * 16777619u; }
    return h;
}
static int find_index(const px_game *g, const char *rel) {
    if (!g->index_size) return -1;
    for (uint32_t h = path_hash(rel) & (g->index_size - 1);; h = (h + 1) & (g->index_size - 1)) {
        int i = g->index[h];
        if (i < 0) return -1;
        if (!strcasecmp(g->files[i].rel, rel)) return i;
    }
}
static void index_insert(px_game *g, int i) {
    for (uint32_t h = path_hash(g->files[i].rel) & (g->index_size - 1);; h = (h + 1) & (g->index_size - 1))
        if (g->index[h] < 0) { g->index[h] = i; return; }
}
static px_gfile *upsert(px_game *g, const char *rel, int *cap) {
    int found = find_index(g, rel);
    if (found >= 0) return &g->files[found];
    if (g->file_count == *cap) { *cap = *cap ? *cap * 2 : 512; g->files = realloc(g->files, *cap * sizeof *g->files); }
    if ((uint32_t)(g->file_count + 1) * 2 > g->index_size) {
        g->index_size = g->index_size ? g->index_size * 2 : 2048;
        free(g->index); g->index = malloc(g->index_size * sizeof *g->index);
        memset(g->index, -1, g->index_size * sizeof *g->index);
        for (int i = 0; i < g->file_count; ++i) index_insert(g, i);
    }
    px_gfile *f = &g->files[g->file_count++];
    memset(f, 0, sizeof *f);
    snprintf(f->rel, sizeof f->rel, "%s", rel);
    index_insert(g, g->file_count - 1);
    return f;
}

static int load_sfo_fields(px_game *g) {
    if (!g->sfo) return -1;
    px_sfo_get(g->sfo, g->sfo_size, "TITLE", g->title, sizeof g->title, NULL);
    px_sfo_get(g->sfo, g->sfo_size, "TITLE_ID", g->title_id, sizeof g->title_id, NULL);
    px_sfo_get(g->sfo, g->sfo_size, "APP_VER", g->app_ver, sizeof g->app_ver, NULL);
    px_sfo_get(g->sfo, g->sfo_size, "VERSION", g->version, sizeof g->version, NULL);
    px_sfo_get(g->sfo, g->sfo_size, "CONTENT_ID", g->content_id, sizeof g->content_id, NULL);
    px_sfo_get(g->sfo, g->sfo_size, "CATEGORY", g->category, sizeof g->category, NULL);
    return g->title_id[0] ? 0 : -1;
}

int px_game_open_pkg(px_game *g, const char *base_pkg, const char *update_pkg, char *err, size_t errsz) {
    memset(g, 0, sizeof *g);
    g->is_pkg = 1;
    const char *paths[2] = {base_pkg, update_pkg};
    int cap = 0;
    for (int l = 0; l < 2 && paths[l]; ++l) {
        char e2[200];
        if (px_pkg_open(&g->layers[l], paths[l], e2, sizeof e2)) FAIL("%s: %s", px_tr(l ? "업데이트 PKG" : "PKG"), e2);
        g->layer_count = l + 1;
        if (px_pkg_load_fs(&g->layers[l], e2, sizeof e2)) FAIL("%s: %s", px_tr(l ? "업데이트 PKG" : "PKG"), e2);
        px_pkg *p = &g->layers[l];
        /* metadata entries -> sce_sys (the PFS copy wins where both exist) */
        for (uint32_t i = 0; i < p->entry_count; ++i) {
            const char *nm = px_pkg_entry_name(p->entries[i].id);
            if (p->entries[i].id < 0x400 || !nm) continue;
            char rel[512]; snprintf(rel, sizeof rel, "sce_sys/%s", nm);
            px_gfile *f = upsert(g, rel, &cap);
            f->layer = l; f->inode = UINT32_MAX; f->entry_id = p->entries[i].id; f->size = p->entries[i].size;
            if (p->entries[i].id == 0x1000) {
                free(g->sfo); g->sfo = px_pkg_entry_data(p, 0x1000, &g->sfo_size);
            }
        }
        for (uint32_t k = 0; k < p->item_count; ++k) {
            if (p->items[k].type != PX_PFS_FILE || skip_name(p->items[k].path)) continue;
            px_gfile *f = upsert(g, p->items[k].path, &cap);
            f->layer = l; f->inode = p->items[k].inode; f->size = p->items[k].size; f->entry_id = 0;
        }
    }
    const px_gfile *sfo = px_game_find(g, "sce_sys/param.sfo");
    if (sfo && sfo->inode != UINT32_MAX) { free(g->sfo); size_t n; g->sfo = px_game_read_all(g, sfo, &n); g->sfo_size = (uint32_t)n; }
    if (load_sfo_fields(g)) FAIL("param.sfo를 읽지 못했어요");
    if (g->layer_count == 2) {
        char base_id[16] = {0};
        uint8_t *bs; uint32_t bn;
        if ((bs = px_pkg_entry_data(&g->layers[0], 0x1000, &bn))) { px_sfo_get(bs, bn, "TITLE_ID", base_id, sizeof base_id, NULL); free(bs); }
        if (base_id[0] && strcmp(base_id, g->title_id)) FAIL("업데이트 PKG가 다른 게임이에요 (%s / %s)", base_id, g->title_id);
    }
    for (int i = 0; i < g->file_count; ++i) g->total_size += g->files[i].size;
    if (!px_game_find(g, "eboot.bin")) FAIL("eboot.bin이 없어요 (게임 본체 PKG가 맞나요?)");
    return 0;
}

static int walk_folder(px_game *g, const char *base, const char *rel, int *cap, int depth) {
    if (depth > 24) return -1;
    char path[1024];
    snprintf(path, sizeof path, "%s%s%s", base, *rel ? "/" : "", rel);
    DIR *d = opendir(path);
    if (!d) return -1;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char r[512], full[1024];
        snprintf(r, sizeof r, "%s%s%s", rel, *rel ? "/" : "", e->d_name);
        snprintf(full, sizeof full, "%s/%s", base, r);
        struct stat st;
        if (stat(full, &st)) continue;
        if (S_ISDIR(st.st_mode)) { if (walk_folder(g, base, r, cap, depth + 1)) { closedir(d); return -1; } continue; }
        if (skip_name(r)) continue;
        px_gfile *f = upsert(g, r, cap);
        f->layer = -1; f->size = (uint64_t)st.st_size;
        snprintf(f->host, sizeof f->host, "%s", full);
    }
    closedir(d);
    return 0;
}

int px_game_open_folder(px_game *g, const char *folder, char *err, size_t errsz) {
    memset(g, 0, sizeof *g);
    snprintf(g->folder, sizeof g->folder, "%s", folder);
    int cap = 0;
    if (walk_folder(g, folder, "", &cap, 0)) FAIL("폴더를 읽지 못했어요");
    const px_gfile *sfo = px_game_find(g, "sce_sys/param.sfo");
    if (!sfo) FAIL("sce_sys/param.sfo가 없어요");
    size_t n; g->sfo = px_game_read_all(g, sfo, &n); g->sfo_size = (uint32_t)n;
    if (load_sfo_fields(g)) FAIL("param.sfo를 읽지 못했어요");
    if (!px_game_find(g, "eboot.bin")) FAIL("eboot.bin이 없어요");
    for (int i = 0; i < g->file_count; ++i) g->total_size += g->files[i].size;
    return 0;
}

void px_game_close(px_game *g) {
    for (int l = 0; l < g->layer_count; ++l) px_pkg_close(&g->layers[l]);
    free(g->files); free(g->sfo); free(g->index);
    memset(g, 0, sizeof *g);
}

const px_gfile *px_game_find(const px_game *g, const char *rel) {
    int i = find_index(g, rel);
    return i < 0 ? NULL : &g->files[i];
}

int px_game_read(px_game *g, const px_gfile *f, uint64_t off, void *buf, size_t len) {
    if (off + len > f->size) return -1;
    if (f->layer < 0) {
        static FILE *cf; static char cpath[768];
        if (!cf || strcmp(cpath, f->host)) {
            if (cf) fclose(cf);
            cf = fopen(f->host, "rb");
            if (!cf) { cpath[0] = 0; return -1; }
            setvbuf(cf, NULL, _IOFBF, 1 << 20);
            snprintf(cpath, sizeof cpath, "%s", f->host);
        }
        if (fseeko(cf, (int64_t)off, SEEK_SET)) return -1;
        return fread(buf, 1, len, cf) == len ? 0 : -1;
    }
    px_pkg *p = &g->layers[f->layer];
    if (f->inode == UINT32_MAX) {
        uint32_t n; uint8_t *d = px_pkg_entry_data(p, f->entry_id, &n);
        if (!d) return -1;
        memcpy(buf, d + off, len); free(d);
        return 0;
    }
    return px_pkg_read_file(p, f->inode, off, buf, len);
}

uint8_t *px_game_read_all(px_game *g, const px_gfile *f, size_t *size) {
    uint8_t *b = malloc(f->size ? f->size : 1);
    if (!b) return NULL;
    if (f->size && px_game_read(g, f, 0, b, f->size)) { free(b); return NULL; }
    if (size) *size = f->size;
    return b;
}

int px_pkg_peek(const char *path, char *title, size_t tsz, char *title_id, size_t idsz, char *category, size_t csz, char *app_ver, size_t vsz) {
    px_pkg p;
    char err[128];
    if (px_pkg_open(&p, path, err, sizeof err)) { px_pkg_close(&p); return -1; }
    uint32_t n; uint8_t *s = px_pkg_entry_data(&p, 0x1000, &n);
    int ok = s != NULL;
    if (s) {
        if (title) px_sfo_get(s, n, "TITLE", title, tsz, NULL);
        if (title_id) px_sfo_get(s, n, "TITLE_ID", title_id, idsz, NULL);
        if (category) px_sfo_get(s, n, "CATEGORY", category, csz, NULL);
        if (app_ver) px_sfo_get(s, n, "APP_VER", app_ver, vsz, NULL);
        free(s);
    }
    px_pkg_close(&p);
    return ok ? 0 : -1;
}

int px_game_plan(px_game *g, const px_gfile *f, uint64_t off, uint8_t *dst, size_t len, px_slot *s) {
    if (off + len > f->size) return -1;
    if (f->layer < 0 || f->inode == UINT32_MAX) return 1;
    return px_pkg_plan(&g->layers[f->layer], f->inode, off, dst, len, s);
}
