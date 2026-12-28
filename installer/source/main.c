/* PS4NX: PS4 fPKG (또는 풀어둔 게임 폴더) -> 스위치 SD카드에 바로 설치 (NSP 파일은 만들지 않음). */
#ifdef __SWITCH__
#include "convert.h"
#include "ui.h"
#include "log.h"
#include "cpkx.h"
#include "texprep.h"
#include "lang.h"
#include "third_party/stb_image.h"
#include <ctype.h>
#include <switch.h>
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#ifndef PX_VERSION
#define PX_VERSION "local"
#endif
#define T(s) px_tr(s)

#define C_BG RGB(18, 20, 26)
#define C_PANEL RGBA(22, 24, 32, 205) /* translucent over the background picture */
#define C_SEL RGBA(70, 78, 106, 215)
#define C_TEXT RGB(236, 238, 244)
#define C_MUTE RGB(150, 156, 172)
#define C_RED RGB(230, 0, 18)
#define C_BLUE RGB(80, 160, 255)
#define C_OK RGB(70, 200, 120)
#define C_WARN RGB(250, 190, 60)

typedef struct {
    int is_pkg;
    char path[512], update[512];
    char title[256], title_id[16], ver[16], upd_ver[16];
} entry;

static entry g_list[256];
static int g_count;
static char g_status[512];

/* ---------------- scanning ---------------- */
static int has_suffix(const char *s, const char *suf) {
    size_t a = strlen(s), b = strlen(suf);
    return a >= b && !strcasecmp(s + a - b, suf);
}
static int file_exists(const char *p) { struct stat st; return !stat(p, &st) && S_ISREG(st.st_mode); }

typedef struct { char path[512], title[256], id[16], cat[8], ver[16]; } pkginfo;

static void scan_pkgs(const char *dir, pkginfo *out, int *n, int max) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && *n < max) {
        if (!has_suffix(e->d_name, ".pkg")) continue;
        pkginfo *p = &out[*n];
        memset(p, 0, sizeof *p);
        snprintf(p->path, sizeof p->path, "%s/%s", dir, e->d_name);
        if (px_pkg_peek(p->path, p->title, sizeof p->title, p->id, sizeof p->id, p->cat, sizeof p->cat, p->ver, sizeof p->ver)) {
            px_errf(p->title, sizeof p->title, "%s (읽을 수 없는 PKG)", e->d_name);
            p->cat[0] = '?';
            px_log("scan: PKG 읽기 실패 (fPKG가 아니거나 손상): %s", p->path);
        } else {
            px_log("scan: PKG %s | %s | %s | 분류 %s | APP_VER %s", p->path, p->id, p->title, p->cat, p->ver);
        }
        ++*n;
    }
    closedir(d);
}

static void add_folder(const char *path) {
    char eb[600], sfo[600];
    snprintf(eb, sizeof eb, "%s/eboot.bin", path);
    snprintf(sfo, sizeof sfo, "%s/sce_sys/param.sfo", path);
    if (!file_exists(eb) || !file_exists(sfo) || g_count >= 256) return;
    entry *e = &g_list[g_count];
    memset(e, 0, sizeof *e);
    snprintf(e->path, sizeof e->path, "%s", path);
    FILE *f = fopen(sfo, "rb");
    if (f) {
        uint8_t b[8192]; size_t n = fread(b, 1, sizeof b, f); fclose(f);
        px_sfo_get(b, n, "TITLE", e->title, sizeof e->title, NULL);
        px_sfo_get(b, n, "TITLE_ID", e->title_id, sizeof e->title_id, NULL);
        px_sfo_get(b, n, "APP_VER", e->ver, sizeof e->ver, NULL);
    }
    if (!e->title[0]) snprintf(e->title, sizeof e->title, "%s", path);
    px_log("scan: 폴더 %s | %s | %s | APP_VER %s", path, e->title_id, e->title, e->ver);
    ++g_count;
}

/* A split NSP from the phone app (FAT32 card): a folder "<name>.nsp" holding 00, 01, ... Android cannot set the
 * archive bit that makes Horizon and installers (DBI, Tinfoil, ...) read such a folder as one file; set it here. */
static void fix_split_nsps(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        size_t n = strlen(e->d_name);
        if (n < 5 || strcasecmp(e->d_name + n - 4, ".nsp") || e->d_name[0] == '.') continue;
        char path[768], part[800];
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        snprintf(part, sizeof part, "%s/00", path);
        struct stat st;
        if (stat(path, &st) || !S_ISDIR(st.st_mode) || stat(part, &st)) continue; /* a plain NSP, or already one file */
        Result rc = fsdevSetConcatenationFileAttribute(path);
        px_log("scan: 분할 NSP %s 를 하나의 파일로 설정 (archive bit) rc=0x%x", path, rc);
    }
    closedir(d);
}

static void scan(void) {
    g_count = 0;
    mkdir("sdmc:/ps4nx", 0777); mkdir("sdmc:/ps4nx/pkg", 0777); mkdir("sdmc:/ps4nx/games", 0777); mkdir("sdmc:/ps4nx/nsp", 0777);
    fix_split_nsps("sdmc:/ps4nx/nsp");
    static pkginfo pk[256];
    int np = 0;
    scan_pkgs("sdmc:/ps4nx/pkg", pk, &np, 256);
    scan_pkgs("sdmc:", pk, &np, 256);
    /* base games, each with its newest matching update */
    for (int i = 0; i < np; ++i) {
        if (!strcmp(pk[i].cat, "gp") || g_count >= 256) continue;
        entry *e = &g_list[g_count++];
        memset(e, 0, sizeof *e);
        e->is_pkg = 1;
        snprintf(e->path, sizeof e->path, "%s", pk[i].path);
        snprintf(e->title, sizeof e->title, "%s", pk[i].title);
        snprintf(e->title_id, sizeof e->title_id, "%s", pk[i].id);
        snprintf(e->ver, sizeof e->ver, "%s", pk[i].ver);
        for (int k = 0; k < np; ++k)
            if (!strcmp(pk[k].cat, "gp") && !strcmp(pk[k].id, pk[i].id) && strcmp(pk[k].ver, e->upd_ver) > 0) {
                snprintf(e->update, sizeof e->update, "%s", pk[k].path);
                snprintf(e->upd_ver, sizeof e->upd_ver, "%s", pk[k].ver);
            }
    }
    DIR *d = opendir("sdmc:/ps4nx/games");
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            if (e->d_name[0] == '.') continue;
            char p[512]; snprintf(p, sizeof p, "sdmc:/ps4nx/games/%s", e->d_name);
            add_folder(p);
        }
        closedir(d);
    }
    add_folder("sdmc:/switch/dragons_crown_pro/game");
    px_log("scan: 목록 %d개", g_count);
    for (int i = 0; i < g_count; ++i)
        if (g_list[i].update[0]) px_log("scan: %s 에 업데이트 %s (%s) 합침", g_list[i].title_id, g_list[i].upd_ver, g_list[i].update);
}

