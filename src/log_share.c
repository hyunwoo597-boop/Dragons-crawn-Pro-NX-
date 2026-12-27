/* PS4NX: the log transfer web server (log_share.h). One request at a time on its own thread; plain HTTP/1.0 with
 * Connection: close. Only GET under /<code>/ is answered. */
#include "log_share.h"

#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef __SWITCH__
#include <switch.h>
#include "nx/nx_platform.h"
#else
#include <ifaddrs.h>
#endif
#include "runtime_log.h"
#include <zlib.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

enum { kMaxFiles = 7, kRecentLogs = 5, kIdleSeconds = 300, kKeepaliveMs = 2000 };

typedef struct {
    char name[64];
    char path[320];
    long size;
    time_t mtime;
} LogFile;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_thread;
static int g_running, g_stop, g_listen = -1, g_downloads, g_no_network, g_mode, g_installed;
static char g_url[96], g_code[20], g_dir[300], g_mods[300], g_saves[300], g_last[256];
static long long g_receiving, g_receive_total;
static unsigned g_generation;
static int64_t g_last_request_ms, g_keepalive_ms;
static int g_files;

static int64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static uint32_t local_ipv4(void) { /* host order, 0 when none */
#ifdef __SWITCH__
    const uint32_t ip = ntohl((uint32_t)gethostid());
    return ip == 0x7f000001u ? 0 : ip;
#else
    struct ifaddrs *list = NULL;
    uint32_t found = 0;
    if (getifaddrs(&list) != 0) return 0;
    for (struct ifaddrs *i = list; i && !found; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET) continue;
        const uint32_t ip = ntohl(((struct sockaddr_in *)i->ifa_addr)->sin_addr.s_addr);
        if ((ip >> 24) != 127) found = ip;
    }
    freeifaddrs(list);
    return found;
#endif
}

static void make_code(char *out, size_t size) {
    uint64_t v = 0;
#ifdef __SWITCH__
    randomGet(&v, sizeof v);
#else
    v = (uint64_t)now_ms() * 6364136223846793005ull ^ (uint64_t)getpid() * 1442695040888963407ull ^ (uint64_t)time(NULL);
#endif
    snprintf(out, size, "%08x", (unsigned)(v ^ (v >> 32)));
}

static int by_number_desc(const void *a, const void *b) {
    return strcmp(((const LogFile *)b)->name, ((const LogFile *)a)->name); /* zero-padded numbers sort as text */
}

/* The newest run logs first, then bringup.log. */
static int list_logs(LogFile *out) {
    LogFile all[256];
    int count = 0;
    DIR *d = opendir(g_dir);
    if (!d) return 0;
    for (struct dirent *e; (e = readdir(d)) && count < 256;) {
        unsigned number = 0;
        int used = 0;
        if (sscanf(e->d_name, "dragons_crown_pro_%u.log%n", &number, &used) != 1 || used <= 0 || e->d_name[used]) continue;
        const size_t name_len = strlen(e->d_name), dir_len = strlen(g_dir);
        if (name_len >= sizeof all[0].name || dir_len + 1 + name_len >= sizeof all[0].path) continue;
        LogFile *f = &all[count];
        memcpy(f->name, e->d_name, name_len + 1);
        memcpy(f->path, g_dir, dir_len);
        f->path[dir_len] = '/';
        memcpy(f->path + dir_len + 1, e->d_name, name_len + 1);
        struct stat st;
        if (stat(f->path, &st) != 0) continue;
        f->size = (long)st.st_size;
        f->mtime = st.st_mtime;
        ++count;
    }
    closedir(d);
    qsort(all, (size_t)count, sizeof all[0], by_number_desc);
    int n = count < kRecentLogs ? count : kRecentLogs;
    memcpy(out, all, sizeof all[0] * (size_t)n);
    LogFile *b = &out[n];
    memcpy(b->name, "bringup.log", sizeof "bringup.log");
    const size_t dir_len = strlen(g_dir);
    if (dir_len + sizeof "/bringup.log" > sizeof b->path) return n;
    memcpy(b->path, g_dir, dir_len);
    memcpy(b->path + dir_len, "/bringup.log", sizeof "/bringup.log");
    struct stat st;
    if (stat(b->path, &st) == 0) {
        b->size = (long)st.st_size;
        b->mtime = st.st_mtime;
        ++n;
    }
    /* PS4NX: what the crash handler wrote when the game died (sdmc:/switch/ps4nx/crash.log), if anything. */
    LogFile *c = &out[n];
    static const char kCrash[] = "sdmc:/switch/ps4nx/crash.log";
    memcpy(c->name, "crash.log", sizeof "crash.log");
    memcpy(c->path, kCrash, sizeof kCrash);
    if (stat(c->path, &st) == 0 && st.st_size > 0) {
        c->size = (long)st.st_size;
        c->mtime = st.st_mtime;
        ++n;
    }
    return n;
}

static int send_all(int fd, const void *data, size_t size) {
    const char *p = (const char *)data;
    while (size) {
        const ssize_t n = send(fd, p, size, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return 0;
        p += n;
        size -= (size_t)n;
    }
    return 1;
}

static int send_text(int fd, const char *text) { return send_all(fd, text, strlen(text)); }

static void send_status(int fd, const char *status, const char *body) {
    char head[256];
    snprintf(head, sizeof head,
             "HTTP/1.0 %s\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: %u\r\nConnection: close\r\n\r\n",
             status, (unsigned)strlen(body));
    send_text(fd, head);
    send_text(fd, body);
}

static uint32_t g_crc_table[256];
static void crc_init(void) {
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t c = i;
        for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        g_crc_table[i] = c;
    }
}
static uint32_t crc_update(uint32_t crc, const uint8_t *p, size_t n) {
    crc = ~crc;
    while (n--) crc = g_crc_table[(crc ^ *p++) & 0xff] ^ (crc >> 8);
    return ~crc;
}

/* Up to `limit` bytes of the file, through `sink` (NULL: only counted); returns the bytes read and their CRC. */
static long stream_file(const char *path, long limit, int fd, uint32_t *crc_out) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    static uint8_t buf[32768];
    long done = 0;
    uint32_t crc = 0;
    while (limit < 0 || done < limit) {
        size_t want = sizeof buf;
        if (limit >= 0 && (long)want > limit - done) want = (size_t)(limit - done);
        const size_t got = fread(buf, 1, want, f);
        if (!got) break;
        crc = crc_update(crc, buf, got);
        if (fd >= 0 && !send_all(fd, buf, got)) {
            fclose(f);
            return -1;
        }
        done += (long)got;
    }
    fclose(f);
    if (crc_out) *crc_out = crc;
    return done;
}

static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v & 0xffff); put16(p + 2, v >> 16); }

static void dos_time(time_t t, unsigned *time_out, unsigned *date_out) {
    struct tm tmv;
    const struct tm *lt = localtime_r(&t, &tmv);
    if (!lt || lt->tm_year < 80) {
        *time_out = 0;
        *date_out = (1 << 5) | 1;
        return;
    }
    *time_out = (unsigned)(lt->tm_hour << 11 | lt->tm_min << 5 | lt->tm_sec / 2);
    *date_out = (unsigned)((lt->tm_year - 80) << 9 | (lt->tm_mon + 1) << 5 | lt->tm_mday);
}

/* All listed run logs (not bringup.log) in one zip, stored without compression. The sizes are taken first, so a log
 * still growing is sent as it was then. */
