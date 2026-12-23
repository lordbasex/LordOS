/* adopt_test.c — which processes lord-sessiond takes for sessions when it starts (src/remote/adopt.c), over a /proc of the test's own; and
 * that it asks no socket. */
#include "remote/adopt.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int fails, total;
#define check(ok, ...) do { total++; if (!(ok)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static char root[64];
static int made[64], nmade;
static void proc(int pid, const char *name, char state, int parent, unsigned uid, const char *exe) {
    char p[160], q[200];
    snprintf(p, sizeof p, "%s/%d", root, pid);
    mkdir(p, 0700);
    snprintf(q, sizeof q, "%s/status", p);
    FILE *f = fopen(q, "w");
    if (!f) abort();
    fprintf(f, "Name:\t%s\nUmask:\t0022\nState:\t%c (x)\nTgid:\t%d\nNgid:\t0\nPid:\t%d\nPPid:\t%d\nTracerPid:\t0\nUid:\t%u\t%u\t%u\t%u\nGid:\t0\t0\t0\t0\n", name, state, pid, pid, parent, uid, uid, uid, uid);
    fclose(f);
    snprintf(q, sizeof q, "%s/exe", p);
    if (exe && symlink(exe, q)) abort();
    made[nmade++] = pid;
}
static void clear(void) {
    char p[200];
    while (nmade) {
        int i = made[--nmade];
        snprintf(p, sizeof p, "%s/%d/status", root, i); unlink(p);
        snprintf(p, sizeof p, "%s/%d/exe", root, i); unlink(p);
        snprintf(p, sizeof p, "%s/%d", root, i); rmdir(p);
    }
}
static char got[256];
static void fn(pid_t pid, uid_t uid) { snprintf(got + strlen(got), sizeof got - strlen(got), "%d:%u ", (int)pid, (unsigned)uid); }
#define SD "/usr/lib/lordos/bin/lord-sessiond"
#define LS "/usr/lib/lordos/bin/lord-server"
static const char *who(void) { got[0] = 0; adopt_sessions(root, SD, fn); return got; }
#define IS(want, ...) do { const char *w_ = who(); check(!strcmp(w_, want), __VA_ARGS__); if (strcmp(w_, want)) printf("      '%s', wanted '%s'\n", w_, want); clear(); } while (0)

/* ---- who answers on a session's socket ---- */
static int door(const char *path, int backlog) {
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s", path);
    unlink(path);
    if (s < 0 || bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, backlog)) abort();
    return s;
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static void sockets(void) {
    char p[100];
    snprintf(p, sizeof p, "%s/remote.sock", root);
    unsigned me = getuid();
    int pid = getpid(), fd, s;
    check(sess_connect(p, root, SD, me) == -ENOENT, "nobody there");
    s = door(p, 8);
    /* the lord-server that lord-sessiond started; and the descriptor waits as it always did */
    proc(100, "lord-sessreap", 'S', 1, 0, SD); proc(pid, "lord-server", 'S', 100, me, LS);
    fd = sess_connect(p, root, SD, me);
    check(fd >= 0 && !(fcntl(fd, F_GETFL) & O_NONBLOCK) && (fcntl(fd, F_GETFD) & FD_CLOEXEC), "the real one: %d", fd);
    if (fd >= 0) close(fd);
    check(sess_connect(p, root, SD, me + 1) == -EPERM, "another person's");
    clear();
    /* a program of the user's in its place */
    proc(pid, "lord-server", 'S', 1, me, LS);
    check(sess_connect(p, root, SD, me) == -EPERM, "one that lord-sessiond didn't start");
    clear();
    proc(100, "lord-sessreap", 'S', 1, 0, "/usr/bin/sudo"); proc(pid, "lord-server", 'S', 100, me, LS);
    check(sess_connect(p, root, SD, me) == -EPERM, "one under a set-uid program");
    clear();
    check(sess_connect(p, root, SD, me) == -EPERM, "gone from /proc");
    close(s);
    check(sess_connect(p, root, SD, me) == -ECONNREFUSED, "it ended");
    /* one that takes nobody in: at once, never a wait */
    proc(100, "lord-sessreap", 'S', 1, 0, SD); proc(pid, "lord-server", 'S', 100, me, LS);
    s = door(p, 0);
    int q[8], n = 0;
    double t0 = now();
    while (n < 8 && (q[n] = sess_connect(p, root, SD, me)) >= 0) n++;
    check(n < 8 && q[n] == -EAGAIN && now() - t0 < 1, "a full one: %d after %d, %.1f s", n < 8 ? q[n] : 0, n, now() - t0);
    while (n) close(q[--n]);
    close(s);
    /* the socket of a process that ended, kept open by another: its number may be the real one's by now */
    int pp[2];
    if (pipe(pp)) abort();
    s = -1;
    pid_t k = fork();
    if (!k) { int d = door(p, 8); if (write(pp[1], &d, sizeof d) < 0) _exit(1); pid_t g = fork(); if (!g) { sleep(3); _exit(0); } _exit(0); }
    if (read(pp[0], &s, sizeof s) < 0) abort();
    waitpid(k, NULL, 0);
    clear();
    proc(100, "lord-sessreap", 'S', 1, 0, SD); proc((int)k, "lord-server", 'S', 100, me, LS);
    fd = sess_connect(p, root, SD, me);
    int pf = -1; socklen_t pl = sizeof pf; int sv[2];
    int can = !socketpair(AF_UNIX, SOCK_STREAM, 0, sv) && !getsockopt(sv[0], SOL_SOCKET, 77, &pf, &pl);      /* SO_PEERPIDFD: Linux 6.5 */
    if (can) { check(fd == -EPERM, "a number that was somebody else's: %d", fd); close(pf); } else puts("adopt-test: skipped: needs Linux 6.5 for the peer's pidfd");
    if (fd >= 0) close(fd);
    clear();
    unlink(p);
    char big[200]; memset(big, 'x', sizeof big - 1); big[sizeof big - 1] = 0;
    check(sess_connect(big, root, SD, me) == -ENAMETOOLONG, "a path that doesn't fit");
}

