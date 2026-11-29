/* oauthcb_test.c — lord-oauthcb (Mail's Microsoft sign-in, docs/MAIL.md "OAuth"): its request parser
 * (src/mail/oauthcbp.c) case by case and under a mutation fuzzer (oversize, missing state, duplicate parameters,
 * percent-encoding, other methods, header floods), then the real binary end to end over loopback when
 * build/lord-oauthcb is there: the port line, a 404 for /favicon.ico, a 400 for garbage, the static page (nothing of
 * the request in it), the result line to the parent, an exit when the parent goes away. Run by tests/run_suites.sh. */
#include "mail/oauthcbp.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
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

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static const char *ST = "Qm9vYm9vYm9vYm9vYm9vYm9vYm9vYm9vYm9vYm9vYm8";     /* 43 characters, like ours */

static int parse(const char *req, CbResult *r) { return oauthcb_parse(req, strlen(req), r); }
static int line(const char *target, CbResult *r) {
    char b[OAUTHCB_REQ_MAX + 64];
    snprintf(b, sizeof b, "GET %s HTTP/1.1\r\nHost: localhost:53123\r\nUser-Agent: test\r\n\r\n", target);
    return parse(b, r);
}

static void unit(void) {
    CbResult r;
    char t[1024];
    snprintf(t, sizeof t, "/?code=M.C507_BAY.2.U.ab-cd*ef!12&state=%s", ST);
    CHECK(line(t, &r) == CB_CODE && !strcmp(r.code, "M.C507_BAY.2.U.ab-cd*ef!12") && !strcmp(r.state, ST));
    snprintf(t, sizeof t, "/?state=%s&code=abc&session_state=xyz&client_info=eyJ", ST);      /* order, extra parameters ignored */
    CHECK(line(t, &r) == CB_CODE && !strcmp(r.code, "abc"));
    snprintf(t, sizeof t, "/?code=a%%2Fb%%2Bc&state=%s", ST);                                    /* percent-encoding decoded */
    CHECK(line(t, &r) == CB_CODE && !strcmp(r.code, "a/b+c"));
    snprintf(t, sizeof t, "/?error=access_denied&error_description=AADSTS65004%%3A+User+declined&state=%s", ST);
    CHECK(line(t, &r) == CB_ERROR && !strcmp(r.error, "access_denied") && !strcmp(r.aadsts, "AADSTS65004") && !r.code[0]);
    snprintf(t, sizeof t, "/?error=consent_required&state=%s", ST);
    CHECK(line(t, &r) == CB_ERROR && !r.aadsts[0]);
    /* refusals */
    CHECK(line("/?code=abc", &r) == CB_BAD);                                                  /* no state */
    CHECK(line("/?error=access_denied", &r) == CB_BAD);
    snprintf(t, sizeof t, "/?code=a&code=b&state=%s", ST);
    CHECK(line(t, &r) == CB_BAD);                                                             /* a code twice */
    snprintf(t, sizeof t, "/?code=a&state=%s&state=%s", ST, ST);
    CHECK(line(t, &r) == CB_BAD);
    snprintf(t, sizeof t, "/?code=a%%zz&state=%s", ST);
    CHECK(line(t, &r) == CB_BAD);                                                             /* a bad escape */
    snprintf(t, sizeof t, "/?code=a%%2&state=%s", ST);
    CHECK(line(t, &r) == CB_BAD);
    snprintf(t, sizeof t, "/?code=a%%00b&state=%s", ST);
    CHECK(line(t, &r) == CB_BAD);                                                             /* a NUL */
    snprintf(t, sizeof t, "/?code=a%%3Cscript%%3E&state=%s", ST);
    CHECK(line(t, &r) == CB_BAD);                                                             /* "<" can't be in a code */
    snprintf(t, sizeof t, "/?code=a+b&state=%s", ST);
    CHECK(line(t, &r) == CB_BAD);                                                             /* a space */
    CHECK(line("/?code=abc&state=short", &r) == CB_BAD);
    CHECK(line("/?code=abc&state=has%20space1234567890", &r) == CB_BAD);
    snprintf(t, sizeof t, "/?error=Bad-Error&state=%s", ST);
    CHECK(line(t, &r) == CB_BAD);
    CHECK(line("/", &r) == CB_BAD);
    CHECK(line("/favicon.ico", &r) == CB_NOTFOUND);
    snprintf(t, sizeof t, "/callback?code=a&state=%s", ST);
    CHECK(line(t, &r) == CB_NOTFOUND);
    { char many[2048]; int k = snprintf(many, sizeof many, "/?code=a&state=%s", ST); for (int i = 0; i < 20; i++) k += snprintf(many + k, sizeof many - (size_t)k, "&x%d=1", i);
      CHECK(line(many, &r) == CB_BAD); }                                                     /* too many parameters */
    snprintf(t, sizeof t, "POST /?code=a&state=%s HTTP/1.1\r\n\r\n", ST);
    CHECK(parse(t, &r) == CB_BAD);
    CHECK(parse("POST / HTTP/1.1", &r) == CB_BAD);                                           /* refused before the headers end */
    CHECK(parse("GE", &r) == CB_MORE && parse("XY", &r) == CB_BAD);
    snprintf(t, sizeof t, "GET /?code=a&state=%s HTTP/2.0\r\n\r\n", ST);
    CHECK(parse(t, &r) == CB_BAD);
    snprintf(t, sizeof t, "GET /?code=a&state=%s HTTP/1.1\r\nBroken header\r\n\r\n", ST);
    CHECK(parse(t, &r) == CB_BAD);
    snprintf(t, sizeof t, "GET /?code=a&state=%s HTTP/1.1\r\nX: a\nb\r\n\r\n", ST);
    CHECK(parse(t, &r) == CB_BAD);                                                           /* a bare LF */
    snprintf(t, sizeof t, "GET  /?code=a&state=%s HTTP/1.1\r\n\r\n", ST);
    CHECK(parse(t, &r) == CB_BAD);
    snprintf(t, sizeof t, "GET /?code=a&state=%s HTTP/1.1\r\nHost: x\r\n", ST);
    CHECK(parse(t, &r) == CB_MORE);                                                          /* the headers didn't end yet */
    /* a header flood */
    {
        char *b = malloc(OAUTHCB_REQ_MAX);
        int k = snprintf(b, OAUTHCB_REQ_MAX, "GET /?code=a&state=%s HTTP/1.1\r\n", ST);
        for (int i = 0; i < 70; i++) k += snprintf(b + k, OAUTHCB_REQ_MAX - (size_t)k, "X-%d: y\r\n", i);
        k += snprintf(b + k, OAUTHCB_REQ_MAX - (size_t)k, "\r\n");
        CHECK(oauthcb_parse(b, (size_t)k, &r) == CB_BAD);
        free(b);
    }
    /* oversize: 8 KiB without the end of the headers, and more than 8 KiB */
    {
        char *b = malloc(OAUTHCB_REQ_MAX + 10);
        memcpy(b, "GET /?code=", 11);
        memset(b + 11, 'a', OAUTHCB_REQ_MAX - 1);
        CHECK(oauthcb_parse(b, OAUTHCB_REQ_MAX, &r) == CB_BAD);
        CHECK(oauthcb_parse(b, OAUTHCB_REQ_MAX + 5, &r) == CB_BAD);
        free(b);
    }
    { char big[6000]; memset(big, 'a', 4500); big[4500] = 0; snprintf(t, sizeof t, "%s", ""); char tgt[6100]; snprintf(tgt, sizeof tgt, "/?code=%s&state=%s", big, ST);
      CHECK(line(tgt, &r) == CB_BAD); }                                                     /* a code longer than 4096 */
}

