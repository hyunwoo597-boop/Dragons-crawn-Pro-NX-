#include <errno.h>
#include "nx_platform.h"
#include "nx_wait.h"
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifdef __SWITCH__
#include <pthread.h>
#include <switch.h>
#endif

static int g_nx_initialized = 0;
static int g_nxlink_sock = -1;
/* Fixed for the current process; the saved menu setting applies next launch. */
static int g_nx_log_enabled = 0;
int nx_platform_logging_enabled(void) { return g_nx_log_enabled; }

static void ensure_dir(const char *path) {
    char tmp[512];
    size_t len = strlen(path);
    if (len == 0 || len >= sizeof(tmp)) return;
    memcpy(tmp, path, len + 1);
    for (char *p = tmp + 1; *p; ++p) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0777);
            *p = '/';
        }
    }
    mkdir(tmp, 0777);
}

static char *trim(char *s) {
    while (*s == ' ' || *s == '\t') ++s;
    char *end = s + strlen(s);
    while (end > s && (end[-1] == '\n' || end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t')) *--end = '\0';
    return s;
}


/* ---- PS4NX: where the game and its writable folders live ----
 * Installed NSP: the game is in RomFS (romfs:/game/boot.bin) and romfs:/ps4nx.ini names the title,
 * so saves/logs/cache go to sdmc:/switch/ps4nx/<TITLE_ID>. Otherwise the original SD layout. */
static char g_nx_root[256] = "sdmc:/switch/dragons_crown_pro";
static char g_nx_game[256] = "sdmc:/switch/dragons_crown_pro/game";
static int g_nx_romfs = 0;
static int g_nx_roots_done = 0;

static void nx_resolve_roots(void) {
    if (g_nx_roots_done) return;
    g_nx_roots_done = 1;
#ifdef __SWITCH__
    // Recover the original LayeredFS directory if power was lost between the two renames.
    struct stat game_st;
    const char *game_sd = "sdmc:/atmosphere/contents/01C9940004FC2000/romfs/game";
    if (stat(game_sd, &game_st) != 0 && errno == ENOENT)
        rename("sdmc:/atmosphere/contents/01C9940004FC2000/romfs/.ps4nx102-backup", game_sd);
    if (R_SUCCEEDED(romfsInit())) {
        FILE *b = fopen("romfs:/game/boot.bin", "rb");
        if (b) {
            fclose(b);
            char title[32] = "UNKNOWN";
            FILE *f = fopen("romfs:/ps4nx.ini", "r");
            if (f) {
                char line[256];
                while (fgets(line, sizeof line, f)) {
                    if (!strncmp(line, "TITLE_ID=", 9)) {
                        size_t n = 0;
                        for (const char *c = line + 9; *c && n + 1 < sizeof title; ++c)
                            if ((*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '_' || *c == '-')
                                title[n++] = *c;
                        if (n) title[n] = 0;
                    }
                }
                fclose(f);
            }
            snprintf(g_nx_root, sizeof g_nx_root, "sdmc:/switch/ps4nx/%s", title);
            snprintf(g_nx_game, sizeof g_nx_game, "romfs:/game");
            g_nx_romfs = 1;
        }
    }
#endif
}

/* PS4NX: the system software keyboard with every language (opens in the console language).
 * Returns 1 accepted (text in out), 2 cancelled, 0 when the keyboard could not be shown. */
int nx_platform_keyboard(const char *initial, const char *header, int max_len, char *out, size_t out_size) {
#ifdef __SWITCH__
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0))) return 0;
    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetType(&kbd, SwkbdType_All);
    if (max_len > 0) swkbdConfigSetStringLenMax(&kbd, (u32)(max_len < 500 ? max_len : 500));
    if (header && *header) { swkbdConfigSetHeaderText(&kbd, header); swkbdConfigSetGuideText(&kbd, header); }
    if (initial && *initial) swkbdConfigSetInitialText(&kbd, initial);
    out[0] = 0;
    Result rc = swkbdShow(&kbd, out, out_size);
    swkbdClose(&kbd);
    printf("Switch: keyboard %s (max %d)\n", R_SUCCEEDED(rc) ? "accepted" : "cancelled", max_len);
    return R_SUCCEEDED(rc) ? 1 : 2;
#else
    (void)initial; (void)header; (void)max_len; (void)out; (void)out_size;
    return 0;
#endif
}

int nx_platform_keyboard_digits(const char *initial, const char *header, int max_len, char *out, size_t out_size) {
#ifdef __SWITCH__
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0))) return 0;
    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetType(&kbd, SwkbdType_NumPad);
    if (max_len > 0) swkbdConfigSetStringLenMax(&kbd, (u32)max_len);
    if (header && *header) { swkbdConfigSetHeaderText(&kbd, header); swkbdConfigSetGuideText(&kbd, header); }
    if (initial && *initial) swkbdConfigSetInitialText(&kbd, initial);
    out[0] = 0;
    Result rc = swkbdShow(&kbd, out, out_size);
    swkbdClose(&kbd);
    printf("Switch: number keyboard %s\n", R_SUCCEEDED(rc) ? "accepted" : "cancelled");
    return R_SUCCEEDED(rc) ? 1 : 2;
#else
    (void)initial; (void)header; (void)max_len; (void)out; (void)out_size;
    return 0;
#endif
}

/* PS4NX: the console's standard (Japanese) system font, for the overlay's Japanese menus and the kana and kanji. */
int nx_platform_shared_font_ja(const void **data, size_t *size) {
#ifdef __SWITCH__
    static int inited;
    PlFontData fd;
    if (!inited) { if (R_FAILED(plInitialize(PlServiceType_User))) return 0; inited = 1; }
    if (R_FAILED(plGetSharedFontByType(&fd, PlSharedFontType_Standard))) return 0;
    *data = fd.address; *size = fd.size;
    return 1;
#else
    (void)data; (void)size;
    return 0;
#endif
}

/* PS4NX: the console's Korean system font, for the overlay's Korean menus. */
int nx_platform_shared_font_ko(const void **data, size_t *size) {
#ifdef __SWITCH__
    static int inited;
    PlFontData fd;
    if (!inited) { if (R_FAILED(plInitialize(PlServiceType_User))) return 0; inited = 1; }
    if (R_FAILED(plGetSharedFontByType(&fd, PlSharedFontType_KO))) return 0;
    *data = fd.address; *size = fd.size;
    return 1;
#else
    (void)data; (void)size;
    return 0;
#endif
}

const char *nx_platform_root(void) { nx_resolve_roots(); return g_nx_root; }
const char *nx_platform_game_dir(void) { nx_resolve_roots(); return g_nx_game; }
int nx_platform_game_in_romfs(void) { nx_resolve_roots(); return g_nx_romfs; }

static const char *nx_path(char *buf, size_t size, const char *sub) {
    snprintf(buf, size, "%s/%s", nx_platform_root(), sub);
    return buf;
}

