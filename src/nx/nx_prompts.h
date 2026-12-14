/* PS4NX: the Controls tab's "Button icons" choice. The installer may have baked Switch button icons into the NSP's
 * archives (installer/source/prompts.c, PXCPK1 patches); at start the runtime reads which icons the installed archives
 * hold and, when nx.ini PROMPTS asks for the other ones, lays an overlay over the archive (nothing is written):
 *  - Switch archive, PlayStation wanted: the table of contents points back at the original entry, still in the archive.
 *  - PlayStation archive, Switch wanted: the patched entry is built in memory and appended, as the installer does. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "runtime.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { NX_PROMPTS_UNKNOWN = -1, NX_PROMPTS_PLAYSTATION = 0, NX_PROMPTS_SWITCH = 1 };
enum { NX_PROMPT_PATCHES = 2 }; /* 0: button icons (DRACRO.CPK), 1: the manual's pictures (DRACRO_CK.CPK) */

typedef struct {
    char archive[64];
    uint64_t length;
    RuntimeFilePatch patches[6];
    size_t count;
} NxPromptOverlay;

/* What the patch's archive in `app0` holds (NX_PROMPTS_*). */
int nx_prompts_state(const char *app0, int index);
/* 1 with `out` filled when the archive must be overlaid to show `want`; 0 when it already does or cannot (`message`
 * says why). The overlay's data stays allocated for the life of the process. */
int nx_prompts_plan(const char *app0, int index, int want, NxPromptOverlay *out, char *message, size_t message_size);

#ifdef __cplusplus
}
#endif