/* ---------------- worker ---------------- */
enum { ST_LIST, ST_BUSY, ST_DETAIL, ST_MISSING, ST_CONVERT, ST_DONE, ST_ERROR };
static volatile int g_state = ST_LIST;
static volatile int g_cancel;
static volatile int g_phase;
static volatile uint64_t g_done, g_total;
static px_game g_game;
static px_analysis g_an;
static int g_have_game;
static char g_out[600];
static uint64_t g_free_space;
static time_t g_started;
static px_prompt_patch g_prompts, g_manual;
static int g_prompts_avail, g_use_switch_prompts, g_manual_avail;
static int g_show_qr; /* \uE0F0: the Discord QR code over the screen */
static int is_dcp_title(const char *id) {
    static const char *const dcp[] = {"CUSA10209", "CUSA07001", "CUSA10454", "CUSA10487"};
    for (size_t i = 0; i < sizeof dcp / sizeof dcp[0]; ++i) if (!strcmp(id, dcp[i])) return 1;
    return 0;
}

/* Two runtimes come with the installer: Dragon's Crown Pro's own (romfs:/runtime) and the one other titles (Odin Sphere
 * ...) run on (romfs:/runtime_other). A build without the second one uses the first for every title. version.txt in
 * each folder is what the screen calls it. */
static const char *runtime_dir(const char *title_id) {
    return !is_dcp_title(title_id) && file_exists("romfs:/runtime_other/main") ? "romfs:/runtime_other" : "romfs:/runtime";
}
static char g_runtime_version[48];

/* Dragon's Crown Pro: is eboot.bin one of the files the runtime knows (launcher/game_profile.cpp)? Another one is a
 * package made again (for an older firmware ...); the runtime then tells the build by its code. */
static int known_eboot(const char *image_json) {
    static const char *const sha[] = {
        "f9bff150c4c28507096e7e143a07492063ed89bf05ac6cb995a55a0946e3508a", "434b3bb43f407990f7b861ed57b8007ba459d63af25b1511ce7489be94c908c0",
        "e838e5c551f4ea2d13a13246dcd5474a888c56aa8abf5110f1219c0ceb0ae05f", "e512685aef4fa1e50eafec8c9699b611992356cbae84e9b0147febceb49843fe",
        "dccfd331b02d462f6586330664b230a887928ed1b3909f8625b49623630d1a64", "d37cbc39d84524dd38b818a18bba26ec556bb13e075c493fc927163fec8d039b",
        "927a3d0f73284b52e87e6f22dc4ecbea6350450182a94c1dc20d76907b086ac5", "25c58f473337bc1da768d86e4cd12fe8a15e4af48e0826ac9a857fd9e3c09845"};
    for (size_t i = 0; i < sizeof sha / sizeof sha[0]; ++i) if (strstr(image_json, sha[i])) return 1;
    return 0;
}

static char g_prompts_note[256];

static void progress(void *u, int phase, uint64_t done, uint64_t total) {
    (void)u;
    static int last_phase = -1, last_pct = -1;
    int pct = total ? (int)(done * 10 / total) : 0;
    if (phase != last_phase || pct != last_pct) {
        double el = difftime(time(NULL), g_started);
        px_log("convert: %s %d0%% (%llu/%llu 바이트, %.0f초, %.1f MB/s)", phase ? "검증" : "쓰기", pct,
               (unsigned long long)done, (unsigned long long)total, el, el > 0 ? done / 1048576.0 / el : 0.0);
        last_phase = phase; last_pct = pct;
    }
    g_phase = phase; g_done = done; g_total = total;
}

static uint8_t *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long l = ftell(f); rewind(f);
    uint8_t *b = malloc((size_t)l + 1);
    if (b && fread(b, 1, (size_t)l, f) != (size_t)l) { free(b); b = NULL; }
    if (b) b[l] = 0;
    fclose(f);
    if (n) *n = (size_t)l;
    return b;
}


/* PS4NX: another title than Dragon's Crown Pro (Odin Sphere ...): its file list, with every CPK's entries, to
 * sdmc:/switch/ps4nx/<title>/game_files.txt, and the entries whose names look like button pictures to .../prompt_dump/,
 * so its controller prompts can be made for Switch. Done once per title (delete the file to do it again). */
static int name_has(const char *s, const char *word) {
    for (size_t n = strlen(word); *s; ++s) if (!strncasecmp(s, word, n)) return 1;
    return 0;
}
static void dump_game_files(px_game *g) {
    static const char *dcp[] = {"CUSA10209", "CUSA07001", "CUSA10454", "CUSA10487"};
    for (int i = 0; i < 4; ++i) if (!strcmp(g->title_id, dcp[i])) return;
    char dir[256], path[384];
    mkdir("sdmc:/switch", 0777); mkdir("sdmc:/switch/ps4nx", 0777);
    snprintf(dir, sizeof dir, "sdmc:/switch/ps4nx/%s", g->title_id); mkdir(dir, 0777);
    snprintf(path, sizeof path, "%s/game_files.txt", dir);
    if (file_exists(path)) return;
    FILE *out = fopen(path, "w");
    if (!out) return;
    char dump[320]; snprintf(dump, sizeof dump, "%s/prompt_dump", dir); mkdir(dump, 0777);
    static const char *words[] = {"button", "btn", "pad", "key", "icon", "guide", "help", "operation", "ctrl", "control"};
    uint64_t dumped = 0; int dumped_files = 0;
    for (int i = 0; i < g->file_count; ++i) {
        const px_gfile *f = &g->files[i];
        fprintf(out, "%s\t%llu\n", f->rel, (unsigned long long)f->size);
        size_t n = strlen(f->rel);
        if (n < 4 || strcasecmp(f->rel + n - 4, ".cpk")) continue;
        char err[200];
        px_cpk c;
        if (px_cpk_open(&c, g, f, err, sizeof err)) { fprintf(out, "  ! %s\n", err); continue; }
        for (int k = 0; k < c.count; ++k) {
            const px_cpk_entry *e = &c.entries[k];
            fprintf(out, "  %s\t%llu\t%llu\n", e->path, (unsigned long long)e->size, (unsigned long long)e->extract_size);
            int match = 0;
            for (size_t w = 0; w < sizeof words / sizeof words[0]; ++w) match |= name_has(e->path, words[w]);
            if (!match || e->extract_size > (8u << 20) || dumped + e->extract_size > (96u << 20)) continue;
            size_t sz = 0; uint8_t *data = px_cpk_read(&c, e, &sz);
            if (!data) continue;
            char name[600], *q;
            snprintf(name, sizeof name, "%s/%s__%s", dump, f->rel, e->path);
            for (q = name + strlen(dump) + 1; *q; ++q) if (*q == '/' || *q == '\\' || *q == ':') *q = '_';
            FILE *o = fopen(name, "wb");
            if (o) { if (fwrite(data, 1, sz, o) == sz) { dumped += sz; ++dumped_files; } fclose(o); }
            free(data);
        }
        px_cpk_close(&c);
    }
    fclose(out);
    px_log("dump: %s 파일 목록 -> %s, 버튼 후보 %d개 (%llu 바이트) -> %s", g->title_id, path, dumped_files, (unsigned long long)dumped, dump);
}

