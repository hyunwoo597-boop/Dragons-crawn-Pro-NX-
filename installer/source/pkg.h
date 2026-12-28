/* PS4 fake PKG (fPKG) reader: port of scripts/pkg_extract.py (itself following shadPS4's PKG::Extract). */
#pragma once
#include <stdint.h>
#include <stdio.h>
#include "pipe.h"

enum { PX_PFS_FILE = 2, PX_PFS_DIR = 3 };

typedef struct {
    uint32_t id, flags1, flags2, offset, size;
    uint8_t raw[32];
} px_pkg_entry;

typedef struct {
    uint16_t mode;
    uint32_t flags;
    uint64_t size;
    uint32_t blocks, loc;
} px_pfs_inode;

typedef struct {
    char path[512];   /* relative to the game root, '/' separated */
    uint32_t inode;
    int type;         /* PX_PFS_FILE / PX_PFS_DIR */
    uint64_t size;
} px_pkg_item;

typedef struct px_pkg {
    FILE *f;
    int raw_fd;            /* the PKG again, for reads past stdio (px_pkg_fetch); -1 when there is none */
    char content_id[40];
    uint32_t entry_count, table_offset;
    uint64_t pfs_offset, pfs_size;
    px_pkg_entry *entries;
    uint8_t dk3[32], data_key[16], tweak_key[16];
    uint64_t pfsc_offset, block_size, num_blocks;
    uint64_t *sector_map;
    px_pfs_inode *inodes;
    uint32_t inode_count;
    int64_t superroot;
    px_pkg_item *items;
    uint32_t item_count;
    /* one-block cache for file reads */
    uint8_t *cache;
    int64_t cache_block;
    uint8_t *tmp;          /* scratch for compressed reads */
    size_t tmp_size;
} px_pkg;

int px_pkg_open(px_pkg *p, const char *path, char *err, size_t errsz);
void px_pkg_close(px_pkg *p);
/* Decrypted metadata entry (param.sfo is 0x1000). Caller frees. NULL if absent. */
uint8_t *px_pkg_entry_data(px_pkg *p, uint32_t id, uint32_t *size);
const char *px_pkg_entry_name(uint32_t id);
/* Loads the inner PFS and lists everything under uroot into p->items. */
int px_pkg_load_fs(px_pkg *p, char *err, size_t errsz);
/* Reads `len` bytes of an inner-PFS file at `offset`. Returns 0 on success. */
int px_pkg_read_file(px_pkg *p, uint32_t inode, uint64_t offset, void *buf, size_t len);
/* The same in stages (pipe.h). Plan notes what to read and unpack for these bytes: 0 done, 1 when it does not fit (read it
 * with px_pkg_read_file instead), -1 on a damaged PKG. */
int px_pkg_plan(px_pkg *p, uint32_t inode, uint64_t offset, uint8_t *dst, size_t len, px_slot *s);
