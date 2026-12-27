/* PS4NX: Settings > System > Send log files. While the menu row runs it, a small web server on the console hands the
 * recent run logs to a phone on the same Wi-Fi: a page lists them, each downloads on its own or all in one zip. The
 * address carries a random code (the QR code holds it); the server stops when the menu closes, when it is turned off
 * or after 5 minutes without a request. */
#ifndef LOG_SHARE_H
#define LOG_SHARE_H
#ifdef __cplusplus
extern "C" {
#endif

enum { LOG_SHARE_LOGS = 0, LOG_SHARE_MODS = 1, LOG_SHARE_SAVES = 2 };

typedef struct {
    int running;    /* 1 while it serves */
    int mode;       /* LOG_SHARE_LOGS: the phone downloads logs; LOG_SHARE_MODS / LOG_SHARE_SAVES: the phone uploads mods / a save */
    int no_network; /* the last start found no Wi-Fi address */
    char url[96];   /* http://a.b.c.d:port/code/ */
    int downloads;  /* files sent so far */
    int seconds_left;
    int files;      /* logs listed */
    int installed;  /* mods mode: files put into the mods folder so far */
    long long receiving, receive_total; /* mods mode: bytes of the upload in progress (0/0 when none) */
    unsigned generation; /* goes up with every finished install */
    char last[256]; /* mods mode: what the last upload did */
} LogShareStatus;

/* 1 when it serves (already running counts), 0 without a network address or a free port. */
int log_share_start(void);
/* The same server in another mode; a server running in the other mode is stopped first. */
int log_share_start_mode(int mode);
/* Called every frame the menu shows it; without it for 2 s the server stops. */
void log_share_keepalive(void);
void log_share_stop(void);
void log_share_status(LogShareStatus *out);
/* Unpacks a mod zip into mods_dir (`folder`: where loose files go); how many files, or -1 when one could not be
 * written or it is not a zip. For the online mods; the phone upload uses the same code. */
int log_share_install_zip(const char *zip, const char *folder, const char *mods_dir);
/* Deletes the old logs (every run log but this run's, bringup.log, crash.log): how many, with their bytes in freed. */
int log_share_delete_logs(long long *freed);

#ifdef __cplusplus
}
#endif
#endif
