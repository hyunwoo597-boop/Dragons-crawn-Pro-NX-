/* Switch button prompts: applies a PXCPK1 patch (scripts/prompts/make_pxcpk.py) to a game archive while it is
 * streamed into the NSP. The archive on the SD card is never changed. */
#pragma once
#include "gamesrc.h"
#include <stdint.h>

typedef struct {
    uint64_t pos; uint32_t len, crc0, crc1, nruns;
    const uint8_t *runs;          /* nruns x (u32 offset, 16 bytes) */
    uint8_t *bytes;               /* patched region, built by prepare */
} px_cpk_region;

typedef struct {
    char archive[64];
    uint64_t orig_size, append_pos, entry_off;
    uint32_t stored, extract;
    px_cpk_region regions[4]; int nregions;
    uint32_t t_size, t_crc0, t_crc1, t_nruns; const uint8_t *t_runs;
    uint8_t *patched;             /* the patched entry, extract bytes */
    px_game *game; const px_gfile *src;
    uint8_t *blob;
} px_prompt_patch;

/* Loads the patch for a PS4 title ID from the installer's RomFS; 0 when there is one. */
int px_prompts_load(px_prompt_patch *p, const char *path);
/* Checks the game's archive is the one the patch was made for and builds the patched data; 0 on success. */
int px_prompts_prepare(px_prompt_patch *p, px_game *g, char *err, size_t errsz);
uint64_t px_prompts_size(const px_prompt_patch *p);
int px_prompts_read(void *ctx, uint64_t off, void *buf, size_t len);
int px_prompts_plan(void *ctx, uint64_t off, uint8_t *dst, size_t len, px_slot *s);
void px_prompts_free(px_prompt_patch *p);
/* CRILAYLA (CRI CPK entry compression). out must hold extract bytes. 0 on success. */
int px_crilayla_decompress(const uint8_t *in, size_t in_size, uint8_t *out, size_t out_size);