static unsigned rnd_state = 12345;
static unsigned rnd(void) { rnd_state = rnd_state * 1103515245u + 12345u; return rnd_state >> 8; }

static void fuzz(void) {
    char base[512];
    snprintf(base, sizeof base, "GET /?code=M.C507_BAY.2.U.ab%%2Fcd&state=%s&error_description=AADSTS1 HTTP/1.1\r\nHost: localhost\r\n\r\n", ST);
    static const char pieces[][12] = { "%", "%0", "%00", "&", "=", "&code=", "&state=", "&error=", "\r\n", "\n", " ", "?", "/", "\x01", "\xff", "+" };
    char buf[OAUTHCB_REQ_MAX + 64];
    for (int it = 0; it < 200000; it++) {
        size_t n = strlen(base);
        memcpy(buf, base, n);
        int edits = 1 + (int)(rnd() % 6);
        for (int e = 0; e < edits; e++) {
            size_t pos = n ? rnd() % n : 0;
            switch (rnd() % 4) {
            case 0: buf[pos] = (char)(rnd() & 0xff); break;
            case 1: if (n > 1) { memmove(buf + pos, buf + pos + 1, n - pos - 1); n--; } break;
            case 2: {
                const char *p = pieces[rnd() % (sizeof pieces / sizeof pieces[0])];
                size_t pl = strlen(p);
                if (n + pl < sizeof buf - 1) { memmove(buf + pos + pl, buf + pos, n - pos); memcpy(buf + pos, p, pl); n += pl; }
                break;
            }
            default: {                                    /* repeat a chunk (long values, floods) */
                size_t len = 1 + rnd() % 64, reps = 1 + rnd() % 200;
                if (pos + len > n) len = n - pos;
                for (size_t r = 0; r < reps && n + len < sizeof buf - 1; r++) { memmove(buf + pos + len, buf + pos, n - pos); n += len; }
            }
            }
        }
        if (n > OAUTHCB_REQ_MAX) n = OAUTHCB_REQ_MAX;
        CbResult r;
        int k = oauthcb_parse(buf, n, &r);
        CHECK(k >= CB_NOTFOUND && k <= CB_ERROR);
        if (k == CB_CODE) {
            /* whatever passes holds only what a code and a state may */
            CHECK(r.code[0] && strlen(r.code) < sizeof r.code && !strpbrk(r.code, " \r\n\"'<>&\\") && strlen(r.state) >= 16);
            for (const char *p = r.code; *p; p++) CHECK((unsigned char)*p > 0x20 && (unsigned char)*p < 0x7f);
        }
        if (k == CB_ERROR) { CHECK(r.error[0] && !r.code[0]); for (const char *p = r.error; *p; p++) CHECK((*p >= 'a' && *p <= 'z') || *p == '_'); }
    }
}

