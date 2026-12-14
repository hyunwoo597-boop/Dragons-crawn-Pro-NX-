#include "../source/bootimg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint8_t *rd(const char *p, size_t *n) { FILE *f = fopen(p, "rb"); if (!f) { perror(p); exit(1); } fseek(f, 0, SEEK_END); *n = ftell(f); rewind(f); uint8_t *b = malloc(*n); fread(b, 1, *n, f); fclose(f); return b; }
int main(int argc, char **argv) {
    const char *g = argv[1]; char p[512]; size_t n;
    snprintf(p, sizeof p, "%s/eboot.bin", g); uint8_t *e = rd(p, &n); size_t en = n;
    const char *names[] = {"libc.prx", "libSceFios2.prx", "libSceNpToolkit2.prx"};
    px_module_file mf[3];
    for (int i = 0; i < 3; ++i) { snprintf(p, sizeof p, "%s/sce_module/%s", g, names[i]); mf[i].name = names[i]; mf[i].data = rd(p, &mf[i].size); }
    uint8_t *out; size_t on; px_boot_report r; char err[256];
    if (px_boot_build(e, en, mf, 3, &out, &on, &r, err, sizeof err)) { printf("FAIL %s\n", err); return 1; }
    printf("image %llu imports %d bound %d unresolved %d size %zu\n", (unsigned long long)r.image_bytes, r.imports, r.native_bindings, r.unresolved, on);
    FILE *f = fopen(argv[2], "wb"); fwrite(out, 1, on, f); fclose(f);
    snprintf(p, sizeof p, "%s/sce_sys/param.sfo", g); uint8_t *s = rd(p, &n); uint8_t c[28]; px_content_build(s, n, c);
    snprintf(p, sizeof p, "%s/content.bin", g); size_t cn; uint8_t *ref = rd(p, &cn);
    printf("content.bin %s\n", cn == 28 && !memcmp(ref, c, 28) ? "MATCH" : "DIFF");
    return 0;
}