static void *analyze_thread(void *arg) {
    entry *e = arg;
    char err[256];
    px_log("analyze: 시작 %s%s%s", e->path, e->update[0] ? " + 업데이트 " : "", e->update);
    time_t t0 = time(NULL);
    if (g_have_game) { px_analysis_free(&g_an); px_game_close(&g_game); g_have_game = 0; }
    int rc = e->is_pkg ? px_game_open_pkg(&g_game, e->path, e->update[0] ? e->update : NULL, err, sizeof err)
                       : px_game_open_folder(&g_game, e->path, err, sizeof err);
    if (!rc) {
        g_have_game = 1;
        rc = px_analyze(&g_game, &g_an, err, sizeof err);
    }
    if (rc) { px_log("analyze: 실패: %s", err); snprintf(g_status, sizeof g_status, "%s", err); g_state = ST_ERROR; return NULL; }
    px_log("analyze: %s | %s | APP_VER %s | 파일 %d개 %llu 바이트 | %.0f초", g_game.title, g_game.title_id, g_game.app_ver,
           g_game.file_count, (unsigned long long)g_game.total_size, difftime(time(NULL), t0));
    px_log("analyze: 가져오기 %d / 직접 %d / 런타임 %d (있음 %d, 없음 %d) | NSP 예상 %llu 바이트",
           g_an.rep.imports, g_an.rep.native_bindings, g_an.rep.unresolved, g_an.runtime_ok, g_an.runtime_missing,
           (unsigned long long)g_an.nsp_estimate);
    dump_game_files(&g_game);
    if (is_dcp_title(g_game.title_id)) px_log("analyze: eboot.bin %s", known_eboot(g_an.image_json) ? "확인된 원본" : "목록에 없음 (다시 포장된 PKG)");
    {
        char vp[64]; snprintf(vp, sizeof vp, "%s/version.txt", runtime_dir(g_game.title_id));
        char *v = (char *)slurp(vp, NULL);
        snprintf(g_runtime_version, sizeof g_runtime_version, "%s", v ? v : "");
        g_runtime_version[strcspn(g_runtime_version, "\r\n")] = 0;
        free(v);
    }
    for (int i = 0; i < g_an.runtime_missing; ++i) px_log("analyze: 없는 함수 %s", g_an.missing[i]);
    px_prompts_free(&g_prompts);
    px_prompts_free(&g_manual);
    {
        char pp[128];
        snprintf(pp, sizeof pp, "romfs:/prompts/%s.manual.pxcpk", g_game.title_id);
        g_manual_avail = px_prompts_load(&g_manual, pp) == 0;
        px_log("analyze: 스위치 설명서(조작 방법) 패치 %s", g_manual_avail ? pp : "없음");
        snprintf(pp, sizeof pp, "romfs:/prompts/%s.pxcpk", g_game.title_id);
        g_prompts_avail = px_prompts_load(&g_prompts, pp) == 0;
        g_use_switch_prompts = g_prompts_avail;
        px_log("analyze: 스위치 버튼 그림 패치 %s", g_prompts_avail ? pp : "없음 (이 게임/판용이 아직 없어요)");
    }
    s64 fs = 0;
    fsFsGetFreeSpace(fsdevGetDeviceFileSystem("sdmc"), "/", &fs);
    g_free_space = (uint64_t)fs;
    px_log("analyze: SD 남은 공간 %llu 바이트", (unsigned long long)g_free_space);
    g_state = ST_DETAIL;
    return NULL;
}

static void safe_name(char *out, size_t n, const char *s) {
    size_t o = 0;
    for (; *s && o + 1 < n; ++s) {
        unsigned char c = (unsigned char)*s;
        out[o++] = (c < 32 || strchr("\\/:*?\"<>|", c)) ? '_' : (char)c;
    }
    out[o] = 0;
}

static char g_exefs_note[256];
static int g_tex_count;