/* ---- the binary, end to end ---- */

static long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }

static int read_line(int fd, char *out, size_t cap, int ms) {
    size_t k = 0;
    long end = now_ms() + ms;
    while (k + 1 < cap) {
        struct pollfd p = { fd, POLLIN, 0 };
        long left = end - now_ms();
        if (left <= 0 || poll(&p, 1, (int)left) != 1) return -1;
        char c;
        if (read(fd, &c, 1) != 1) return -1;
        if (c == '\n') { out[k] = 0; return 0; }
        out[k++] = c;
    }
    return -1;
}

static pid_t start(int *chan, int *port, const char *text) {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv)) return -1;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, sv[1], 3);
    char *argv[] = { "lord-oauthcb", NULL }, *envp[] = { NULL };
    pid_t pid;
    int e = posix_spawn(&pid, "build/lord-oauthcb", &fa, NULL, argv, envp);
    posix_spawn_file_actions_destroy(&fa);
    close(sv[1]);
    if (e) { close(sv[0]); return -1; }
    char l[64];
    if (write(sv[0], text, strlen(text)) < 0 || write(sv[0], "\n", 1) != 1 || read_line(sv[0], l, sizeof l, 3000) || sscanf(l, "PORT %d", port) != 1) {
        kill(pid, SIGKILL); waitpid(pid, NULL, 0); close(sv[0]); return -1;
    }
    *chan = sv[0];
    return pid;
}

/* one request to 127.0.0.1:port; the answer into out */
static int ask(int port, const char *req, size_t len, char *out, size_t cap) {
    int s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = { 0 };
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (s < 0 || connect(s, (struct sockaddr *)&a, sizeof a)) { if (s >= 0) close(s); return -1; }
    size_t w = 0;
    while (w < len) { ssize_t k = write(s, req + w, len - w); if (k <= 0) break; w += (size_t)k; }
    size_t n = 0;
    for (;;) {
        struct pollfd p = { s, POLLIN, 0 };
        if (poll(&p, 1, 3000) != 1) break;
        ssize_t k = read(s, out + n, cap - 1 - n);
        if (k <= 0) break;
        n += (size_t)k;
        if (n >= cap - 1) break;
    }
    out[n] = 0;
    close(s);
    return (int)n;
}