static int send_zip(int fd, const LogFile *files, int count) {
    uint32_t crc[kMaxFiles];
    long size[kMaxFiles];
    int n = 0;
    for (int i = 0; i < count; ++i) {
        if (!strcmp(files[i].name, "bringup.log")) continue;
        size[n] = stream_file(files[i].path, files[i].size, -1, &crc[n]);
        if (size[n] < 0) return 0;
        ++n;
    }
    long total = 22;
    for (int i = 0; i < n; ++i) total += 30 + 46 + 2 * (long)strlen(files[i].name) + size[i];
    char head[320];
    snprintf(head, sizeof head,
             "HTTP/1.0 200 OK\r\nContent-Type: application/zip\r\nContent-Length: %ld\r\n"
             "Content-Disposition: attachment; filename=\"dqp_logs.zip\"\r\nConnection: close\r\n\r\n",
             total);
    if (!send_text(fd, head)) return 0;
    uint32_t offset[kMaxFiles];
    uint32_t at = 0;
    for (int i = 0; i < n; ++i) {
        const size_t name_len = strlen(files[i].name);
        unsigned t, d;
        dos_time(files[i].mtime, &t, &d);
        uint8_t h[30] = {0};
        put32(h, 0x04034b50);
        put16(h + 4, 10);
        put16(h + 10, t);
        put16(h + 12, d);
        put32(h + 14, crc[i]);
        put32(h + 18, (uint32_t)size[i]);
        put32(h + 22, (uint32_t)size[i]);
        put16(h + 26, (unsigned)name_len);
        offset[i] = at;
        if (!send_all(fd, h, sizeof h) || !send_all(fd, files[i].name, name_len)) return 0;
        uint32_t check = 0;
        if (stream_file(files[i].path, size[i], fd, &check) != size[i]) return 0;
        at += 30 + (uint32_t)name_len + (uint32_t)size[i];
    }
    const uint32_t central = at;
    for (int i = 0; i < n; ++i) {
        const size_t name_len = strlen(files[i].name);
        unsigned t, d;
        dos_time(files[i].mtime, &t, &d);
        uint8_t c[46] = {0};
        put32(c, 0x02014b50);
        put16(c + 4, 20);
        put16(c + 6, 10);
        put16(c + 12, t);
        put16(c + 14, d);
        put32(c + 16, crc[i]);
        put32(c + 20, (uint32_t)size[i]);
        put32(c + 24, (uint32_t)size[i]);
        put16(c + 28, (unsigned)name_len);
        put32(c + 42, offset[i]);
        if (!send_all(fd, c, sizeof c) || !send_all(fd, files[i].name, name_len)) return 0;
        at += 46 + (uint32_t)name_len;
    }
    uint8_t e[22] = {0};
    put32(e, 0x06054b50);
    put16(e + 8, (unsigned)n);
    put16(e + 10, (unsigned)n);
    put32(e + 12, at - central);
    put32(e + 16, central);
    return send_all(fd, e, sizeof e);
}

static void send_index(int fd, const LogFile *files, int count) {
    static char page[8192];
    size_t used = 0;
#define ADD(...) used += (size_t)snprintf(page + used, used < sizeof page ? sizeof page - used : 0, __VA_ARGS__)
    ADD("<!DOCTYPE html><html lang=\"ko\"><head><meta charset=\"utf-8\">"
        "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"><title>DQP-NX 로그</title><style>"
        "body{font-family:sans-serif;background:#16120e;color:#f2e6cc;margin:0;padding:18px}"
        "h1{font-size:20px;color:#e0b45a;margin:0 0 6px}p{color:#bfae8c;font-size:14px;margin:4px 0 14px}"
        "a.f{display:block;background:#2a211a;border:1px solid #5a4630;border-radius:10px;padding:14px;margin:10px 0;"
        "color:#f2e6cc;text-decoration:none}a.f b{display:block;font-size:16px}a.f span{font-size:13px;color:#bfae8c}"
        "a.z{display:block;text-align:center;background:#3c6e3e;color:#fff;border-radius:10px;padding:14px;"
        "font-size:16px;font-weight:bold;text-decoration:none;margin:16px 0}</style></head><body>"
        "<h1>드래곤즈 크라운 로그 파일</h1><p>눌러서 받으세요. 멈추거나 튕긴 판은 보통 두 번째 줄(바로 이전 판)이에요.</p>");
    ADD("<a class=\"z\" href=\"/%s/all.zip\">최근 로그 전부 받기 (zip)</a>", g_code);
    int run = 0;
    for (int i = 0; i < count; ++i) {
        const int bringup = !strcmp(files[i].name, "bringup.log");
        const char *note = bringup ? "시작 기록 (전체 누적, 큼)" : !strcmp(files[i].name, "crash.log") ? "튕김 기록" : run == 0 ? "지금 실행 중인 판" : run == 1 ? "바로 이전 판" : "이전 판";
        if (!bringup) ++run;
        char when[32] = "";
        struct tm tmv;
        if (localtime_r(&files[i].mtime, &tmv) && tmv.tm_year >= 100) strftime(when, sizeof when, "%m-%d %H:%M", &tmv);
        ADD("<a class=\"f\" href=\"/%s/f/%s\"><b>%s</b><span>%s · %ld KB%s%s</span></a>", g_code, files[i].name,
            files[i].name, note, (files[i].size + 1023) / 1024, when[0] ? " · " : "", when);
    }
    ADD("</body></html>");
#undef ADD
    if (used >= sizeof page) used = sizeof page - 1;
    char head[192];
    snprintf(head, sizeof head,
             "HTTP/1.0 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %u\r\n"
             "Cache-Control: no-store\r\nConnection: close\r\n\r\n",
             (unsigned)used);
    if (send_text(fd, head)) send_all(fd, page, used);
}


/* ---------------- mods mode: the phone uploads mod files ---------------- */

static int hexval(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

/* Percent-decodes one query value (stops at '&'), into out; 0 when it does not fit. */
static int query_value(const char *query, const char *key, char *out, size_t size) {
    const size_t klen = strlen(key);
    for (const char *p = query; p && *p;) {
        if (!strncmp(p, key, klen) && p[klen] == '=') {
            p += klen + 1;
            size_t n = 0;
            while (*p && *p != '&') {
                int c = (unsigned char)*p++;
                if (c == '+') c = ' ';
                else if (c == '%' && hexval(p[0]) >= 0 && hexval(p[1]) >= 0) {
                    c = hexval(p[0]) * 16 + hexval(p[1]);
                    p += 2;
                }
                if (n + 1 >= size) return 0;
                out[n++] = (char)c;
            }
            out[n] = 0;
            return 1;
        }
        p = strchr(p, '&');
        if (p) ++p;
    }
    if (size) out[0] = 0;
    return 0;
}

/* A file or folder name part a phone sent: no separators, no "..", no control characters, trimmed. */
static int clean_part(char *s) {
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '.')) s[--n] = 0;
    char *start = s;
    while (*start == ' ') ++start;
    if (start != s) memmove(s, start, strlen(start) + 1);
    if (!*s || !strcmp(s, "..") || !strcmp(s, ".")) return 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p)
        if (*p < 0x20 || *p == '/' || *p == '\\' || *p == ':' || *p == '*' || *p == '?' || *p == '"' || *p == '<' ||
            *p == '>' || *p == '|')
            return 0;
    return 1;
}

