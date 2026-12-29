/* pwproxy.c — lord-pwproxy: the program a browser starts for LordOS's Passwords extension (docs/PASSWORDS-BROWSER.md;
 * approved by the maintainer 2026-12-28, A1). One question from the browser to the session's lord-server, one answer back, and it
 * ends. libc only, static; it opens no file but its own session's socket and the /proc entry of whoever answers there, and
 * understands nothing of what it carries.
 *
 * On the browser's side: native messaging, a length of four bytes in this computer's order and that many bytes of JSON. On the
 * other: $XDG_RUNTIME_DIR/lordos-passwords.sock, one message each way.
 *
 * Before the question leaves, it looks at who listens: a process of this account in the control group lord-sessiond makes for
 * the session's own programs (/system.slice/lordos.service/lordos-session-<uid>/server), which only root can put a process in.
 * lord-server's own file can't be asked for (its /proc entry is closed to the account). A program of the same account that made
 * a socket of its own there is refused, and gets no password. */
#include "wpwire.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <unistd.h>

#ifndef SO_PEERPIDFD
#define SO_PEERPIDFD 77
#endif

static char buf[WP_ANSWER + 1];

/* 0, or -1 at the end or when nothing comes in ms */
static int take(int fd, void *b, size_t n, int ms) {
    for (size_t at = 0; at < n;) {
        struct pollfd p = { fd, POLLIN, 0 };
        int r = poll(&p, 1, ms);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return -1;
        ssize_t k = read(fd, (char *)b + at, n - at);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return -1;
        at += (size_t)k;
    }
    return 0;
}

static void give(const char *s, size_t n) {
    uint32_t len = (uint32_t)n;
    char head[4];
    memcpy(head, &len, 4);
    for (int part = 0; part < 2; part++) {
        const char *b = part ? s : head;
        for (size_t at = 0, m = part ? n : 4; at < m;) {
            ssize_t k = write(1, b + at, m - at);
            if (k < 0 && errno == EINTR) continue;
            if (k <= 0) return;
            at += (size_t)k;
        }
    }
}

static int fail(const char *code) {
    explicit_bzero(buf, sizeof buf);
    int n = snprintf(buf, sizeof buf, "{\"error\":\"%s\"}", code);
    give(buf, (size_t)n);
    return 1;
}

static int is_session(int s) {
#ifdef WEBPW_TEST_BUILD                     /* a lord-server that no lord-sessiond started (tests) */
    (void)s;
    return 1;
#else
    struct ucred cr;
    socklen_t l = sizeof cr;
    if (getsockopt(s, SOL_SOCKET, SO_PEERCRED, &cr, &l) || cr.uid != getuid()) return 0;
    int pf = -1;
    l = sizeof pf;
    if (getsockopt(s, SOL_SOCKET, SO_PEERPIDFD, &pf, &l)) return 0;
    char p[48], g[512], want[96];
    snprintf(p, sizeof p, "/proc/%d/cgroup", (int)cr.pid);
    snprintf(want, sizeof want, "0::/system.slice/lordos.service/lordos-session-%u/server\n", (unsigned)getuid());
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    ssize_t n = fd >= 0 ? read(fd, g, sizeof g - 1) : -1;
    /* still alive: what was read is that process's, not a later one's with its number */
    int alive = !syscall(SYS_pidfd_send_signal, pf, 0, NULL, 0);
    close(pf);
    if (fd >= 0) close(fd);
    if (n <= 0 || !alive) return 0;
    g[n] = 0;
    return !strcmp(g, want);
#endif
}

int main(void) {
    struct rlimit none = { 0, 0 };
    setrlimit(RLIMIT_CORE, &none);
    signal(SIGPIPE, SIG_IGN);
    prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);

    const char *rt = getenv("XDG_RUNTIME_DIR");
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    if (!rt || rt[0] != '/' || snprintf(a.sun_path, sizeof a.sun_path, "%s/" WP_SOCK, rt) >= (int)sizeof a.sun_path) return fail("no-lordos");
    int s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (s < 0 || connect(s, (struct sockaddr *)&a, sizeof a) || !is_session(s)) return fail("no-lordos");

    /* lord-server looks at this process and the browser first, so this can't be closed to it before it said so */
    struct pollfd w = { s, POLLIN, 0 };
    if (poll(&w, 1, 5000) <= 0) return fail("no-lordos");
    ssize_t n = recv(s, buf, sizeof buf - 1, 0);
    if (n != sizeof WP_GO - 1 || memcmp(buf, WP_GO, sizeof WP_GO - 1)) return fail("refused");
    prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);     /* from here on it holds passwords: closed to the account's other programs */

    uint32_t len;
    if (take(0, &len, 4, 10000)) return 1;
    if (!len || len > WP_MAX) return fail("bad-request");
    if (take(0, buf, len, 10000)) return 1;
    n = send(s, buf, len, MSG_NOSIGNAL);
    explicit_bzero(buf, sizeof buf);
    if (n != (ssize_t)len) return fail("no-lordos");

    /* the answer may wait for the person. The browser closing its end ends this, and that ends the question there */
    for (;;) {
        struct pollfd p[2] = { { s, POLLIN, 0 }, { 0, POLLIN, 0 } };
        int r = poll(p, 2, -1);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) return 1;
        if (p[0].revents) break;
        if (p[1].revents) return 1;         /* its end, or a second question: one each time */
    }
    n = recv(s, buf, sizeof buf - 1, MSG_TRUNC);             /* its whole length: one that doesn't fit isn't passed on in part */
    if (n <= 0 || (size_t)n > WP_ANSWER) { explicit_bzero(buf, sizeof buf); return fail("no-lordos"); }
    give(buf, (size_t)n);
    explicit_bzero(buf, sizeof buf);
    return 0;
}
