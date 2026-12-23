/* adopt.c — see adopt.h. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "adopt.h"

#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define REAPER "lord-sessreap"

typedef struct { char name[32], state; long parent; unsigned long uid; } Proc;

static int text(const char *proc, long pid, const char *file, char *out, size_t n) {
    char p[PATH_MAX];
    if (snprintf(p, sizeof p, "%s/%ld/%s", proc, pid, file) >= (int)sizeof p) return -1;
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    ssize_t r = read(fd, out, n - 1);
    close(fd);
    if (r <= 0) return -1;
    out[r] = 0;
    return 0;
}

/* Of /proc/<pid>/status, whose lines have a fixed order: Name first, with its line ends escaped, so what a process calls itself can't make
 * up another line. The real uid */
static int about(const char *proc, long pid, Proc *o) {
    char t[4096];
    memset(o, 0, sizeof *o);
    if (text(proc, pid, "status", t, sizeof t)) return -1;
    char *s = strstr(t, "\nState:\t"), *p = strstr(t, "\nPPid:\t"), *u = strstr(t, "\nUid:\t");
    return sscanf(t, "Name:\t%31[^\n]", o->name) == 1 && s && p && u && sscanf(s, "\nState:\t%c", &o->state) == 1 &&
           sscanf(p, "\nPPid:\t%ld", &o->parent) == 1 && sscanf(u, "\nUid:\t%lu", &o->uid) == 1 ? 0 : -1;
}

static int runs(const char *proc, long pid, const char *exe) {
    char p[PATH_MAX], t[PATH_MAX + 16];
    if (snprintf(p, sizeof p, "%s/%ld/exe", proc, pid) >= (int)sizeof p) return 0;
    ssize_t r = readlink(p, t, sizeof t - 1);
    if (r <= 0) return 0;
    t[r] = 0;
    size_t n = strlen(exe);
    return !strncmp(t, exe, n) && (!t[n] || !strcmp(t + n, " (deleted)"));
}

int adopt_sessions(const char *proc, const char *exe, void (*fn)(pid_t pid, uid_t uid)) {
    DIR *d = opendir(proc);
    struct dirent *e;
    int n = 0;
    while (d && (e = readdir(d))) {
        char *end;
        long pid = strtol(e->d_name, &end, 10);
        Proc me, up;
        if (*end || pid <= 1 || about(proc, pid, &me) || me.state == 'Z' || me.uid < 1000 || me.uid > 59999 || me.parent <= 1) continue;
        if (about(proc, me.parent, &up) || up.uid != 0 || strcmp(up.name, REAPER) || !runs(proc, me.parent, exe)) continue;
        fn((pid_t)pid, (uid_t)me.uid);
        n++;
    }
    if (d) closedir(d);
    return n;
}
