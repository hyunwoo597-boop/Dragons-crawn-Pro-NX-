/* PS4NX Android: JNI bridge over the same converter the Switch installer uses (installer/source). */
#include <jni.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include "convert.h"
#include "log.h"

#define APP_VERSION "1.0.0"

static char g_assets[512];
static px_game g_game; static px_analysis g_an; static int g_have;
static uint8_t *g_splash; static size_t g_splash_size; static int g_splash_png;
static uint8_t *g_cover; static size_t g_cover_size;
static px_prompt_patch g_prompts, g_manual; static int g_prompts_avail, g_manual_avail;
static volatile int g_cancel;
static volatile int g_phase; static volatile uint64_t g_done, g_total;

static uint8_t *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseeko(f, 0, SEEK_END); off_t l = ftello(f); fseeko(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)l + 1);
    if (b && fread(b, 1, (size_t)l, f) != (size_t)l) { free(b); b = NULL; }
    if (b) b[l] = 0;
    fclose(f);
    if (n) *n = (size_t)l;
    return b;
}
/* Real UTF-8 -> String (NewStringUTF wants modified UTF-8, which breaks characters outside the BMP). */
static jstring S(JNIEnv *e, const char *s) {
    jsize n = (jsize)strlen(s);
    jbyteArray b = (*e)->NewByteArray(e, n);
    (*e)->SetByteArrayRegion(e, b, 0, n, (const jbyte *)s);
    jclass sc = (*e)->FindClass(e, "java/lang/String");
    jmethodID ctor = (*e)->GetMethodID(e, sc, "<init>", "([BLjava/lang/String;)V");
    jstring r = (jstring)(*e)->NewObject(e, sc, ctor, b, (*e)->NewStringUTF(e, "UTF-8"));
    (*e)->DeleteLocalRef(e, b); (*e)->DeleteLocalRef(e, sc);
    return r;
}
static void progress(void *u, int ph, uint64_t d, uint64_t t) { (void)u; g_phase = ph; g_done = d; g_total = t; }

JNIEXPORT void JNICALL Java_com_luka_ps4nx_Native_init(JNIEnv *e, jclass c, jstring assets, jstring log) {
    (void)c;
    const char *a = (*e)->GetStringUTFChars(e, assets, 0), *l = (*e)->GetStringUTFChars(e, log, 0);
    snprintf(g_assets, sizeof g_assets, "%s", a);
    px_log_open(l);
    px_log("PS4NX 이식기 (안드로이드) %s 시작", APP_VERSION);
    (*e)->ReleaseStringUTFChars(e, assets, a); (*e)->ReleaseStringUTFChars(e, log, l);
}

JNIEXPORT void JNICALL Java_com_luka_ps4nx_Native_log(JNIEnv *e, jclass c, jstring msg) {
    (void)c;
    const char *m = (*e)->GetStringUTFChars(e, msg, 0);
    px_log("%s", m);
    (*e)->ReleaseStringUTFChars(e, msg, m);
}