static void *convert_thread(void *arg) {
    (void)arg;
    char err[256];
    px_convert_opts o;
    memset(&o, 0, sizeof o);
    size_t kn;
    char *keys = (char *)slurp("sdmc:/switch/prod.keys", &kn);
    if (!keys) keys = (char *)slurp("sdmc:/prod.keys", &kn);
    if (!keys || px_keys_parse(keys, &o.keys)) {
        free(keys);
        px_log("convert: prod.keys 없음 또는 header_key/key_area_key_application_00 없음");
        px_errf(g_status, sizeof g_status, "sdmc:/switch/prod.keys가 없거나 header_key가 없어요.\nLockpick_RCM으로 이 기기의 키를 뽑아 넣어 주세요.");
        g_state = ST_ERROR; return NULL;
    }
    free(keys);
    const char *rt = runtime_dir(g_game.title_id);
    char rp[64];
    snprintf(rp, sizeof rp, "%s/main", rt); uint8_t *nso = slurp(rp, &o.runtime_nso_size);
    snprintf(rp, sizeof rp, "%s/main.npdm", rt); uint8_t *npdm = slurp(rp, &o.npdm_size);
    snprintf(rp, sizeof rp, "%s/nx.ini", rt); char *ini = (char *)slurp(rp, NULL);
    px_log("convert: 런타임 %s (%s, %zu 바이트)", rt, g_runtime_version[0] ? g_runtime_version : "?", nso ? o.runtime_nso_size : (size_t)0);
    if (!nso || !npdm) { px_log("convert: 설치기 romfs에 런타임 없음"); free(nso); free(npdm); free(ini); snprintf(g_status, sizeof g_status, "설치기 안에 런타임이 없어요 (빌드 오류)"); g_state = ST_ERROR; return NULL; }
    /* The language chosen on the first screen becomes the installed game's menu language (nx.ini UI_LANG); the
     * game's own settings can change it later. */
    {
        static const char *codes[] = {"ko", "en", "ja"};
        const size_t had = ini ? strlen(ini) : 0;
        char *with = malloc(had + 32);
        if (with) {
            snprintf(with, had + 32, "%s%sUI_LANG=%s\n", ini ? ini : "", had && ini[had - 1] != '\n' ? "\n" : "", codes[px_lang_get()]);
            free(ini);
            ini = with;
        }
    }
    o.runtime_nso = nso; o.npdm_template = npdm; o.nx_ini = ini;
    o.progress = progress; o.cancel = &g_cancel;
    /* First-screen picture: the SD card's own (sdmc:/switch/ps4nx/splash.png or .jpg) or the one built in. */
    {
        size_t sz = 0; uint8_t *b = slurp("sdmc:/switch/ps4nx/splash.png", &sz); int png = b != NULL;
        if (!b) b = slurp("sdmc:/switch/ps4nx/splash.jpg", &sz);
        if (b) { o.splash[0] = b; o.splash_size[0] = sz; o.splash_png[0] = png; o.splash_count = 1; }
        else for (int i = 1; i <= PX_MAX_SPLASH; ++i) {   /* the built-in ones, shown at random */
            char sp[64]; snprintf(sp, sizeof sp, "romfs:/splash/splash_%d.jpg", i);
            if (!(b = slurp(sp, &sz))) break;
            o.splash[o.splash_count] = b; o.splash_size[o.splash_count] = sz; o.splash_png[o.splash_count++] = 0;
        }
    }
    px_log("convert: 첫 화면 그림 %d장 넣음", o.splash_count);
    /* Home-menu cover: the SD card's own (sdmc:/switch/ps4nx/cover.png or .jpg) or the one built in for this game. */
    size_t cover_size = 0;
    uint8_t *cover = slurp("sdmc:/switch/ps4nx/cover.png", &cover_size);
    if (!cover) cover = slurp("sdmc:/switch/ps4nx/cover.jpg", &cover_size);
    if (!cover) { char cp[96]; snprintf(cp, sizeof cp, "romfs:/covers/%s.jpg", g_game.title_id); cover = slurp(cp, &cover_size); }
    o.cover = cover; o.cover_size = cover ? cover_size : 0;
    px_log("convert: 홈 화면 표지 %zu 바이트 %s", o.cover_size, cover ? "넣음" : "게임 아이콘 사용");
    g_prompts_note[0] = 0;
    if (g_prompts_avail && g_use_switch_prompts) {
        char perr[200];
        if (px_prompts_prepare(&g_prompts, &g_game, perr, sizeof perr)) {
            px_log("convert: 스위치 버튼 그림을 건너뜀: %s", perr);
            px_errf(g_prompts_note, sizeof g_prompts_note, "스위치 버튼 그림을 넣지 못했어요 (%s). PS4 버튼으로 만들었어요.", perr);
        } else {
            px_log("convert: 스위치 버튼 그림 적용 (%s, %u 바이트 추가)", g_prompts.archive, g_prompts.extract);
            o.prompts = &g_prompts;
            px_errf(g_prompts_note, sizeof g_prompts_note, "게임 안 버튼 표시: 스위치 (A/B/X/Y)");
        }
        if (g_manual_avail) {
            if (px_prompts_prepare(&g_manual, &g_game, perr, sizeof perr)) px_log("convert: 스위치 설명서 패치를 건너뜀: %s", perr);
            else { px_log("convert: 스위치 설명서 패치 적용 (%s)", g_manual.archive); o.manual = &g_manual; }
        }
    } else {
        px_errf(g_prompts_note, sizeof g_prompts_note, "게임 안 버튼 표시: PS4");
    }
    int rc;
    /* Installed straight into the SD card: no NSP file is written. */
    px_errf(g_out, sizeof g_out, "%s  [%016llX]  → SD카드에 설치", g_game.title, (unsigned long long)g_an.title_id);
    o.install_storage = NcmStorageId_SdCard;
    px_log("convert: 바로 설치 시작 -> SD카드 (런타임 NSO %zu 바이트, 타이틀 ID %016llX)", o.runtime_nso_size, (unsigned long long)g_an.title_id);
    g_tex_count = 0;
    progress(NULL, 2, 0, 0);
    /* The system's own "loading" clocks (CPU 1785 MHz, the GPU has nothing to do here) while it unpacks. */
    appletSetCpuBoostMode(ApmCpuBoostMode_FastLoad);
    rc = px_texprep_game(&g_game, o.prompts, o.manual, o.progress, o.user, o.cancel, &g_tex_count, err, sizeof err);
    if (!rc) rc = px_convert(&g_game, &g_an, &o, NULL, err, sizeof err);
    appletSetCpuBoostMode(ApmCpuBoostMode_Normal);
    px_log("convert: 압축 풀기 스레드 %d개%s", px_pipe_workers(), px_pipe_workers() ? "" : " (메모리가 부족해 하나씩 처리)");
    if (!rc) rc = px_texprep_mark(g_game.title_id, g_tex_count, err, sizeof err);
    free(nso); free(npdm); free(ini); for (int i = 0; i < o.splash_count; ++i) free((void *)o.splash[i]); free(cover);
    if (rc) {
        px_log("convert: %s: %s (%.0f초)", g_cancel ? "취소" : "실패", err, difftime(time(NULL), g_started));
        snprintf(g_status, sizeof g_status, "%s", err); g_state = ST_ERROR; return NULL;
    }
    px_log("convert: 완료 %s (%.0f초)", g_out, difftime(time(NULL), g_started));
    /* An exefs override left from an earlier test (atmosphere/contents/<TID>/exefs/main) would run instead of the
     * installed runtime: it is renamed to main.old, so the new install's fixes apply. */
    g_exefs_note[0] = 0;
    {
        int moved = 0;
        static const char *names[] = {"main", "main.npdm"};
        for (int i = 0; i < 2; ++i) {
            char from[160], to[168];
            snprintf(from, sizeof from, "sdmc:/atmosphere/contents/%016llX/exefs/%s", (unsigned long long)g_an.title_id, names[i]);
            if (!file_exists(from)) continue;
            snprintf(to, sizeof to, "%s.old", from);
            remove(to);
            if (!rename(from, to)) { ++moved; px_log("convert: 예전 런타임 %s -> %s", from, to); }
            else px_log("convert: 예전 런타임 %s 이름 바꾸기 실패", from);
        }
        if (moved) px_errf(g_exefs_note, sizeof g_exefs_note, "SD카드에 남아 있던 예전 main(atmosphere/contents/%016llX/exefs)을 main.old로 바꿨어요. 이제 새로 설치한 런타임이 실행돼요.", (unsigned long long)g_an.title_id);
    }
    /* Dragon's Crown Pro: Korean text by default */
    static const char *dcp[] = {"CUSA10209", "CUSA07001", "CUSA10454", "CUSA10487"};
    for (int i = 0; i < 4; ++i) if (!strcmp(g_game.title_id, dcp[i])) {
        char p[256];
        mkdir("sdmc:/switch", 0777); mkdir("sdmc:/switch/ps4nx", 0777);
        snprintf(p, sizeof p, "sdmc:/switch/ps4nx/%s", g_game.title_id); mkdir(p, 0777);
        snprintf(p, sizeof p, "sdmc:/switch/ps4nx/%s/user", g_game.title_id); mkdir(p, 0777);
        snprintf(p, sizeof p, "sdmc:/switch/ps4nx/%s/user/dcp.ini", g_game.title_id);
        if (!file_exists(p)) { FILE *f = fopen(p, "w"); if (f) { fputs("text_language=korean\n", f); fclose(f); } }
    }
    g_state = ST_DONE;
    return NULL;
}

static int g_overlay_done;

/* The manual patch alone, as an Atmosphère LayeredFS file for the NSP already installed: no NSP to build again. */
static void *overlay_thread(void *arg) {
    (void)arg;
    char perr[200];
    if (px_prompts_prepare(&g_manual, &g_game, perr, sizeof perr)) {
        px_log("overlay: 실패: %s", perr);
        px_errf(g_status, sizeof g_status, "설명서 패치를 만들지 못했어요.\n%s", perr); g_state = ST_ERROR; return NULL;
    }
    char dir[256];
    snprintf(dir, sizeof dir, "sdmc:/atmosphere/contents/%016llX", (unsigned long long)g_an.title_id);
    mkdir("sdmc:/atmosphere", 0777); mkdir("sdmc:/atmosphere/contents", 0777); mkdir(dir, 0777);
    strncat(dir, "/romfs", sizeof dir - strlen(dir) - 1); mkdir(dir, 0777);
    strncat(dir, "/game", sizeof dir - strlen(dir) - 1); mkdir(dir, 0777);
    snprintf(g_out, sizeof g_out, "%s/%s", dir, g_manual.archive);
    char tmp[sizeof g_out + 8];
    snprintf(tmp, sizeof tmp, "%s.part", g_out);
    FILE *f = fopen(tmp, "wb");
    if (!f) { px_errf(g_status, sizeof g_status, "%s를 만들지 못했어요", tmp); g_state = ST_ERROR; return NULL; }
    const uint64_t total = px_prompts_size(&g_manual);
    const size_t chunk = 4u << 20;
    uint8_t *buf = malloc(chunk);
    int rc = buf ? 0 : -1;
    g_phase = 0; g_total = total; g_done = 0;
    for (uint64_t off = 0; !rc && off < total; off += chunk) {
        if (g_cancel) { rc = -1; break; }
        size_t n = total - off < chunk ? (size_t)(total - off) : chunk;
        rc = px_prompts_read(&g_manual, off, buf, n) || fwrite(buf, 1, n, f) != n ? -1 : 0;
        g_done = off + n;
    }
    free(buf);
    if (fclose(f)) rc = -1;
    if (rc) {
        remove(tmp);
        px_log("overlay: %s", g_cancel ? "취소" : "쓰기 실패");
        px_errf(g_status, sizeof g_status, "%s", g_cancel ? T("취소했어요") : T("SD카드에 쓰지 못했어요 (남은 공간을 확인해 주세요)"));
        g_state = ST_ERROR; return NULL;
    }
    remove(g_out);
    rename(tmp, g_out);
    px_log("overlay: 완료 %s (%llu 바이트)", g_out, (unsigned long long)total);
    g_overlay_done = 1;
    g_state = ST_DONE;
    return NULL;
}