static int ends_with(const char *s, const char *tail) {
    const size_t a = strlen(s), b = strlen(tail);
    if (a < b) return 0;
    for (size_t i = 0; i < b; ++i) {
        char x = s[a - b + i], y = tail[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return 0;
    }
    return 1;
}

static void make_dirs_for(const char *path) {
    char buf[1024];
    snprintf(buf, sizeof buf, "%s", path);
    for (char *p = buf + 1; *p; ++p)
        if (*p == '/') {
            *p = 0;
            mkdir(buf, 0777);
            *p = '/';
        }
}

/* The mods-folder path (relative) for a zip entry, or 0 to skip it. Takes zips of the SD layout
 * (switch/ps4nx/<title>/mods/<mod>/DRACRO.CPK/...), of one mod folder (<mod>/DRACRO.CPK/...), of an archive folder
 * (DRACRO.CPK/..., put in `fallback`), and loose character files (any .ftx/.mbs: <fallback>/DRACRO.CPK/player/<file>). */
static int map_entry(const char *entry, const char *fallback, char *out, size_t size) {
    char name[512];
    if (strlen(entry) >= sizeof name) return 0;
    size_t n = 0;
    for (const char *p = entry; *p; ++p) name[n++] = *p == '\\' ? '/' : *p;
    name[n] = 0;
    char *path = name;
    while (*path == '/') ++path;
    if (!*path || path[strlen(path) - 1] == '/') return 0; /* a folder */
    /* every part must be clean */
    char parts[24][128];
    int count = 0;
    for (char *seg = path; seg && *seg;) {
        char *slash = strchr(seg, '/');
        const size_t len = slash ? (size_t)(slash - seg) : strlen(seg);
        if (count >= 24 || len >= sizeof parts[0]) return 0;
        memcpy(parts[count], seg, len);
        parts[count][len] = 0;
        if (!clean_part(parts[count])) return 0;
        ++count;
        seg = slash ? slash + 1 : NULL;
    }
    if (!strcmp(parts[count - 1], "mods.ini")) return 0;
    int from = -1;
    for (int i = count - 2; i >= 0; --i)
        if (!strcmp(parts[i], "mods")) {
            from = i + 1;
            break;
        }
    size_t used = 0;
#define PUT(...) used += (size_t)snprintf(out + used, used < size ? size - used : 0, __VA_ARGS__)
    if (from >= 0 && from < count - 1) {
        for (int i = from; i < count; ++i) PUT("%s%s", i > from ? "/" : "", parts[i]);
    } else {
        int cpk = -1;
        for (int i = 0; i < count - 1; ++i)
            if (ends_with(parts[i], ".cpk")) {
                cpk = i;
                break;
            }
        if (cpk > 0) {
            PUT("%s", parts[cpk - 1]);
            for (int i = cpk; i < count; ++i) PUT("/%s", parts[i]);
        } else if (cpk == 0) {
            PUT("%s", fallback);
            for (int i = 0; i < count; ++i) PUT("/%s", parts[i]);
        } else if (ends_with(parts[count - 1], ".ftx") || ends_with(parts[count - 1], ".mbs")) {
            PUT("%s/DRACRO.CPK/player/%s", fallback, parts[count - 1]);
        } else {
            return 0;
        }
    }
#undef PUT
    return used < size;
}

/* Writes `size` bytes from `in` (stored or raw deflate) to `path`, through path.part. */
static int extract_to(FILE *in, int method, long comp, long size, const char *path) {
    char part[1100];
    snprintf(part, sizeof part, "%s.part", path);
    make_dirs_for(path);
    FILE *out = fopen(part, "wb");
    if (!out) return 0;
    static uint8_t inbuf[65536], outbuf[65536];
    int ok = 1;
    if (method == 0) {
        long left = comp;
        while (left > 0 && ok) {
            const size_t want = left > (long)sizeof inbuf ? sizeof inbuf : (size_t)left;
            const size_t got = fread(inbuf, 1, want, in);
            if (!got || fwrite(inbuf, 1, got, out) != got) ok = 0;
            left -= (long)got;
        }
    } else if (method == 8) {
        z_stream zs;
        memset(&zs, 0, sizeof zs);
        if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) ok = 0;
        long left = comp;
        int rc = Z_OK;
        while (ok && rc != Z_STREAM_END) {
            if (!zs.avail_in) {
                if (left <= 0) { ok = 0; break; }
                const size_t want = left > (long)sizeof inbuf ? sizeof inbuf : (size_t)left;
                const size_t got = fread(inbuf, 1, want, in);
                if (!got) { ok = 0; break; }
                left -= (long)got;
                zs.next_in = inbuf;
                zs.avail_in = (uInt)got;
            }
            zs.next_out = outbuf;
            zs.avail_out = sizeof outbuf;
            rc = inflate(&zs, Z_NO_FLUSH);
            if (rc != Z_OK && rc != Z_STREAM_END) { ok = 0; break; }
            const size_t have = sizeof outbuf - zs.avail_out;
            if (have && fwrite(outbuf, 1, have, out) != have) ok = 0;
        }
        if (ok && (long)zs.total_out != size) ok = 0;
        inflateEnd(&zs);
    } else {
        ok = 0;
    }
    if (fclose(out) != 0) ok = 0;
    if (!ok) {
        remove(part);
        return 0;
    }
    remove(path);
    return rename(part, path) == 0;
}

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static unsigned rd16(const uint8_t *p) { return (unsigned)p[0] | (unsigned)p[1] << 8; }

/* Puts every usable entry of the zip into the mods folder `mods_dir`; the count, or -1 when it is not a zip. `failed`
 * counts the entries that could not be written. One at a time (g_zip_lock): the buffers are shared. */
static pthread_mutex_t g_zip_lock = PTHREAD_MUTEX_INITIALIZER;
/* The player's own start clip (intro/intro.mjpg, intro/intro.wav) in a zip sent from the phone goes beside the mods folder,
 * where the presenter looks for it; without a computer there was no way to put it there. Set, under g_zip_lock, only for a
 * zip the player sends: a published mod never brings one. */
