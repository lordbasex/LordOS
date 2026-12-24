/* inflight.h — for the tests' own Wayland clients: another suite's floods must not end them.
 *
 * The kernel counts the files on their way between processes (SCM_RIGHTS, sent and not read yet) per user, not per
 * process: once a user has more of them than a sender's soft limit of open files, that sender's sendmsg() fails with
 * ETOOMANYREFS ("Too many references: cannot splice"; net/core/scm.c, too_many_unix_fds()). libwayland-client takes it
 * as fatal: every later call fails while the connection, and so the windows, stay as they were. tests/wlfds_headless.sh
 * puts thousands of files on their way for a moment, so a client of another suite run at the same time by the same user
 * stopped after its first window (launch-placement; lord-server starts apps with the usual limit of 1024, nofile.h).
 * An app of a real session is under the same rule, which is the kernel's: docs/WAYLAND.md. */
#ifndef LORD_TESTS_INFLIGHT_H
#define LORD_TESTS_INFLIGHT_H

#include <sys/resource.h>

/* first thing in main(): the soft limit up to the hard one */
static inline void inflight_raise(void) {
    struct rlimit rl;
    if (getrlimit(RLIMIT_NOFILE, &rl) || rl.rlim_cur == rl.rlim_max) return;
    rl.rlim_cur = rl.rlim_max;
    setrlimit(RLIMIT_NOFILE, &rl);
}

#endif
