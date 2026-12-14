/* PS4NX: the version players see, from the build's tag (ps4nx-N): the same text in the update row, the friend list
 * and the release. From build 191 it is 3.0, 3.1, ... 3.9, 4.0 (one step per build); before that DQP-NX 1.NN/2.NN. */
#ifndef PS4NX_BUILD_VERSION_H
#define PS4NX_BUILD_VERSION_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PS4NX_VERSION_3_BUILD = 191 };

/* "3.0" for ps4nx-191; 0 when the tag is not a release tag (a local build). */
static inline int ps4nx_version_text(const char *tag, char *out, size_t size) {
    if (!tag || strncmp(tag, "ps4nx-", 6) != 0) return 0;
    char *end = NULL;
    const long build = strtol(tag + 6, &end, 10);
    if (!end || *end || build < 0 || build > 99999) return 0;
    if (build >= PS4NX_VERSION_3_BUILD) {
        const long step = build - PS4NX_VERSION_3_BUILD;
        snprintf(out, size, "%ld.%ld", 3 + step / 10, step % 10);
    } else {
        snprintf(out, size, "%ld.%02ld", 1 + build / 100, build % 100);
    }
    return 1;
}
#endif
