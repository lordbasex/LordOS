/* loginonce.c — what starts with the session starts once (loginonce.h, docs/SESSIONS.md "What starts at login").
 *
 * lord-server keeps, per kind, the ids still to start. They are in its memory, which a theme switch, a language change or
 * a restart of the interface's JavaScript doesn't touch, and in $XDG_RUNTIME_DIR/lordos/login-started for the session
 * signed in after lord-server died. That folder is a tmpfs (a reboot empties it), login_end removes the file when the
 * session ends, and no app or theme reaches it: lord.fs refuses /run, an isolated app's sandbox and a Flatpak don't have
 * the folder, the broker has no lord.login and a community theme is refused it. What the file says is never started by
 * itself: the interface starts an id only if the person's own list (settings.json) still has it. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "loginonce.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define FILE_NAME "login-started"
#define FILE_TMP  ".login-started.new"
#define HEADER    "lordos-login 1\n"

enum { KINDS = 4 };
static const char *const kind_name[KINDS] = { "apps", "machines", "kvm", "firewall" };
static struct { int begun, n; char id[LOGIN_ITEMS_MAX][LOGIN_ID_MAX]; } list[KINDS];
static int loaded;
/* the whole file at its largest: the header, and per kind its line and its ids ("<kind>\t<id>\n") */
#define TEXT_MAX (sizeof HEADER + KINDS * (16 + LOGIN_ITEMS_MAX * (LOGIN_ID_MAX + 16)))

static int kind_of(const char *s, size_t n) {
    for (int k = 0; k < KINDS; k++) if (strlen(kind_name[k]) == n && !strncmp(kind_name[k], s, n)) return k;
    return -1;
}

static int id_ok(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (!n || n >= LOGIN_ID_MAX) return 0;
    for (; *s; s++) if ((unsigned char)*s < 0x20 || *s == 0x7f) return 0;
    return 1;
}

static void add(int k, const char *id) {
    if (list[k].n >= LOGIN_ITEMS_MAX || !id_ok(id)) return;
    for (int i = 0; i < list[k].n; i++) if (!strcmp(list[k].id[i], id)) return;
    snprintf(list[k].id[list[k].n++], LOGIN_ID_MAX, "%s", id);
}

/* $XDG_RUNTIME_DIR/lordos: a folder of ours, never through a link; -1 without one */
static int folder(void) {
    const char *rt = getenv("XDG_RUNTIME_DIR");
    char p[PATH_MAX];
    if (!rt || rt[0] != '/' || snprintf(p, sizeof p, "%s/lordos", rt) >= (int)sizeof p) return -1;
    mkdir(p, 0700);
    int fd = open(p, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (fd >= 0 && (fstat(fd, &st) || st.st_uid != geteuid())) { close(fd); fd = -1; }
    return fd;
}

static void load(void) {
    if (loaded) return;
    loaded = 1;
    int dir = folder();
    int fd = dir >= 0 ? openat(dir, FILE_NAME, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC) : -1;
    if (dir >= 0) close(dir);
    if (fd < 0) return;
    struct stat st;
    char *t = NULL;
    size_t n = 0;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == geteuid() && st.st_size > 0 && (size_t)st.st_size <= TEXT_MAX)
        t = malloc((size_t)st.st_size + 1);
    while (t && n < (size_t)st.st_size) {
        ssize_t r = read(fd, t + n, (size_t)st.st_size - n);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        n += (size_t)r;
    }
    close(fd);
    if (!t) return;
    t[n] = 0;
    if (!strncmp(t, HEADER, sizeof HEADER - 1)) {
        char *save = NULL;
        for (char *l = strtok_r(t + sizeof HEADER - 1, "\n", &save); l; l = strtok_r(NULL, "\n", &save)) {
            char *tab = strchr(l, '\t');
            int k = kind_of(l, tab ? (size_t)(tab - l) : strlen(l));
            if (k < 0) continue;
            list[k].begun = 1;
            if (tab) add(k, tab + 1);
        }
    }
    free(t);
}

static void save(void) {
    int dir = folder();
    if (dir < 0) return;                    /* memory alone: a theme switch is covered, a crash isn't */
    char *t = malloc(TEXT_MAX);
    size_t o = 0;
    if (t) {
        o = (size_t)snprintf(t, TEXT_MAX, HEADER);
        for (int k = 0; k < KINDS; k++) {
            if (!list[k].begun) continue;
            o += (size_t)snprintf(t + o, TEXT_MAX - o, "%s\n", kind_name[k]);
            for (int i = 0; i < list[k].n; i++) o += (size_t)snprintf(t + o, TEXT_MAX - o, "%s\t%s\n", kind_name[k], list[k].id[i]);
        }
        unlinkat(dir, FILE_TMP, 0);         /* left by a lord-server that died as it wrote it */
        int fd = openat(dir, FILE_TMP, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        int ok = fd >= 0;
        for (size_t w = 0; ok && w < o;) {
            ssize_t r = write(fd, t + w, o - w);
            if (r < 0 && errno == EINTR) continue;
            if (r <= 0) ok = 0; else w += (size_t)r;
        }
        if (fd >= 0 && close(fd)) ok = 0;
        if (!ok || renameat(dir, FILE_TMP, dir, FILE_NAME)) {
            fprintf(stderr, "lord-server: what started at login could not be written down: %s\n", strerror(errno));
            unlinkat(dir, FILE_TMP, 0);
        }
        free(t);
    }
    close(dir);
}

int login_begin(const char *kind, const char *const *ids, int n) {
    int k = kind ? kind_of(kind, strlen(kind)) : -1;
    if (k < 0) return 0;
    load();
    if (list[k].begun) return 0;
    list[k].begun = 1;
    list[k].n = 0;
    for (int i = 0; i < n; i++) add(k, ids[i]);
    save();
    return 1;
}

int login_next(const char *kind, char out[LOGIN_ID_MAX]) {
    int k = kind ? kind_of(kind, strlen(kind)) : -1;
    if (k < 0) return 0;
    load();
    if (!list[k].n) return 0;
    memcpy(out, list[k].id[0], LOGIN_ID_MAX);
    list[k].n--;
    memmove(list[k].id[0], list[k].id[1], (size_t)list[k].n * LOGIN_ID_MAX);
    save();                                 /* before it starts: an app that takes lord-server down isn't started again */
    return 1;
}

void login_end(void) {
    login_forget();
    loaded = 1;                             /* this process's session is over: the file isn't read again */
    int dir = folder();
    if (dir < 0) return;
    if (unlinkat(dir, FILE_NAME, 0) && errno != ENOENT) fprintf(stderr, "lord-server: %s: %s\n", FILE_NAME, strerror(errno));
    close(dir);
}

void login_forget(void) {
    memset(list, 0, sizeof list);
    loaded = 0;
}
