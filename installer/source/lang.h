/* Dragons Crown Nx: the language chosen on the first screen (Korean, English, Japanese). Every text the installer
 * shows is written in Korean in the source; px_tr gives the chosen language's version of it (the Korean text itself
 * when it has none, or when a translation's printf conversions would not match). Other builds of these sources
 * (the Android app, the host tests) keep the Korean text. */
#pragma once
#include <stdarg.h>
#include <stdio.h>

enum { PX_LANG_KO = 0, PX_LANG_EN = 1, PX_LANG_JA = 2 };

#ifdef __SWITCH__
void px_lang_set(int lang);
int px_lang_get(void);
const char *px_tr(const char *ko);
#else
static inline const char *px_tr(const char *ko) { return ko; }
#endif

/* snprintf with the format in the chosen language. */
static inline __attribute__((format(printf, 3, 4))) void px_errf(char *out, size_t size, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
    vsnprintf(out, size, px_tr(fmt), ap);
#pragma GCC diagnostic pop
    va_end(ap);
}