static int g_zip_intro, g_zip_intro_files;
static const char *intro_file(const char *entry) {
    const char *base = strrchr(entry, '/');
    if (!base || (strcmp(base, "/intro.mjpg") && strcmp(base, "/intro.wav"))) return NULL;
    if (base - entry < 5 || strncmp(base - 5, "intro", 5) || (base - entry > 5 && base[-6] != '/')) return NULL;
    return base + 1;
}
static int install_zip(const char *zip, const char *fallback, const char *mods_dir, char *mods_seen, size_t mods_size,
                       int *failed) {
    FILE *f = fopen(zip, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    const long tail = size < 65557 ? size : 65557;
    static uint8_t buf[65557];
    fseek(f, size - tail, SEEK_SET);
    if (fread(buf, 1, (size_t)tail, f) != (size_t)tail) { fclose(f); return -1; }
    long eocd = -1;
    for (long i = tail - 22; i >= 0; --i)
        if (rd32(buf + i) == 0x06054b50) { eocd = i; break; }
    if (eocd < 0) { fclose(f); return -1; }
    const unsigned entries = rd16(buf + eocd + 10);
    long cd = (long)rd32(buf + eocd + 16);
    int done = 0;
    mods_seen[0] = 0;
    for (unsigned e = 0; e < entries; ++e) {
        uint8_t h[46];
        fseek(f, cd, SEEK_SET);
        if (fread(h, 1, 46, f) != 46 || rd32(h) != 0x02014b50) break;
        const int method = (int)rd16(h + 10);
        const long comp = (long)rd32(h + 20), usize = (long)rd32(h + 24);
        const unsigned nlen = rd16(h + 28), xlen = rd16(h + 30), clen = rd16(h + 32);
        const long local = (long)rd32(h + 42);
        char name[512] = "";
        if (nlen < sizeof name && fread(name, 1, nlen, f) == nlen) name[nlen] = 0;
        cd += 46 + nlen + xlen + clen;
        char rel[512], dest[900];
        const char *intro = g_zip_intro ? intro_file(name) : NULL;
        if (intro) {
            const char *up = strrchr(mods_dir, '/');
            snprintf(rel, sizeof rel, "intro/%s", intro);
            snprintf(dest, sizeof dest, "%.*s/%s", up ? (int)(up - mods_dir) : 1, up ? mods_dir : ".", rel);
            if (usize <= 0 || usize > 64L * 1024 * 1024) { ++*failed; continue; }
            make_dirs_for(dest);
        } else {
            if (!name[0] || !map_entry(name, fallback, rel, sizeof rel)) continue;
            snprintf(dest, sizeof dest, "%s/%s", mods_dir, rel);
        }
        uint8_t lh[30];
        fseek(f, local, SEEK_SET);
        if (fread(lh, 1, 30, f) != 30 || rd32(lh) != 0x04034b50) {
            ++*failed;
            continue;
        }
        fseek(f, local + 30 + rd16(lh + 26) + rd16(lh + 28), SEEK_SET);
        if (extract_to(f, method, comp, usize, dest)) {
            ++done;
            printf("Mod upload: %s (%ld bytes)\n", rel, usize);
            if (intro) {
                ++g_zip_intro_files;
                continue;
            }
            const char *slash = strchr(rel, '/');
            const size_t mlen = slash ? (size_t)(slash - rel) : strlen(rel);
            char mod[130];
            if (mlen < sizeof mod) {
                memcpy(mod, rel, mlen);
                mod[mlen] = 0;
                if (!strstr(mods_seen, mod) && strlen(mods_seen) + mlen + 3 < mods_size) {
                    if (mods_seen[0]) strcat(mods_seen, ", ");
                    strcat(mods_seen, mod);
                }
            }
        } else {
            ++*failed;
            printf("Mod upload: %s could not be written\n", rel);
        }
    }
    fclose(f);
    return done;
}

/* ---- PS4NX: saves mode ----
 * The game's saves: <root>/user/savedata/1/<title>/<dir>/... and <title>.memory/memory.dat. A zip of a save (from
 * another Switch, the PC port or a backup) is found by its folders: a title folder (CUSA12345), a <title>.memory
 * folder or a save folder (SAVEDATA00...). The saves there before are kept beside them as <title>.backup-N. */
static int is_title_id(const char *s) {
    if (strlen(s) != 9) return 0;
    for (int i = 0; i < 4; ++i)
        if (!((s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= 'a' && s[i] <= 'z'))) return 0;
    for (int i = 4; i < 9; ++i)
        if (s[i] < '0' || s[i] > '9') return 0;
    return 1;
}
static int starts_with_ci(const char *s, const char *head) {
    for (; *head; ++s, ++head) {
        char x = *s, y = *head;
        if (x >= 'a' && x <= 'z') x = (char)(x - 'a' + 'A');
        if (y >= 'a' && y <= 'z') y = (char)(y - 'a' + 'A');
        if (x != y) return 0;
    }
    return 1;
}

/* Where a loose save file goes, by its name: memory.dat to <title>.memory, the save's description (param.*, icon0.png)
 * beside the save folder, anything else into the save folder SAVEDATA00. */
static int map_loose_save(const char *file, const char *title, char *out, size_t size) {
    int n;
    if (!strcmp(file, "memory.dat")) n = snprintf(out, size, "%s.memory/memory.dat", title);
    else if (!strcmp(file, "param.bin") || !strcmp(file, "param.sfo") || !strcmp(file, "icon0.png"))
        n = snprintf(out, size, "%s/SAVEDATA00.sce_sys/%s", title, file);
    else n = snprintf(out, size, "%s/SAVEDATA00/%s", title, file);
    return n > 0 && (size_t)n < size;
}

/* The path under savedata/1 for a zip entry, or 0 to skip it. */
static int map_save_entry(const char *entry, const char *title, char *out, size_t size) {
    char name[512];
    if (strlen(entry) >= sizeof name) return 0;
    size_t n = 0;
    for (const char *p = entry; *p; ++p) name[n++] = *p == '\\' ? '/' : *p;
    name[n] = 0;
    char *path = name;
    while (*path == '/') ++path;
    if (!*path || path[strlen(path) - 1] == '/') return 0;
    char parts[24][128];
    int count = 0;
    for (char *seg = path; seg && *seg;) {
        char *slash = strchr(seg, '/');
        const size_t len = slash ? (size_t)(slash - seg) : strlen(seg);
        if (count >= 24 || len >= sizeof parts[0]) return 0;
        memcpy(parts[count], seg, len);
        parts[count][len] = 0;
        if (!clean_part(parts[count])) return 0;
        ++count;
        seg = slash ? slash + 1 : NULL;
    }
    if (!strncmp(parts[count - 1], "._", 2) || !strcmp(parts[count - 1], ".DS_Store") ||
        !strcmp(parts[count - 1], "desktop.ini") || !strcmp(parts[count - 1], "Thumbs.db"))
        return 0;
    size_t used = 0;
#define PUT(...) used += (size_t)snprintf(out + used, used < size ? size - used : 0, __VA_ARGS__)
    for (int i = 0; i < count - 1; ++i) {
        const int memory = ends_with(parts[i], ".memory") && strlen(parts[i]) == 16 && (parts[i][9] = 0, is_title_id(parts[i]));
        if (memory || is_title_id(parts[i])) { /* <title>/... or <title>.memory/... : under this game's title */
            PUT("%s%s", title, memory ? ".memory" : "");
            for (int k = i + 1; k < count; ++k) PUT("/%s", parts[k]);
            return used < size;
        }
        if (starts_with_ci(parts[i], "SAVEDATA")) { /* SAVEDATA00/... or SAVEDATA00.sce_sys/... */
            PUT("%s", title);
            for (int k = i; k < count; ++k) PUT("/%s", parts[k]);
            return used < size;
        }
    }
#undef PUT
    /* no save folder in the path: the file itself, put where its name says */
    return map_loose_save(parts[count - 1], title, out, size);
}

/* The game's title folder under savedata/1: the one there already, else CUSA10209. */
static void save_title(char *out, size_t size) {
    snprintf(out, size, "CUSA10209");
    DIR *d = opendir(g_saves);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)))
        if (is_title_id(e->d_name)) {
            snprintf(out, size, "%s", e->d_name);
            break;
        }
    closedir(d);
}

/* The saves there now move aside to <title>.backup-N (and its .memory); the N, or 0 when there was nothing. Once
 * per QR session: the later files of the same upload go beside the first ones. */
static int g_save_backup = -1; /* -1: not yet this session */
static int backup_saves(const char *title) {
    if (g_save_backup >= 0) return g_save_backup;
    char from[400], mem_from[420], to[420], mem_to[440];
    struct stat st;
    snprintf(from, sizeof from, "%s/%s", g_saves, title);
    snprintf(mem_from, sizeof mem_from, "%s/%s.memory", g_saves, title);
    const int has = stat(from, &st) == 0, has_mem = stat(mem_from, &st) == 0;
    if (!has && !has_mem) return g_save_backup = 0;
    for (int n = 1; n < 1000; ++n) {
        snprintf(to, sizeof to, "%s/%s.backup-%d", g_saves, title, n);
        snprintf(mem_to, sizeof mem_to, "%s/%s.backup-%d.memory", g_saves, title, n);
        if (stat(to, &st) == 0 || stat(mem_to, &st) == 0) continue;
        if (has && rename(from, to) != 0) return -1;
        if (has_mem) rename(mem_from, mem_to);
        printf("Save upload: the saves there before kept as %s.backup-%d\n", title, n);
        return g_save_backup = n;
    }
    return -1;
}

/* Puts the save of the zip in place (the old one kept aside first): the files written, -1 when not a zip, -2 when
 * the old saves could not be moved. `backup` gets the backup number. */
