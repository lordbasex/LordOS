/* themes_fetch_test.c — lord-fetch's FQ_THEMES job (0.8.9.6.3, src/fetch/themesxchg.c and fetch.c), no network:
 *  1. the exchange (tf_exchange) over a plain socket to a stand-in server: the catalog and its signature only from the
 *     fixed address (GET path and Host), their caps, a redirect followed for nobody (the catalog's is a failure; only a
 *     github.com release asset's comes back as a location), a bad status, an asset outside the two repositories;
 *  2. build/lord-fetch itself: the FQ_THEMES requests it must refuse (another what, other keys, a host or path outside
 *     the theme repositories, a max over 32 MB, no socket) and a peer that doesn't speak TLS.
 *   build/themes-fetch-test [path to build/lord-fetch] (run from server/) */
#include "../src/fetch/themesget.h"
#include "../src/fetch/fetchproto.h"
#include "../src/doc/wire.h"

#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(x) do { checks++; if (!(x)) { fails++; fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)

typedef struct { int fd; const char *answer; char request[2048]; size_t rlen; } Srv;

static void *serve(void *arg) {
    Srv *s = arg;
    while (s->rlen < sizeof s->request - 1 && !strstr(s->request, "\r\n\r\n")) {
        ssize_t r = read(s->fd, s->request + s->rlen, sizeof s->request - 1 - s->rlen);
        if (r <= 0) break;
        s->rlen += (size_t)r;
        s->request[s->rlen] = 0;
    }
    size_t n = strlen(s->answer), off = 0;
    while (off < n) { ssize_t w = write(s->fd, s->answer + off, n - off); if (w <= 0) break; off += (size_t)w; }
    shutdown(s->fd, SHUT_WR);
    return NULL;
}

static int exchange(int what, const char *host, const char *path, size_t max, const char *answer, HttpResp *r, char *err, Srv *s) {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv)) return -2;
    memset(s, 0, sizeof *s);
    s->fd = sv[1];
    s->answer = answer;
    pthread_t th;
    pthread_create(&th, NULL, serve, s);
    Conn *c = conn_new(sv[0], host ? host : TF_HOST, 5000);
    err[0] = 0;
    int rc = tf_exchange(c, what, host, path, max, r, err, 24);
    conn_close(c);
    pthread_join(th, NULL);
    close(sv[1]);
    return rc;
}

static int count(const char *s, const char *needle) {
    int n = 0;
    for (const char *p = s; (p = strstr(p, needle)); p += strlen(needle)) n++;
    return n;
}

static const char *ZIP_HOST ="github.com", *ZIP_PATH = "/lordbasex/LordOS-themes-community/releases/download/celeste-1.0.0/celeste-1.0.0.zip";

