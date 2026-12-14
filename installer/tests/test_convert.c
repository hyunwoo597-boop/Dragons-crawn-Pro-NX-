#include "../source/convert.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint8_t *slurp(const char *p, size_t *n) { FILE *f = fopen(p, "rb"); if (!f) { perror(p); exit(1); } fseek(f, 0, 2); *n = ftell(f); rewind(f); uint8_t *b = malloc(*n + 1); if (fread(b, 1, *n, f) != *n) exit(1); b[*n] = 0; fclose(f); return b; }
static void prog(void *u, int ph, uint64_t d, uint64_t t) { (void)u; if (d == t) fprintf(stderr, "phase %d %llu\n", ph, (unsigned long long)t); }
int main(int argc, char **argv) {
    px_game g; char err[256]; px_analysis a;
    if (px_game_open_folder(&g, argv[1], err, sizeof err)) { printf("open: %s\n", err); return 1; }
    printf("%s | %s | %s | files %d | %.1f MB\n", g.title, g.title_id, g.app_ver, g.file_count, g.total_size / 1048576.0);
    if (px_analyze(&g, &a, err, sizeof err)) { printf("analyze: %s\n", err); return 1; }
    printf("modules:"); for (int i = 0; i < a.module_count; ++i) printf(" %s", a.modules[i]); printf("\n");
    printf("imports %d bound %d unresolved %d -> runtime ok %d missing %d (libs %d) tid %016llx icon %zu est %.1f MB\n", a.rep.imports, a.rep.native_bindings, a.rep.unresolved, a.runtime_ok, a.runtime_missing, a.missing_libs, (unsigned long long)a.title_id, a.icon_size, a.nsp_estimate / 1048576.0);
    for (int i = 0; i < a.runtime_missing && i < 30; ++i) printf("  missing %s\n", a.missing[i]);
    if (argc < 4) return 0;
    px_convert_opts o; memset(&o, 0, sizeof o);
    size_t n; char *keys = (char *)slurp(argv[2], &n); px_keys_parse(keys, &o.keys);
    o.runtime_nso = slurp("/tmp/main.nso", &o.runtime_nso_size); o.npdm_template = slurp("/tmp/ps4nx.npdm", &o.npdm_size);
    o.nx_ini = "NX_SAFE=0\nGL_MODE=gles\n"; o.progress = prog;
    static px_prompt_patch pp;
    if (argc > 4 && !px_prompts_load(&pp, argv[4])) { if (px_prompts_prepare(&pp, &g, err, sizeof err)) { printf("prompts: %s\n", err); return 1; } o.prompts = &pp; puts("prompts on"); }
    if (px_convert(&g, &a, &o, argv[3], err, sizeof err)) { printf("convert: %s\n", err); return 1; }
    puts("NSP ok"); return 0;
}