static void nx_apply_env_kv(const char *key, const char *value) {
    if (!strcmp(key, "BOX64_TRACE_FILE") || !strcmp(key, "MESA_LOG_FILE")) return;
    char name[160];
    snprintf(name, sizeof name, "DCP_%s", key);
    setenv(name, value ? value : "", 1);
    /* Box64 and Mesa/Nouveau read their own unprefixed env names. */
    if (!strncmp(key, "BOX64_", 6) || !strncmp(key, "MESA_", 5) ||
        !strncmp(key, "NOUVEAU_", 8) || !strncmp(key, "LIBGL_", 6) ||
        !strcmp(key, "mesa_glthread")) {
        setenv(key, value ? value : "", 1);
    }
}

/* nx.ini: KEY=VALUE lines become DCP_KEY so the port's existing environment knobs work on a
 * console with no shell (AUDIO=none, PAD_MAP=..., NX_SAFE=0, NX_DMEM_MB=1536, ...). */
static unsigned load_ini_file(FILE *f) {
    char line[256];
    unsigned count = 0;
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = trim(line), *value = trim(eq + 1);
        if (!*key || *key == '#' || *key == ';') continue;
        nx_apply_env_kv(key, value);
        ++count;
    }
    fclose(f);
    return count;
}
/* The NSP's romfs:/nx.ini holds the installer's defaults (NX_SAFE=0, ...); the SD nx.ini, which the L3+R3 menu writes
 * one key at a time, is applied on top. Reading only the SD file once it existed dropped every default it lacked
 * (NX_SAFE=0 among them, which turned all guest-hook features off). */
static void load_ini(void) {
    char ini_path[300];
    unsigned base = 0, own = 0;
    FILE *f;
    if (nx_platform_game_in_romfs() && (f = fopen("romfs:/nx.ini", "r"))) base = load_ini_file(f);
    /* Installers before 2.43 wrote NX_SCHED=spread, then the default, into the NSP; the built-in default is now split
     * (the GPU thread keeps core 2). Only the SD nx.ini chooses the scheduler. */
    unsetenv("DCP_NX_SCHED");
    if ((f = fopen(nx_path(ini_path, sizeof ini_path, "nx.ini"), "r"))) own = load_ini_file(f);
    if (base || own) printf("Switch: nx.ini settings: %u defaults, %u from SD\n", base, own);
}

int nx_platform_save_ini(const char *key, const char *value) {
    if (!key || !*key) return 0;
    const char *val = value ? value : "";
    nx_apply_env_kv(key, val);
#ifdef __SWITCH__
    char kIniPath[300], kTmpPath[300];
    nx_path(kIniPath, sizeof kIniPath, "nx.ini");
    nx_path(kTmpPath, sizeof kTmpPath, "nx.ini.tmp");
    FILE *in = fopen(kIniPath, "r");
    FILE *out = fopen(kTmpPath, "w");
    if (!out) {
        if (in) fclose(in);
        return 0;
    }
    int replaced = 0;
    char line[512];
    if (in) {
        while (fgets(line, sizeof line, in)) {
            char probe[512];
            snprintf(probe, sizeof probe, "%s", line);
            char *eq = strchr(probe, '=');
            if (eq) {
                *eq = '\0';
                char *k = trim(probe);
                if (*k && *k != '#' && *k != ';' && strcmp(k, key) == 0) {
                    if (!replaced && *val) fprintf(out, "%s=%s\n", key, val);
                    replaced = 1;
                    continue;
                }
            }
            fputs(line, out);
        }
        fclose(in);
    }
    if (!replaced && *val) fprintf(out, "%s=%s\n", key, val);
    int ok = fflush(out) == 0 && !ferror(out);
    if (fclose(out) != 0) ok = 0;
    if (!ok) {
        remove(kTmpPath);
        return 0;
    }
    remove(kIniPath);
    if (rename(kTmpPath, kIniPath) != 0) {
        remove(kTmpPath);
        return 0;
    }
    nx_platform_trace("Switch: nx.ini %s=%s\n", key, *val ? val : "(unset)");
#else
    (void)val;
#endif
    return 1;
}

/* libnx pthreads inherit the creator's priority and the process default core, so every guest
 * thread lands on one core at one priority. Horizon never time-slices equal priorities (only
 * priority 59 on cores 0-2 is rotated every 10 ms), so one polling guest thread starves the rest.
 * NX_SCHED: split (default) = main on core 0, other guest threads cores 0-1, GPU thread core 2; off = libnx default; spread = priority 59 on cores 0-2; mapped = PS4 256..767 -> 44..59
 * on cores 0-2. Always logs where the thread runs. */
static void nx_cpu_register(const char *name);
static unsigned g_guest_threads;
int nx_odin_fast;
int nx_odin_overlap;
/* The wait census of the Odin Sphere line is not taken here (nx_func_profile says where threads wait). */
uint64_t nx_wait_begin(void) { return 0; }
void nx_wait_end(int kind, uint64_t t0) { (void)kind; (void)t0; }