/* Returns the result text; starts with "ERR:" on failure. */
/* base_fd/upd_fd: PKG files from the system picker; or folder (not NULL): an extracted game folder. */
JNIEXPORT jstring JNICALL Java_com_luka_ps4nx_Native_analyze(JNIEnv *e, jclass c, jint base_fd, jint upd_fd, jstring folder) {
    (void)c;
    char err[256], bp[32], up[32], dir[700] = "";
    if (folder) {
        const char *f = (*e)->GetStringUTFChars(e, folder, 0);
        snprintf(dir, sizeof dir, "%s", f);
        (*e)->ReleaseStringUTFChars(e, folder, f);
    }
    if (g_have) { px_prompts_free(&g_prompts); px_prompts_free(&g_manual); px_analysis_free(&g_an); px_game_close(&g_game); g_have = 0; }
    g_prompts_avail = 0; g_manual_avail = 0;
    snprintf(bp, sizeof bp, "fd:%d", base_fd); snprintf(up, sizeof up, "fd:%d", upd_fd);
    if (dir[0]) px_log("analyze: 시작 (압축 푼 폴더 %s)", dir);
    else px_log("analyze: 시작%s", upd_fd >= 0 ? " (본체+업데이트)" : "");
    time_t t0 = time(NULL);
    int rc = dir[0] ? px_game_open_folder(&g_game, dir, err, sizeof err)
                    : px_game_open_pkg(&g_game, bp, upd_fd >= 0 ? up : NULL, err, sizeof err);
    if (!rc) { g_have = 1; rc = px_analyze(&g_game, &g_an, err, sizeof err); }
    if (rc) {
        px_log("analyze: 실패: %s", err);
        if (g_have) { px_game_close(&g_game); g_have = 0; }
        char out[300]; snprintf(out, sizeof out, "ERR:%s", err); return S(e, out);
    }
    px_log("analyze: %s | %s | APP_VER %s | 파일 %d개 %llu 바이트 | %.0f초", g_game.title, g_game.title_id, g_game.app_ver,
           g_game.file_count, (unsigned long long)g_game.total_size, difftime(time(NULL), t0));
    px_log("analyze: 가져오기 %d / 직접 %d / 런타임 %d (있음 %d, 없음 %d) | NSP 예상 %llu 바이트",
           g_an.rep.imports, g_an.rep.native_bindings, g_an.rep.unresolved, g_an.runtime_ok, g_an.runtime_missing,
           (unsigned long long)g_an.nsp_estimate);
    for (int i = 0; i < g_an.runtime_missing; ++i) px_log("analyze: 없는 함수 %s", g_an.missing[i]);
    char pp[700];
    snprintf(pp, sizeof pp, "%s/prompts/%s.pxcpk", g_assets, g_game.title_id);
    g_prompts_avail = px_prompts_load(&g_prompts, pp) == 0;
    px_log("analyze: 스위치 버튼 그림 패치 %s", g_prompts_avail ? "있음" : "없음");
    snprintf(pp, sizeof pp, "%s/prompts/%s.manual.pxcpk", g_assets, g_game.title_id);
    g_manual_avail = px_prompts_load(&g_manual, pp) == 0;
    px_log("analyze: 스위치 설명서(조작 방법) 패치 %s", g_manual_avail ? "있음" : "없음");

    size_t cap = 4096 + (size_t)g_an.runtime_missing * 80, o = 0;
    char *t = malloc(cap);
#define P(...) o += (size_t)snprintf(t + o, cap - o, __VA_ARGS__)
    P("게임: %s\n타이틀 ID: %s  /  버전: %s\n", g_game.title, g_game.title_id, g_game.app_ver);
    P("입력: %s\n", g_game.folder[0] ? "압축 푼 게임 폴더" : g_game.layer_count == 2 ? "본체 PKG + 업데이트 PKG" : "본체 PKG");
    P("게임 데이터: %.2f GB (파일 %d개)\n", g_game.total_size / 1073741824.0, g_game.file_count);
    P("만들어질 NSP: 약 %.2f GB\n", g_an.nsp_estimate / 1073741824.0);
    P("스위치 타이틀 ID: %016llX\n", (unsigned long long)g_an.title_id);
    P("동봉 모듈:");
    for (int i = 0; i < g_an.module_count; ++i) P(" %s", g_an.modules[i]);
    P("\n\n[호환성]\n시스템 함수 %d개 중 런타임에 있음 %d개, 없음 %d개\n", g_an.rep.unresolved, g_an.runtime_ok, g_an.runtime_missing);
    if (g_an.runtime_missing == 0) P("→ 모든 함수가 준비되어 있어요.\n");
    else P("→ 없는 함수가 있어 실행이 안 되거나 중간에 멈출 수 있어요.\n");
    P("스위치 버튼 그림: %s\n", g_prompts_avail ? "지원 (설정 가능)" : "이 게임/판용 패치 없음 (PS4 버튼)");
    if (g_an.runtime_missing) {
        P("\n[없는 함수 NID#라이브러리]\n");
        for (int i = 0; i < g_an.runtime_missing && o + 100 < cap; ++i) P("%s\n", g_an.missing[i]);
    }
#undef P
    jstring r = S(e, t); free(t);
    return r;
}