static int install_save_zip(const char *zip, int *backup) {
    *backup = 0;
    char title[16];
    save_title(title, sizeof title);
    FILE *f = fopen(zip, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    const long tail = size < 65557 ? size : 65557;
    static uint8_t buf[65557];
    fseek(f, size - tail, SEEK_SET);
    if (fread(buf, 1, (size_t)tail, f) != (size_t)tail) { fclose(f); return -1; }
    long eocd = -1;
    for (long i = tail - 22; i >= 0; --i)
        if (rd32(buf + i) == 0x06054b50) { eocd = i; break; }
    if (eocd < 0) { fclose(f); return -1; }
    const unsigned entries = rd16(buf + eocd + 10);
    int done = 0;
    for (int pass = 0; pass < 2; ++pass) { /* 0: is there a save in it at all; 1: write it */
        long cd = (long)rd32(buf + eocd + 16);
        int found = 0;
        for (unsigned e = 0; e < entries; ++e) {
            uint8_t h[46];
            fseek(f, cd, SEEK_SET);
            if (fread(h, 1, 46, f) != 46 || rd32(h) != 0x02014b50) break;
            const int method = (int)rd16(h + 10);
            const long comp = (long)rd32(h + 20), usize = (long)rd32(h + 24);
            const unsigned nlen = rd16(h + 28), xlen = rd16(h + 30), clen = rd16(h + 32);
            const long local = (long)rd32(h + 42);
            char name[512] = "";
            if (nlen < sizeof name && fread(name, 1, nlen, f) == nlen) name[nlen] = 0;
            cd += 46 + nlen + xlen + clen;
            char rel[512], dest[900];
            if (!name[0] || !map_save_entry(name, title, rel, sizeof rel)) continue;
            ++found;
            if (!pass) continue;
            snprintf(dest, sizeof dest, "%s/%s", g_saves, rel);
            uint8_t lh[30];
            fseek(f, local, SEEK_SET);
            if (fread(lh, 1, 30, f) != 30 || rd32(lh) != 0x04034b50) continue;
            fseek(f, local + 30 + rd16(lh + 26) + rd16(lh + 28), SEEK_SET);
            if (extract_to(f, method, comp, usize, dest)) {
                ++done;
                printf("Save upload: %s (%ld bytes)\n", rel, usize);
            } else {
                printf("Save upload: %s could not be written\n", rel);
            }
        }
        if (!pass) {
            if (!found) break;
            *backup = backup_saves(title);
            if (*backup < 0) { fclose(f); return -2; }
        }
    }
    fclose(f);
    return done;
}

/* ---- saves mode, the other way: the save on the console, as a zip for the phone ----
 * <title>/... and <title>.memory/... (the backups beside them are left out), stored without compression under those
 * same names, so the zip goes back in through the upload above as it is. */
enum { kMaxSaveFiles = 256 };
typedef struct {
    char name[300]; /* inside the zip */
    char path[720];
    long size;
    time_t mtime;
    uint32_t crc;
} ZipItem;

static void collect_save_files(const char *dir, const char *name, ZipItem *items, int *count, int depth) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && *count < kMaxSaveFiles) {
        if (e->d_name[0] == '.' && (!e->d_name[1] || (e->d_name[1] == '.' && !e->d_name[2]))) continue;
        if (!strcmp(e->d_name, ".upload.part")) continue;
        char path[720], inner[300];
        struct stat st;
        if (snprintf(path, sizeof path, "%s/%s", dir, e->d_name) >= (int)sizeof path ||
            snprintf(inner, sizeof inner, "%s/%s", name, e->d_name) >= (int)sizeof inner || stat(path, &st) != 0)
            continue;
        if (S_ISDIR(st.st_mode)) {
            if (depth < 6) collect_save_files(path, inner, items, count, depth + 1);
        } else if (S_ISREG(st.st_mode) && st.st_size < 0x7fffffffL) {
            ZipItem *it = &items[(*count)++];
            snprintf(it->name, sizeof it->name, "%s", inner);
            snprintf(it->path, sizeof it->path, "%s", path);
            it->size = (long)st.st_size;
            it->mtime = st.st_mtime;
        }
    }
    closedir(d);
}

/* GET /<code>/save.zip: 1 when sent. */
static int send_save_zip(int fd) {
    static ZipItem items[kMaxSaveFiles];
    int count = 0;
    char title[16], dir[340], name[32];
    save_title(title, sizeof title);
    snprintf(dir, sizeof dir, "%s/%s", g_saves, title);
    collect_save_files(dir, title, items, &count, 0);
    snprintf(dir, sizeof dir, "%s/%s.memory", g_saves, title);
    snprintf(name, sizeof name, "%s.memory", title);
    collect_save_files(dir, name, items, &count, 0);
    if (!count) {
        send_status(fd, "404 Not Found", "스위치에 아직 세이브가 없어요.\n");
        return 0;
    }
    long total = 22;
    for (int i = 0; i < count; ++i) { /* sizes and CRCs as they are now */
        const long size = stream_file(items[i].path, items[i].size, -1, &items[i].crc);
        if (size < 0) {
            send_status(fd, "500 Internal Server Error", "세이브 파일을 읽지 못했어요.\n");
            return 0;
        }
        items[i].size = size;
        total += 30 + 46 + 2 * (long)strlen(items[i].name) + size;
    }
    char when[16] = "save";
    const time_t now = time(NULL);
    struct tm tmv;
    if (localtime_r(&now, &tmv) && tmv.tm_year >= 100) strftime(when, sizeof when, "%Y%m%d_%H%M", &tmv);
    char head[360];
    snprintf(head, sizeof head,
             "HTTP/1.0 200 OK\r\nContent-Type: application/zip\r\nContent-Length: %ld\r\n"
             "Content-Disposition: attachment; filename=\"dqp_save_%s_%s.zip\"\r\nCache-Control: no-store\r\n"
             "Connection: close\r\n\r\n",
             total, title, when);
    if (!send_text(fd, head)) return 0;
    static uint32_t offset[kMaxSaveFiles];
    uint32_t at = 0;
    for (int i = 0; i < count; ++i) {
        const size_t name_len = strlen(items[i].name);
        unsigned t, d;
        dos_time(items[i].mtime, &t, &d);
        uint8_t h[30] = {0};
        put32(h, 0x04034b50);
        put16(h + 4, 10);
        put16(h + 10, t);
        put16(h + 12, d);
        put32(h + 14, items[i].crc);
        put32(h + 18, (uint32_t)items[i].size);
        put32(h + 22, (uint32_t)items[i].size);
        put16(h + 26, (unsigned)name_len);
        offset[i] = at;
        if (!send_all(fd, h, sizeof h) || !send_all(fd, items[i].name, name_len)) return 0;
        if (stream_file(items[i].path, items[i].size, fd, NULL) != items[i].size) return 0;
        at += 30 + (uint32_t)name_len + (uint32_t)items[i].size;
    }
    const uint32_t central = at;
    for (int i = 0; i < count; ++i) {
        const size_t name_len = strlen(items[i].name);
        unsigned t, d;
        dos_time(items[i].mtime, &t, &d);
        uint8_t c[46] = {0};
        put32(c, 0x02014b50);
        put16(c + 4, 20);
        put16(c + 6, 10);
        put16(c + 12, t);
        put16(c + 14, d);
        put32(c + 16, items[i].crc);
        put32(c + 20, (uint32_t)items[i].size);
        put32(c + 24, (uint32_t)items[i].size);
        put16(c + 28, (unsigned)name_len);
        put32(c + 42, offset[i]);
        if (!send_all(fd, c, sizeof c) || !send_all(fd, items[i].name, name_len)) return 0;
        at += 46 + (uint32_t)name_len;
    }
    uint8_t e[22] = {0};
    put32(e, 0x06054b50);
    put16(e + 8, (unsigned)count);
    put16(e + 10, (unsigned)count);
    put32(e + 12, at - central);
    put32(e + 16, central);
    if (!send_all(fd, e, sizeof e)) return 0;
    printf("Save download: %d file(s) of %s sent\n", count, title);
    return 1;
}

static void mods_changed(void) {
#ifdef __SWITCH__
    /* New textures: "Prepare big textures" is offered again at the next start. */
    char marker[340];
    snprintf(marker, sizeof marker, "%s/cache/texhalf/prepared.txt", nx_platform_root());
    remove(marker);
#endif
}

int log_share_install_zip(const char *zip, const char *folder, const char *mods_dir) {
    char seen[120];
    int failed = 0;
    pthread_mutex_lock(&g_zip_lock);
    const int installed = install_zip(zip, folder, mods_dir, seen, sizeof seen, &failed);
    pthread_mutex_unlock(&g_zip_lock);
    if (installed > 0) mods_changed();
    return failed ? -1 : installed;
}

