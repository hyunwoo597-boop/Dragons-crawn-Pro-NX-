#include "log.h"
#ifndef __SWITCH__
#include <stdio.h>
#endif

void px_log_open(const char *path) { (void)path; }
void px_log_close(void) {}
void px_log(const char *fmt, ...) {
#ifdef __SWITCH__
    (void)fmt;
#else
    // The Windows porter's progress panel consumes stderr while conversion runs.
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
#endif
}