void nx_platform_thread_setup(const char *name, int ps4_prio) {
#ifdef __SWITCH__
    static int next_index;
    const char *mode = getenv("DCP_NX_SCHED");
    if (!mode || !*mode) mode = "split";
    int core0 = (int)svcGetCurrentProcessorNumber();
    s32 prio0 = -1;
    svcGetThreadPriority(&prio0, CUR_THREAD_HANDLE);
    Result rc_mask = 0, rc_prio = 0;
    if (mode && !strcmp(mode, "split")) {
        /* PS4NX default: the game's main thread alone on core 0, its other threads (render list builders,
         * CRI file/audio) on core 1 and spilling to core 0, so the GPU thread keeps core 2 to itself. Before, the
         * twelve render list threads shared the GPU thread's core and waited behind it. */
        const int is_main = name && !strcmp(name, "main");
        /* In a crowded fight the sound server alone took 25-42% of a core and shared cores 0 and 1 with the main thread and
         * the render list builders: at the same number of draws those stretches ran at 47-55 fps against 59 (log of
         * ps4nx-360, 78 minutes). Core 3 belongs to the system but is mostly idle, and the system's own threads go before
         * priority 59: the sound threads live there, and the list builders may use it when it is free. nx.ini CORE3=0
         * keeps every game thread on cores 0 and 1. */
        const char *core3 = getenv("DCP_CORE3");
        const int use_core3 = !(core3 && core3[0] == '0');
        const int sound = name && (!strcmp(name, "CRI Server Manager") || !strcmp(name, "CRI Audio Output"));
        const int lists = name && !strncmp(name, "RenderDLThread", 14);
        rc_mask = is_main ? svcSetThreadCoreMask(CUR_THREAD_HANDLE, 0, 0x1)
                : use_core3 && sound ? svcSetThreadCoreMask(CUR_THREAD_HANDLE, 3, 0xB)
                : svcSetThreadCoreMask(CUR_THREAD_HANDLE, 1, use_core3 && lists ? 0xB : 0x3);
        if (R_FAILED(rc_mask) && !is_main) rc_mask = svcSetThreadCoreMask(CUR_THREAD_HANDLE, 1, 0x3); /* no core 3 here */
        /* The other guest threads spill onto core 0 at priority 59, which Horizon rotates every 10 ms: the main thread
         * waited a full slice behind them (on Odin Sphere, 81% of its time neither running nor blocked). Main gets
         * priority 58: it runs whenever it is ready, the others take core 0 when it blocks. MAIN_PRIO=0 in nx.ini
         * gives it 59 again. */
        const char *main_prio = getenv("DCP_MAIN_PRIO");
        const int raise = is_main && !(main_prio && main_prio[0] == '0');
        rc_prio = svcSetThreadPriority(CUR_THREAD_HANDLE, raise ? 58 : 59);
        if (raise) mode = "main58";
        svcSleepThread(-1);
    } else if (mode && (!strcmp(mode, "spread") || !strcmp(mode, "mapped"))) {
        int index = __atomic_fetch_add(&next_index, 1, __ATOMIC_RELAXED);
        s32 prio = 59;
        if (!strcmp(mode, "mapped")) {
            int p = ps4_prio < 256 ? 256 : ps4_prio > 767 ? 767 : ps4_prio;
            prio = 44 + (p - 256) * 15 / 511;
        }
        rc_mask = svcSetThreadCoreMask(CUR_THREAD_HANDLE, index % 3, 0x7);
        rc_prio = svcSetThreadPriority(CUR_THREAD_HANDLE, prio);
        svcSleepThread(-1); /* yield with core migration so the new ideal core takes effect */
    }
    s32 prio1 = -1;
    svcGetThreadPriority(&prio1, CUR_THREAD_HANDLE);
    /* A thread per loaded file: the first few are enough, the rest are counted (PerfHw: threads=). */
    const int unnamed = name && !strcmp(name, "guest");
    const unsigned nth = unnamed ? __atomic_fetch_add(&g_guest_threads, 1, __ATOMIC_RELAXED) : 0;
    if (!unnamed || nth < 8 || rc_mask || rc_prio)
        nx_platform_trace("Sched: '%s' ps4=%d core %d->%d prio %d->%d mode=%s rc=0x%x/0x%x\n", name ? name : "?",
                      ps4_prio, core0, (int)svcGetCurrentProcessorNumber(), (int)prio0, (int)prio1,
                      mode ? mode : "off", (unsigned)rc_mask, (unsigned)rc_prio);
    extern void nx_hle_thread_begin(const char *name);
    nx_hle_thread_begin(name);
    nx_cpu_register(name);
    if (name && !strcmp(name, "main")) {
        extern void nx_platform_func_profile_start(void);
        nx_platform_func_profile_start();
    }
#else
    (void)name; (void)ps4_prio;
#endif
}

/* CPU census: every guest thread and the GPU thread, with the CPU time Horizon counted for it.
 * nx_platform_cpu_report() prints the busiest ones over the last interval. */
enum { NX_CPU_SLOTS = 160 };
typedef struct {
    char name[28];
    Handle handle;
    u64 last_ticks;
    int alive;
} NxCpuSlot;
static NxCpuSlot g_cpu_slots[NX_CPU_SLOTS];
static Mutex g_cpu_lock;
static __thread int t_cpu_slot = -1;

static int nx_thread_ticks(Handle handle, u64 *ticks) {
    if (R_SUCCEEDED(svcGetInfo(ticks, InfoType_ThreadTickCount, handle, TickCountInfo_Total))) return 1;
    return R_SUCCEEDED(svcGetInfo(ticks, InfoType_ThreadTickCountDeprecated, handle, TickCountInfo_Total));
}

static void nx_cpu_register(const char *name) {
    mutexLock(&g_cpu_lock);
    for (int i = 0; i < NX_CPU_SLOTS; ++i) {
        if (g_cpu_slots[i].alive) continue;
        NxCpuSlot *s = &g_cpu_slots[i];
        snprintf(s->name, sizeof s->name, "%s", name ? name : "?");
        s->handle = threadGetCurHandle();
        s->last_ticks = 0;
        nx_thread_ticks(s->handle, &s->last_ticks);
        s->alive = 1;
        t_cpu_slot = i;
        break;
    }
    mutexUnlock(&g_cpu_lock);
}

void nx_platform_thread_exit(void) {
    if (t_cpu_slot < 0) return;
    mutexLock(&g_cpu_lock);
    g_cpu_slots[t_cpu_slot].alive = 0;
    mutexUnlock(&g_cpu_lock);
    t_cpu_slot = -1;
}

int nx_platform_cpu_report_str(char *buf, size_t size) {
    if (!buf || size == 0) return 0;
    buf[0] = '\0';
#ifdef __SWITCH__
    static u64 last_wall;
    const u64 now = armGetSystemTick();
    const u64 wall = last_wall ? now - last_wall : 0;
    last_wall = now;
    typedef struct { const char *name; u64 ticks; } Use;
    Use use[NX_CPU_SLOTS];
    int n = 0;
    u64 total = 0;
    mutexLock(&g_cpu_lock);
    for (int i = 0; i < NX_CPU_SLOTS; ++i) {
        NxCpuSlot *s = &g_cpu_slots[i];
        u64 ticks;
        if (!s->alive || !nx_thread_ticks(s->handle, &ticks)) continue;
        const u64 d = ticks - s->last_ticks;
        s->last_ticks = ticks;
        total += d;
        if (d) use[n++] = (Use){s->name, d};
    }
    mutexUnlock(&g_cpu_lock);
    if (!wall) return 0;
    /* Busiest first; the rest only count toward the total. */
    int len = snprintf(buf, size, "CPU: total %.0f%% of one core;", 100.0 * (double)total / (double)wall);
    for (int k = 0; k < 10 && k < n; ++k) {
        int best = k;
        for (int j = k + 1; j < n; ++j)
            if (use[j].ticks > use[best].ticks) best = j;
        const Use tmp = use[k]; use[k] = use[best]; use[best] = tmp;
        if (len > 0 && len < (int)size)
            len += snprintf(buf + len, size - (size_t)len, " %s %.0f%%", use[k].name,
                            100.0 * (double)use[k].ticks / (double)wall);
    }
    return len > 0;
#else
    return 0;
#endif
}

#ifdef __SWITCH__
/* PS4NX: where the game's threads spend their time, for choosing which game functions to write again for the Switch. With
 * log recording on (nx.ini FUNC_PROFILE=0 turns it off) each of them is paused for a moment about 100 times a second and
 * its place noted: the start of the translated block it runs (Box64 keeps the x86 address in x27 while a block runs), the
 * runtime's own code (+offset, read with the release's symbols file), or a wait in the kernel. The "Func:" lines, every
 * 20 seconds, hold the busiest places of the main thread, the render thread and its list builders. Nothing is allocated and no
 * lock is taken while a thread is paused. */
enum { FUNC_CLASSES = 5, FUNC_SLOTS = 4096 };
typedef struct { uint64_t key; uint32_t count; } FuncSlot;
static FuncSlot g_func[FUNC_CLASSES][FUNC_SLOTS];
static uint32_t g_func_kind[FUNC_CLASSES][4]; /* game code, runtime code, waiting, elsewhere */
static const char *const kFuncClass[FUNC_CLASSES] = {"main", "render", "lists", "gpu", "sound"};

