/* fopen that also takes:
 *   "fd:N"            a file descriptor from the Android system file picker (it is duplicated);
 *   "split:N,N,..."   a split NSP for a FAT32 card: one descriptor per part (00, 01, ...), each part
 *                     PX_SPLIT_PART bytes but the last, read and written as one file.
 * The Switch build only ever opens real paths. */
#pragma once
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if !defined(__SWITCH__) && !defined(_WIN32)
#include <errno.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#ifndef PX_SPLIT_PART
#define PX_SPLIT_PART 0xFFFF0000ull /* what Switch installers and splitNSP use: under FAT32's 4 GiB limit */
#endif
#define PX_SPLIT_MAX 32

#if !defined(__SWITCH__) && !defined(_WIN32)
typedef struct {
    int fd[PX_SPLIT_MAX];
    int n;
    unsigned long long pos, end;
} px_split;

static long long px_split_io(px_split *s, char *rbuf, const char *wbuf, size_t len) {
    size_t done = 0;
    while (done < len) {
        unsigned long long part = s->pos / PX_SPLIT_PART, off = s->pos % PX_SPLIT_PART;
        if (part >= (unsigned long long)s->n) {
            if (rbuf) break; /* end of file */
            errno = ENOSPC;
            return done ? (long long)done : -1;
        }
        size_t chunk = len - done;
        if (chunk > PX_SPLIT_PART - off) chunk = (size_t)(PX_SPLIT_PART - off);
        ssize_t r = rbuf ? pread(s->fd[part], rbuf + done, chunk, (off_t)off)
                         : pwrite(s->fd[part], wbuf + done, chunk, (off_t)off);
        if (r < 0) return done ? (long long)done : -1;
        if (r == 0) break;
        done += (size_t)r;
        s->pos += (unsigned long long)r;
        if (s->pos > s->end) s->end = s->pos;
    }
    return (long long)done;
}

static int px_split_close(void *c) {
    px_split *s = (px_split *)c;
    for (int i = 0; i < s->n; ++i) close(s->fd[i]);
    free(s);
    return 0;
}

static long long px_split_seek(px_split *s, long long off, int whence) {
    long long base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? (long long)s->pos : (long long)s->end;
    if (base + off < 0) { errno = EINVAL; return -1; }
    s->pos = (unsigned long long)(base + off);
    return (long long)s->pos;
}

#if defined(__ANDROID__)
/* bionic: funopen's offsets are 64-bit on arm64 (fpos_t is off_t); declared here in case the BSD prototypes are hidden. */
FILE *funopen(const void *cookie, int (*readfn)(void *, char *, int), int (*writefn)(void *, const char *, int),
              fpos_t (*seekfn)(void *, fpos_t, int), int (*closefn)(void *));
static int px_split_read_a(void *c, char *b, int n) { return (int)px_split_io((px_split *)c, b, NULL, (size_t)n); }
static int px_split_write_a(void *c, const char *b, int n) { return (int)px_split_io((px_split *)c, NULL, b, (size_t)n); }
static fpos_t px_split_seek_a(void *c, fpos_t off, int whence) { return (fpos_t)px_split_seek((px_split *)c, (long long)off, whence); }
#else
static ssize_t px_split_read_g(void *c, char *b, size_t n) { return (ssize_t)px_split_io((px_split *)c, b, NULL, n); }
static ssize_t px_split_write_g(void *c, const char *b, size_t n) { return (ssize_t)px_split_io((px_split *)c, NULL, b, n); }
static int px_split_seek_g(void *c, __off64_t *off, int whence) {
    long long r = px_split_seek((px_split *)c, (long long)*off, whence);
    if (r < 0) return -1;
    *off = (__off64_t)r;
    return 0;
}
#endif

static inline FILE *px_split_open(const char *list) {
    px_split *s = (px_split *)calloc(1, sizeof *s);
    if (!s) return NULL;
    for (const char *p = list; *p && s->n < PX_SPLIT_MAX;) {
        int fd = dup(atoi(p));
        if (fd < 0) { px_split_close(s); return NULL; }
        s->fd[s->n++] = fd;
        p = strchr(p, ',');
        if (!p) break;
        ++p;
    }
    if (!s->n) { free(s); return NULL; }
#if defined(__ANDROID__)
    _Static_assert(sizeof(fpos_t) == 8, "64-bit offsets needed for parts past 4 GiB");
    FILE *f = funopen(s, px_split_read_a, px_split_write_a, px_split_seek_a, px_split_close);
#else
    cookie_io_functions_t io = {px_split_read_g, px_split_write_g, px_split_seek_g, px_split_close};
    FILE *f = fopencookie(s, "w+", io);
#endif
    if (!f) px_split_close(s);
    return f;
}
#endif

static inline FILE *px_fopen(const char *path, const char *mode) {
#if !defined(__SWITCH__) && !defined(_WIN32)
    if (!strncmp(path, "split:", 6)) return px_split_open(path + 6);
    if (!strncmp(path, "fd:", 3)) {
        int fd = dup(atoi(path + 3));
        if (fd < 0) return NULL;
        FILE *f = fdopen(fd, mode);
        if (!f) { close(fd); return NULL; }
        fseeko(f, 0, SEEK_SET);
        return f;
    }
#endif
    return fopen(path, mode);
}