int main(void) {
    snprintf(root, sizeof root, "/tmp/lordos-adopt-XXXXXX");
    if (!mkdtemp(root)) return 1;
    /* a session, its helper and an app of it */
    proc(1, "systemd", 'S', 0, 0, "/usr/lib/systemd/systemd");
    proc(100, "lord-sessreap", 'S', 1, 0, SD); proc(101, "lord-server", 'R', 100, 1000, LS); proc(102, "lord-admin", 'S', 101, 0, LS); proc(103, "bash", 'S', 101, 1000, "/usr/bin/bash");
    IS("101:1000 ", "a session, and nothing of what it started");
    /* after an upgrade: the one that waits runs the file of before */
    proc(100, "lord-sessreap", 'S', 1, 0, SD " (deleted)"); proc(101, "lord-server", 'S', 100, 1000, LS " (deleted)");
    IS("101:1000 ", "started before an upgrade");
    /* the user switcher; and a person past the first hundred, whom nobody found before */
    proc(100, "lord-sessreap", 'S', 1, 0, SD); proc(101, "lord-server", 'S', 100, 1000, LS);
    proc(200, "lord-sessreap", 'S', 1, 0, SD); proc(201, "lord-server", 'S', 200, 20001, LS);
    const char *w = who();
    check(strstr(w, "101:1000 ") && strstr(w, "201:20001 ") && strlen(w) == strlen("101:1000 201:20001 "), "two sessions: %s", w);
    clear();
    /* the login screen isn't a session */
    proc(100, "lord-sessreap", 'S', 1, 0, SD); proc(101, "lord-server", 'S', 100, 997, LS);
    IS("", "the login screen");
    /* one that has ended and isn't collected yet */
    proc(100, "lord-sessreap", 'S', 1, 0, SD); proc(101, "lord-server", 'Z', 100, 1000, NULL);
    IS("", "one that ended");

    /* what a user can do: run lord-server by themselves, or anything with its name and an open socket where it would have it */
    proc(300, "lord-server", 'S', 1, 1000, LS); proc(301, "bash", 'S', 1, 1000, "/usr/bin/bash"); proc(302, "lord-server", 'S', 301, 1000, "/home/ana/lord-server");
    IS("", "one that lord-sessiond didn't start");
    /* a parent of theirs with that name */
    proc(300, "lord-sessreap", 'S', 1, 1000, "/home/ana/lord-sessreap"); proc(301, "lord-server", 'S', 300, 1000, LS);
    IS("", "a parent that isn't root's");
    proc(300, "lord-sessreap", 'S', 1, 1000, SD); proc(301, "lord-server", 'S', 300, 1000, LS);
    IS("", "lord-sessiond's own file, run by them");
    /* and one that is root's, with that name: su or sudo through a link called so */
    proc(300, "lord-sessreap", 'S', 1, 0, "/usr/bin/sudo"); proc(301, "lord-server", 'S', 300, 1000, LS);
    IS("", "a set-uid program with that name");
    proc(300, "lord-sessreap", 'S', 1, 0, "/home/ana" SD); proc(301, "lord-server", 'S', 300, 1000, LS);
    proc(400, "lord-sessreap", 'S', 1, 0, SD "-mine"); proc(401, "lord-server", 'S', 400, 1000, LS);
    proc(500, "lord-sessreap", 'S', 1, 0, SD " (deleted)x"); proc(501, "lord-server", 'S', 500, 1000, LS);
    proc(600, "lord-sessreap", 'S', 1, 0, NULL); proc(601, "lord-server", 'S', 600, 1000, LS);
    IS("", "a file that only looks like it");
    /* lord-sessiond itself has other children that aren't sessions */
    proc(100, "lord-sessiond", 'S', 1, 0, SD); proc(101, "lord-server", 'S', 100, 1000, LS);
    IS("", "a child of lord-sessiond itself");
    /* a name can't make up lines: the kernel escapes the line ends */
    proc(300, "x\\nPPid:\\t100", 'S', 301, 1000, LS); proc(301, "bash", 'S', 1, 1000, "/usr/bin/bash"); proc(100, "lord-sessreap", 'S', 1, 0, SD);
    IS("", "a name with lines in it");
    /* gone while it looks */
    proc(101, "lord-server", 'S', 100, 1000, LS);
    IS("", "its parent is gone");
    check(!adopt_sessions("/nowhere", SD, fn), "no /proc");
    sockets();
    rmdir(root);
    printf("adopt-test: %d checks, %d failed\n", total, fails);
    return fails != 0;
}