static int func_class(const char *name) {
    if (!strcmp(name, "main")) return 0;
    if (!strcmp(name, "RenderDLThread")) return 1;
    if (!strncmp(name, "RenderDLThreadLocal", 19)) return 2;
    if (!strcmp(name, "GpuCommandProcessor")) return 3;
    if (!strcmp(name, "CRI Server Manager")) return 4;
    return -1;
}

static void func_count(int c, uint64_t key) {
    FuncSlot *t = g_func[c];
    for (uint32_t i = (uint32_t)((key * 0x9E3779B97F4A7C15ull) >> 52), n = 0; n < 64; ++n, i = (i + 1) & (FUNC_SLOTS - 1)) {
        if (t[i].count && t[i].key != key) continue;
        t[i].key = key;
        ++t[i].count;
        return;
    }
}

static void func_report(void) {
    char line[1000];
    for (int c = 0; c < FUNC_CLASSES; ++c) {
        const uint32_t *k = g_func_kind[c];
        const uint32_t all = k[0] + k[1] + k[2] + k[3];
        if (all) {
            for (int part = 0; part < 2; ++part) { /* game code, then the runtime's */
                int len = snprintf(line, sizeof line, "Func: %s %s %.0f%% (samples %u, waiting %.0f%%):", kFuncClass[c], part ? "runtime" : "game",
                                   100.0 * k[part] / all, all, 100.0 * k[2] / all);
                for (int shown = 0; shown < (part ? 16 : 48) && len < (int)sizeof line - 24; ++shown) {
                    FuncSlot *best = NULL;
                    for (int i = 0; i < FUNC_SLOTS; ++i)
                        if (g_func[c][i].count && (int)(g_func[c][i].key >> 63) == part && (!best || g_func[c][i].count > best->count)) best = &g_func[c][i];
                    if (!best || best->count < 3) break;
                    len += snprintf(line + len, sizeof line - (size_t)len, " %llx:%u", (unsigned long long)(best->key & ~(1ull << 63)), best->count);
                    best->count = 0;
                }
                nx_platform_trace("%s\n", line);
            }
        }
        memset(g_func[c], 0, sizeof g_func[c]);
        memset(g_func_kind[c], 0, sizeof g_func_kind[c]);
    }
}

static void *func_profile_thread(void *arg) {
    (void)arg;
    extern uint64_t g_nx_image_base;
    extern char _start[];
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, 3, 0x8); /* not on a core the game uses */
    svcSetThreadPriority(CUR_THREAD_HANDLE, 50);
    MemoryInfo text;
    u32 page = 0;
    memset(&text, 0, sizeof text);
    if (R_FAILED(svcQueryMemory(&text, &page, (u64)(uintptr_t)_start))) return NULL;
    unsigned tick = 0, refused = 0;
    u64 last_report = armGetSystemTick(), spent = 0, last_idle = 0;
    for (;;) {
        svcSleepThread(9000000LL + (long long)(tick * 7919u % 2000u) * 1000LL); /* 9-11 ms: not in step with the frames */
        const u64 t0 = armGetSystemTick();
        ++tick;
        mutexLock(&g_cpu_lock); /* no thread leaves the table, so every handle in it stays good */
        for (int i = 0, local = 0; i < NX_CPU_SLOTS; ++i) {
            if (!g_cpu_slots[i].alive) continue;
            const int c = func_class(g_cpu_slots[i].name);
            if (c < 0) continue;
            if (c == 2 && (local++ + tick) % 4) continue; /* twelve list builders: three of them each time */
            ThreadContext ctx;
            const Handle h = g_cpu_slots[i].handle;
            Result rc = svcSetThreadActivity(h, ThreadActivity_Paused);
            if (R_FAILED(rc)) { ++refused; continue; }
            rc = svcGetThreadContext3(&ctx, h);
            svcSetThreadActivity(h, ThreadActivity_Runnable);
            if (R_FAILED(rc)) { ++refused; continue; }
            const uint64_t pc = ctx.pc.x, rip = ctx.cpu_gprs[27].x;
            if (pc >= text.addr && pc < text.addr + text.size) {
                /* On a svc or just behind one: waiting in the kernel. The kernel reports a waiting thread at the svc itself. */
                uint32_t at = 0, before = 0;
                memcpy(&at, (const void *)(uintptr_t)pc, sizeof at);
                if (pc > text.addr) memcpy(&before, (const void *)(uintptr_t)(pc - 4), sizeof before);
                if ((at & 0xFFE0001Fu) == 0xD4000001u || (before & 0xFFE0001Fu) == 0xD4000001u) ++g_func_kind[c][2];
                else { ++g_func_kind[c][1]; func_count(c, (pc - text.addr) | 1ull << 63); }
            } else if (g_nx_image_base && rip >= g_nx_image_base && rip < g_nx_image_base + 0x2000000) {
                ++g_func_kind[c][0];
                func_count(c, rip - g_nx_image_base);
            } else {
                ++g_func_kind[c][3];
            }
        }
        mutexUnlock(&g_cpu_lock);
        const u64 now = armGetSystemTick();
        spent += now - t0;
        if (refused >= 200) {
            nx_platform_trace("Func: threads cannot be looked at on this system, profile off\n");
            return NULL;
        }
        if (armTicksToNs(now - last_report) >= 20000000000ULL) {
            u64 idle = 0; /* of the core this thread runs on, core 3 */
            const int core = (int)svcGetCurrentProcessorNumber();
            if (R_FAILED(svcGetInfo(&idle, InfoType_IdleTickCount, INVALID_HANDLE, (u64)-1))) idle = last_idle = 0;
            nx_platform_trace("Func: %s, cost %.2f%%, core %d idle %.0f%%\n", nx_platform_clock_text(),
                              100.0 * (double)spent / (double)(now - last_report), core,
                              last_idle && idle >= last_idle ? 100.0 * (double)(idle - last_idle) / (double)(now - last_report) : -1.0);
            last_idle = idle;
            func_report();
            last_report = armGetSystemTick();
            spent = 0;
        }
    }
}

void nx_platform_func_profile_start(void) {
    static int started;
    const char *v = getenv("DCP_FUNC_PROFILE");
    if (started || !g_nx_log_enabled || (v && v[0] == '0')) return;
    started = 1;
    pthread_t t;
    if (pthread_create(&t, NULL, func_profile_thread, NULL) == 0) nx_platform_trace("Func: profile on\n");
}
#endif

void nx_platform_cpu_report(void) {
    char line[512];
    if (nx_platform_cpu_report_str(line, sizeof line)) {
        nx_platform_trace("%s\n", line);
    }
}

/* A helper thread of ours: libnx starts every one on core 0 with its creator's priority. */
void nx_platform_use_core(int core) {
#ifdef __SWITCH__
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, core, 1u << core);
    svcSetThreadPriority(CUR_THREAD_HANDLE, 59);
    svcSleepThread(-1);
#else
    (void)core;
#endif
}

