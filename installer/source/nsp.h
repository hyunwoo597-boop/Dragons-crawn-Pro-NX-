/* Streaming NSP writer (formats follow hacBrewPack, ISC): program NCA (ExeFS + RomFS), control NCA, meta NCA.
 * The program RomFS is generated on the fly from a virtual file list and written straight into the NSP. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "pipe.h"

typedef int (*px_read_fn)(void *ctx, uint64_t offset, void *buf, size_t len);

typedef struct {
    char path[512];        /* inside RomFS, no leading slash, '/' separated */
    uint64_t size;
    px_read_fn read;       /* NULL with data != NULL: memory file */
    void *ctx;
    const uint8_t *data;
    /* Optional, read in stages (pipe.h): notes in the slot what to fetch and unpack for these bytes. 0 noted (or already
     * there), 1 use read() for them, -1 error. */
    int (*plan)(void *ctx, uint64_t offset, uint8_t *dst, size_t len, px_slot *s);
} px_vfile;

typedef struct {
    uint8_t header_key[32];
    uint8_t key_area_key[16];  /* key_area_key_application_00 */
} px_nca_keys;

typedef struct {
    uint64_t title_id;
    const char *title;         /* UTF-8 */
    const char *publisher;
    const char *version;       /* display version */
    const uint8_t *exefs_main; size_t exefs_main_size;   /* NSO */
    const uint8_t *exefs_npdm; size_t exefs_npdm_size;
    const px_vfile *romfs; int romfs_count;
    const uint8_t *icon_jpg; size_t icon_jpg_size;       /* 256x256 JPEG, may be NULL */
    px_nca_keys keys;
    /* progress: phase 0 = writing game data, 1 = verifying (hash), done/total bytes */
    void (*progress)(void *user, int phase, uint64_t done, uint64_t total);
    void *user;
    volatile int *cancel;
    /* Switch: 0 writes the NSP file; NcmStorageId_SdCard (5) or NcmStorageId_BuiltInUser (4) installs the title
     * there directly (no NSP file): out_path is then ignored. */
    int install_storage;
    int serial;                /* 1: one chunk after the other, no threads */
} px_nsp_job;

/* Parses prod.keys text. Returns 0 if header_key and key_area_key_application_00 were found. */
int px_keys_parse(const char *text, px_nca_keys *out);
int px_nsp_write(const px_nsp_job *job, const char *out_path, char *err, size_t errsz);
/* Patches main.npdm's program IDs (ACI0 and ACID range) for title_id. */
int px_npdm_set_title(uint8_t *npdm, size_t size, uint64_t title_id);
