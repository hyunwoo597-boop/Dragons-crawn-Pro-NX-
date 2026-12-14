/* Progress diagnostics; the release creates no log files. */
#pragma once
#include <stdarg.h>

void px_log_open(const char *path);
void px_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void px_log_close(void);