/* The same for a few milliseconds of work a frame waits for: before the game's threads (58, 59). */
void nx_platform_use_core_first(int core) {
    nx_platform_use_core(core);
#ifdef __SWITCH__
    svcSetThreadPriority(CUR_THREAD_HANDLE, 50);
#endif
}

void nx_platform_set_realtime_thread(void) {
#ifdef __SWITCH__
    svcSetThreadPriority(CUR_THREAD_HANDLE, 40);
#endif
}

/* Host threads (GPU command processor, ...) run at the libnx default (priority 59, cores 0-2),
 * equal to every guest thread. nx.ini NX_<key>=prio[:core] moves one; always logs where it runs. */
void nx_platform_host_thread_setup(const char *name, const char *key) {
#ifdef __SWITCH__
    char var[64];
    snprintf(var, sizeof var, "DCP_NX_%s", key);
    const char *value = getenv(var);
    Result rc_mask = 0, rc_prio = 0;
    if (value && *value) {
        int prio = atoi(value);
        const char *colon = strchr(value, ':');
        if (colon) {
            int core = atoi(colon + 1);
            rc_mask = svcSetThreadCoreMask(CUR_THREAD_HANDLE, core, 1u << core);
        }
        if (prio >= 0x1c && prio <= 0x3f) rc_prio = svcSetThreadPriority(CUR_THREAD_HANDLE, prio);
        svcSleepThread(-1); /* yield with core migration so a new core takes effect */
    } else if (!strcmp(key, "GPU_THREAD")) {
        const char *sched = getenv("DCP_NX_SCHED");
        const int split = !sched || !*sched || !strcmp(sched, "split");
        rc_mask = svcSetThreadCoreMask(CUR_THREAD_HANDLE, 2, split ? 0x4 : 0x7); /* split: core 2 is the GPU thread's */
        rc_prio = svcSetThreadPriority(CUR_THREAD_HANDLE, 48);
        svcSleepThread(-1);
    }
    { extern void nx_freeze_register_host(const char *); nx_freeze_register_host(name); }
    s32 prio1 = -1;
    svcGetThreadPriority(&prio1, CUR_THREAD_HANDLE);
    nx_platform_trace("Sched: host '%s' core %d prio %d %s=%s rc=0x%x/0x%x\n", name, (int)svcGetCurrentProcessorNumber(),
                      (int)prio1, var + 4, value ? value : "off", (unsigned)rc_mask, (unsigned)rc_prio);
    nx_cpu_register(name);
#else
    (void)name; (void)key;
#endif
}

int nx_platform_safe_mode(void) {
#ifdef __SWITCH__
    const char *value = getenv("DCP_NX_SAFE");
    if (value && !strcmp(value, "0")) return 0;
    return 1; /* a port that has never booted keeps its guest hooks off until asked */
#else
    return 0;
#endif
}

int nx_platform_handheld(void) {
#ifdef __SWITCH__
    return appletGetOperationMode() == AppletOperationMode_Handheld;
#else
    return 0;
#endif
}

#ifdef __SWITCH__
static pthread_mutex_t g_trace_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_trace_cv = PTHREAD_COND_INITIALIZER;
static char g_trace_buf[32768];
static size_t g_trace_len = 0;
/* The same lines without the timestamp, for stdout (the run log). stdout is line buffered: printing on the calling
 * thread was one SD write a line, and the ~15 report lines every 600 frames froze the GPU thread over 100 ms. */
static char g_out_buf[32768];
static size_t g_out_len = 0;
static int g_trace_async = 0;
static int g_trace_stop = 0;
static pthread_t g_trace_thread;

/* The run log is one file behind stdout and stderr, and libnx keeps one position for it without a lock: a printf on a
 * game thread and a write from the log thread at the same moment landed on the same place, and the position then moved
 * past both. One of the two lines was lost and the hole held whatever was on the SD card there. Every write to it goes
 * through this lock. */
static pthread_mutex_t g_log_io_lock = PTHREAD_MUTEX_INITIALIZER;
typedef __typeof__(((FILE *)0)->_write) LogWriteFn;
static LogWriteFn g_stdout_write, g_stderr_write;

static _READ_WRITE_RETURN_TYPE stdout_write_locked(struct _reent *r, void *cookie, const char *data, _READ_WRITE_BUFSIZE_TYPE n) {
    pthread_mutex_lock(&g_log_io_lock);
    const _READ_WRITE_RETURN_TYPE done = g_stdout_write(r, cookie, data, n);
    pthread_mutex_unlock(&g_log_io_lock);
    return done;
}

static _READ_WRITE_RETURN_TYPE stderr_write_locked(struct _reent *r, void *cookie, const char *data, _READ_WRITE_BUFSIZE_TYPE n) {
    pthread_mutex_lock(&g_log_io_lock);
    const _READ_WRITE_RETURN_TYPE done = g_stderr_write(r, cookie, data, n);
    pthread_mutex_unlock(&g_log_io_lock);
    return done;
}

static void log_lock_streams(void) {
    if (g_stdout_write) return;
    fflush(stdout);
    fflush(stderr);
    g_stdout_write = stdout->_write;
    g_stderr_write = stderr->_write;
    stdout->_write = stdout_write_locked;
    stderr->_write = stderr_write_locked;
}

static void flush_bringup_locked(const char *extra, size_t extra_len) {
    if (g_out_len) {
        fwrite(g_out_buf, 1, g_out_len, stdout);
        fflush(stdout);
        g_out_len = 0;
    }
    if (g_trace_len == 0 && extra_len == 0) return;
    char bl_path[300];
    FILE *f = fopen(nx_path(bl_path, sizeof bl_path, "logs/bringup.log"), "a");
    if (f) {
        if (g_trace_len) fwrite(g_trace_buf, 1, g_trace_len, f);
        if (extra_len) fwrite(extra, 1, extra_len, f);
        fclose(f);
    }
    g_trace_len = 0;
}

static void *nx_trace_worker(void *arg) {
    (void)arg;
    svcSetThreadPriority(CUR_THREAD_HANDLE, 61);
    static char local[sizeof g_trace_buf], out[sizeof g_out_buf]; /* one worker; too large for its stack */
    for (;;) {
        pthread_mutex_lock(&g_trace_lock);
        while (!g_trace_stop && g_trace_len == 0) {
            pthread_cond_wait(&g_trace_cv, &g_trace_lock);
        }
        const size_t n = g_trace_len;
        if (n) {
            memcpy(local, g_trace_buf, n);
            g_trace_len = 0;
        }
        const size_t m = g_out_len;
        if (m) {
            memcpy(out, g_out_buf, m);
            g_out_len = 0;
        }
        const int stop = g_trace_stop;
        pthread_mutex_unlock(&g_trace_lock);
        if (m) {
            /* write(), not fwrite(): what printf left in stdout's buffer is not this thread's to send. */
            size_t done = 0;
            pthread_mutex_lock(&g_log_io_lock);
            while (done < m) {
                const ssize_t w = write(STDOUT_FILENO, out + done, m - done);
                if (w <= 0) break;
                done += (size_t)w;
            }
            pthread_mutex_unlock(&g_log_io_lock);
        }
        if (n) {
            char bl_path[300];
            FILE *f = fopen(nx_path(bl_path, sizeof bl_path, "logs/bringup.log"), "a");
            if (f) {
                fwrite(local, 1, n, f);
                fclose(f);
            }
        }
        if (stop) break;
    }
    return NULL;
}