JNIEXPORT jboolean JNICALL Java_com_luka_ps4nx_Native_hasPrompts(JNIEnv *e, jclass c) { (void)e; (void)c; return g_have && g_prompts_avail; }
JNIEXPORT jstring JNICALL Java_com_luka_ps4nx_Native_titleId(JNIEnv *e, jclass c) { (void)c; return S(e, g_have ? g_game.title_id : ""); }
JNIEXPORT jstring JNICALL Java_com_luka_ps4nx_Native_nspName(JNIEnv *e, jclass c) {
    (void)c;
    char name[300], out[340]; size_t o = 0;
    for (const char *s = g_have ? g_game.title : "game"; *s && o + 1 < sizeof name; ++s) {
        unsigned char ch = (unsigned char)*s;
        name[o++] = (ch < 32 || strchr("\\/:*?\"<>|", ch)) ? '_' : (char)ch;
    }
    name[o] = 0;
    snprintf(out, sizeof out, "%s [%016llX].nsp", name, (unsigned long long)(g_have ? g_an.title_id : 0));
    return S(e, out);
}
JNIEXPORT jlong JNICALL Java_com_luka_ps4nx_Native_nspSize(JNIEnv *e, jclass c) { (void)e; (void)c; return g_have ? (jlong)g_an.nsp_estimate : 0; }

/* out: "fd:N" (one file) or "split:N,N,..." (a split NSP's parts 00, 01, ...); keys: prod.keys text.
 * Returns "OK:" + note on success, else the error (Korean). */
JNIEXPORT jstring JNICALL Java_com_luka_ps4nx_Native_convert(JNIEnv *e, jclass c, jstring out, jstring keys_text, jboolean use_prompts) {
    (void)c;
    char err[256], op[512], note[300] = "";
    if (!g_have) return S(e, "먼저 PKG를 분석해 주세요.");
    px_convert_opts o; memset(&o, 0, sizeof o);
    const char *k = (*e)->GetStringUTFChars(e, keys_text, 0);
    int krc = px_keys_parse(k, &o.keys);
    (*e)->ReleaseStringUTFChars(e, keys_text, k);
    if (krc) { px_log("convert: prod.keys에 header_key/key_area_key_application_00 없음"); return S(e, "prod.keys에 header_key 또는 key_area_key_application_00이 없어요.\nLockpick_RCM으로 뽑은 키 파일인지 확인해 주세요."); }
    char p[700];
    snprintf(p, sizeof p, "%s/runtime/main", g_assets); uint8_t *nso = slurp(p, &o.runtime_nso_size);
    snprintf(p, sizeof p, "%s/runtime/main.npdm", g_assets); uint8_t *npdm = slurp(p, &o.npdm_size);
    snprintf(p, sizeof p, "%s/runtime/nx.ini", g_assets); char *ini = (char *)slurp(p, NULL);
    if (!nso || !npdm) { free(nso); free(npdm); free(ini); px_log("convert: 앱 안에 런타임 없음"); return S(e, "앱 안에 런타임이 없어요 (빌드 오류)"); }
    o.runtime_nso = nso; o.npdm_template = npdm; o.nx_ini = ini;
    o.progress = progress; o.cancel = &g_cancel;
    /* First-screen picture: set by the app (the SD card's own), else the one built into the app. */
    int own_splash = 0;
    if (g_splash && g_splash_size) { o.splash[0] = g_splash; o.splash_size[0] = g_splash_size; o.splash_png[0] = g_splash_png; o.splash_count = 1; }
    else for (int i = 1; i <= PX_MAX_SPLASH; ++i) {   /* the built-in ones, shown at random */
        size_t sz = 0; snprintf(p, sizeof p, "%s/splash/splash_%d.jpg", g_assets, i);
        uint8_t *b = slurp(p, &sz);
        if (!b) break;
        o.splash[o.splash_count] = b; o.splash_size[o.splash_count] = sz; o.splash_png[o.splash_count++] = 0; own_splash = 1;
    }
    px_log("convert: 첫 화면 그림 %d장", o.splash_count);
    /* Home-menu cover: set by the app (the SD card's own), else the one built in for this game. */
    uint8_t *cover = NULL; size_t cover_size = 0;
    if (g_cover && g_cover_size) { o.cover = g_cover; o.cover_size = g_cover_size; }
    else {
        snprintf(p, sizeof p, "%s/covers/%s.jpg", g_assets, g_game.title_id); cover = slurp(p, &cover_size);
        o.cover = cover; o.cover_size = cover ? cover_size : 0;
    }
    px_log("convert: 홈 화면 표지 %zu 바이트", o.cover_size);
    g_cancel = 0; g_phase = 0; g_done = 0; g_total = 0;
    if (use_prompts && g_prompts_avail) {
        char perr[200];
        if (px_prompts_prepare(&g_prompts, &g_game, perr, sizeof perr)) {
            px_log("convert: 스위치 버튼 그림을 건너뜀: %s", perr);
            snprintf(note, sizeof note, "스위치 버튼 그림을 넣지 못해 PS4 버튼으로 만들었어요 (%s)", perr);
        } else { px_log("convert: 스위치 버튼 그림 적용 (%s)", g_prompts.archive); o.prompts = &g_prompts; }
        if (g_manual_avail) {
            if (px_prompts_prepare(&g_manual, &g_game, perr, sizeof perr)) px_log("convert: 스위치 설명서 패치를 건너뜀: %s", perr);
            else { px_log("convert: 스위치 설명서 패치 적용 (%s)", g_manual.archive); o.manual = &g_manual; }
        }
    }
    {
        const char *o2 = (*e)->GetStringUTFChars(e, out, 0);
        snprintf(op, sizeof op, "%s", o2);
        (*e)->ReleaseStringUTFChars(e, out, o2);
    }
    time_t t0 = time(NULL);
    px_log("convert: 시작 (런타임 NSO %zu 바이트, 타이틀 ID %016llX)", o.runtime_nso_size, (unsigned long long)g_an.title_id);
    int rc = px_convert(&g_game, &g_an, &o, op, err, sizeof err);
    free(nso); free(npdm); free(ini); if (own_splash) for (int i = 0; i < o.splash_count; ++i) free((void *)o.splash[i]); free(cover);
    if (rc) { px_log("convert: %s: %s (%.0f초)", g_cancel ? "취소" : "실패", err, difftime(time(NULL), t0)); return S(e, err); }
    px_log("convert: 완료 (%.0f초)", difftime(time(NULL), t0));
    char ok[340]; snprintf(ok, sizeof ok, "OK:%s", note);
    return S(e, ok);
}

