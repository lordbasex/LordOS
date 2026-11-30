/* oauthcb.c — lord-oauthcb: the loopback redirect listener of Mail's Microsoft sign-in (RFC 8252; docs/MAIL.md
 * "OAuth"; AGENTS.md, approved by the maintainer on 2026-11-29).
 *
 * Started only by lord-server (mail/mailoauth.c), from a fixed path next to it, no arguments, the channel on fd 3
 * (a unix stream socket). It:
 *   1. reads one line from the parent: the text of the page the browser shows at the end (already translated;
 *      HTML-escaped here, at most 512 bytes);
 *   2. binds ONE TCP socket on 127.0.0.1 (never any address, never IPv6) on a port the kernel picks, listens;
 *   3. locks itself in: no new privileges, Landlock with no file access at all (when the kernel has it), and a
 *      seccomp allowlist of read, write, close, poll/ppoll, accept/accept4, clock_gettime, exit (anything else
 *      kills it: no socket, connect, bind, open, exec or clone);
 *   4. tells the parent "PORT <n>";
 *   5. accepts at most OAUTHCB_CONNS connections for at most 5 minutes; each request is read up to 8 KiB within
 *      10 s and parsed by oauthcbp.c: "/?code=…&state=…" or "/?error=…&state=…" gets the static page, another path a
 *      404, anything else a 400. Nothing of the request goes into an answer;
 *   6. writes "CODE <state> <code>" or "ERROR <state> <error> <AADSTS…|->" (or "TIMEOUT") to the parent and exits.
 * The parent checks the state (constant time) and drops everything else. It exits too when the parent closes fd 3
 * (Cancel, a new sign-in, lord-server gone; PR_SET_PDEATHSIG). */
#include "oauthcbp.h"

#include <arpa/inet.h>
#include <errno.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/landlock.h>
#include <linux/seccomp.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#define CHAN 3
#define OAUTHCB_CONNS 8
#define TOTAL_MS (5 * 60 * 1000)
#define CONN_MS  10000

static char page[2048];           /* the 200 answer, made before the sandbox */
static size_t page_len;
static const char NOTFOUND[] = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\nCache-Control: no-store\r\n\r\n";
static const char BADREQ[] = "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: close\r\nCache-Control: no-store\r\n\r\n";

static long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }

static int write_all(int fd, const char *s, size_t n) {
    while (n) {
        ssize_t w = write(fd, s, n);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return -1;
        s += w;
        n -= (size_t)w;
    }
    return 0;
}

/* the parent's text, HTML-escaped, into the page */
static void make_page(const char *text) {
    char esc[1200];
    size_t k = 0;
    for (const unsigned char *p = (const unsigned char *)text; *p && k + 7 < sizeof esc; p++) {
        const char *r = *p == '<' ? "&lt;" : *p == '>' ? "&gt;" : *p == '&' ? "&amp;" : *p == '"' ? "&quot;" : *p == '\'' ? "&#39;" : NULL;
        if (r) { size_t l = strlen(r); memcpy(esc + k, r, l); k += l; }
        else if (*p >= 0x20 && *p != 0x7f) esc[k++] = (char)*p;
    }
    esc[k] = 0;
    char body[1400];
    int bl = snprintf(body, sizeof body, "<!doctype html><html><head><meta charset=\"utf-8\"><title>LordOS</title></head>"
                                         "<body style=\"font-family:sans-serif;margin:3em\"><p>%s</p></body></html>", esc);
    if (bl < 0 || (size_t)bl >= sizeof body) bl = 0;
    int n = snprintf(page, sizeof page, "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %d\r\n"
                     "Cache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nContent-Security-Policy: default-src 'none'; style-src 'unsafe-inline'\r\n"
                     "X-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n%s", bl, bl ? body : "");
    page_len = n > 0 && (size_t)n < sizeof page ? (size_t)n : 0;
}

/* Landlock: every file access handled and none allowed (best effort: an older kernel goes on with seccomp alone) */
static void landlock_nothing(void) {
#ifdef LANDLOCK_CREATE_RULESET_VERSION
    long abi = syscall(SYS_landlock_create_ruleset, NULL, 0, LANDLOCK_CREATE_RULESET_VERSION);
    if (abi < 1) return;
    struct landlock_ruleset_attr ra = { 0 };
    ra.handled_access_fs = LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_READ_FILE |
                           LANDLOCK_ACCESS_FS_READ_DIR | LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_REMOVE_FILE |
                           LANDLOCK_ACCESS_FS_MAKE_CHAR | LANDLOCK_ACCESS_FS_MAKE_DIR | LANDLOCK_ACCESS_FS_MAKE_REG |
                           LANDLOCK_ACCESS_FS_MAKE_SOCK | LANDLOCK_ACCESS_FS_MAKE_FIFO | LANDLOCK_ACCESS_FS_MAKE_BLOCK |
                           LANDLOCK_ACCESS_FS_MAKE_SYM;
    long fd = syscall(SYS_landlock_create_ruleset, &ra, sizeof ra, 0);
    if (fd < 0) return;
    syscall(SYS_landlock_restrict_self, (int)fd, 0);
    close((int)fd);
#endif
}

#if defined(__x86_64__)
#define OCB_ARCH AUDIT_ARCH_X86_64
#elif defined(__aarch64__)
#define OCB_ARCH AUDIT_ARCH_AARCH64
#else
#error "lord-oauthcb: unknown architecture for the seccomp filter"
#endif