static void nx_trace_start_async(void) {
    pthread_mutex_lock(&g_trace_lock);
    if (!g_trace_async) {
        g_trace_stop = 0;
        log_lock_streams();
        if (pthread_create(&g_trace_thread, NULL, nx_trace_worker, NULL) == 0) {
            g_trace_async = 1;
        }
    }
    pthread_mutex_unlock(&g_trace_lock);
}

static void nx_trace_stop_async(void) {
    pthread_mutex_lock(&g_trace_lock);
    if (!g_trace_async) {
        flush_bringup_locked(NULL, 0);
        pthread_mutex_unlock(&g_trace_lock);
        return;
    }
    g_trace_stop = 1;
    pthread_cond_signal(&g_trace_cv);
    pthread_mutex_unlock(&g_trace_lock);
    pthread_join(g_trace_thread, NULL);
    pthread_mutex_lock(&g_trace_lock);
    g_trace_async = 0;
    flush_bringup_locked(NULL, 0);
    pthread_mutex_unlock(&g_trace_lock);
}

void nx_platform_trace(const char *format, ...) {
    if (!g_nx_log_enabled) return;
    char line[1024];
    va_list ap;
    va_start(ap, format);
    vsnprintf(line, sizeof line, format, ap);
    va_end(ap);
    char entry[1088];
    const int entry_len = snprintf(entry, sizeof entry, "%8llu %s",
                                   (unsigned long long)(armTicksToNs(armGetSystemTick()) / 1000000ULL),
                                   line);
    pthread_mutex_lock(&g_trace_lock);
    const size_t line_len = strlen(line);
    if (entry_len > 0) {
        const size_t n = (size_t)entry_len < sizeof(entry) ? (size_t)entry_len : sizeof(entry) - 1;
        const int queued = g_trace_async && !g_trace_stop && g_trace_len + n <= sizeof(g_trace_buf) &&
                           g_out_len + line_len <= sizeof(g_out_buf);
        if (!queued) {
            if (g_out_len) fwrite(g_out_buf, 1, g_out_len, stdout); /* earlier lines first */
            g_out_len = 0;
            printf("%s", line);
            fflush(stdout);
        }
        if (queued) {
            memcpy(g_out_buf + g_out_len, line, line_len);
            g_out_len += line_len;
            memcpy(g_trace_buf + g_trace_len, entry, n);
            g_trace_len += n;
            // A nonempty queue already has a pending wakeup or an active writer.
            if (g_trace_len == n) pthread_cond_signal(&g_trace_cv);
        } else {
            flush_bringup_locked(entry, n);
        }
    }
    pthread_mutex_unlock(&g_trace_lock);
}
#else
void nx_platform_trace(const char *format, ...) {
    char line[1024];
    va_list ap;
    va_start(ap, format);
    vsnprintf(line, sizeof line, format, ap);
    va_end(ap);
    printf("%s", line);
    fflush(stdout);
}
#endif

#ifdef __SWITCH__
/* The newer chip (red box Switch, Lite, OLED) runs its GPU at 614 MHz in the hands without strain, 460 is where the first
 * one stops. */
static int nx_newer_chip(void) {
    static int newer = -1;
    if (newer < 0) {
        SetSysProductModel model = 0;
        newer = 0;
        if (R_SUCCEEDED(setsysInitialize())) {
            if (R_SUCCEEDED(setsysGetProductModel(&model))) newer = (int)model >= 3;
            setsysExit();
        }
    }
    return newer;
}
#endif
static void nx_apply_clocks(int boost, int log_trace) {
#ifdef __SWITCH__
    const int handheld = nx_platform_handheld();
    Result rc = clkrstInitialize();
    if (R_FAILED(rc)) {
        if (log_trace) nx_platform_trace("Switch: clkrstInitialize failed rc=0x%x\n", rc);
        return;
    }
    ClkrstSession s = {0};
    u32 cpu_hz = 0, gpu_hz = 0, emc_hz = 0;
    if (R_SUCCEEDED(clkrstOpenSession(&s, PcvModuleId_CpuBus, 3))) {
        clkrstSetClockRate(&s, boost ? 1785000000 : 1020000000);
        if (log_trace) clkrstGetClockRate(&s, &cpu_hz);
        clkrstCloseSession(&s);
    }
    if (R_SUCCEEDED(clkrstOpenSession(&s, PcvModuleId_GPU, 3))) {
        clkrstSetClockRate(&s, boost ? (handheld ? (nx_newer_chip() ? 614400000 : 460800000) : 768000000)
                                    : (handheld ? 307200000 : 768000000));
        if (log_trace) clkrstGetClockRate(&s, &gpu_hz);
        clkrstCloseSession(&s);
    }
    if (R_SUCCEEDED(clkrstOpenSession(&s, PcvModuleId_EMC, 3))) {
        clkrstSetClockRate(&s, boost ? 1600000000 : (handheld ? 1331200000 : 1600000000));
        if (log_trace) clkrstGetClockRate(&s, &emc_hz);
        clkrstCloseSession(&s);
    }
    clkrstExit();
    if (log_trace) {
        nx_platform_trace("Switch: clkrst cpu=%uMHz gpu=%uMHz emc=%uMHz (boost=%d)\n",
                          cpu_hz / 1000000, gpu_hz / 1000000, emc_hz / 1000000, boost ? 1 : 0);
    }
#else
    (void)boost; (void)log_trace;
#endif
}

const char *nx_platform_clock_text(void) {
    static __thread char text[48]; /* the GPU thread and the function profile ask */
#ifdef __SWITCH__
    static u64 start;
    const u64 now = armGetSystemTick();
    if (!start) start = now;
    const time_t t = time(NULL);
    struct tm tm_now;
    char clock[16] = "?";
    if (localtime_r(&t, &tm_now)) strftime(clock, sizeof clock, "%H:%M:%S", &tm_now);
    snprintf(text, sizeof text, "%s +%llus", clock, (unsigned long long)(armTicksToNs(now - start) / 1000000000ULL));
#endif
    return text;
}

