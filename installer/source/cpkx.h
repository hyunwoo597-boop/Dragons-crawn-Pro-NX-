/* CRI CPK reader for the installer: the table of contents and whole entries (CRILAYLA-compressed or not).
 * Port of scripts/prompts/cpk.py (Cpk, UtfTable). Used to take a game's files out for making mods. */
#pragma once
#include "gamesrc.h"
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char path[256];         /* DirName/FileName */
    uint64_t offset;        /* absolute, in the CPK file */
    uint64_t size;          /* stored */
    uint64_t extract_size;  /* after CRILAYLA */
} px_cpk_entry;

typedef struct {
    px_game *g;
    const px_gfile *f;
    px_cpk_entry *entries;
    int count;
    px_read_fn read;
    void *read_ctx;
} px_cpk;

int px_cpk_open(px_cpk *c, px_game *g, const px_gfile *f, char *err, size_t errsz);
int px_cpk_open_reader(px_cpk *c, px_game *g, const px_gfile *f, px_read_fn read, void *ctx, char *err, size_t errsz);
void px_cpk_close(px_cpk *c);
/* The entry's contents (caller frees), decompressed. */
uint8_t *px_cpk_read(px_cpk *c, const px_cpk_entry *e, size_t *size);
