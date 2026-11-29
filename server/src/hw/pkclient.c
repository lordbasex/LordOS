/* pkclient.c — see pkclient.h. Safe in a forked child: no allocation, no locks, no stdio. */
#include "pkclient.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

#define SOCK_NAME "lordos-pkagent.sock"

static size_t put_str(char *o, size_t at, size_t n, const char *s) {
    while (*s && at + 1 < n) o[at++] = *s++;
    o[at < n ? at : n - 1] = 0;
    return at;
}

static size_t put_uint(char *o, size_t at, size_t n, unsigned long v) {
    char d[24];
    int k = 0;
    do { d[k++] = (char)('0' + v % 10); v /= 10; } while (v && k < (int)sizeof d);
    while (k && at + 1 < n) o[at++] = d[--k];
    o[at < n ? at : n - 1] = 0;
    return at;
}

int pkclient_ask(pid_t pid, int keep, int timeout_ms) {
    if (pid <= 0) return 0;
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    const char *rt = getenv("XDG_RUNTIME_DIR");
    size_t n;
    if (rt && *rt) n = put_str(a.sun_path, 0, sizeof a.sun_path, rt);
    else n = put_uint(a.sun_path, put_str(a.sun_path, 0, sizeof a.sun_path, "/run/user/"), sizeof a.sun_path, (unsigned long)getuid());
    n = put_str(a.sun_path, n, sizeof a.sun_path, "/" SOCK_NAME);
    if (n + 1 >= sizeof a.sun_path) return 0;   /* cut: not the agent's socket */
    int s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (s < 0) return 0;
    struct timeval tv = { timeout_ms / 1000, (timeout_ms % 1000) * 1000 };
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    int ok = 0;
    if (!connect(s, (struct sockaddr *)&a, sizeof a)) {
        char m[24], r[8];
        size_t l = put_uint(m, put_str(m, 0, sizeof m, keep ? "keep " : ""), sizeof m, (unsigned long)pid);
        if (send(s, m, l, MSG_NOSIGNAL) == (ssize_t)l) {
            ssize_t got = recv(s, r, sizeof r - 1, 0);
            ok = got == 2 && r[0] == 'o' && r[1] == 'k';
        }
    }
    close(s);
    return ok;
}
