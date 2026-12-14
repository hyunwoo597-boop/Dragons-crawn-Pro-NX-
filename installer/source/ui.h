/* Minimal framebuffer UI with the console's shared Korean font (FreeType). */
#pragma once
#include <stdint.h>

#define UI_W 1280
#define UI_H 720
#define RGB(r, g, b) ((uint32_t)(r) | (uint32_t)(g) << 8 | (uint32_t)(b) << 16 | 0xFF000000u)
#define RGBA(r, g, b, a) ((uint32_t)(r) | (uint32_t)(g) << 8 | (uint32_t)(b) << 16 | (uint32_t)(a) << 24)

int ui_init(void);
void ui_exit(void);
void ui_begin(uint32_t bg);
/* A picture of UI_W x UI_H pixels (RGBA as RGB() packs them) drawn instead of the plain colour; NULL for none. */
void ui_set_background(const uint32_t *pixels);
/* The Japanese font ahead of the Korean one (kanji and kana shapes), or the Korean one first. */
void ui_set_japanese_first(int japanese);
void ui_end(void);
void ui_rect(int x, int y, int w, int h, uint32_t color);
/* Draws UTF-8 text; returns the advance width. max_w > 0 clips with an ellipsis. */
int ui_text(int x, int y, int px, uint32_t color, const char *utf8, int max_w);
int ui_text_width(int px, const char *utf8);
