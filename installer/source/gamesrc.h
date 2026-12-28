/* A PS4 game to convert: an fPKG (plus optional update PKG layered on top) or an extracted folder. */
#pragma once
#include "nsp.h"
#include "pkg.h"
#include <stdint.h>

typedef struct {
    char rel[512];     /* game-relative path */
    uint64_t size;
    int layer;         /* index into src->layers, or -1 for a folder file */
    uint32_t inode;    /* PKG inode; UINT32_MAX for a PKG metadata entry */
    uint32_t entry_id;
    char host[768];    /* folder file path */
} px_gfile;

typedef struct {
    int is_pkg;
    px_pkg layers[2];
    int layer_count;
    char folder[512];
    px_gfile *files;
    int file_count;
    /* from param.sfo */
    char title[256], title_id[16], app_ver[16], version[16], content_id[48], category[8];
    uint8_t *sfo; uint32_t sfo_size;
    uint64_t total_size;
    int *index; uint32_t index_size;
} px_game;

int px_game_open_pkg(px_game *g, const char *base_pkg, const char *update_pkg, char *err, size_t errsz);
int px_game_open_folder(px_game *g, const char *folder, char *err, size_t errsz);
void px_game_close(px_game *g);
const px_gfile *px_game_find(const px_game *g, const char *rel);
/* Whole file into memory (caller frees). */
uint8_t *px_game_read_all(px_game *g, const px_gfile *f, size_t *size);
int px_game_read(px_game *g, const px_gfile *f, uint64_t off, void *buf, size_t len);
/* px_pkg_plan for a file of the game; 1 for one that is not in a PKG's file system. */
int px_game_plan(px_game *g, const px_gfile *f, uint64_t off, uint8_t *dst, size_t len, px_slot *s);
/* Peek a PKG's param.sfo only (for the file list). */
int px_pkg_peek(const char *path, char *title, size_t tsz, char *title_id, size_t idsz, char *category, size_t csz, char *app_ver, size_t vsz);