static void e2e(void) {
    struct stat st;
    if (stat("build/lord-oauthcb", &st)) { printf("  e2e    skipped: needs build/lord-oauthcb\n"); return; }
    signal(SIGPIPE, SIG_IGN);
    int chan, port;
    pid_t pid = start(&chan, &port, "Close <this> tab & go back");
    CHECK(pid > 0 && port >= 1024);
    if (pid <= 0) return;
    char out[4096], l[512];
    /* only on 127.0.0.1: the same port on another local address of this machine is not ours (no "any" bind) */
    const char *fav = "GET /favicon.ico HTTP/1.1\r\nHost: localhost\r\n\r\n";
    CHECK(ask(port, fav, strlen(fav), out, sizeof out) > 0 && !strncmp(out, "HTTP/1.1 404", 12));
    const char *junk = "BREW /pot HTTP/1.1\r\n\r\n";
    CHECK(ask(port, junk, strlen(junk), out, sizeof out) > 0 && !strncmp(out, "HTTP/1.1 400", 12));
    char *flood = malloc(OAUTHCB_REQ_MAX * 2);
    memcpy(flood, "GET /?", 6);
    memset(flood + 6, 'a', OAUTHCB_REQ_MAX * 2 - 6);
    CHECK(ask(port, flood, OAUTHCB_REQ_MAX * 2, out, sizeof out) > 0 && !strncmp(out, "HTTP/1.1 400", 12));
    free(flood);
    char req[1024];
    int n = snprintf(req, sizeof req, "GET /?code=M.C5-xyz*1&state=%s&<b>=1 HTTP/1.1\r\nHost: localhost:%d\r\n\r\n", ST, port);
    CHECK(ask(port, req, (size_t)n, out, sizeof out) > 0 && !strncmp(out, "HTTP/1.1 200", 12));
    CHECK(strstr(out, "Close &lt;this&gt; tab &amp; go back") && !strstr(out, "M.C5") && !strstr(out, ST) && !strstr(out, "<b>"));
    CHECK(strstr(out, "Referrer-Policy: no-referrer") && strstr(out, "Content-Security-Policy: default-src 'none'"));
    CHECK(read_line(chan, l, sizeof l, 3000) == 0);
    char want[256];
    snprintf(want, sizeof want, "CODE %s M.C5-xyz*1", ST);
    CHECK(!strcmp(l, want));
    int status = -1;
    long end = now_ms() + 3000;
    while (waitpid(pid, &status, WNOHANG) == 0 && now_ms() < end) usleep(10000);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    close(chan);

    /* an error answer, then the parent going away (Cancel) */
    pid = start(&chan, &port, "ok");
    CHECK(pid > 0);
    if (pid <= 0) return;
    n = snprintf(req, sizeof req, "GET /?error=consent_required&error_description=AADSTS65001%%3A+needs+admin&state=%s HTTP/1.1\r\n\r\n", ST);
    CHECK(ask(port, req, (size_t)n, out, sizeof out) > 0 && !strncmp(out, "HTTP/1.1 200", 12));
    CHECK(read_line(chan, l, sizeof l, 3000) == 0);
    snprintf(want, sizeof want, "ERROR %s consent_required AADSTS65001", ST);
    CHECK(!strcmp(l, want));
    waitpid(pid, NULL, 0);
    close(chan);
    pid = start(&chan, &port, "ok");
    CHECK(pid > 0);
    if (pid <= 0) return;
    close(chan);
    status = -1;
    end = now_ms() + 3000;
    while (waitpid(pid, &status, WNOHANG) == 0 && now_ms() < end) usleep(10000);
    CHECK(WIFEXITED(status));
    if (!WIFEXITED(status)) { kill(pid, SIGKILL); waitpid(pid, NULL, 0); }
    /* started by hand (no channel on fd 3): refuses */
    pid_t p2 = fork();
    if (p2 == 0) { close(3); execl("build/lord-oauthcb", "lord-oauthcb", (char *)NULL); _exit(99); }
    waitpid(p2, &status, 0);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 2);
    printf("  e2e    ok\n");
}

int main(void) {
    alarm(120);
    unit();
    fuzz();
    e2e();
    printf("oauthcb-test: %d/%d checks ok\n", checks - fails, checks);
    return fails ? 1 : 0;
}