static void send_upload_page(int fd) {
    static char page[12288];
    const int n = snprintf(page, sizeof page,
        "<!DOCTYPE html><html lang=\"ko\"><head><meta charset=\"utf-8\">"
        "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"><title>DQP-NX 모드 보내기</title><style>"
        "body{font-family:sans-serif;background:#16120e;color:#f2e6cc;margin:0;padding:18px}"
        "h1{font-size:20px;color:#e0b45a;margin:0 0 6px}p{color:#bfae8c;font-size:14px;margin:4px 0 12px}"
        "input{width:100%%;box-sizing:border-box;margin:8px 0;padding:12px;border-radius:10px;border:1px solid #5a4630;"
        "background:#2a211a;color:#f2e6cc;font-size:15px}button{width:100%%;padding:14px;border:0;border-radius:10px;"
        "background:#3c6e3e;color:#fff;font-size:16px;font-weight:bold;margin-top:8px}#s{white-space:pre-wrap;margin-top:14px;"
        "font-size:14px}.bar{height:10px;background:#2a211a;border-radius:5px;overflow:hidden;margin-top:10px}"
        ".bar div{height:100%%;width:0;background:#e0b45a}"
        "a.dl{display:block;text-align:center;background:#2f5a8a;color:#fff;border-radius:10px;padding:14px;font-size:16px;"
        "font-weight:bold;text-decoration:none;margin:10px 0}</style></head><body>"
        "%s"
        "<button id=\"b\" onclick=\"go()\">스위치로 보내기</button><div class=\"bar\"><div id=\"p\"></div></div><div id=\"s\"></div>"
        "<script>var code='%s';function go(){var fs=document.getElementById('f').files;if(!fs.length){say('파일을 먼저 골라 주세요.');return}"
        "var nm=document.getElementById('n').value.trim();var i=0;document.getElementById('b').disabled=true;"
        "var ok=0,bad=0;"
        "function next(){if(i>=fs.length){document.getElementById('b').disabled=false;document.getElementById('p').style.width='100%%';"
        "say(bad?('끝났어요: '+ok+'개 성공, '+bad+'개 실패'):('다 보냈어요 ('+ok+'개). 스위치에서 게임을 다시 시작하세요.'));return}"
        "var f=fs[i++];var line=say('['+i+'/'+fs.length+'] '+f.name+' 보내는 중...');"
        "var x=new XMLHttpRequest();x.open('POST','/'+code+'/up?file='+encodeURIComponent(f.name)+'&name='+encodeURIComponent(nm));"
        "x.timeout=300000;"
        "x.upload.onprogress=function(e){if(e.lengthComputable){var pc=Math.floor(e.loaded*100/e.total);"
        "document.getElementById('p').style.width=pc+'%%';line.textContent='['+i+'/'+fs.length+'] '+f.name+' 보내는 중... '+pc+'%%'}};"
        "x.onload=function(){if(x.status==200)ok++;else bad++;line.textContent='['+i+'/'+fs.length+'] '+f.name+': '+x.responseText;next()};"
        "x.onerror=x.ontimeout=function(){bad++;line.textContent='['+i+'/'+fs.length+'] '+f.name+': 보내지 못했어요 (스위치 메뉴가 열려 있는지, 같은 와이파이인지 확인)';next()};"
        "x.send(f)}next()}"
        "function say(t){var d=document.createElement('div');d.textContent=t;document.getElementById('s').appendChild(d);return d}</script></body></html>",
        g_mode == LOG_SHARE_SAVES
            ? "<h1>드래곤즈 크라운 세이브 가져오기</h1>"
              "<p>스위치에 있는 지금 세이브를 zip 하나로 휴대폰에 받아요. 백업해 두거나 다른 스위치에 그대로 넣을 수 있어요.</p>"
              "<a class=\"dl\" href=\"save.zip\" download>스위치 세이브 받기 (zip)</a>"
              "<h1 style=\"margin-top:26px\">드래곤즈 크라운 세이브 넣기</h1>"
              "<p>세이브 파일을 골라서 보내면 스위치의 세이브 폴더로 알아서 들어가요. 여러 개를 한 번에 골라도 되고, zip이어도 돼요. "
              "지금 세이브는 지워지지 않고 옆에 백업으로 남아요. 다 보낸 뒤 게임을 다시 시작하세요.</p>"
              "<input type=\"file\" id=\"f\" multiple><input id=\"n\" type=\"hidden\">"
            : "<h1>드래곤즈 크라운 모드 보내기</h1>"
              "<p>모드 zip이나 .ftx/.mbs 파일을 골라서 보내면 스위치의 mods 폴더에 바로 들어가요. 다 보내고 게임을 다시 시작하면 적용돼요. "
              "내 시작 영상 zip도 여기로 보내면 돼요.</p>"
              "<input type=\"file\" id=\"f\" multiple accept=\".zip,.ftx,.mbs\">"
              "<input id=\"n\" placeholder=\"모드 이름 (zip이 아닌 파일일 때, 영어 권장)\">",
        g_code);
    if (n <= 0 || n >= (int)sizeof page) {
        send_status(fd, "500 Internal Server Error", "page too long\n");
        return;
    }
    char head[192];
    snprintf(head, sizeof head,
             "HTTP/1.0 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %d\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n",
             n);
    if (send_text(fd, head)) send_all(fd, page, (size_t)n);
}

/* POST /<code>/up?file=<name>&name=<mod>: the body (Content-Length bytes) goes to a file in the mods folder, then
 * into place. `body` holds what came with the headers. */
