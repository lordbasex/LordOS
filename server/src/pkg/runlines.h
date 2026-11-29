/* runlines.h — reads a child's output line by line until the child exits, not until every copy of the pipe is
 * closed (GitHub #287). pkg.c's run_dpkg gives dpkg a pipe for its stdout and stderr; a maintainer script that
 * leaves a process behind (a daemon started by hand, a "( … ) &") hands it that pipe too, and reading to end of
 * file then waits for that process: dpkg has finished and written "status installed" for every package, but
 * the Store's job never ends until the computer restarts. Here, once the child is gone, what is already in the
 * pipe is read for grace_ms more and then the reading stops. No allocation; Linux's pidfd_open (5.3) tells when
 * the child exits, and without it the old way (end of file) is kept. Used by build/runlines-test too. */
#ifndef LORD_RUNLINES_H
#define LORD_RUNLINES_H

#include <errno.h>
#include <poll.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define RUNLINES_MAX 600                /* longer lines arrive in pieces of RUNLINES_MAX - 1 bytes, as fgets did */

static inline long long runlines_now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* Calls line() for each line (without its newline; empty lines skipped) the child pid writes to fd, until the
 * child has exited and the pipe is empty, closed or grace_ms have passed since. Closes fd. Returns the child's
 * exit code (128 when a signal ended it); *lingered (may be NULL) is 1 when the pipe was still held open by
 * something else after the child exited. */
static inline int runlines_wait(pid_t pid, int fd, void (*line)(const char *s, void *ud), void *ud, int grace_ms,
                                int *lingered) {
    char cur[RUNLINES_MAX];
    size_t cl = 0;
    char buf[4096];
#ifdef SYS_pidfd_open
    int pfd = (int)syscall(SYS_pidfd_open, pid, 0);
#else
    int pfd = -1;
#endif
    long long deadline = -1;            /* set once the child is gone */
    int eof = 0;
    if (lingered) *lingered = 0;
    while (!eof) {
        struct pollfd p[2] = { { .fd = fd, .events = POLLIN }, { .fd = pfd, .events = POLLIN } };
        int timeout = -1;
        if (deadline >= 0) {
            long long left = deadline - runlines_now_ms();
            if (left <= 0) { if (lingered) *lingered = 1; break; }
            timeout = (int)left;
        }
        int np = pfd >= 0 && deadline < 0 ? 2 : 1;
        int r = poll(p, (nfds_t)np, timeout);
        if (r < 0) { if (errno == EINTR) continue; break; }
        if (r == 0) continue;           /* the grace ran out: the check at the top ends it */
        if (np == 2 && p[1].revents) { deadline = runlines_now_ms() + grace_ms; close(pfd); pfd = -1; }
        if (!p[0].revents) continue;
        ssize_t n = read(fd, buf, sizeof buf);
        if (n < 0) { if (errno == EINTR || errno == EAGAIN) continue; break; }
        if (n == 0) { eof = 1; break; }
        for (ssize_t i = 0; i < n; i++) {
            if (buf[i] == '\n' || cl == sizeof cur - 1) {
                int nl = buf[i] == '\n';
                cur[cl] = 0;
                if (cl) line(cur, ud);
                cl = 0;
                if (nl) continue;
            }
            cur[cl++] = buf[i];
        }
    }
    if (cl) { cur[cl] = 0; line(cur, ud); }
    if (pfd >= 0) close(pfd);
    close(fd);
    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128;
}

#endif
