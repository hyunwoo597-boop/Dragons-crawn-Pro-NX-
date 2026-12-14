/* Home-menu icon: PS4 icon0.png or icon0.dds (DXT1/DXT5) -> 256x256 JPEG. */
#include "icon.h"
#include <stdlib.h>
#include <string.h>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#include "third_party/stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "third_party/stb_image_write.h"

static void rgb565(uint16_t c, uint8_t o[3]) {
    o[0] = (uint8_t)(((c >> 11) & 31) * 255 / 31); o[1] = (uint8_t)(((c >> 5) & 63) * 255 / 63); o[2] = (uint8_t)((c & 31) * 255 / 31);
}
static uint8_t *decode_dds(const uint8_t *d, size_t n, int *w, int *h) {
    if (n < 128 || memcmp(d, "DDS ", 4)) return NULL;
    uint32_t hh, ww; memcpy(&hh, d + 12, 4); memcpy(&ww, d + 16, 4);
    int dxt5 = !memcmp(d + 84, "DXT5", 4), dxt1 = !memcmp(d + 84, "DXT1", 4);
    if ((!dxt1 && !dxt5) || ww > 4096 || hh > 4096) return NULL;
    size_t bs = dxt1 ? 8 : 16, need = 128 + (size_t)((ww + 3) / 4) * ((hh + 3) / 4) * bs;
    if (n < need) return NULL;
    uint8_t *out = calloc((size_t)ww * hh, 4);
    const uint8_t *b = d + 128;
    for (uint32_t by = 0; by < (hh + 3) / 4; ++by)
        for (uint32_t bx = 0; bx < (ww + 3) / 4; ++bx, b += bs) {
            const uint8_t *c = dxt5 ? b + 8 : b;
            uint16_t c0 = (uint16_t)(c[0] | c[1] << 8), c1 = (uint16_t)(c[2] | c[3] << 8);
            uint8_t p[4][4];
            rgb565(c0, p[0]); rgb565(c1, p[1]);
            for (int k = 0; k < 3; ++k) {
                if (c0 > c1 || dxt5) { p[2][k] = (uint8_t)((2 * p[0][k] + p[1][k]) / 3); p[3][k] = (uint8_t)((p[0][k] + 2 * p[1][k]) / 3); }
                else { p[2][k] = (uint8_t)((p[0][k] + p[1][k]) / 2); p[3][k] = 0; }
            }
            uint32_t idx = (uint32_t)c[4] | (uint32_t)c[5] << 8 | (uint32_t)c[6] << 16 | (uint32_t)c[7] << 24;
            for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) {
                uint32_t px = bx * 4 + x, py = by * 4 + y;
                if (px >= ww || py >= hh) continue;
                uint8_t *o = out + ((size_t)py * ww + px) * 4;
                int s = (idx >> (2 * (y * 4 + x))) & 3;
                o[0] = p[s][0]; o[1] = p[s][1]; o[2] = p[s][2]; o[3] = 255;
            }
        }
    *w = (int)ww; *h = (int)hh;
    return out;
}
typedef struct { uint8_t *b; size_t n, cap; } membuf;
static void put(void *ctx, void *data, int size) {
    membuf *m = ctx;
    if (m->n + (size_t)size > m->cap) { m->cap = (m->n + (size_t)size) * 2; m->b = realloc(m->b, m->cap); }
    memcpy(m->b + m->n, data, (size_t)size); m->n += (size_t)size;
}
uint8_t *px_icon_jpeg(const uint8_t *png, size_t png_size, const uint8_t *dds, size_t dds_size, size_t *out_size) {
    int w = 0, h = 0, c = 0;
    uint8_t *rgba = NULL;
    if (png) rgba = stbi_load_from_memory(png, (int)png_size, &w, &h, &c, 4);
    if (!rgba && dds) rgba = decode_dds(dds, dds_size, &w, &h);
    if (!rgba || w < 16 || h < 16) { free(rgba); return NULL; }
    /* box-filter to 256x256 */
    uint8_t *rgb = malloc(256 * 256 * 3);
    for (int y = 0; y < 256; ++y) for (int x = 0; x < 256; ++x) {
        int x0 = x * w / 256, x1 = (x + 1) * w / 256, y0 = y * h / 256, y1 = (y + 1) * h / 256;
        if (x1 <= x0) x1 = x0 + 1;
        if (y1 <= y0) y1 = y0 + 1;
        unsigned s[3] = {0, 0, 0}, n = 0;
        for (int yy = y0; yy < y1; ++yy) for (int xx = x0; xx < x1; ++xx) {
            const uint8_t *p = rgba + ((size_t)yy * w + xx) * 4;
            for (int k = 0; k < 3; ++k) s[k] += p[k] * p[3] / 255;
            ++n;
        }
        for (int k = 0; k < 3; ++k) rgb[(y * 256 + x) * 3 + k] = (uint8_t)(s[k] / n);
    }
    free(rgba);
    membuf m = {0};
    stbi_write_jpg_to_func(put, &m, 256, 256, 3, rgb, 92);
    free(rgb);
    *out_size = m.n;
    return m.b;
}