const char *nx_platform_hardware_text(void) {
    static char text[256];
#ifdef __SWITCH__
    u32 hz[3] = {0};
    static const PcvModuleId modules[3] = {PcvModuleId_CpuBus, PcvModuleId_GPU, PcvModuleId_EMC};
    if (R_SUCCEEDED(clkrstInitialize())) {
        for (int i = 0; i < 3; ++i) {
            ClkrstSession s = {0};
            if (R_FAILED(clkrstOpenSession(&s, modules[i], 3))) continue;
            clkrstGetClockRate(&s, &hz[i]);
            clkrstCloseSession(&s);
        }
        clkrstExit();
    }
    float celsius = 0.0f;
    if (R_SUCCEEDED(tsInitialize())) {
        TsSession s = {0};
        if (R_SUCCEEDED(tsOpenSession(&s, TsDeviceCode_LocationExternal))) {
            if (R_FAILED(tsSessionGetTemperature(&s, &celsius))) celsius = 0.0f;
            tsSessionClose(&s);
        }
        tsExit();
    }
    /* What the calling thread's core (the GPU thread's) had left over; Horizon tells a process no other core's. */
    static u64 last_idle, last_now;
    static unsigned last_threads;
    const u64 now = armGetSystemTick();
    double idle = -1;
    u64 ticks = 0;
    if (R_SUCCEEDED(svcGetInfo(&ticks, InfoType_IdleTickCount, INVALID_HANDLE, (u64)-1))) {
        if (last_now && now > last_now && ticks >= last_idle) idle = 100.0 * (double)(ticks - last_idle) / (double)(now - last_now);
        last_idle = ticks;
    }
    last_now = now;
    const unsigned threads = __atomic_load_n(&g_guest_threads, __ATOMIC_RELAXED);
    snprintf(text, sizeof text, "%s cpu=%uMHz gpu=%uMHz emc=%uMHz soc=%.0fC gpucore_idle=%.0f%% threads=%u",
             nx_platform_handheld() ? "handheld" : "docked", hz[0] / 1000000, hz[1] / 1000000, hz[2] / 1000000, celsius,
             idle, threads - last_threads);
    last_threads = threads;
#endif
    return text;
}

#ifdef __SWITCH__
/* The system sets its own clocks again when the console goes into or out of the dock and when it wakes up: the boost was
 * gone from then on. */
static void *clock_keeper(void *unused) {
    (void)unused;
    nx_platform_use_core(3);
    int docked = !nx_platform_handheld(), due = 0;
    time_t wall = time(NULL);
    u64 tick = armGetSystemTick();
    for (;;) {
        svcSleepThread(1000000000ll);
        const int now_docked = !nx_platform_handheld();
        const time_t now_wall = time(NULL);
        const u64 now_tick = armGetSystemTick();
        const double gap = difftime(now_wall, wall) - (double)armTicksToNs(now_tick - tick) / 1e9;
        const int slept = gap > 3.0 || armTicksToNs(now_tick - tick) > 4000000000ull;
        wall = now_wall; tick = now_tick;
        if (now_docked != docked || slept) due = 3; /* after the system has made its change */
        docked = now_docked;
        if (due && --due == 0) {
            const char *boost = getenv("DCP_NX_BOOST");
            if (!boost || strcmp(boost, "0") != 0) nx_apply_clocks(1, 1);
        }
    }
    return NULL;
}
#endif

void nx_platform_set_boost(int boost) {
    const int on = boost != 0;
    setenv("DCP_NX_BOOST", on ? "1" : "0", 1);
    nx_apply_clocks(on, 1);
}

void nx_platform_init(void) {
    if (g_nx_initialized) return;
    g_nx_initialized = 1;
#ifdef __SWITCH__
    {
        char d[300];
        nx_resolve_roots();
        if (g_nx_romfs) { ensure_dir("sdmc:/switch"); ensure_dir("sdmc:/switch/ps4nx"); }
        ensure_dir(nx_platform_root());
        if (!g_nx_romfs) ensure_dir(nx_path(d, sizeof d, "game"));
        ensure_dir(nx_path(d, sizeof d, "save"));
        ensure_dir(nx_path(d, sizeof d, "user"));
        ensure_dir(nx_path(d, sizeof d, "cache"));
        setenv("MESA_SHADER_CACHE_DIR", nx_path(d, sizeof d, "cache"), 0);
    }
    load_ini();
    {
        const char *fast = getenv("DCP_DRAW_FAST"), *ahead = getenv("DCP_FRAME_AHEAD");
        nx_odin_fast = !(fast && fast[0] == '0');
        nx_odin_overlap = !(ahead && ahead[0] == '0');
    }
    {
        const char *logging = getenv("DCP_LOG_RECORDING");
        g_nx_log_enabled = logging && strcmp(logging, "1") == 0;
        if (g_nx_log_enabled) {
            char d[300];
            ensure_dir(nx_path(d, sizeof d, "logs"));
        }
        // crash.log is written even with log recording off.
        extern void nx_crash_logging_install(void);
        nx_crash_logging_install();
    }
    setenv("MESA_SHADER_CACHE_DISABLE", "false", 0);
    {
        time_t now = time(NULL);
        struct tm *tmv = localtime(&now);
        char stamp[32] = "?";
        if (tmv) strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", tmv);
        uint64_t htot = 0, hfree = 0;
        nx_platform_heap_info(&htot, &hfree);
        nx_platform_trace("--- bringup %s | applet=%d | RAM=%llu MiB | heap=%llu/%llu MiB free ---\n",
                          stamp, nx_platform_is_applet_mode(),
                          (unsigned long long)(nx_platform_total_ram_bytes() >> 20),
                          (unsigned long long)(hfree >> 20),
                          (unsigned long long)(htot >> 20));
    }
    { extern void nx_freeze_register_host(const char *); nx_freeze_register_host("process main"); }
    socketInitializeDefault();
    nx_platform_trace("Switch: nxlink fd=%d\n", g_nxlink_sock);
    appletLockExit();
    atexit(nx_platform_exit);
    {
        const char *boost = getenv("DCP_NX_BOOST");
        if (!boost || strcmp(boost, "0") != 0) nx_apply_clocks(1, 1);
        pthread_t keeper;
        if (!pthread_create(&keeper, NULL, clock_keeper, NULL)) pthread_detach(keeper);
    }
    nx_large_arena_init();
    if (g_nx_log_enabled) nx_trace_start_async();
    if (nx_platform_is_applet_mode())
        nx_platform_trace("Switch: APPLET MODE: limited memory; launch in Title Takeover\n");
    nx_platform_trace("Switch: init done\n");
#endif
}

/* Stock clocks (what the boost in nx_platform_init replaced): they outlive the process otherwise. */
static void nx_restore_clocks(void) {
    nx_apply_clocks(0, 0);
}

/* Graceful Switch process exit from any thread (HOME -> Close / SDL_QUIT).
 * Unlocking appletLockExit and driving libnx's _appletExitProcess path (via __nx_applet_exit_mode=1)
 * calls ISelfController::Exit() (Application) or ExitProcessAndReturn() (Applet) and sleeps while
 * Horizon AM terminates the process cleanly; raw svcExitProcess() triggers a Switch error dialog. */
void nx_platform_quit(void) {
#ifdef __SWITCH__
    extern u32 __nx_applet_exit_mode;
    nx_platform_trace("Switch: quitting (unlock + appletExit)\n");
    nx_restore_clocks();
    nx_platform_exit();
    __nx_applet_exit_mode = 1;
    LoaderReturnFn prev = envGetExitFuncPtr();
    appletExit();
    LoaderReturnFn next = envGetExitFuncPtr();
    if (next && next != prev) {
        next(0);
    }
    svcExitProcess();
#endif
}

/* Options menu "Restart game". Installed NSP: the game is the Application, so ask AM to start it again once this
 * process has exited. NRO (hbmenu / title takeover): hand the homebrew loader our own path as the next program. */
