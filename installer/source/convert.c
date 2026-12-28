#include "convert.h"
#include "lang.h"
#include "icon.h"
#include "px_crypto.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const char *const k_runtime_nids[] = {
#include "runtime_nids.inc"
};

int px_runtime_has(const char *nid) {
    char key[32]; size_t n = 0;
    while (nid[n] && nid[n] != '#' && n + 1 < sizeof key) { key[n] = nid[n]; ++n; }
    key[n] = 0;
    size_t lo = 0, hi = sizeof k_runtime_nids / sizeof *k_runtime_nids;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        int c = strcmp(key, k_runtime_nids[mid]);
        if (!c) return 1;
        if (c < 0) hi = mid; else lo = mid + 1;
    }
    return 0;
}

/* CUSA10209 -> 0x01C9910000000000 | (10209 << 13): an application ID in its own range, one per PS4 title. */
uint64_t px_title_id_for(const char *t) {
    uint64_t num = 0;
    for (const char *p = t; *p; ++p) if (*p >= '0' && *p <= '9') num = num * 10 + (uint64_t)(*p - '0');
    uint64_t region = 0;
    for (int i = 0; i < 4 && t[i]; ++i) region = region * 31 + (uint64_t)(unsigned char)t[i];
    return 0x01C9900000000000ull | ((region & 0x7f) << 36) | ((num & 0x7ffff) << 13);
}

static int cmp_name(const void *a, const void *b) { return strcasecmp(*(const char *const *)a, *(const char *const *)b); }

int px_analyze(px_game *g, px_analysis *a, char *err, size_t errsz) {
    memset(a, 0, sizeof *a);
    const px_gfile *eb = px_game_find(g, "eboot.bin");
    if (!eb) { px_errf(err, errsz, "eboot.bin이 없어요"); return -1; }
    /* bundled modules: libc.prx first, then the rest by name */
    const char *mods[16]; int nm = 0;
    if (!px_game_find(g, "sce_module/libc.prx")) { px_errf(err, errsz, "sce_module/libc.prx가 없어요"); return -1; }
    for (int i = 0; i < g->file_count && nm < 16; ++i) {
        const char *r = g->files[i].rel;
        if (strncasecmp(r, "sce_module/", 11) || strchr(r + 11, '/')) continue;
        const char *dot = strrchr(r, '.');
        if (!dot || strcasecmp(dot, ".prx") || !strcasecmp(r + 11, "libc.prx")) continue;
        mods[nm++] = r + 11;
    }
    qsort(mods, nm, sizeof *mods, cmp_name);
    snprintf(a->modules[0], 64, "libc.prx"); a->module_count = 1;
    for (int i = 0; i < nm && a->module_count < 16; ++i) snprintf(a->modules[a->module_count++], 64, "%s", mods[i]);

    size_t en; uint8_t *ebd = px_game_read_all(g, eb, &en);
    if (!ebd) { px_errf(err, errsz, "eboot.bin을 읽지 못했어요"); return -1; }
    {
        /* image.json: the runtime recognizes a supported build (and turns on its fixes) by these three fields */
        uint8_t sha[32]; char hex[65];
        px_sha256(ebd, en, sha);
        for (int i = 0; i < 32; ++i) snprintf(hex + 2 * i, 3, "%02x", sha[i]);
        snprintf(a->image_json, sizeof a->image_json,
                 "{\r\n  \"title_id\": \"%s\",\r\n  \"app_ver\": \"%s\",\r\n  \"eboot_sha256\": \"%s\"\r\n}\r\n",
                 g->title_id, g->app_ver, hex);
    }
    px_module_file mf[16]; uint8_t *bufs[16] = {0};
    for (int i = 0; i < a->module_count; ++i) {
        char rel[96]; snprintf(rel, sizeof rel, "sce_module/%s", a->modules[i]);
        const px_gfile *f = px_game_find(g, rel);
        bufs[i] = f ? px_game_read_all(g, f, &mf[i].size) : NULL;
        if (!bufs[i]) { px_errf(err, errsz, "%s를 읽지 못했어요", rel); free(ebd); for (int k = 0; k < i; ++k) free(bufs[k]); return -1; }
        mf[i].name = a->modules[i]; mf[i].data = bufs[i];
    }
    int rc = px_boot_build(ebd, en, mf, a->module_count, &a->boot, &a->boot_size, &a->rep, err, errsz);
    free(ebd);
    for (int i = 0; i < a->module_count; ++i) free(bufs[i]);
    if (rc) return -1;
    px_content_build(g->sfo, g->sfo_size, a->content);

    /* compatibility: every import left to the host runtime must be one it implements */
    a->missing = calloc(a->rep.unresolved + 1, sizeof *a->missing);
    char libs[64][48]; int nlibs = 0;
    for (int i = 0; i < a->rep.unresolved; ++i) {
        const char *n = a->rep.unresolved_names[i];
        if (px_runtime_has(n)) { ++a->runtime_ok; continue; }
        a->missing[a->runtime_missing++] = a->rep.unresolved_names[i];
        const char *lib = strchr(n, '#'); lib = lib ? lib + 1 : n;
        int seen = 0;
        for (int k = 0; k < nlibs; ++k) if (!strcmp(libs[k], lib)) seen = 1;
        if (!seen && nlibs < 64) snprintf(libs[nlibs++], 48, "%s", lib);
    }
    a->missing_libs = nlibs;
    a->title_id = px_title_id_for(g->title_id);

    const px_gfile *png = px_game_find(g, "sce_sys/icon0.png"), *dds = px_game_find(g, "sce_sys/icon0.dds");
    size_t pn = 0, dn = 0;
    uint8_t *pb = png ? px_game_read_all(g, png, &pn) : NULL, *db = dds ? px_game_read_all(g, dds, &dn) : NULL;
    a->icon = px_icon_jpeg(pb, pn, db, dn, &a->icon_size);
    free(pb); free(db);

    uint64_t data = 0;
    for (int i = 0; i < g->file_count; ++i) data += (g->files[i].size + 15) & ~15ull;
    data += a->boot_size + (64u << 20);
    a->nsp_estimate = data + data / 256 + (48u << 20);
    return 0;
}

