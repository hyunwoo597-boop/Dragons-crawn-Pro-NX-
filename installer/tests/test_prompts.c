#define _FILE_OFFSET_BITS 64
#include "../source/prompts.h"
#include "../source/px_crypto.h"
#include <stdio.h>
#include <stdlib.h>
int main(int c, char **v) {
    px_game g; char err[256]; px_prompt_patch p;
    if (px_game_open_folder(&g, v[1], err, sizeof err)) { printf("open %s\n", err); return 1; }
    if (px_prompts_load(&p, v[2])) { puts("load failed"); return 1; }
    printf("archive %s orig %llu append %#llx extract %u\n", p.archive, (unsigned long long)p.orig_size, (unsigned long long)p.append_pos, p.extract);
    if (px_prompts_prepare(&p, &g, err, sizeof err)) { printf("prepare: %s\n", err); return 1; }
    uint64_t n = px_prompts_size(&p); px_sha256_ctx s; px_sha256_init(&s);
    size_t ch = 8 << 20; unsigned char *buf = malloc(ch);
    for (uint64_t o = 0; o < n; o += ch) { size_t l = n - o < ch ? n - o : ch; if (px_prompts_read(&p, o, buf, l)) { puts("read fail"); return 1; } px_sha256_update(&s, buf, l); }
    unsigned char h[32]; px_sha256_final(&s, h); printf("size %llu sha ", (unsigned long long)n); for (int i = 0; i < 32; ++i) printf("%02x", h[i]); puts("");
    return 0;
}