void nx_platform_restart(void) {
#ifdef __SWITCH__
    if (envHasNextLoad()) {
        extern char **__system_argv;
        extern int __system_argc;
        const char *self = __system_argc > 0 && __system_argv ? __system_argv[0] : NULL;
        const char *args = envGetArgv();
        if (self && self[0]) {
            Result rc = envSetNextLoad(self, args && args[0] ? args : self);
            nx_platform_trace("Switch: restart through the homebrew loader (%s): rc=0x%x\n", self, rc);
        } else {
            nx_platform_trace("Switch: restart: own path unknown, closing only\n");
        }
    } else {
        Result rc = appletRestartProgram(NULL, 0);
        nx_platform_trace("Switch: restart requested from AM: rc=0x%x\n", rc);
    }
    nx_platform_quit();
#endif
}

void userAppExit(void) {
    nx_platform_exit();
}

void nx_platform_exit(void) {
    if (!g_nx_initialized) return;
    nx_platform_trace("Switch: nx_platform_exit called\n");
    g_nx_initialized = 0;
#ifdef __SWITCH__
    if (g_nx_log_enabled) nx_trace_stop_async();
    if (g_nxlink_sock >= 0) {
        close(g_nxlink_sock);
        g_nxlink_sock = -1;
    }
    appletUnlockExit();
    /* No socketExit(): the online threads (lobby links, the relay) may still be sending at this moment, and libnx's
     * socket table gone under them faults (Exit Game crashed with an error report). The process ends right after;
     * Horizon closes its sockets with it. */
#endif
}

int nx_platform_is_applet_mode(void) {
#ifdef __SWITCH__
    AppletType type = appletGetAppletType();
    return type != AppletType_Application && type != AppletType_SystemApplication;
#else
    return 0;
#endif
}

uint64_t nx_platform_total_ram_bytes(void) {
#ifdef __SWITCH__
    u64 size = 0;
    if (R_SUCCEEDED(svcGetInfo(&size, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0))) {
        return (uint64_t)size;
    }
#endif
    return 0;
}

void nx_platform_heap_info(uint64_t *heap_total, uint64_t *heap_free) {
#ifdef __SWITCH__
    extern char *fake_heap_start;
    extern char *fake_heap_end;
    uint64_t total = (fake_heap_end > fake_heap_start)
                         ? (uint64_t)(uintptr_t)(fake_heap_end - fake_heap_start)
                         : 0;
    char *cur_brk = (char *)sbrk(0);
    uint64_t unmapped = (cur_brk && fake_heap_end > cur_brk)
                            ? (uint64_t)(uintptr_t)(fake_heap_end - cur_brk)
                            : 0;
    struct mallinfo mi = mallinfo();
    uint64_t free_bytes = unmapped + (uint64_t)(uint32_t)mi.fordblks + nx_large_arena_free_bytes();
    if (heap_total) *heap_total = total;
    if (heap_free) *heap_free = free_bytes;
#else
    if (heap_total) *heap_total = 0;
    if (heap_free) *heap_free = 0;
#endif
}

#if defined(__SWITCH__) && !defined(DCP_MESA_SWITCH)
int __real_nouveau_bo_new(void *dev, uint32_t flags, uint32_t align, uint64_t size, void *cfg, void **pbo);
int __wrap_nouveau_bo_new(void *dev, uint32_t flags, uint32_t align, uint64_t size, void *cfg, void **pbo) {
    static uint64_t total_ok = 0, calls_ok = 0, fails = 0;
    int rc = __real_nouveau_bo_new(dev, flags, align, size, cfg, pbo);
    if (rc == 0) {
        total_ok += size;
        ++calls_ok;
    } else if (++fails <= 24) {
        extern char *fake_heap_end;
        char *cur_brk = (char *)sbrk(0);
        uint64_t unmapped = (cur_brk && fake_heap_end > cur_brk)
                                ? (uint64_t)(uintptr_t)(fake_heap_end - cur_brk)
                                : 0;
        struct mallinfo mi = mallinfo();
        uint64_t au = 0, af = 0, abig = 0;
        int ana = 0, anf = 0;
        nx_large_arena_stats(&au, &af, &abig, &ana, &anf);
        nx_platform_trace("NOUVEAU_BO_FAIL[#%llu]: rc=%d(0x%x) sz=%lluKiB al=0x%x fl=0x%x ok=%llu(%lluMiB) unmap=%lluMiB ford=%uMiB arena=%llu/%lluMiB(big=%lluMiB n=%d/%d)\n",
                          (unsigned long long)fails, rc, (unsigned)(-rc),
                          (unsigned long long)(size >> 10), align, flags,
                          (unsigned long long)calls_ok, (unsigned long long)(total_ok >> 20),
                          (unsigned long long)(unmapped >> 20),
                          (unsigned)((uint32_t)mi.fordblks >> 20),
                          (unsigned long long)(au >> 20), (unsigned long long)((au + af) >> 20),
                          (unsigned long long)(abig >> 20), ana, anf);
    }
    return rc;
}
#endif

int nx_platform_has_nxlink(void) {
    return g_nxlink_sock >= 0;
}

void nx_platform_translate_path(const char *ps4_path, char *out, size_t out_size) {
    if (!out || !out_size) return;
    if (!ps4_path || !*ps4_path) {
        out[0] = '\0';
        return;
    }
    if (strncmp(ps4_path, "sdmc:/", 6) == 0 || strncmp(ps4_path, "romfs:/", 7) == 0) {
        snprintf(out, out_size, "%s", ps4_path);
        return;
    }
    if (strncmp(ps4_path, "/app0/", 6) == 0) {
        snprintf(out, out_size, "%s/%s", nx_platform_game_dir(), ps4_path + 6);
    } else if (strcmp(ps4_path, "/app0") == 0) {
        snprintf(out, out_size, "%s", nx_platform_game_dir());
    } else if (strncmp(ps4_path, "/savedata0/", 11) == 0) {
        snprintf(out, out_size, "%s/save/%s", nx_platform_root(), ps4_path + 11);
    } else if (strcmp(ps4_path, "/savedata0") == 0) {
        snprintf(out, out_size, "%s/save", nx_platform_root());
    } else if (strncmp(ps4_path, "/user/", 6) == 0) {
        snprintf(out, out_size, "%s/user/%s", nx_platform_root(), ps4_path + 6);
    } else {
        snprintf(out, out_size, "%s", ps4_path);
    }
}

int nx_npad_present(int index) {
    if (index < 0 || index > 7) return 0;
    u32 style = hidGetNpadStyleSet((HidNpadIdType)(HidNpadIdType_No1 + index));
    if (index == 0) style |= hidGetNpadStyleSet(HidNpadIdType_Handheld);
    return style != 0;
}

void nx_platform_error_dialog(const char *message, const char *details) {
    printf("Error dialog: %s\n%s\n", message ? message : "", details ? details : "");
    fflush(stdout);
    ErrorSystemConfig c;
    if (R_FAILED(errorSystemCreate(&c, message ? message : "", details ? details : ""))) return;
    errorSystemShow(&c);
}