static void receive_upload(int fd, const char *req, const char *query, const char *body, size_t body_len) {
    char file[160], mod[160];
    query_value(query, "file", file, sizeof file);
    query_value(query, "name", mod, sizeof mod);
    if (!clean_part(file)) {
        send_status(fd, "400 Bad Request", "파일 이름을 쓸 수 없어요.");
        return;
    }
    const int is_zip = ends_with(file, ".zip");
    const int saves = g_mode == LOG_SHARE_SAVES;
    if (!clean_part(mod)) {
        /* no mod name: the zip's own name, or one for loose files */
        snprintf(mod, sizeof mod, "%s", is_zip ? file : "Phone Mod");
        if (is_zip) mod[strlen(mod) - 4] = 0;
        if (!clean_part(mod)) snprintf(mod, sizeof mod, "Phone Mod");
    }
    if (!saves && !is_zip && !ends_with(file, ".ftx") && !ends_with(file, ".mbs")) {
        send_status(fd, "415 Unsupported Media Type", "zip, .ftx, .mbs 파일만 받아요.");
        return;
    }
    const char *cl = strstr(req, "Content-Length:");
    if (!cl) cl = strstr(req, "content-length:");
    const long long total = cl ? atoll(cl + 15) : -1;
    if (total <= 0 || total > 1024LL * 1024 * 1024) {
        send_status(fd, "411 Length Required", "파일 크기를 알 수 없어요.");
        return;
    }
    const char *folder = saves ? g_saves : g_mods;
    make_dirs_for(folder);
    mkdir(folder, 0777);
    char tmp[340];
    snprintf(tmp, sizeof tmp, "%s/.upload.part", folder);
    FILE *out = fopen(tmp, "wb");
    if (!out) {
        send_status(fd, "500 Internal Server Error", "SD카드에 쓸 수 없어요.");
        return;
    }
    pthread_mutex_lock(&g_lock);
    g_receiving = 0;
    g_receive_total = total;
    pthread_mutex_unlock(&g_lock);
    long long got = 0;
    int ok = 1;
    if (body_len) {
        const size_t take = (long long)body_len > total ? (size_t)total : body_len;
        if (fwrite(body, 1, take, out) != take) ok = 0;
        got += (long long)take;
    }
    static uint8_t buf[65536];
    while (ok && got < total) {
        const size_t want = total - got > (long long)sizeof buf ? sizeof buf : (size_t)(total - got);
        const ssize_t n = recv(fd, buf, want, 0);
        if (n <= 0) { ok = 0; break; }
        if (fwrite(buf, 1, (size_t)n, out) != (size_t)n) ok = 0;
        got += n;
        pthread_mutex_lock(&g_lock);
        g_receiving = got;
        g_last_request_ms = now_ms();
        pthread_mutex_unlock(&g_lock);
    }
    if (fclose(out) != 0) ok = 0;
    char result[256];
    int installed = 0, intro_only = 0;
    if (!ok) {
        snprintf(result, sizeof result, "받는 중에 끊겼어요. 다시 보내 주세요.");
    } else if (saves && !is_zip) { /* one save file: where its name says */
        char title[16], rel[400], dest[760];
        save_title(title, sizeof title);
        const int backup = map_loose_save(file, title, rel, sizeof rel) ? backup_saves(title) : -1;
        snprintf(dest, sizeof dest, "%s/%s", g_saves, rel);
        if (backup < 0) {
            snprintf(result, sizeof result, "지금 세이브를 백업하지 못해서 넣지 않았어요.");
        } else {
            make_dirs_for(dest);
            remove(dest);
            if (rename(tmp, dest) == 0) {
                installed = 1;
                printf("Save upload: %s (%lld bytes)\n", rel, got);
                if (backup > 0)
                    snprintf(result, sizeof result, "세이브에 넣었어요: %s. 전 세이브는 backup-%d로 남겼어요. 다 보내고 게임을 다시 시작하세요.",
                             file, backup);
                else snprintf(result, sizeof result, "세이브에 넣었어요: %s. 다 보내고 게임을 다시 시작하세요.", file);
            } else {
                snprintf(result, sizeof result, "SD카드에 쓸 수 없어요.");
            }
        }
    } else if (saves) {
        int backup = 0;
        installed = install_save_zip(tmp, &backup);
        if (installed == -1) snprintf(result, sizeof result, "zip 파일이 아니에요.");
        else if (installed == -2) snprintf(result, sizeof result, "지금 세이브를 백업하지 못해서 넣지 않았어요.");
        else if (!installed) snprintf(result, sizeof result, "zip 안에 세이브 폴더(CUSA..., SAVEDATA...)가 없어요.");
        else if (backup > 0)
            snprintf(result, sizeof result, "세이브를 넣었어요 (파일 %d개). 전 세이브는 backup-%d로 남겼어요. 게임을 다시 시작하세요.",
                     installed, backup);
        else snprintf(result, sizeof result, "세이브를 넣었어요 (파일 %d개). 게임을 다시 시작하세요.", installed);
    } else if (is_zip) {
        char seen[120];
        int failed = 0;
        pthread_mutex_lock(&g_zip_lock);
        g_zip_intro = 1;
        g_zip_intro_files = 0;
        installed = install_zip(tmp, mod, g_mods, seen, sizeof seen, &failed);
        g_zip_intro = 0;
        intro_only = installed > 0 && installed == g_zip_intro_files;
        pthread_mutex_unlock(&g_zip_lock);
        if (installed < 0) snprintf(result, sizeof result, "zip 파일이 아니에요.");
        else if (!installed) snprintf(result, sizeof result, "zip 안에 모드 파일(.ftx/.mbs 등)이 없어요.");
        else if (intro_only) snprintf(result, sizeof result, "시작 영상을 넣었어요. 게임을 다시 시작하면 나와요.");
        else snprintf(result, sizeof result, "설치했어요: %s (파일 %d개)", seen, installed);
    } else {
        char rel[400], dest[760];
        snprintf(rel, sizeof rel, "%s/DRACRO.CPK/player/%s", mod, file);
        snprintf(dest, sizeof dest, "%s/%s", g_mods, rel);
        make_dirs_for(dest);
        remove(dest);
        if (rename(tmp, dest) == 0) {
            installed = 1;
            printf("Mod upload: %s (%lld bytes)\n", rel, got);
            snprintf(result, sizeof result, "설치했어요: %s", mod);
        } else {
            snprintf(result, sizeof result, "SD카드에 쓸 수 없어요.");
        }
    }
    remove(tmp);
    if (installed > 0 && !saves && !intro_only) mods_changed();
    pthread_mutex_lock(&g_lock);
    g_receiving = g_receive_total = 0;
    if (installed > 0) {
        g_installed += installed;
        ++g_generation;
    }
    snprintf(g_last, sizeof g_last, "%s", result);
    pthread_mutex_unlock(&g_lock);
    send_status(fd, installed > 0 ? "200 OK" : "400 Bad Request", result);
}

static void handle(int fd) {
    char req[2048];
    size_t got = 0;
    while (got + 1 < sizeof req) {
        const ssize_t n = recv(fd, req + got, sizeof req - 1 - got, 0);
        if (n <= 0) break;
        got += (size_t)n;
        req[got] = 0;
        if (strstr(req, "\r\n\r\n")) break;
    }
    req[got] = 0;
    char method[8] = "", path[512] = "";
    if (sscanf(req, "%7s %511s", method, path) != 2 || (strcmp(method, "GET") && strcmp(method, "POST"))) {
        send_status(fd, "400 Bad Request", "bad request\n");
        return;
    }
    const char *header_end = strstr(req, "\r\n\r\n");
    const char *body = header_end ? header_end + 4 : req + got;
    const size_t body_len = (size_t)(req + got - body);
    char prefix[32];
    snprintf(prefix, sizeof prefix, "/%s/", g_code);
    const size_t plen = strlen(prefix);
    if (strncmp(path, prefix, plen)) {
        send_status(fd, "403 Forbidden", "QR 코드를 다시 찍어 주세요.\n");
        return;
    }
    pthread_mutex_lock(&g_lock);
    g_last_request_ms = now_ms();
    const int mode = g_mode;
    pthread_mutex_unlock(&g_lock);
    if (mode == LOG_SHARE_MODS || mode == LOG_SHARE_SAVES) {
        const char *rest = path + plen;
        if (!strcmp(method, "POST") && !strncmp(rest, "up?", 3)) receive_upload(fd, req, rest + 3, body, body_len);
        else if (mode == LOG_SHARE_SAVES && !strcmp(method, "GET") && !strcmp(rest, "save.zip")) {
            if (send_save_zip(fd)) {
                pthread_mutex_lock(&g_lock);
                ++g_downloads;
                pthread_mutex_unlock(&g_lock);
            }
        }
        else if (!strcmp(method, "GET") && (!*rest || !strcmp(rest, "index.html"))) send_upload_page(fd);
        else send_status(fd, "404 Not Found", "없는 주소예요.\n");
        return;
    }
    if (strcmp(method, "GET")) {
        send_status(fd, "400 Bad Request", "bad request\n");
        return;
    }
    runtime_log_flush(); /* the running game's own log, written up to now */
    LogFile files[kMaxFiles];
    const int count = list_logs(files);
    pthread_mutex_lock(&g_lock);
    g_files = count;
    pthread_mutex_unlock(&g_lock);
    const char *rest = path + plen;
    if (!*rest || !strcmp(rest, "index.html")) {
        send_index(fd, files, count);
        return;
    }
    if (!strcmp(rest, "all.zip")) {
        if (send_zip(fd, files, count)) {
            pthread_mutex_lock(&g_lock);
            ++g_downloads;
            pthread_mutex_unlock(&g_lock);
        }
        return;
    }
    if (!strncmp(rest, "f/", 2)) {
        for (int i = 0; i < count; ++i) {
            if (strcmp(rest + 2, files[i].name)) continue;
            char head[320];
            snprintf(head, sizeof head,
                     "HTTP/1.0 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: %ld\r\n"
                     "Content-Disposition: attachment; filename=\"%.63s\"\r\nConnection: close\r\n\r\n",
                     files[i].size, files[i].name);
            if (send_text(fd, head) && stream_file(files[i].path, files[i].size, fd, NULL) == files[i].size) {
                pthread_mutex_lock(&g_lock);
                ++g_downloads;
                pthread_mutex_unlock(&g_lock);
            }
            return;
        }
    }
    send_status(fd, "404 Not Found", "없는 파일이에요.\n");
}