/* Mods: the player characters' files (PLAYER/ in every CPK) and the archives' file lists, copied out to
 * sdmc:/ps4nx/mods/<title id>/ so a mod can be made from them. Nothing in the game is changed. */
static void mkdirs(const char *path) {
    char p[768]; snprintf(p, sizeof p, "%s", path);
    for (char *s = p + 6; *s; ++s) if (*s == '/') { *s = 0; mkdir(p, 0777); *s = '/'; }
    mkdir(p, 0777);
}

static int ci_prefix(const char *s, const char *prefix) {
    for (; *prefix; ++s, ++prefix) if (tolower((unsigned char)*s) != tolower((unsigned char)*prefix)) return 0;
    return 1;
}

static void *extract_thread(void *arg) {
    (void)arg;
    char root[256], p[768], err[256];
    snprintf(root, sizeof root, "sdmc:/ps4nx/mods/%s", g_game.title_id);
    mkdirs(root);
    snprintf(p, sizeof p, "%s/cpk_list.txt", root);
    FILE *list = fopen(p, "w");
    int files = 0, failed = 0;
    uint64_t bytes = 0;
    g_phase = 0; g_done = 0; g_total = 0;
    /* first pass: count what will be copied, for the progress bar */
    for (int pass = 0; pass < 2 && !g_cancel; ++pass) {
        for (int i = 0; i < g_game.file_count && !g_cancel; ++i) {
            const px_gfile *f = &g_game.files[i];
            size_t n = strlen(f->rel);
            if (n < 4 || strcasecmp(f->rel + n - 4, ".cpk")) continue;
            px_cpk c;
            if (px_cpk_open(&c, &g_game, f, err, sizeof err)) { if (pass) px_log("extract: %s", err); continue; }
            if (pass && list) fprintf(list, "=== %s (%d개)\n", f->rel, c.count);
            for (int k = 0; k < c.count && !g_cancel; ++k) {
                const px_cpk_entry *e = &c.entries[k];
                if (pass && list) fprintf(list, "%10llu %10llu %s\n", (unsigned long long)e->size, (unsigned long long)e->extract_size, e->path);
                if (!ci_prefix(e->path, "PLAYER/")) continue;
                if (!pass) { g_total += e->extract_size; continue; }
                size_t sz = 0;
                uint8_t *d = px_cpk_read(&c, e, &sz);
                snprintf(p, sizeof p, "%s/%s/%s", root, f->rel, e->path);
                char *slash = strrchr(p, '/'); *slash = 0; mkdirs(p); *slash = '/';
                FILE *o = d ? fopen(p, "wb") : NULL;
                if (o && fwrite(d, 1, sz, o) == sz) { ++files; bytes += sz; } else { ++failed; px_log("extract: %s 실패", p); }
                if (o) fclose(o);
                free(d);
                g_done += e->extract_size;
            }
            px_cpk_close(&c);
        }
    }
    if (list) fclose(list);
    px_log("extract: 캐릭터 파일 %d개 (%llu 바이트), 실패 %d개 -> %s", files, (unsigned long long)bytes, failed, root);
    if (g_cancel) { px_errf(g_status, sizeof g_status, "꺼내기를 취소했어요."); g_state = ST_ERROR; return NULL; }
    px_errf(g_out, sizeof g_out, "%s  (%d개, %llu MB%s)", root, files, (unsigned long long)(bytes >> 20), failed ? T(", 일부 실패") : "");
    g_overlay_done = 4;
    g_state = ST_DONE;
    return NULL;
}

static void start_thread(void *(*fn)(void *), void *arg) {
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 1 << 20);
    pthread_create(&t, &a, fn, arg);
    pthread_detach(t);
}

/* ---------------- drawing ---------------- */
static void header(const char *sub) {
    ui_rect(0, 0, UI_W, 88, C_PANEL);
    ui_rect(0, 0, UI_W, 6, C_RED);
    ui_text(48, 22, 34, C_TEXT, "PS4NX", 0);
    static const char credit[] = "제작자 : 디시인사이드 스위치CFW 갤러리 -루카-";
    ui_text(UI_W - 32 - ui_text_width(18, credit), 14, 18, C_MUTE, credit, 0);
    if (sub) ui_text(560, 48, 20, C_MUTE, sub, UI_W - 560 - 32);
}
static void footer(const char *keys) {
    ui_rect(0, UI_H - 64, UI_W, 64, C_PANEL);
    ui_text(48, UI_H - 46, 24, C_TEXT, keys, 0);
}
static void human(char *o, size_t n, uint64_t b) {
    if (b >= (1ull << 30)) snprintf(o, n, "%.2f GB", b / 1073741824.0);
    else snprintf(o, n, "%.1f MB", b / 1048576.0);
}

static void draw_list(int sel, int top, int applet) {
    header(T("SD카드의 PS4 게임"));
    if (applet) {
        ui_rect(48, 100, UI_W - 96, 44, RGB(70, 50, 10));
        ui_text(64, 108, 22, C_WARN, T("앨범에서 실행 중이에요. 큰 게임은 메모리가 모자랄 수 있어요 — 게임을 R 버튼을 누른 채 실행해 주세요."), UI_W - 130);
    }
    int y0 = applet ? 160 : 112;
    if (!g_count) {
        ui_text(64, y0 + 20, 28, C_TEXT, T("아직 게임이 없어요"), 0);
        ui_text(64, y0 + 70, 24, C_MUTE, T("• 복호화된 PS4 PKG(fPKG)를 sdmc:/ps4nx/pkg/ 에 넣어 주세요"), 0);
        ui_text(64, y0 + 106, 24, C_MUTE, T("  업데이트 PKG도 같은 폴더에 넣으면 자동으로 합쳐요"), 0);
        ui_text(64, y0 + 142, 24, C_MUTE, T("• 이미 풀어둔 게임 폴더는 sdmc:/ps4nx/games/<이름>/ 에 넣어 주세요"), 0);
        ui_text(64, y0 + 178, 24, C_MUTE, T("• 설치하려면 sdmc:/switch/prod.keys 와 사인패치(sigpatches)가 필요해요"), 0);
    }
    int rows = (UI_H - 64 - y0 - 10) / 64;
    for (int i = top; i < g_count && i < top + rows; ++i) {
        int y = y0 + (i - top) * 64;
        if (i == sel) ui_rect(32, y, UI_W - 64, 60, C_SEL);
        entry *e = &g_list[i];
        ui_rect(48, y + 14, 90, 32, e->is_pkg ? C_BLUE : C_MUTE);
        ui_text(56, y + 18, 20, RGB(10, 12, 18), e->is_pkg ? "PKG" : T("폴더"), 0);
        ui_text(156, y + 8, 26, C_TEXT, e->title, 760);
        char info[128];
        if (e->upd_ver[0]) px_errf(info, sizeof info, "%s  v%s → 업데이트 %s", e->title_id, e->ver, e->upd_ver);
        else snprintf(info, sizeof info, "%s  v%s", e->title_id, e->ver);
        ui_text(156, y + 38, 18, C_MUTE, info, 760);
    }
    footer(T("\uE0E0 선택    \uE0E3 새로고침    \uE0F0 디스코드    \uE0EF 종료"));
}