#define ALLOW(nr) BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (nr), 0, 1), BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)

static int seccomp_lock(void) {
    struct sock_filter f[] = {
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, arch)),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, OCB_ARCH, 1, 0),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS),
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
#if defined(__x86_64__)
        BPF_JUMP(BPF_JMP | BPF_JGE | BPF_K, 0x40000000, 0, 1),          /* no x32 numbers */
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS),
        ALLOW(__NR_poll),
#endif
        ALLOW(__NR_read), ALLOW(__NR_write), ALLOW(__NR_close), ALLOW(__NR_ppoll),
        ALLOW(__NR_accept), ALLOW(__NR_accept4), ALLOW(__NR_clock_gettime),
        ALLOW(__NR_exit), ALLOW(__NR_exit_group), ALLOW(__NR_rt_sigreturn), ALLOW(__NR_restart_syscall),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS),
    };
    struct sock_fprog prog = { (unsigned short)(sizeof f / sizeof f[0]), f };
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0)) return -1;
    landlock_nothing();
    return prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &prog);
}

/* the parent's first line, within 5 s */
static int read_text(char *out, size_t cap) {
    size_t k = 0;
    long end = now_ms() + 5000;
    while (k + 1 < cap) {
        struct pollfd p = { CHAN, POLLIN, 0 };
        long left = end - now_ms();
        if (left <= 0 || poll(&p, 1, (int)left) != 1) return -1;
        char c;
        ssize_t r = read(CHAN, &c, 1);
        if (r <= 0) return -1;
        if (c == '\n') { out[k] = 0; return 0; }
        out[k++] = c;
    }
    return -1;
}

/* one connection: the request (at most OAUTHCB_REQ_MAX bytes, CONN_MS), parsed and answered */
static int one(int c, CbResult *res) {
    static char buf[OAUTHCB_REQ_MAX];
    size_t n = 0;
    long end = now_ms() + CONN_MS;
    int r = CB_MORE;
    while (r == CB_MORE) {
        struct pollfd p = { c, POLLIN, 0 };
        long left = end - now_ms();
        if (left <= 0 || poll(&p, 1, (int)left) != 1) { r = CB_BAD; break; }
        ssize_t k = read(c, buf + n, sizeof buf - n);
        if (k <= 0) { r = CB_BAD; break; }
        n += (size_t)k;
        r = oauthcb_parse(buf, n, res);
    }
    if (r == CB_CODE || r == CB_ERROR) write_all(c, page, page_len);
    else if (r == CB_NOTFOUND) write_all(c, NOTFOUND, sizeof NOTFOUND - 1);
    else write_all(c, BADREQ, sizeof BADREQ - 1);
    explicit_bzero(buf, n);
    close(c);
    return r;
}

int main(void) {
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    prctl(PR_SET_DUMPABLE, 0);
    struct rlimit zero = { 0, 0 };
    setrlimit(RLIMIT_CORE, &zero);
    signal(SIGPIPE, SIG_IGN);
    struct stat st;
    if (fstat(CHAN, &st) || !S_ISSOCK(st.st_mode)) { fprintf(stderr, "lord-oauthcb: started by lord-server only\n"); return 2; }
    char text[513];
    if (read_text(text, sizeof text)) return 3;
    make_page(text);
    int s = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (s < 0) return 4;
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = 0;
    socklen_t al = sizeof a;
    if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 4) || getsockname(s, (struct sockaddr *)&a, &al) || a.sin_addr.s_addr != htonl(INADDR_LOOPBACK)) return 5;
    int port = ntohs(a.sin_port);
    struct rlimit nf = { 16, 16 };
    setrlimit(RLIMIT_NOFILE, &nf);
    if (seccomp_lock()) return 6;
    char line[64];
    int ll = snprintf(line, sizeof line, "PORT %d\n", port);
    if (write_all(CHAN, line, (size_t)ll)) return 7;
    long end = now_ms() + TOTAL_MS;
    static CbResult res;
    for (int conns = 0; conns < OAUTHCB_CONNS; ) {
        struct pollfd p[2] = { { s, POLLIN, 0 }, { CHAN, POLLIN, 0 } };
        long left = end - now_ms();
        if (left <= 0) break;
        int r = poll(p, 2, (int)left);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        if (p[1].revents) return 0;                    /* the parent closed (Cancel) or wrote something: done */
        if (!(p[0].revents & POLLIN)) continue;
        int c = accept4(s, NULL, NULL, SOCK_CLOEXEC);
        if (c < 0) continue;
        conns++;
        int k = one(c, &res);
        if (k != CB_CODE && k != CB_ERROR) continue;
        /* the result goes to the parent (one line; every field was checked by the parser: no spaces, no newlines) */
        static char out[OAUTHCB_STATE_MAX + 4200 + 128];
        int n = k == CB_CODE ? snprintf(out, sizeof out, "CODE %s %s\n", res.state, res.code)
                             : snprintf(out, sizeof out, "ERROR %s %s %s\n", res.state, res.error, res.aadsts[0] ? res.aadsts : "-");
        int w = n > 0 && (size_t)n < sizeof out ? write_all(CHAN, out, (size_t)n) : -1;
        explicit_bzero(out, sizeof out);
        explicit_bzero(&res, sizeof res);
        return w ? 8 : 0;
    }
    write_all(CHAN, "TIMEOUT\n", 8);
    return 0;
}
