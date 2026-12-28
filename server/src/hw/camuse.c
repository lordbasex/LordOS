/* camuse.c — the capture indicator's camera rows for what opens a camera itself (camuse.h). */
#include "camuse.h"
#include "../media/mstudiohub.h"
#include "../sec/appid.h"
#include "../fw/rules.h"

#include <dirent.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

#define V4L_MAJOR   81
#define SETTLE_MS   300.0               /* after an open or close: a probe that opens and closes at once isn't shown */
#define RECHECK_MS  3000.0              /* while somebody holds a camera */
#define MAX_HOLDERS 64

static void (*emit)(const char *kind, const char *json);
static int ifd = -1, donefd = -1, efd = -1;             /* the watches, "a scan ended", and both as the loop's one fd */
static double due = -1;                 /* CLOCK_MONOTONIC ms of the next scan, -1 none */
static char last[2048] = "{\"apps\":[]}";
/* The scan reads every process's open files, 26 ms on a fast desktop: on a thread of its own, never the one that draws. One
 * at a time: what it found is the loop's again once `found` is set. */
static int scanning;
static atomic_int found;
static struct { int holding; char json[sizeof last]; } res;

/* "video<N>", N digits */
static int video_node(const char *name) {
    if (strncmp(name, "video", 5) || !name[5]) return 0;
    for (const char *p = name + 5; *p; p++) if (*p < '0' || *p > '9') return 0;
    return 1;
}

void camuse_rewatch(void) {
    if (ifd < 0) return;
    DIR *d = opendir("/dev");
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!video_node(e->d_name)) continue;
        char p[300];
        struct stat st;
        snprintf(p, sizeof p, "/dev/%s", e->d_name);
        if (lstat(p, &st) || !S_ISCHR(st.st_mode) || major(st.st_rdev) != V4L_MAJOR) continue;
        /* the same inode again gives the same watch; a node that went away dropped its own (IN_IGNORED) */
        inotify_add_watch(ifd, p, IN_OPEN | IN_CLOSE_WRITE | IN_CLOSE_NOWRITE | IN_DONT_FOLLOW);
    }
    closedir(d);
    due = 0;                            /* a camera that went may have been in use: look again now */
}

void camuse_start(void (*fn)(const char *kind, const char *json)) {
    emit = fn;
    ifd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (ifd < 0) { fprintf(stderr, "hw: no inotify (a camera a web app opens itself isn't shown in the capture indicator)\n"); return; }
    donefd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    efd = epoll_create1(EPOLL_CLOEXEC);
    struct epoll_event a = { .events = EPOLLIN, .data.fd = ifd }, b = { .events = EPOLLIN, .data.fd = donefd };
    if (donefd < 0 || efd < 0 || epoll_ctl(efd, EPOLL_CTL_ADD, ifd, &a) || epoll_ctl(efd, EPOLL_CTL_ADD, donefd, &b)) {
        fprintf(stderr, "hw: no epoll (a camera a web app opens itself isn't shown in the capture indicator)\n");
        close(ifd);
        if (donefd >= 0) close(donefd);
        if (efd >= 0) close(efd);
        ifd = donefd = efd = -1;
        return;
    }
    camuse_rewatch();
    due = -1;                           /* nothing to say before the first open */
}

int camuse_fd(void) { return efd; }

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static void scan(void) {
    pid_t pids[MAX_HOLDERS];
    char apps[MAX_HOLDERS][FW_APP_MAX];
    int n = camera_scan_holders("/proc", V4L_MAJOR, 0, getpid(), getuid(), pids, MAX_HOLDERS);
    if (n > MAX_HOLDERS) n = MAX_HOLDERS;
    for (int i = 0; i < n; i++) if (appid_of_pid((unsigned)pids[i], apps[i], sizeof apps[i])) apps[i][0] = 0;
    res.holding = n > 0;
    if (camera_use_format(&apps[0][0], FW_APP_MAX, n, res.json, sizeof res.json)) snprintf(res.json, sizeof res.json, "{\"apps\":[\"\"]}");
}

static void *scan_thread(void *arg) {
    (void)arg;
    scan();
    atomic_store(&found, 1);
    if (eventfd_write(donefd, 1)) { /* full: it is readable already */ }
    return NULL;
}

/* what the scan found, said if it changed; whoever holds a camera is looked at again */
static void scan_done(void) {
    scanning = 0;
    if (res.holding) {
        double at = now_ms() + RECHECK_MS;
        if (due < 0 || at < due) due = at;      /* (one opened or closed meanwhile is sooner) */
    }
    if (!strcmp(res.json, last)) return;
    snprintf(last, sizeof last, "%s", res.json);
    if (emit) emit("camera-use", last);
}

void camuse_dispatch(void) {
    char b[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
    int seen = 0;
    for (;;) {
        ssize_t n = read(ifd, b, sizeof b);
        if (n <= 0) break;
        seen = 1;
    }
    if (seen) {
        double at = now_ms() + SETTLE_MS;
        if (due < 0 || at < due) due = at;
    }
    eventfd_t e;
    if (!eventfd_read(donefd, &e) && scanning && atomic_exchange(&found, 0)) scan_done();
}

void camuse_tick(double now) {
    if (scanning || due < 0 || now < due) return;
    due = -1;
    scanning = 1;
    pthread_t t;
    if (!pthread_create(&t, NULL, scan_thread, NULL)) { pthread_detach(t); return; }
    scan();                                     /* no thread to be had: late is better than not shown */
    scan_done();
}

double camuse_timeout(double now) {
    if (scanning || due < 0) return -1;         /* (its end wakes the loop) */
    return due > now ? due - now : 0;
}