static void draw_detail(void) {
    header(g_game.title_id);
    char b1[64], b2[64], b3[64], line[256];
    ui_text(48, 110, 34, C_TEXT, g_game.title, UI_W - 96);
    px_errf(line, sizeof line, "%s · 버전 %s · 파일 %d개", g_game.title_id, g_game.app_ver[0] ? g_game.app_ver : g_game.version, g_game.file_count);
    ui_text(48, 158, 24, C_MUTE, line, 0);
    human(b1, sizeof b1, g_game.total_size); human(b2, sizeof b2, g_an.nsp_estimate); human(b3, sizeof b3, g_free_space);
    px_errf(line, sizeof line, "게임 데이터 %s → 설치 크기 약 %s (SD 남은 공간 %s)", b1, b2, b3);
    ui_text(48, 196, 24, g_free_space && g_free_space < g_an.nsp_estimate ? C_RED : C_MUTE, line, 0);

    int total = g_an.rep.unresolved, ok = g_an.runtime_ok;
    int pct = total ? ok * 100 / total : 100;
    ui_rect(48, 250, UI_W - 96, 210, C_PANEL);
    ui_text(72, 266, 26, C_TEXT, T("호환성 검사"), 0);
    char big[16]; snprintf(big, sizeof big, "%d%%", pct);
    uint32_t col = g_an.runtime_missing == 0 ? C_OK : g_an.runtime_missing <= 5 ? C_WARN : C_RED;
    ui_text(72, 306, 72, col, big, 0);
    px_errf(line, sizeof line, "런타임이 대신 처리할 PS4 함수 %d개 중 %d개를 갖췄어요", total, ok);
    ui_text(300, 316, 24, C_TEXT, line, 0);
    const char *verdict = g_an.runtime_missing == 0 ? T("필요한 함수가 모두 있어요. 실행될 가능성이 높아요.") :
                          g_an.runtime_missing <= 5 ? T("몇 개가 없어요. 게임이 그 함수를 부르지 않으면 괜찮아요.") :
                          T("없는 함수가 많아요. 실행 중 멈출 수 있어요 (\uE0E2로 목록 확인).");
    ui_text(300, 352, 24, col, verdict, UI_W - 380);
    px_errf(line, sizeof line, "게임 동봉 모듈 %d개 연결 · 직접 연결 %d개 · 부족한 라이브러리 %d개", g_an.module_count, g_an.rep.native_bindings, g_an.missing_libs);
    ui_text(72, 402, 20, C_MUTE, line, 0);
    if (g_runtime_version[0]) {
        px_errf(line, sizeof line, "설치되는 런타임: %s", g_runtime_version);
        ui_text(72, 428, 20, C_TEXT, line, 0);
        if (is_dcp_title(g_game.title_id)) {
            const int known = known_eboot(g_an.image_json);
            ui_text(500, 428, 20, known ? C_OK : C_WARN,
                    known ? T("게임 파일: 확인된 원본") : T("게임 파일: 다시 포장된 PKG (실행될 때 한 번 더 확인해요)"), UI_W - 580);
        }
    }
    if (g_prompts_avail)
        ui_text(48, 470, 24, C_TEXT, g_use_switch_prompts ? T("게임 안 버튼 표시: 스위치 (\uE0E3로 PS4로 바꾸기)") : T("게임 안 버튼 표시: PS4 (\uE0E3로 스위치로 바꾸기)"), 0);
    else
        ui_text(48, 470, 24, C_MUTE, T("게임 안 버튼 표시: PS4 (이 게임/판용 스위치 버튼 그림은 아직 없어요)"), 0);
    ui_text(48, 510, 22, C_MUTE, T("\uE0E0 SD카드에 바로 설치해요 (NSP 파일은 만들지 않아요). 사인패치(sigpatches)가 필요해요."), 0);
    ui_text(48, 544, 22, C_MUTE, T("세이브와 설정은 sdmc:/switch/ps4nx/<타이틀ID>/ 에 저장돼요."), 0);
    if (g_manual_avail && is_dcp_title(g_game.title_id))
        ui_text(48, 580, 22, C_TEXT, T("설명서 조작 방법(스위치판): 이미 설치했다면 \uE0E5로 이것만 바로 적용할 수 있어요 (다시 설치 안 해도 돼요)."), UI_W - 96);
    /* Above the footer bar (it starts at UI_H - 64): right under the last line shown. */
    const int discord_y = g_manual_avail && is_dcp_title(g_game.title_id) ? 614 : 580;
    ui_text(48, discord_y, 22, C_OK, T("\uE0F0 디스코드 커뮤니티: 정보 공유와 질문은 여기서! QR코드로 바로 들어와요."), UI_W - 96);
    footer(g_prompts_avail ? T("\uE0E0 설치하기    \uE0E3 버튼 표시    \uE0E2 없는 함수    \uE0F0 디스코드    \uE0E1 뒤로")
                           : T("\uE0E0 설치하기    \uE0E2 없는 함수 보기    \uE0F0 디스코드    \uE0E1 뒤로"));
}

#include "discord_qr.h"
/* The Discord invite as a QR code, over whatever screen is open. */
static void draw_discord_qr(void) {
    const int cell = 13, size = PX_DISCORD_QR_N * cell, quiet = cell * 3;
    const int box = size + quiet * 2, x0 = (UI_W - box) / 2, y0 = (UI_H - box) / 2 - 24;
    ui_rect(0, 0, UI_W, UI_H, RGB(10, 10, 14));
    ui_rect(x0, y0, box, box, RGB(255, 255, 255));
    for (int y = 0; y < PX_DISCORD_QR_N; ++y)
        for (int x = 0; x < PX_DISCORD_QR_N; ++x)
            if (kDiscordQr[y][x] == '#') ui_rect(x0 + quiet + x * cell, y0 + quiet + y * cell, cell, cell, RGB(0, 0, 0));
    const char *title = T("PS4NX 디스코드 커뮤니티");
    ui_text((UI_W - ui_text_width(30, title)) / 2, y0 - 46, 30, C_TEXT, title, 0);
    const char *invite = T("포팅 팁과 실행되는 게임 정보를 함께 나눠요. 막히는 건 언제든 편하게 물어보세요!");
    ui_text((UI_W - ui_text_width(22, invite)) / 2, y0 + box + 12, 22, C_TEXT, invite, 0);
    const char *url = "discord.gg/p5gKGcvuP";
    ui_text((UI_W - ui_text_width(22, url)) / 2, y0 + box + 44, 22, C_MUTE, url, 0);
    footer(T("\uE0F0 / \uE0E1 닫기"));
}

static void draw_missing(int top) {
    header(T("런타임에 없는 PS4 함수"));
    if (!g_an.runtime_missing) ui_text(64, 120, 26, C_OK, T("없는 함수가 없어요."), 0);
    for (int i = top; i < g_an.runtime_missing && i < top + 16; ++i)
        ui_text(64, 110 + (i - top) * 32, 22, C_TEXT, g_an.missing[i], 0);
    footer(T("↑↓ 스크롤    \uE0E1 뒤로"));
}

