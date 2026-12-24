/* adopt.c — see adopt.h. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "adopt.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/un.h>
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

int adopt_is(const char *proc, const char *exe, pid_t pid, uid_t uid) {
    Proc me, up;
    return pid > 1 && !about(proc, pid, &me) && me.state != 'Z' && me.uid == uid && me.parent > 1 &&
           !about(proc, me.parent, &up) && up.uid == 0 && !strcmp(up.name, REAPER) && runs(proc, me.parent, exe);
}

#ifndef SO_PEERPIDFD
#define SO_PEERPIDFD 77                 /* Linux 6.5 */
#endif

/* The peer is who called listen. Its number alone could be another's by now: a program can listen, end, and leave the socket to one of its own until
 * the session gets that number. The pidfd is of that very process, and it is still alive after looking at it */
static int peer_ok(int fd, const char *proc, const char *exe, uid_t uid) {
    struct ucred cr;
    socklen_t n = sizeof cr;
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cr, &n) || cr.uid != uid) return 0;
    int pf = -1, r;
    n = sizeof pf;
    if (getsockopt(fd, SOL_SOCKET, SO_PEERPIDFD, &pf, &n)) {
        if (errno != ENOPROTOOPT) return 0;                 /* it ended */
        pf = -1;
    }
    r = adopt_is(proc, exe, cr.pid, uid) && (pf < 0 || !syscall(SYS_pidfd_send_signal, pf, 0, NULL, 0) || errno == EPERM);
    if (pf >= 0) close(pf);
    return r;
}

int sess_connect(const char *path, const char *proc, const char *exe, uid_t uid) {
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    if (strlen(path) >= sizeof a.sun_path) return -ENAMETOOLONG;
    memcpy(a.sun_path, path, strlen(path) + 1);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0) return -errno;
    int e = connect(fd, (struct sockaddr *)&a, sizeof a) ? errno : peer_ok(fd, proc, exe, uid) ? 0 : EPERM;
    if (!e && fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK)) e = errno;
    if (!e) return fd;
    close(fd);
    return -e;
}

int adopt_sessions(const char *proc, const char *exe, void (*fn)(pid_t pid, uid_t uid)) {
    DIR *d = opendir(proc);
    struct dirent *e;
    int n = 0;
    while (d && (e = readdir(d))) {
        char *end;
        long pid = strtol(e->d_name, &end, 10);
        Proc me;
        if (*end || pid <= 1 || about(proc, pid, &me) || me.uid < 1000 || me.uid > 59999 || !adopt_is(proc, exe, (pid_t)pid, (uid_t)me.uid)) continue;
        fn((pid_t)pid, (uid_t)me.uid);
        n++;
    }
    if (d) closedir(d);
    return n;
}