static void test_exchange(void) {
    static Srv s;
    HttpResp r;
    char err[24];
    int rc = exchange(TF_CATALOG, "evil.example", "/x", 0, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\n{}", &r, err, &s);
    CHECK(rc == 0 && r.blen == 2);
    CHECK(strstr(s.request, "GET /themes/catalog.json HTTP/1.1\r\n") && strstr(s.request, "Host: lordos.org\r\n"));   /* never the host or path given */
    CHECK(!strstr(s.request, "Cookie") && !strstr(s.request, "?"));
    http_resp_free(&r);
    rc = exchange(TF_SIG, NULL, NULL, 0, "HTTP/1.1 200 OK\r\nContent-Length: 89\r\n\r\nAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA==\n", &r, err, &s);
    CHECK(rc == 0 && r.blen == 89 && strstr(s.request, "GET /themes/catalog.json.sig "));
    http_resp_free(&r);
    rc = exchange(TF_SIG, NULL, NULL, 0, "HTTP/1.1 200 OK\r\nContent-Length: 4000\r\n\r\n", &r, err, &s);
    CHECK(rc == -1 && !strcmp(err, "big"));                                   /* the signature's 128-byte cap */
    char big[128];
    snprintf(big, sizeof big, "HTTP/1.1 200 OK\r\nContent-Length: %u\r\n\r\n", TF_CATALOG_MAX + 1);
    rc = exchange(TF_CATALOG, NULL, NULL, 0, big, &r, err, &s);
    CHECK(rc == -1 && !strcmp(err, "big"));                                   /* the catalog's 256 KB cap */
    rc = exchange(TF_CATALOG, NULL, NULL, 0, "HTTP/1.1 302 Found\r\nLocation: https://evil.example/catalog.json\r\nContent-Length: 0\r\n\r\n", &r, err, &s);
    CHECK(rc == -1 && !strcmp(err, "redirect"));                              /* the catalog is never redirected */
    rc = exchange(TF_CATALOG, NULL, NULL, 0, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n", &r, err, &s);
    CHECK(rc == -1 && !strcmp(err, "status") && r.status == 404);           /* the code stays for lord-server's log */
    /* 0.8.9.6.3 regression: release-assets.githubusercontent.com answers 400 "Invalid Header" to a request with two
     * User-Agent lines (http_request's default and ours); every header once */
    rc = exchange(TF_ASSET, "release-assets.githubusercontent.com", "/github-production-release-asset/1/a?sp=r&sig=x", 1000,
                  "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nPK", &r, err, &s);
    CHECK(rc == 0 && r.blen == 2);
    CHECK(count(s.request, "\r\nUser-Agent:") == 1 && strstr(s.request, "\r\nUser-Agent: LordOS\r\n"));
    CHECK(count(s.request, "\r\nAccept-Encoding:") == 1 && count(s.request, "\r\nHost:") == 1 && count(s.request, "\r\nAccept:") == 1);
    CHECK(strstr(s.request, "GET /github-production-release-asset/1/a?sp=r&sig=x HTTP/1.1\r\n"));
    http_resp_free(&r);
    CHECK(http_has_header("Accept: */*\r\nuser-agent: x\r\n", "User-Agent") && !http_has_header("X-User-Agent: x\r\n", "User-Agent") &&
          !http_has_header("Accept: User-Agent: x\r\n", "User-Agent") && !http_has_header(NULL, "User-Agent"));
    rc = exchange(TF_ASSET, ZIP_HOST, ZIP_PATH, 1000, "HTTP/1.1 302 Found\r\nLocation: https://release-assets.githubusercontent.com/a?b=c\r\nContent-Length: 0\r\n\r\n", &r, err, &s);
    CHECK(rc == 1 && !strcmp(r.location, "https://release-assets.githubusercontent.com/a?b=c"));     /* lord-server checks it */
    CHECK(strstr(s.request, "GET /lordbasex/LordOS-themes-community/releases/download/celeste-1.0.0/celeste-1.0.0.zip HTTP/1.1\r\n") && strstr(s.request, "Host: github.com\r\n"));
    http_resp_free(&r);
    rc = exchange(TF_ASSET, "raw.githubusercontent.com", "/lordbasex/LordOS-themes-official/26fe231484241a5f2d178b3c2dabec673f7a49ce/flow/screenshots/dark.png", 1000,
                  "HTTP/1.1 301 Moved\r\nLocation: https://evil.example/x.png\r\nContent-Length: 0\r\n\r\n", &r, err, &s);
    CHECK(rc == -1 && !strcmp(err, "redirect"));                              /* only github.com's release assets redirect */
    rc = exchange(TF_ASSET, ZIP_HOST, ZIP_PATH, 10, "HTTP/1.1 200 OK\r\nContent-Length: 11\r\n\r\n01234567890", &r, err, &s);
    CHECK(rc == -1 && !strcmp(err, "big"));                                   /* the catalog's size is the cap */
    rc = exchange(TF_ASSET, "evil.example", "/x.zip", 10, "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n", &r, err, &s);
    CHECK(rc == -1 && !strcmp(err, "bad-request") && !s.rlen);                /* nothing sent */
    rc = exchange(TF_ASSET, ZIP_HOST, ZIP_PATH, TF_ASSET_MAX + 1, "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n", &r, err, &s);
    CHECK(rc == -1 && !strcmp(err, "bad-request"));
    rc = exchange(7, NULL, NULL, 0, "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n", &r, err, &s);
    CHECK(rc == -1 && !strcmp(err, "bad-request"));
}

static int ask(int ch, uint32_t id, const char *req, int with_fd, char *err, size_t en) {
    int pair[2];
    socketpair(AF_UNIX, SOCK_STREAM, 0, pair);
    int rc = doc_send(ch, FQ_THEMES, id, req, strlen(req), with_fd ? &pair[0] : NULL, with_fd ? 1 : 0);
    close(pair[0]);
    close(pair[1]);
    if (rc) return -1;
    DocMsg m;
    struct pollfd pf = { ch, POLLIN, 0 };
    if (poll(&pf, 1, 35000) != 1 || doc_recv(ch, &m)) return -1;
    rc = (int)m.h.op;
    const char *e = m.json ? strstr(m.json, "\"error\":\"") : NULL;
    snprintf(err, en, "%s", e ? e + 9 : "");
    char *q = strchr(err, '"');
    if (q) *q = 0;
    CHECK(m.h.id == id && !m.nfds);
    doc_msg_free(&m);
    return rc;
}

static void test_helper(const char *bin) {
    if (access(bin, X_OK)) { printf("themes-fetch-test: lord-fetch skipped: needs %s\n", bin); return; }
    int sv[2];
    CHECK(!socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv));
    pid_t p = fork();
    if (p == 0) {
        dup2(sv[1], 3);
        char *argv[] = { "lord-fetch", NULL }, *envp[] = { NULL };
        execve(bin, argv, envp);
        _exit(127);
    }
    close(sv[1]);
    const char *bad[] = {
        "{\"what\":3}", "{\"what\":-1}", "{\"what\":0.5}", "{\"what\":\"0\"}", "{}", "[0]", "not json",
        "{\"what\":0,\"host\":\"evil.example\"}", "{\"what\":1,\"path\":\"/etc/passwd\"}",
        "{\"what\":2,\"host\":\"evil.example\",\"path\":\"/x.zip\",\"max\":10}",
        "{\"what\":2,\"host\":\"github.com\",\"path\":\"/lordbasex/LordOS-themes-official/releases/download/a/b.zip\",\"max\":10}",
        "{\"what\":2,\"host\":\"github.com\",\"path\":\"/lordbasex/LordOS-themes-community/releases/download/a/b.zip\",\"max\":99999999999}",
        "{\"what\":2,\"host\":\"github.com\",\"path\":\"/lordbasex/LordOS-themes-community/releases/download/a/b.zip\",\"max\":0}",
        "{\"what\":2,\"host\":\"github.com\",\"path\":\"/lordbasex/LordOS-themes-community/releases/download/a/b.zip\"}",
        "{\"what\":2,\"host\":\"github.com\",\"path\":\"/lordbasex/LordOS-themes-community/releases/download/a/b.zip\",\"max\":10,\"x\":1}",
        "{\"what\":2,\"host\":\"lordos.org\",\"path\":\"/themes/catalog.json\",\"max\":10}",
        NULL };
    char err[32];
    for (int i = 0; bad[i]; i++) {
        int op = ask(sv[0], (uint32_t)i + 1, bad[i], 1, err, sizeof err);
        CHECK(op == FR_ERR && !strcmp(err, "bad-request"));
        if (op != FR_ERR || strcmp(err, "bad-request")) fprintf(stderr, "  not refused: %s (%d %s)\n", bad[i], op, err);
    }
    CHECK(ask(sv[0], 50, "{\"what\":0}", 0, err, sizeof err) == FR_ERR && !strcmp(err, "bad-request"));      /* no socket */
    CHECK(ask(sv[0], 51, "{\"what\":0}", 1, err, sizeof err) == FR_ERR && !strcmp(err, "tls"));               /* a peer without TLS */
    char good[300];
    snprintf(good, sizeof good, "{\"what\":2,\"host\":\"%s\",\"path\":\"%s\",\"max\":100}", ZIP_HOST, ZIP_PATH);
    CHECK(ask(sv[0], 52, good, 1, err, sizeof err) == FR_ERR && !strcmp(err, "tls"));
    doc_send(sv[0], FQ_END, 0, "{}", 2, NULL, 0);
    int st;
    waitpid(p, &st, 0);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);
    close(sv[0]);
    printf("themes-fetch-test: lord-fetch refuses bad FQ_THEMES requests and a peer without TLS: ok\n");
}

int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    unsetenv("LORDOS_SESSIOND");
    test_exchange();
    test_helper(argc > 1 ? argv[1] : "build/lord-fetch");
    printf("themes-fetch-test: %d/%d ok\n", checks - fails, checks);
    return fails ? 1 : 0;
}