static void draw_convert(void) {
    header(g_game.title);
    const char *label = g_overlay_done == 3 ? T("캐릭터 파일을 꺼내는 중 (PLAYER/)")
                        : g_overlay_done == 2 ? T("설명서 패치 파일을 쓰는 중")
                        : g_phase == 2 ? T("1/3 대용량 텍스처 최적화 중") : g_phase == 0 ? T("2/3 게임 데이터를 설치하는 중") : T("3/3 설치한 데이터를 확인하는 중");
    ui_text(64, 160, 30, C_TEXT, label, 0);
    uint64_t t = g_total ? g_total : 1;
    int w = (int)((UI_W - 128) * (double)g_done / (double)t);
    ui_rect(64, 230, UI_W - 128, 36, C_PANEL);
    ui_rect(64, 230, w, 36, g_phase ? C_BLUE : C_RED);
    char b1[64], b2[64], line[256];
    human(b1, sizeof b1, g_done); human(b2, sizeof b2, g_total);
    double el = difftime(time(NULL), g_started);
    if (g_phase == 2 && !g_overlay_done) px_errf(line, sizeof line, "%d%%   %llu / %llu FTX   경과 %d분 %d초", (int)(100.0 * g_done / t), (unsigned long long)g_done, (unsigned long long)g_total, (int)el / 60, (int)el % 60);
    else px_errf(line, sizeof line, "%d%%   %s / %s   경과 %d분 %d초", (int)(100.0 * g_done / t), b1, b2, (int)el / 60, (int)el % 60);
    ui_text(64, 290, 24, C_MUTE, line, 0);
    ui_text(64, 360, 22, C_MUTE, T("끝날 때까지 SD카드를 빼거나 전원을 끄지 마세요."), 0);
    footer(g_cancel ? T("취소하는 중…") : T("\uE0E1 취소"));
}

static void draw_done(void) {
    header(T("완료"));
    if (g_overlay_done == 4) {
        ui_text(64, 140, 34, C_OK, T("캐릭터 파일을 꺼냈어요!"), 0);
        ui_text(64, 200, 24, C_TEXT, g_out, UI_W - 128);
        ui_text(64, 260, 24, C_MUTE, T("PLAYER/ 폴더의 캐릭터 그림(.FTX)과 부위 정보(.MBS), 그리고 전체 파일 목록(cpk_list.txt)이 들어 있어요."), UI_W - 128);
        ui_text(64, 330, 24, C_MUTE, T("모드를 만든 뒤에는 이 폴더를 지워도 돼요. 게임 파일은 바뀌지 않았어요."), UI_W - 128);
        footer(T("\uE0E1 목록으로    \uE0EF 종료"));
        return;
    }
    if (g_overlay_done == 1) {
        ui_text(64, 140, 34, C_OK, T("설명서 패치를 적용했어요!"), 0);
        ui_text(64, 200, 24, C_TEXT, g_out, UI_W - 128);
        ui_text(64, 260, 24, C_MUTE, T("설치된 게임을 다시 실행하면 옵션 → 설명서의 조작 방법이 스위치판으로 나와요."), UI_W - 128);
        ui_text(64, 296, 24, C_MUTE, T("되돌리려면 이 파일을 지우면 돼요."), 0);
        footer(T("\uE0E1 목록으로    \uE0EF 종료"));
        return;
    }
    ui_text(64, 140, 34, C_OK, T("설치했어요!"), 0);
    ui_text(64, 200, 24, C_TEXT, g_out, UI_W - 128);
    if (g_prompts_note[0]) ui_text(64, 380, 24, C_TEXT, g_prompts_note, UI_W - 128);
    if (g_exefs_note[0]) ui_text(64, 452, 24, C_OK, g_exefs_note, UI_W - 128);
    char texline[160]; px_errf(texline, sizeof texline, "대용량 텍스처 최적화 완료 (%d개)", g_tex_count);
    ui_text(64, 540, 24, C_OK, texline, UI_W - 128);
    ui_text(64, 260, 24, C_MUTE, T("1. 홈 메뉴에서 게임 아이콘으로 실행하세요 (사인패치 필요). L3+R3로 설정 메뉴를 열 수 있어요."), UI_W - 128);
    ui_text(64, 296, 24, C_MUTE, T("2. 원본 PKG는 이제 지워도 돼요."), 0);
    ui_text(64, 332, 24, C_MUTE, T("3. 아이콘이 바로 안 보이면 홈 메뉴로 나갔다 오면 나와요."), 0);
    footer(T("\uE0E1 목록으로    \uE0EF 종료"));
}

static void draw_error(void) {
    header(T("문제가 생겼어요"));
    int y = 140;
    char buf[512]; snprintf(buf, sizeof buf, "%s", g_status);
    for (char *line = strtok(buf, "\n"); line; line = strtok(NULL, "\n"), y += 40) ui_text(64, y, 26, C_RED, line, UI_W - 128);
    footer(T("\uE0E1 목록으로"));
}

/* ---------------- first screen: language ---------------- */
static const char *const kLangNames[3] = {"한국어", "English", "日本語"};
#define LANG_FILE "sdmc:/ps4nx/installer_lang.txt"

/* The last choice, or the console's language the first time. */
static int initial_lang(void) {
    FILE *f = fopen(LANG_FILE, "r");
    if (f) {
        char b[8] = {0};
        const int n = (int)fread(b, 1, sizeof b - 1, f);
        fclose(f);
        if (n > 0 && b[0] >= '0' && b[0] <= '2') return b[0] - '0';
    }
    int lang = PX_LANG_KO;
    u64 code = 0;
    SetLanguage sl;
    if (R_SUCCEEDED(setInitialize())) {
        if (R_SUCCEEDED(setGetSystemLanguage(&code)) && R_SUCCEEDED(setMakeLanguage(code, &sl)))
            lang = sl == SetLanguage_KO ? PX_LANG_KO : sl == SetLanguage_JA ? PX_LANG_JA : PX_LANG_EN;
        setExit();
    }
    return lang;
}

static void save_lang(int lang) {
    FILE *f = fopen(LANG_FILE, "w");
    if (f) { fprintf(f, "%d\n", lang); fclose(f); }
}

static void apply_lang(int lang) {
    px_lang_set(lang);
    ui_set_japanese_first(lang == PX_LANG_JA);
}

static void draw_lang(int sel) {
    px_lang_set(sel); /* the header and keys in the language under the cursor */
    header(NULL);
    static const char title[] = "언어 / Language / 言語";
    ui_set_japanese_first(sel == PX_LANG_JA);
    ui_text((UI_W - ui_text_width(30, title)) / 2, 170, 30, C_TEXT, title, 0);
    for (int i = 0; i < 3; ++i) {
        const int y = 250 + i * 86, w = 420, x = (UI_W - w) / 2;
        ui_rect(x, y, w, 70, i == sel ? C_SEL : C_PANEL);
        if (i == sel) ui_rect(x, y, 6, 70, C_RED);
        ui_text(x + (w - ui_text_width(32, kLangNames[i])) / 2, y + 16, 32, i == sel ? C_TEXT : C_MUTE, kLangNames[i], 0);
    }
    static const char *const keys[3] = {"\uE0E0 선택    \uE0EF 종료", "\uE0E0 Select    \uE0EF Exit", "\uE0E0 決定    \uE0EF 終了"};
    footer(keys[sel]);
}

