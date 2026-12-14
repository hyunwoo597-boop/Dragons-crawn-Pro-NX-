/* PS4 game -> installable NSP: analysis (boot image + compatibility) and conversion. */
#pragma once
#include "bootimg.h"
#include "gamesrc.h"
#include "nsp.h"
#include "prompts.h"

typedef struct {
    uint8_t *boot; size_t boot_size;
    uint8_t content[28];
    px_boot_report rep;
    int runtime_ok, runtime_missing;      /* of rep.unresolved */
    char **missing;                       /* "NID#library" */
    int missing_libs;                     /* distinct libraries with gaps */
    char modules[16][64]; int module_count;
    uint64_t title_id;
    uint8_t *icon; size_t icon_size;
    uint64_t nsp_estimate;
    char image_json[512];                 /* build identity the runtime checks (title_id, app_ver, eboot_sha256) */
} px_analysis;

#define PX_MAX_SPLASH 8

typedef struct {
    const uint8_t *runtime_nso; size_t runtime_nso_size;
    const uint8_t *npdm_template; size_t npdm_size;
    const char *nx_ini;                   /* default settings shipped in the NSP */
    px_nca_keys keys;
    void (*progress)(void *user, int phase, uint64_t done, uint64_t total);
    void *user;
    volatile int *cancel;
    px_prompt_patch *prompts;             /* prepared Switch button patch, or NULL */
    /* First-screen pictures (JPEG/PNG) put in the NSP's romfs; the runtime shows one of them at random each start. */
    const uint8_t *splash[PX_MAX_SPLASH]; size_t splash_size[PX_MAX_SPLASH]; int splash_png[PX_MAX_SPLASH];
    int splash_count;
    const uint8_t *cover; size_t cover_size;    /* home-menu cover picture (JPEG/PNG) replacing the game's icon0, or NULL */
    px_prompt_patch *manual;              /* prepared Switch manual page patch (another archive), or NULL */
    const px_vfile *extra_romfs; int extra_romfs_count; /* generated texture cache files */
    int install_storage;      /* Switch: NcmStorageId to install into directly (no NSP file); 0 = write out_path */
} px_convert_opts;

int px_analyze(px_game *g, px_analysis *a, char *err, size_t errsz);
void px_analysis_free(px_analysis *a);
int px_convert(px_game *g, px_analysis *a, const px_convert_opts *o, const char *out_path, char *err, size_t errsz);
int px_runtime_has(const char *nid_scoped);
uint64_t px_title_id_for(const char *ps4_title_id);
