/* alsacap.c — who has a sound card open to record (alsacap.h). */
#include "alsacap.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define SETTLE_MS  300.0                /* after an open or close: a probe that opens and closes at once isn't shown */
#define RECHECK_MS 3000.0               /* while somebody has one open */

static int ifd = -1;
static double due = -1;
static AlsaCap cur[ALSACAP_MAX];
static int ncur;

int alsacap_parse(const char *t, AlsaCap *out) {
    static const char st[] = "state: ", ow[] = "owner_pid";
    if (strncmp(t, st, sizeof st - 1)) return -1;       /* "closed" */
    out->running = !strncmp(t + sizeof st - 1, "RUNNING", 7);
    const char *p = strstr(t, ow);
    if (!p) return -1;
    p += sizeof ow - 1;
    while (*p == ' ') p++;
    if (*p++ != ':') return -1;
    long v = strtol(p, NULL, 10);
    if (v <= 0 || v > 0x7fffffff) return -1;
    out->pid = (int)v;
    return 0;
}

/* name is <prefix><digits><suffix> */
static int numbered(const char *name, const char *prefix, const char *suffix) {
    size_t n = strlen(prefix);
    if (strncmp(name, prefix, n) || name[n] < '0' || name[n] > '9') return 0;
    while (name[n] >= '0' && name[n] <= '9') n++;
    return !strcmp(name + n, suffix);
}

int alsacap_scan(const char *root, AlsaCap *out, int max) {
    int n = 0;
    char a[256], b[600], c[900], text[512];
    DIR *d = opendir(root), *e, *f;
    struct dirent *x, *y, *z;
    while (d && (x = readdir(d))) {
        if (!numbered(x->d_name, "card", "")) continue;
        snprintf(a, sizeof a, "%.100s/%.60s", root, x->d_name);
        if (!(e = opendir(a))) continue;
        while ((y = readdir(e))) {
            if (!numbered(y->d_name, "pcm", "c")) continue;
            snprintf(b, sizeof b, "%s/%.60s", a, y->d_name);
            if (!(f = opendir(b))) continue;
            while ((z = readdir(f)) && n < max) {
                if (!numbered(z->d_name, "sub", "")) continue;
                snprintf(c, sizeof c, "%s/%.60s/status", b, z->d_name);
                FILE *s = fopen(c, "re");
                if (!s) continue;
                size_t k = fread(text, 1, sizeof text - 1, s);
                fclose(s);
                text[k] = 0;
                if (!alsacap_parse(text, &out[n])) n++;
            }
            closedir(f);
        }
        closedir(e);
    }
    if (d) closedir(d);
    return n;
}

/* The process of a thread of this user; 0 none (gone, or another user's) */
static int process_of(int tid) {
    char p[64], line[256];
    struct stat st;
    snprintf(p, sizeof p, "/proc/%d", tid);
    if (stat(p, &st) || st.st_uid != getuid()) return 0;
    snprintf(p, sizeof p, "/proc/%d/status", tid);
    FILE *f = fopen(p, "re");
    int g = 0;
    while (f && fgets(line, sizeof line, f)) if (sscanf(line, "Tgid: %d", &g) == 1) break;
    if (f) fclose(f);
    return g;
}

static void watch(void) {
    DIR *d = opendir("/dev/snd");
    if (!d) return;
    struct dirent *e;
    char p[300];
    while ((e = readdir(d))) {
        if (strncmp(e->d_name, "pcmC", 4) || e->d_name[strlen(e->d_name) - 1] != 'c') continue;
        snprintf(p, sizeof p, "/dev/snd/%s", e->d_name);
        /* the same inode again gives the same watch; a node that went away dropped its own */
        inotify_add_watch(ifd, p, IN_OPEN | IN_CLOSE_WRITE | IN_CLOSE_NOWRITE | IN_DONT_FOLLOW);
    }
    closedir(d);
}

int alsacap_start(void) {
    if (ifd >= 0) return 0;
    if ((ifd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC)) < 0) return -1;
    /* the folder too: a microphone plugged in later (its node appears, then gets the user's access) */
    inotify_add_watch(ifd, "/dev/snd", IN_CREATE | IN_ATTRIB | IN_ONLYDIR);
    watch();
    due = 0;                            /* somebody may be recording already */
    return 0;
}

int alsacap_fd(void) { return ifd; }

static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

void alsacap_dispatch(void) {
    char b[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
    int seen = 0, nodes = 0;
    ssize_t n;
    while (ifd >= 0 && (n = read(ifd, b, sizeof b)) > 0) {
        seen = 1;
        for (char *p = b; p < b + n;) {
            struct inotify_event *e = (struct inotify_event *)p;
            if (e->len || (e->mask & IN_Q_OVERFLOW)) nodes = 1;
            p += sizeof *e + e->len;
        }
    }
    if (!seen) return;
    if (nodes) watch();
    double at = now_ms() + SETTLE_MS;
    if (due < 0 || at < due) due = at;
}

int alsacap_tick(double now) {
    if (due < 0 || now < due) return 0;
    AlsaCap got[ALSACAP_MAX];
    memset(got, 0, sizeof got);
    int n = 0, k = alsacap_scan("/proc/asound", got, ALSACAP_MAX);
    for (int i = 0; i < k; i++) {
        int pid = process_of(got[i].pid);
        if (pid > 0) got[n++] = (AlsaCap){ pid, got[i].running };
    }
    if (k == ALSACAP_MAX && n < ALSACAP_MAX) got[n++] = (AlsaCap){ 0, 1 };   /* maybe more than fit: an unknown one */
    due = k > 0 ? now + RECHECK_MS : -1;
    if (n == ncur && !memcmp(got, cur, (size_t)n * sizeof *got)) return 0;
    memcpy(cur, got, (size_t)n * sizeof *got);
    ncur = n;
    return 1;
}

double alsacap_timeout(double now) { return due < 0 ? -1 : due > now ? due - now : 0; }

int alsacap_now(AlsaCap *out, int max) {
    int n = ncur < max ? ncur : max;
    memcpy(out, cur, (size_t)n * sizeof *out);
    return n;
}