JNIEXPORT jlongArray JNICALL Java_com_luka_ps4nx_Native_progress(JNIEnv *e, jclass c) {
    (void)c;
    jlong v[3] = {g_phase, (jlong)g_done, (jlong)g_total};
    jlongArray a = (*e)->NewLongArray(e, 3);
    (*e)->SetLongArrayRegion(e, a, 0, 3, v);
    return a;
}
JNIEXPORT void JNICALL Java_com_luka_ps4nx_Native_cancel(JNIEnv *e, jclass c) { (void)e; (void)c; g_cancel = 1; }

/* The SD card's own first-screen picture (switch/ps4nx/splash.png or .jpg), or null to use the built-in one. */
/* The SD card's own home-menu cover (switch/ps4nx/cover.png or .jpg), or null to use the built-in one. */
JNIEXPORT void JNICALL Java_com_luka_ps4nx_Native_setCover(JNIEnv *e, jclass c, jbyteArray data) {
    (void)c;
    free(g_cover); g_cover = NULL; g_cover_size = 0;
    if (!data) return;
    jsize n = (*e)->GetArrayLength(e, data);
    g_cover = malloc((size_t)n);
    if (!g_cover) return;
    (*e)->GetByteArrayRegion(e, data, 0, n, (jbyte *)g_cover);
    g_cover_size = (size_t)n;
}

JNIEXPORT void JNICALL Java_com_luka_ps4nx_Native_setSplash(JNIEnv *e, jclass c, jbyteArray data, jboolean png) {
    (void)c;
    free(g_splash); g_splash = NULL; g_splash_size = 0;
    if (!data) return;
    jsize n = (*e)->GetArrayLength(e, data);
    g_splash = malloc((size_t)n);
    if (!g_splash) return;
    (*e)->GetByteArrayRegion(e, data, 0, n, (jbyte *)g_splash);
    g_splash_size = (size_t)n; g_splash_png = png ? 1 : 0;
}
