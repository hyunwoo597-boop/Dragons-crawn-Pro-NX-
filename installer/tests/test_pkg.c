#include "../source/gamesrc.h"
#include "../source/px_crypto.h"
#include <stdio.h>
#include <stdlib.h>
int main(int c, char **v) {
    px_game g; char err[256];
    if (px_game_open_pkg(&g, v[1], NULL, err, sizeof err)) { printf("FAIL %s\n", err); return 1; }
    printf("%s %s %s files=%d\n", g.title, g.title_id, g.content_id, g.file_count);
    for (int i = 0; i < g.file_count; ++i) {
        size_t n; unsigned char *b = px_game_read_all(&g, &g.files[i], &n), h[32];
        if (!b) { printf("READFAIL %s\n", g.files[i].rel); continue; }
        px_sha256(b, n, h); printf("%s ", g.files[i].rel); for (int k = 0; k < 32; ++k) printf("%02x", h[k]); printf("\n"); free(b);
    }
    char t[64], id[16], cat[8], ver[8];
    printf("peek=%d\n", px_pkg_peek(v[1], t, sizeof t, id, sizeof id, cat, sizeof cat, ver, sizeof ver));
    return 0;
}
