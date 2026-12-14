#define _FILE_OFFSET_BITS 64
#include "../source/nsp.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
static px_vfile vf[4096]; static int nvf; static char base[512];
static int rd(void *ctx, uint64_t off, void *buf, size_t len) { FILE *f = fopen((char *)ctx, "rb"); if (!f) return -1; fseeko(f, off, SEEK_SET); size_t n = fread(buf, 1, len, f); fclose(f); return n == len ? 0 : -1; }
static void walk(const char *rel) {
    char p[1024]; snprintf(p, sizeof p, "%s/%s", base, rel); DIR *d = opendir(p); struct dirent *e;
    while ((e = readdir(d))) { if (e->d_name[0] == '.') continue; char r[600]; snprintf(r, sizeof r, "%s%s%s", rel, *rel ? "/" : "", e->d_name);
        char full[1200]; snprintf(full, sizeof full, "%s/%s", base, r); struct stat st; stat(full, &st);
        if (S_ISDIR(st.st_mode)) walk(r); else { snprintf(vf[nvf].path, sizeof vf[nvf].path, "game/%s", r); vf[nvf].size = st.st_size; vf[nvf].read = rd; vf[nvf].ctx = strdup(full); ++nvf; } }
    closedir(d);
}
static uint8_t *slurp(const char *p, size_t *n) { FILE *f = fopen(p, "rb"); if (!f) { perror(p); exit(1); } fseeko(f, 0, SEEK_END); *n = ftello(f); rewind(f); uint8_t *b = malloc(*n + 1); if (fread(b, 1, *n, f) != *n) exit(1); b[*n] = 0; fclose(f); return b; }
static void prog(void *u, int ph, uint64_t d, uint64_t t) { (void)u; if (d == t) fprintf(stderr, "phase %d done %llu\n", ph, (unsigned long long)t); }
int main(int argc, char **argv) {
    snprintf(base, sizeof base, "%s", argv[1]); walk("");
    size_t n; char *keys = (char *)slurp(argv[2], &n);
    px_nsp_job j; memset(&j, 0, sizeof j);
    if (px_keys_parse(keys, &j.keys)) { puts("keys?"); return 1; }
    j.title_id = 0x0100C99A0000A000ull; j.title = "드래곤즈 크라운 프로"; j.publisher = "PS4NX"; j.version = "1.00";
    size_t mn, nn; uint8_t *main_ = slurp(argv[3], &mn), *npdm = slurp(argv[4], &nn);
    if (px_npdm_set_title(npdm, nn, j.title_id)) { puts("npdm?"); return 1; }
    j.exefs_main = main_; j.exefs_main_size = mn; j.exefs_npdm = npdm; j.exefs_npdm_size = nn;
    static const char ini[] = "TITLE_ID=CUSA10209\n"; snprintf(vf[nvf].path, 512, "ps4nx.ini"); vf[nvf].size = strlen(ini); vf[nvf].data = (const uint8_t *)ini; ++nvf;
    j.romfs = vf; j.romfs_count = nvf; j.progress = prog;
    if (argc > 6) { size_t in; j.icon_jpg = slurp(argv[6], &in); j.icon_jpg_size = in; }
    char err[256];
    if (px_nsp_write(&j, argv[5], err, sizeof err)) { printf("FAIL %s\n", err); return 1; }
    printf("ok %d files\n", nvf); return 0;
}
