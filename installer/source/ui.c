#ifdef __SWITCH__
#include "ui.h"
#include <switch.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <stdlib.h>
#include <string.h>

static Framebuffer g_fb;
static uint32_t *g_px;
static uint32_t g_stride;
static FT_Library g_ft;
static FT_Face g_faces[3];
static int g_nfaces;
static const uint32_t *g_background; /* UI_W x UI_H pixels, or none */

typedef struct { uint32_t cp; int px; int w, h, left, top, adv; uint8_t *bmp; } glyph;
#define CACHE 4096
static glyph g_cache[CACHE];

int ui_init(void) {
    if (R_FAILED(framebufferCreate(&g_fb, nwindowGetDefault(), UI_W, UI_H, PIXEL_FORMAT_RGBA_8888, 2))) return -1;
    framebufferMakeLinear(&g_fb);
    if (FT_Init_FreeType(&g_ft)) return -1;
    if (R_FAILED(plInitialize(PlServiceType_User))) return -1;
    static const PlSharedFontType order[] = {PlSharedFontType_KO, PlSharedFontType_Standard, PlSharedFontType_NintendoExt};
    for (int i = 0; i < 3; ++i) {
        PlFontData fd;
        if (R_SUCCEEDED(plGetSharedFontByType(&fd, order[i])) &&
            !FT_New_Memory_Face(g_ft, fd.address, (FT_Long)fd.size, 0, &g_faces[g_nfaces])) ++g_nfaces;
    }
    return g_nfaces ? 0 : -1;
}

void ui_exit(void) {
    for (int i = 0; i < CACHE; ++i) free(g_cache[i].bmp);
    for (int i = 0; i < g_nfaces; ++i) FT_Done_Face(g_faces[i]);
    FT_Done_FreeType(g_ft);
    plExit();
    framebufferClose(&g_fb);
}

void ui_set_background(const uint32_t *pixels) { g_background = pixels; }

/* Korean first, or Japanese first (the Standard font's kanji shapes); the glyph cache starts over. */
void ui_set_japanese_first(int japanese) {
    if (g_nfaces < 2) return;
    static int swapped; /* faces 0 and 1 are KO and Standard as loaded */
    if (!!japanese != swapped) {
        FT_Face t = g_faces[0]; g_faces[0] = g_faces[1]; g_faces[1] = t;
        swapped = !!japanese;
        for (int i = 0; i < CACHE; ++i) { free(g_cache[i].bmp); g_cache[i].bmp = NULL; }
    }
}

void ui_begin(uint32_t bg) {
    g_px = framebufferBegin(&g_fb, &g_stride);
    g_stride /= 4;
    for (int y = 0; y < UI_H; ++y) {
        uint32_t *row = g_px + y * g_stride;
        if (g_background) memcpy(row, g_background + (size_t)y * UI_W, UI_W * 4);
        else for (int x = 0; x < UI_W; ++x) row[x] = bg;
    }
}
void ui_end(void) { framebufferEnd(&g_fb); }

void ui_rect(int x, int y, int w, int h, uint32_t c) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > UI_W) w = UI_W - x;
    if (y + h > UI_H) h = UI_H - y;
    const unsigned a = c >> 24;
    if (a == 255) {
        for (int j = 0; j < h; ++j) { uint32_t *row = g_px + (y + j) * g_stride + x; for (int i = 0; i < w; ++i) row[i] = c; }
        return;
    }
    const unsigned cr = (c & 255) * a, cg = ((c >> 8) & 255) * a, cb = ((c >> 16) & 255) * a, k = 255 - a;
    for (int j = 0; j < h; ++j) {
        uint32_t *row = g_px + (y + j) * g_stride + x;
        for (int i = 0; i < w; ++i) {
            const uint32_t d = row[i];
            row[i] = RGB((cr + (d & 255) * k) / 255, (cg + ((d >> 8) & 255) * k) / 255, (cb + ((d >> 16) & 255) * k) / 255);
        }
    }
}

static const glyph *get_glyph(uint32_t cp, int px) {
    uint32_t h = (cp * 2654435761u ^ (uint32_t)px * 40503u) & (CACHE - 1);
    glyph *g = &g_cache[h];
    if (g->bmp && g->cp == cp && g->px == px) return g;
    free(g->bmp); memset(g, 0, sizeof *g);
    FT_Face face = g_faces[0];
    for (int i = 0; i < g_nfaces; ++i) if (FT_Get_Char_Index(g_faces[i], cp)) { face = g_faces[i]; break; }
    FT_Set_Pixel_Sizes(face, 0, (FT_UInt)px);
    if (FT_Load_Char(face, cp, FT_LOAD_RENDER)) return NULL;
    FT_GlyphSlot s = face->glyph;
    g->cp = cp; g->px = px; g->w = (int)s->bitmap.width; g->h = (int)s->bitmap.rows;
    g->left = s->bitmap_left; g->top = s->bitmap_top; g->adv = (int)(s->advance.x >> 6);
    g->bmp = malloc((size_t)(g->w * g->h) + 1);
    for (int y = 0; y < g->h; ++y) memcpy(g->bmp + y * g->w, s->bitmap.buffer + y * s->bitmap.pitch, (size_t)g->w);
    return g;
}

static uint32_t next_cp(const char **s) {
    const unsigned char *p = (const unsigned char *)*s;
    uint32_t c = *p++;
    if (c >= 0xF0 && p[0] && p[1] && p[2]) { c = (c & 7) << 18 | (p[0] & 63u) << 12 | (p[1] & 63u) << 6 | (p[2] & 63u); p += 3; }
    else if (c >= 0xE0 && p[0] && p[1]) { c = (c & 15) << 12 | (p[0] & 63u) << 6 | (p[1] & 63u); p += 2; }
    else if (c >= 0xC0 && p[0]) { c = (c & 31) << 6 | (p[0] & 63u); p += 1; }
    *s = (const char *)p;
    return c;
}

int ui_text_width(int px, const char *s) {
    int w = 0;
    while (*s) { const glyph *g = get_glyph(next_cp(&s), px); if (g) w += g->adv; }
    return w;
}

int ui_text(int x, int y, int px, uint32_t color, const char *s, int max_w) {
    int start = x, ell = max_w > 0 ? ui_text_width(px, "…") : 0;
    int total = max_w > 0 ? ui_text_width(px, s) : 0;
    uint8_t cr = color & 255, cg = (color >> 8) & 255, cb = (color >> 16) & 255;
    while (*s) {
        const char *before = s;
        uint32_t cp = next_cp(&s);
        const glyph *g = get_glyph(cp, px);
        if (!g) continue;
        if (max_w > 0 && total > max_w && x - start + g->adv > max_w - ell) { s = "…"; max_w = 0; (void)before; continue; }
        int gx = x + g->left, gy = y + px - g->top;
        for (int j = 0; j < g->h; ++j) {
            int yy = gy + j;
            if (yy < 0 || yy >= UI_H) continue;
            uint32_t *row = g_px + yy * g_stride;
            for (int i = 0; i < g->w; ++i) {
                int xx = gx + i;
                if (xx < 0 || xx >= UI_W) continue;
                unsigned a = g->bmp[j * g->w + i];
                if (!a) continue;
                uint32_t d = row[xx];
                unsigned dr = d & 255, dg = (d >> 8) & 255, db = (d >> 16) & 255;
                row[xx] = RGB((cr * a + dr * (255 - a)) / 255, (cg * a + dg * (255 - a)) / 255, (cb * a + db * (255 - a)) / 255);
            }
        }
        x += g->adv;
    }
    return x - start;
}
#endif
