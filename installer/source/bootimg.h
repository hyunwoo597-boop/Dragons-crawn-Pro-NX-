/* DCPBOOT1 boot image builder: port of scripts/prepare_image.py. */
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *name;           /* e.g. "libc.prx" */
    const uint8_t *data;
    size_t size;
} px_module_file;

typedef struct {
    uint64_t image_bytes, entry;
    int imports, native_bindings, unresolved;
    char **unresolved_names;    /* "NID#lib", unresolved_count entries */
} px_boot_report;

/* Builds boot.bin into *out (malloc'd). eboot must be the main executable; modules are linked in order
 * (libc.prx must be first). Returns 0 on success. */
int px_boot_build(const uint8_t *eboot, size_t eboot_size, const px_module_file *mods, int mod_count,
                  uint8_t **out, size_t *out_size, px_boot_report *rep, char *err, size_t errsz);
void px_boot_report_free(px_boot_report *rep);
/* content.bin from param.sfo (DCPCONT1, full SKU). out: 28 bytes. Returns 0 on success. */
int px_content_build(const uint8_t *sfo, size_t sfo_size, uint8_t out[28]);

/* param.sfo lookup. Returns 1 and fills str or num if found. */
int px_sfo_get(const uint8_t *sfo, size_t size, const char *key, char *str, size_t strsz, uint32_t *num);
