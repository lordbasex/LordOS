/* fetchspawn.c — lord-fetch for lord-server's workers (see fetchspawn.h). */
#include "fetchspawn.h"
#include "fetchproto.h"
#include "../doc/wire.h"
#include "../sec/netconn.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

int fetch_helper_start(const char *bin, FetchHelper *h) {
    struct stat st, me;
    if (!bin || stat(bin, &st) || !S_ISREG(st.st_mode) || stat("/proc/self/exe", &me) ||
        (st.st_uid != 0 && st.st_uid != me.st_uid) || (st.st_mode & 022)) return -1;   /* root's or ours, not writable by others */
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv)) return -1;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, sv[1], 3);
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    sigset_t none, all;
    sigemptyset(&none);
    sigfillset(&all);
    posix_spawnattr_setsigmask(&at, &none);
    posix_spawnattr_setsigdefault(&at, &all);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
    char *argv[] = { "lord-fetch", NULL };
    char *envp[] = { "LANG=C.UTF-8", getenv("LORDOS_SESSIOND") ? "LORDOS_SESSIOND=1" : NULL, NULL };
    int e = posix_spawn(&h->pid, bin, &fa, &at, argv, envp);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    close(sv[1]);
    if (e) { close(sv[0]); h->fd = -1; return -1; }
    h->fd = sv[0];
    return 0;
}

/* an address as text, for a log line */
static void addr_text(const struct sockaddr *sa, char *out, size_t n) {
    const void *in = sa->sa_family == AF_INET6 ? (const void *)&((const struct sockaddr_in6 *)sa)->sin6_addr
                                               : (const void *)&((const struct sockaddr_in *)sa)->sin_addr;
    if (!inet_ntop(sa->sa_family, in, out, (socklen_t)n)) snprintf(out, n, "?");
}

int fetch_connect_why(int comp, const char *host, char *why, size_t n) {
    char dummy[8];
    if (!why || !n) { why = dummy; n = sizeof dummy; }
    why[0] = 0;
    struct addrinfo hints = { 0 }, *res = NULL;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_ADDRCONFIG;
    int g = getaddrinfo(host, "443", &hints, &res);
    if (g) { snprintf(why, n, "the name didn't resolve (%s)", gai_strerror(g)); return -2; }
    int fd = -1, tried = 0, timeouts = 0;
    char ip[INET6_ADDRSTRLEN];
    for (struct addrinfo *a = res; a && fd < 0; a = a->ai_next) {
        tried++;
        addr_text(a->ai_addr, ip, sizeof ip);
        fd = netconn_socket((NcComponent)comp, a->ai_family, SOCK_STREAM, a->ai_addr, a->ai_addrlen);
        /* the connector refused or failed (the firewall's rule for this component, a connector that didn't answer) */
        if (fd < 0) { snprintf(why, n, "%s: no socket from the connector (%s)", ip, strerror(errno)); continue; }
        struct pollfd p = { fd, POLLOUT, 0 };
        int err = 0;
        socklen_t el = sizeof err;
        int r = poll(&p, 1, 15000);
        if (r == 0) { timeouts++; snprintf(why, n, "%s: no answer in 15 s", ip); close(fd); fd = -1; }
        else if (r != 1 || getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &el) || err) {
            snprintf(why, n, "%s: %s", ip, strerror(err ? err : errno));
            close(fd);
            fd = -1;
        }
    }
    freeaddrinfo(res);
    if (fd >= 0) { fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK); why[0] = 0; return fd; }
    if (!tried) { snprintf(why, n, "no address"); return -1; }
    if (tried > 1) { size_t k = strlen(why); snprintf(why + k, n - k, " (%d addresses tried)", tried); }
    return timeouts == tried ? FETCH_CONNECT_TIMEOUT : -1;
}

int fetch_connect(int comp, const char *host) {
    int fd = fetch_connect_why(comp, host, NULL, 0);
    return fd == FETCH_CONNECT_TIMEOUT ? -1 : fd;
}

void fetch_helper_stop(FetchHelper *h) {
    if (h->fd < 0) return;
    doc_send(h->fd, FQ_END, 0, "{}", 2, NULL, 0);
    close(h->fd);
    h->fd = -1;
    for (int i = 0; i < 50; i++) {
        if (waitpid(h->pid, NULL, WNOHANG) == h->pid) return;
        struct timespec ts = { 0, 20 * 1000 * 1000 };
        nanosleep(&ts, NULL);
    }
    kill(h->pid, SIGKILL);
    waitpid(h->pid, NULL, 0);
}