void px_analysis_free(px_analysis *a) {
    free(a->boot); free(a->missing); free(a->icon);
    px_boot_report_free(&a->rep);
    memset(a, 0, sizeof *a);
}

/* Dragon's Crown Pro's PS4 releases. Its first-screen pictures belong to it alone: another title (Odin Sphere ...)
 * gets none, and the runtime shows that game's own sce_sys/pic1.png instead. */
static int is_dcp_title(const char *id) {
    static const char *const dcp[] = {"CUSA10209", "CUSA07001", "CUSA10454", "CUSA10487"};
    for (size_t i = 0; i < sizeof dcp / sizeof dcp[0]; ++i) if (!strcmp(id, dcp[i])) return 1;
    return 0;
}

typedef struct { px_game *g; const px_gfile *f; } gctx;
static int gread(void *ctx, uint64_t off, void *buf, size_t len) {
    gctx *c = ctx;
    return px_game_read(c->g, c->f, off, buf, len);
}

static int gplan(void *ctx, uint64_t off, uint8_t *dst, size_t len, px_slot *s) {
    gctx *c = ctx;
    return px_game_plan(c->g, c->f, off, dst, len, s);
}

int px_convert(px_game *g, px_analysis *a, const px_convert_opts *o, const char *out_path, char *err, size_t errsz) {
    int n = g->file_count + 6 + PX_MAX_SPLASH + o->extra_romfs_count, k = 0;
    px_vfile *vf = calloc(n, sizeof *vf);
    gctx *ctx = calloc(n, sizeof *ctx);
    uint8_t *npdm = malloc(o->npdm_size);
    char ini[256];
    int rc = -1;
    if (!vf || !ctx || !npdm) { px_errf(err, errsz, "메모리가 부족해요"); goto out; }
    for (int i = 0; i < g->file_count; ++i, ++k) {
        snprintf(vf[k].path, sizeof vf[k].path, "game/%s", g->files[i].rel);
        vf[k].size = g->files[i].size;
        ctx[k].g = g; ctx[k].f = &g->files[i];
        vf[k].read = gread; vf[k].plan = gplan; vf[k].ctx = &ctx[k];
        px_prompt_patch *const patches[2] = {o->prompts, o->manual};
        for (int j = 0; j < 2; ++j)
            if (patches[j] && !strcasecmp(g->files[i].rel, patches[j]->archive)) {
                vf[k].size = px_prompts_size(patches[j]);
                vf[k].read = px_prompts_read; vf[k].plan = px_prompts_plan; vf[k].ctx = patches[j];
            }
    }
    snprintf(vf[k].path, sizeof vf[k].path, "game/boot.bin"); vf[k].size = a->boot_size; vf[k].data = a->boot; ++k;
    snprintf(vf[k].path, sizeof vf[k].path, "game/content.bin"); vf[k].size = 28; vf[k].data = a->content; ++k;
    snprintf(vf[k].path, sizeof vf[k].path, "game/image.json"); vf[k].size = strlen(a->image_json); vf[k].data = (const uint8_t *)a->image_json; ++k;
    snprintf(ini, sizeof ini, "TITLE_ID=%s\nCONTENT_ID=%s\nTITLE=%s\n", g->title_id, g->content_id, g->title);
    snprintf(vf[k].path, sizeof vf[k].path, "ps4nx.ini"); vf[k].size = strlen(ini); vf[k].data = (const uint8_t *)ini; ++k;
    for (int i = 0; i < o->splash_count && i < PX_MAX_SPLASH && is_dcp_title(g->title_id); ++i) {
        if (!o->splash[i] || !o->splash_size[i]) continue;
        snprintf(vf[k].path, sizeof vf[k].path, "splash_%d.%s", i + 1, o->splash_png[i] ? "png" : "jpg");
        vf[k].size = o->splash_size[i]; vf[k].data = o->splash[i]; ++k;
    }
    if (o->nx_ini) { snprintf(vf[k].path, sizeof vf[k].path, "nx.ini"); vf[k].size = strlen(o->nx_ini); vf[k].data = (const uint8_t *)o->nx_ini; ++k; }
    for (int i = 0; i < o->extra_romfs_count; ++i) vf[k++] = o->extra_romfs[i];
    memcpy(npdm, o->npdm_template, o->npdm_size);
    if (px_npdm_set_title(npdm, o->npdm_size, a->title_id)) { px_errf(err, errsz, "NPDM 템플릿이 이상해요"); goto out; }

    px_nsp_job j; memset(&j, 0, sizeof j);
    j.title_id = a->title_id; j.title = g->title; j.publisher = "제작자 : 디시인사이드 스위치CFW 갤러리 -루카-"; j.version = g->app_ver[0] ? g->app_ver : g->version;
    j.exefs_main = o->runtime_nso; j.exefs_main_size = o->runtime_nso_size;
    j.exefs_npdm = npdm; j.exefs_npdm_size = o->npdm_size;
    j.romfs = vf; j.romfs_count = k;
    j.icon_jpg = a->icon; j.icon_jpg_size = a->icon_size;
    uint8_t *cover = NULL; size_t cover_size = 0;
    if (o->cover && o->cover_size) cover = px_icon_jpeg(o->cover, o->cover_size, NULL, 0, &cover_size);
    if (cover) { j.icon_jpg = cover; j.icon_jpg_size = cover_size; }
    j.keys = o->keys; j.progress = o->progress; j.user = o->user; j.cancel = o->cancel;
    j.install_storage = o->install_storage;
    rc = px_nsp_write(&j, out_path, err, errsz);
    free(cover);
out:
    free(vf); free(ctx); free(npdm);
    return rc;
}