/* The first screen's picture, darkened: romfs:/bg.jpg as framebuffer pixels. */
static uint32_t *load_background(void) {
    size_t n = 0;
    uint8_t *jpg = slurp("romfs:/bg.jpg", &n);
    if (!jpg) return NULL;
    int w = 0, h = 0, c = 0;
    uint8_t *rgb = stbi_load_from_memory(jpg, (int)n, &w, &h, &c, 3);
    free(jpg);
    if (!rgb || w != UI_W || h != UI_H) { if (rgb) stbi_image_free(rgb); return NULL; }
    uint32_t *px = malloc((size_t)UI_W * UI_H * 4);
    if (px) for (size_t i = 0; i < (size_t)UI_W * UI_H; ++i) px[i] = RGB(rgb[i * 3], rgb[i * 3 + 1], rgb[i * 3 + 2]);
    stbi_image_free(rgb);
    return px;
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    romfsInit();
    mkdir("sdmc:/ps4nx", 0777);
    {
        char fw[32] = "?";
        SetSysFirmwareVersion v;
        if (R_SUCCEEDED(setsysInitialize())) { if (R_SUCCEEDED(setsysGetFirmwareVersion(&v))) snprintf(fw, sizeof fw, "%s", v.display_version); setsysExit(); }
        s64 fs = 0; fsFsGetFreeSpace(fsdevGetDeviceFileSystem("sdmc"), "/", &fs);
        px_log("===== PS4NX %s 시작 | 펌웨어 %s | 실행 방식 %d | Atmosphère %s | SD 남은 공간 %lld 바이트 | prod.keys %s =====",
               PX_VERSION, fw, (int)appletGetAppletType(), hosversionIsAtmosphere() ? "예" : "아니요", (long long)fs,
               file_exists("sdmc:/switch/prod.keys") ? "sdmc:/switch/prod.keys" : file_exists("sdmc:/prod.keys") ? "sdmc:/prod.keys" : "없음");
    }
    if (ui_init()) {
        px_log("UI 초기화 실패 (공유 글꼴)"); consoleInit(NULL); printf("UI init failed\n"); consoleUpdate(NULL); svcSleepThread(3000000000ull); return 1; }
    appletSetAutoSleepDisabled(true);
    appletSetMediaPlaybackState(true);
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad; padInitializeDefault(&pad);
    int applet = appletGetAppletType() != AppletType_Application && appletGetAppletType() != AppletType_SystemApplication;
    uint32_t *background = load_background();
    ui_set_background(background);
    int sel = 0, top = 0, mtop = 0;
    int scanned = 0;
    int lang_chosen = 0, lang_sel = initial_lang();
    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 k = padGetButtonsDown(&pad);
        int st = g_state;
        if (!lang_chosen) {
            if (k & HidNpadButton_Plus) break;
            if ((k & HidNpadButton_AnyDown) && lang_sel < 2) ++lang_sel;
            if ((k & HidNpadButton_AnyUp) && lang_sel > 0) --lang_sel;
            if (k & HidNpadButton_A) {
                lang_chosen = 1;
                apply_lang(lang_sel);
                save_lang(lang_sel);
                px_log("언어: %s", kLangNames[lang_sel]);
                continue;
            }
            ui_begin(C_BG); draw_lang(lang_sel); ui_end();
            continue;
        }
        if (!scanned) {
            ui_begin(C_BG); header(NULL); ui_text(64, 140, 28, C_TEXT, T("SD카드에서 게임을 찾는 중…"), 0); ui_end();
            scan(); scanned = 1; sel = top = 0;
            continue;
        }
        if (g_show_qr) {
            if (k & (HidNpadButton_Minus | HidNpadButton_B)) g_show_qr = 0;
            ui_begin(C_BG); draw_discord_qr(); ui_end();
            continue;
        }
        if ((k & HidNpadButton_Minus) && st != ST_CONVERT && st != ST_BUSY) {
            g_show_qr = 1;
            continue;
        }
        if (st == ST_LIST) {
            if (k & HidNpadButton_Plus) break;
            if (k & HidNpadButton_Y) { scanned = 0; continue; }
            if ((k & (HidNpadButton_AnyDown)) && sel + 1 < g_count) ++sel;
            if ((k & (HidNpadButton_AnyUp)) && sel > 0) --sel;
            int y0 = applet ? 160 : 112, rows = (UI_H - 64 - y0 - 10) / 64;
            if (sel < top) top = sel;
            if (sel >= top + rows) top = sel - rows + 1;
            if ((k & HidNpadButton_A) && g_count) { g_state = ST_BUSY; start_thread(analyze_thread, &g_list[sel]); }
        } else if (st == ST_DETAIL) {
            if (k & HidNpadButton_B) g_state = ST_LIST;
            if (k & HidNpadButton_X) { mtop = 0; g_state = ST_MISSING; }
            if ((k & HidNpadButton_Y) && g_prompts_avail) {
                g_use_switch_prompts = !g_use_switch_prompts;
                px_log("detail: 버튼 표시 %s", g_use_switch_prompts ? "스위치" : "PS4");
            }
            if (k & HidNpadButton_A) { g_overlay_done = 0; g_cancel = 0; g_done = 0; g_total = 0; g_phase = 0; g_started = time(NULL); g_state = ST_CONVERT; start_thread(convert_thread, NULL); }
            if (k & HidNpadButton_L) { g_overlay_done = 3; g_cancel = 0; g_done = 0; g_total = 0; g_phase = 0; g_started = time(NULL); g_state = ST_CONVERT; start_thread(extract_thread, NULL); }
            if ((k & HidNpadButton_R) && g_manual_avail) { g_overlay_done = 2; g_cancel = 0; g_done = 0; g_total = 0; g_phase = 0; g_started = time(NULL); g_state = ST_CONVERT; start_thread(overlay_thread, NULL); }
        } else if (st == ST_MISSING) {
            if (k & HidNpadButton_B) g_state = ST_DETAIL;
            if ((k & HidNpadButton_AnyDown) && mtop + 16 < g_an.runtime_missing) ++mtop;
            if ((k & HidNpadButton_AnyUp) && mtop > 0) --mtop;
        } else if (st == ST_CONVERT) {
            if (k & HidNpadButton_B) g_cancel = 1;
        } else if (st == ST_DONE || st == ST_ERROR) {
            if (k & HidNpadButton_B) { g_state = ST_LIST; scanned = 0; }
            if ((k & HidNpadButton_Plus) && st == ST_DONE) break;
        }
        ui_begin(C_BG);
        switch (g_state) {
        case ST_LIST: draw_list(sel, top, applet); break;
        case ST_BUSY: header(NULL); ui_text(64, 140, 28, C_TEXT, T("게임을 확인하는 중… (PKG가 크면 잠시 걸려요)"), 0); break;
        case ST_DETAIL: draw_detail(); break;
        case ST_MISSING: draw_missing(mtop); break;
        case ST_CONVERT: draw_convert(); break;
        case ST_DONE: draw_done(); break;
        default: draw_error(); break;
        }
        ui_end();
    }
    if (g_state == ST_CONVERT || g_state == ST_BUSY) { g_cancel = 1; svcSleepThread(500000000ull); }
    px_log("===== 종료 =====");
    ui_exit();
    free(background);
    romfsExit();
    return 0;
}
#endif