static void *serve(void *unused) {
    (void)unused;
    for (;;) {
        pthread_mutex_lock(&g_lock);
        const int64_t now = now_ms();
        const int stop = g_stop || now - g_keepalive_ms > kKeepaliveMs || now - g_last_request_ms > kIdleSeconds * 1000;
        const int listen_fd = g_listen;
        pthread_mutex_unlock(&g_lock);
        if (stop) break;
        struct pollfd p = {listen_fd, POLLIN, 0};
        if (poll(&p, 1, 250) <= 0 || !(p.revents & POLLIN)) continue;
        const int fd = accept(listen_fd, NULL, NULL);
        if (fd < 0) continue;
        struct timeval tv = {5, 0};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
        handle(fd);
        shutdown(fd, SHUT_WR);
        close(fd);
    }
    pthread_mutex_lock(&g_lock);
    close(g_listen);
    g_listen = -1;
    g_running = 0;
    pthread_mutex_unlock(&g_lock);
    printf("Log share: stopped (%d file(s) sent)\n", g_downloads);
    return NULL;
}

int log_share_start(void) { return log_share_start_mode(LOG_SHARE_LOGS); }

int log_share_start_mode(int mode) {
    pthread_mutex_lock(&g_lock);
    if (g_running && !g_stop && g_mode != mode) g_stop = 1; /* the other mode: stopped, then started again */
    pthread_mutex_unlock(&g_lock);
    for (int wait = 0;; ++wait) { /* a server that is stopping finishes first */
        pthread_mutex_lock(&g_lock);
        if (g_running && !g_stop) {
            g_keepalive_ms = now_ms();
            pthread_mutex_unlock(&g_lock);
            return 1;
        }
        const int stopping = g_running;
        pthread_mutex_unlock(&g_lock);
        if (!stopping) break;
        if (wait >= 40) return 0;
        usleep(25000);
    }
    static int crc_ready;
    if (!crc_ready) crc_init(), crc_ready = 1;
#ifdef __SWITCH__
    snprintf(g_dir, sizeof g_dir, "%s/logs", nx_platform_root());
    snprintf(g_mods, sizeof g_mods, "%s/mods", nx_platform_root());
    snprintf(g_saves, sizeof g_saves, "%s/user/savedata/1", nx_platform_root());
#else
    const char *saves = getenv("DCP_SAVE_SHARE_DIR");
    snprintf(g_saves, sizeof g_saves, "%s", saves ? saves : "user/savedata/1");
    const char *dir = getenv("DCP_LOG_SHARE_DIR");
    snprintf(g_dir, sizeof g_dir, "%s", dir ? dir : "logs");
    const char *mods = getenv("DCP_MOD_SHARE_DIR");
    snprintf(g_mods, sizeof g_mods, "%s", mods ? mods : "mods");
#endif
    const uint32_t ip = local_ipv4();
    g_no_network = ip == 0;
    if (!ip) {
        printf("Log share: no network address\n");
        return 0;
    }
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return 0;
    const int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    int port = 0;
    for (int p = 8080; p < 8090 && !port; ++p) {
        struct sockaddr_in a;
        memset(&a, 0, sizeof a);
        a.sin_family = AF_INET;
        a.sin_port = htons((uint16_t)p);
        a.sin_addr.s_addr = htonl(INADDR_ANY);
        if (bind(fd, (struct sockaddr *)&a, sizeof a) == 0) port = p;
    }
    if (!port || listen(fd, 4) != 0) {
        close(fd);
        printf("Log share: no free port\n");
        return 0;
    }
    pthread_mutex_lock(&g_lock);
    make_code(g_code, sizeof g_code);
    snprintf(g_url, sizeof g_url, "http://%u.%u.%u.%u:%d/%s/", ip >> 24, (ip >> 16) & 0xff, (ip >> 8) & 0xff, ip & 0xff,
             port, g_code);
    g_listen = fd;
    g_stop = 0;
    g_downloads = 0;
    g_files = 0;
    g_mode = mode;
    g_installed = 0;
    g_save_backup = -1; /* a new session backs the saves up again */
    g_receiving = g_receive_total = 0;
    g_last[0] = 0;
    g_last_request_ms = g_keepalive_ms = now_ms();
    g_running = 1;
    pthread_mutex_unlock(&g_lock);
    if (pthread_create(&g_thread, NULL, serve, NULL) != 0) {
        pthread_mutex_lock(&g_lock);
        g_running = 0;
        g_listen = -1;
        pthread_mutex_unlock(&g_lock);
        close(fd);
        return 0;
    }
    pthread_detach(g_thread);
    printf("Log share: serving %s on port %d\n",
           mode == LOG_SHARE_MODS ? "a mod upload page" : mode == LOG_SHARE_SAVES ? "a save upload page" : "the logs", port); /* the code stays off the log */
    return 1;
}

/* PS4NX: Settings > System > Delete log files. Every run log but the newest (this run's, still being written),
 * bringup.log and crash.log; returns how many went, with their bytes in `freed`. */
int log_share_delete_logs(long long *freed) {
    char dir[300];
#ifdef __SWITCH__
    snprintf(dir, sizeof dir, "%s/logs", nx_platform_root());
#else
    const char *env = getenv("DCP_LOG_SHARE_DIR");
    snprintf(dir, sizeof dir, "%s", env ? env : "logs");
#endif
    if (freed) *freed = 0;
    unsigned newest = 0;
    int any = 0;
    DIR *d = opendir(dir);
    if (d) {
        for (struct dirent *e; (e = readdir(d));) {
            unsigned number = 0;
            int used = 0;
            if (sscanf(e->d_name, "dragons_crown_pro_%u.log%n", &number, &used) == 1 && used > 0 && !e->d_name[used] &&
                (!any || number > newest)) {
                newest = number;
                any = 1;
            }
        }
        closedir(d);
    }
    int deleted = 0;
    char path[600];
    struct stat st;
    d = opendir(dir);
    if (d) {
        for (struct dirent *e; (e = readdir(d));) {
            unsigned number = 0;
            int used = 0;
            const int run_log = sscanf(e->d_name, "dragons_crown_pro_%u.log%n", &number, &used) == 1 && used > 0 &&
                                !e->d_name[used];
            if ((!run_log || number == newest) && strcmp(e->d_name, "bringup.log")) continue;
            if (snprintf(path, sizeof path, "%s/%s", dir, e->d_name) >= (int)sizeof path) continue;
            const long long size = stat(path, &st) == 0 ? (long long)st.st_size : 0;
            if (remove(path) == 0) {
                ++deleted;
                if (freed) *freed += size;
            }
        }
        closedir(d);
    }
#ifdef __SWITCH__
    static const char kCrash[] = "sdmc:/switch/ps4nx/crash.log";
    if (stat(kCrash, &st) == 0) {
        const long long size = (long long)st.st_size;
        if (remove(kCrash) == 0) {
            ++deleted;
            if (freed) *freed += size;
        }
    }
#endif
    printf("Logs: %d old log file(s) deleted (%lld bytes)\n", deleted, freed ? *freed : 0LL);
    return deleted;
}

void log_share_keepalive(void) {
    pthread_mutex_lock(&g_lock);
    g_keepalive_ms = now_ms();
    pthread_mutex_unlock(&g_lock);
}

void log_share_stop(void) {
    pthread_mutex_lock(&g_lock);
    g_stop = 1;
    pthread_mutex_unlock(&g_lock);
}

void log_share_status(LogShareStatus *out) {
    if (!out) return;
    memset(out, 0, sizeof *out);
    pthread_mutex_lock(&g_lock);
    out->running = g_running && !g_stop;
    out->no_network = g_no_network;
    if (out->running) {
        snprintf(out->url, sizeof out->url, "%s", g_url);
        out->downloads = g_downloads;
        const int64_t left = kIdleSeconds * 1000 - (now_ms() - g_last_request_ms);
        out->seconds_left = left > 0 ? (int)(left / 1000) : 0;
        out->files = g_files;
        out->mode = g_mode;
        out->installed = g_installed;
        out->receiving = g_receiving;
        out->receive_total = g_receive_total;
        snprintf(out->last, sizeof out->last, "%s", g_last);
    }
    out->generation = g_generation;
    pthread_mutex_unlock(&g_lock);
}
