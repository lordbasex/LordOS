/* fdroid_fetch_test.c — lord-fetch's FQ_FDROID job (the Store's Android section; src/fetch/fdget.c, fdxchg.c, fetch.c),
 * no network:
 *  1. the request rules (fdg_request_ok, fdg_cap, fdg_url_path): only the two repositories, entry.jar and index-v2.json
 *     by their fixed names, files by the index's path grammar, each kind's cap;
 *  2. the exchange (fdg_exchange) over a plain socket to a stand-in server: GET path and Host from the table (never from
 *     the caller), the body streamed into the file, Content-Length, chunked and until-close bodies, the cap, any 3xx a
 *     failure, a bad status, a file that isn't empty;
 *  3. build/lord-fetch itself: the FQ_FDROID requests it must refuse (other keys, another repository or kind, a path
 *     outside the grammar, a max over the cap, one descriptor instead of two) and a peer that doesn't speak TLS.
 *   build/fdroid-fetch-test [path to build/lord-fetch] (run from server/) */
#include "../src/fetch/fdget.h"
#include "../src/fetch/fetchproto.h"
#include "../src/doc/wire.h"
#include "../src/mail/net.h"

#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(x) do { checks++; if (!(x)) { fails++; fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)

typedef struct { int fd; const char *answer; size_t alen; char request[2048]; size_t rlen; } Srv;

static void *serve(void *arg) {
    Srv *s = arg;
    while (s->rlen < sizeof s->request - 1 && !strstr(s->request, "\r\n\r\n")) {
        ssize_t r = read(s->fd, s->request + s->rlen, sizeof s->request - 1 - s->rlen);
        if (r <= 0) break;
        s->rlen += (size_t)r;
        s->request[s->rlen] = 0;
    }
    size_t n = s->alen ? s->alen : strlen(s->answer), off = 0;
    while (off < n) { ssize_t w = write(s->fd, s->answer + off, n - off); if (w <= 0) break; off += (size_t)w; }
    shutdown(s->fd, SHUT_WR);
    return NULL;
}

static char body[1 << 16];
static size_t body_n;

/* one exchange; the file's bytes into body */
static int exchange(int repo, int what, const char *path, uint64_t max, const char *answer, int prefill, char *err, int *status, Srv *s) {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv)) return -2;
    memset(s, 0, sizeof *s);
    s->fd = sv[1];
    s->answer = answer;
    pthread_t th;
    pthread_create(&th, NULL, serve, s);
    int out = memfd_create("t", MFD_CLOEXEC);
    if (prefill && write(out, "x", 1) != 1) return -2;
    Conn *c = conn_new(sv[0], fdg_host(repo) ? fdg_host(repo) : "x", 5000);
    err[0] = 0;
    uint64_t bytes = 0;
    int rc = fdg_exchange(c, repo, what, path, max, out, &bytes, status, err, 24);
    conn_close(c);
    pthread_join(th, NULL);
    close(sv[1]);
    body_n = (size_t)pread(out, body, sizeof body - 1, 0);
    if ((ssize_t)body_n < 0) body_n = 0;
    body[body_n] = 0;
    if (rc == 0) CHECK(bytes == body_n);
    close(out);
    return rc;
}

static void test_rules(void) {
    CHECK(fdg_host(0) && !strcmp(fdg_host(0), "f-droid.org") && !strcmp(fdg_host(1), "apt.izzysoft.de") && !strcmp(fdg_host(2), "microg.org") && !fdg_host(3) && !fdg_host(-1));
    CHECK(!strcmp(fdg_id(0), "fdroid") && !strcmp(fdg_id(1), "izzyondroid"));
    CHECK(strlen(fdg_fingerprint(0)) == 64 && strlen(fdg_fingerprint(1)) == 64);
    CHECK(fdg_what("entry") == FDG_ENTRY && fdg_what("index") == FDG_INDEX && fdg_what("file") == FDG_FILE && fdg_what("x") < 0 && fdg_what(NULL) < 0);
    CHECK(fdg_request_ok(0, FDG_ENTRY, "/entry.jar", FDG_ENTRY_MAX) && !fdg_request_ok(0, FDG_ENTRY, "/entry.jar", FDG_ENTRY_MAX + 1));
    CHECK(!fdg_request_ok(0, FDG_ENTRY, "/index-v2.json", 10) && !fdg_request_ok(0, FDG_INDEX, "/entry.jar", 10));
    CHECK(fdg_request_ok(1, FDG_INDEX, "/index-v2.json", FDG_INDEX_MAX) && !fdg_request_ok(1, FDG_INDEX, "/index-v2.json", FDG_INDEX_MAX + 1));
    CHECK(fdg_request_ok(0, FDG_FILE, "/org.example.app_42.apk", FDG_APK_MAX) && !fdg_request_ok(0, FDG_FILE, "/org.example.app_42.apk", FDG_APK_MAX + 1));
    CHECK(fdg_request_ok(0, FDG_FILE, "/org.example.app/en-US/icon.png", FDG_ASSET_MAX) &&
          !fdg_request_ok(0, FDG_FILE, "/org.example.app/en-US/icon.png", FDG_ASSET_MAX + 1));     /* not an .apk: 8 MiB */
    static const char *const bad_paths[] = { "", "x.apk", "/../etc/passwd", "/a/../b.apk", "//evil.example/x.apk", "/a?b.apk",
                                             "/a#b.apk", "/a\\b.apk", "/a\n.apk", NULL };
    for (int i = 0; bad_paths[i]; i++) CHECK(!fdg_request_ok(0, FDG_FILE, bad_paths[i], 100));
    CHECK(!fdg_request_ok(3, FDG_FILE, "/a.apk", 100) && fdg_request_ok(2, FDG_FILE, "/a.apk", 100) && !fdg_request_ok(-1, FDG_ENTRY, "/entry.jar", 100) && !fdg_request_ok(0, 3, "/a.apk", 100));
    CHECK(!fdg_request_ok(0, FDG_FILE, "/a.apk", 0));
    char up[FDG_URLPATH_MAX];
    CHECK(!fdg_url_path(1, "/org.example.app_42.apk", up, sizeof up) && !strcmp(up, "/fdroid/repo/org.example.app_42.apk"));
    CHECK(!fdg_url_path(0, "/entry.jar", up, sizeof up) && !strcmp(up, "/repo/entry.jar"));
    /* a space or a '%' in an index's path is taken, and percent-encoded: never a second escape level on the server */
    CHECK(fdg_request_ok(0, FDG_FILE, "/a%2e%2e/b.apk", 100) && !fdg_url_path(0, "/a%2e%2e/b.apk", up, sizeof up) && !strcmp(up, "/repo/a%252e%252e/b.apk"));
    CHECK(fdg_request_ok(0, FDG_FILE, "/a b.apk", 100) && !fdg_url_path(0, "/a b.apk", up, sizeof up) && !strcmp(up, "/repo/a%20b.apk"));
}

static void test_exchange(void) {
    static Srv s;
    char err[24];
    int st = 0;
    int rc = exchange(0, FDG_ENTRY, "/entry.jar", 100, "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello", 0, err, &st, &s);
    CHECK(rc == 0 && body_n == 5 && !strcmp(body, "hello"));
    CHECK(strstr(s.request, "GET /repo/entry.jar HTTP/1.1\r\n") && strstr(s.request, "\r\nHost: f-droid.org\r\n"));
    CHECK(!strstr(s.request, "Cookie") && !strstr(s.request, "Range"));
    rc = exchange(1, FDG_FILE, "/org.example.app_42.apk", 100, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n2\r\nde\r\n0\r\n\r\n", 0, err, &st, &s);
    CHECK(rc == 0 && !strcmp(body, "abcde"));
    CHECK(strstr(s.request, "GET /fdroid/repo/org.example.app_42.apk HTTP/1.1\r\n") && strstr(s.request, "\r\nHost: apt.izzysoft.de\r\n"));
    rc = exchange(0, FDG_FILE, "/a.png", 100, "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\nuntil close", 0, err, &st, &s);
    CHECK(rc == 0 && !strcmp(body, "until close"));
    rc = exchange(0, FDG_FILE, "/a.png", 4, "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello", 0, err, &st, &s);
    CHECK(rc == -1 && !strcmp(err, "big"));
    rc = exchange(0, FDG_FILE, "/a.png", 4, "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\nhello", 0, err, &st, &s);
    CHECK(rc == -1 && !strcmp(err, "big"));                                   /* until-close past the cap */
    rc = exchange(0, FDG_FILE, "/a.png", 4, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\n\r\n", 0, err, &st, &s);
    CHECK(rc == -1 && !strcmp(err, "big"));
    static const char *const redirects[] = { "301 Moved", "302 Found", "303 See Other", "307 Temporary Redirect", "308 Permanent Redirect", NULL };
    for (int i = 0; redirects[i]; i++) {
        char a[200];
        snprintf(a, sizeof a, "HTTP/1.1 %s\r\nLocation: https://evil.example/x.apk\r\nContent-Length: 0\r\n\r\n", redirects[i]);
        rc = exchange(0, FDG_FILE, "/a.apk", 100, a, 0, err, &st, &s);
        CHECK(rc == -1 && !strcmp(err, "redirect"));                          /* never followed */
    }
    rc = exchange(0, FDG_INDEX, "/index-v2.json", 100, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n", 0, err, &st, &s);
    CHECK(rc == -1 && !strcmp(err, "status") && st == 404);
    rc = exchange(0, FDG_INDEX, "/index-v2.json", 100, "garbage\r\n\r\n", 0, err, &st, &s);
    CHECK(rc == -1 && !strcmp(err, "http"));
    rc = exchange(0, FDG_FILE, "/a.png", 100, "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhel", 0, err, &st, &s);
    CHECK(rc == -1);                                                          /* cut short */
    rc = exchange(0, FDG_FILE, "/a.png", 100, "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello", 1, err, &st, &s);
    CHECK(rc == -1 && !strcmp(err, "bad-request") && !s.rlen);                /* the file wasn't empty: nothing sent */
    rc = exchange(0, FDG_FILE, "/../x.png", 100, "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n", 0, err, &st, &s);
    CHECK(rc == -1 && !strcmp(err, "bad-request") && !s.rlen);
    rc = exchange(0, FDG_ENTRY, "/entry.jar", FDG_ENTRY_MAX + 1, "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n", 0, err, &st, &s);
    CHECK(rc == -1 && !strcmp(err, "bad-request"));
}

static int ask(int ch, uint32_t id, const char *req, int nfds, char *err, size_t en) {
    int pair[2];
    socketpair(AF_UNIX, SOCK_STREAM, 0, pair);
    int file = memfd_create("t", MFD_CLOEXEC);
    int fds[2] = { pair[0], file };
    int rc = doc_send(ch, FQ_FDROID, id, req, strlen(req), nfds ? fds : NULL, nfds);
    close(pair[0]);
    close(pair[1]);
    close(file);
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
    if (access(bin, X_OK)) { printf("fdroid-fetch-test: lord-fetch skipped: needs %s\n", bin); return; }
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
        "{}", "[0]", "not json", "{\"repo\":0,\"what\":\"entry\",\"path\":\"/entry.jar\"}",
        "{\"repo\":0,\"what\":\"entry\",\"path\":\"/entry.jar\",\"max\":100,\"host\":\"evil.example\"}",
        "{\"repo\":3,\"what\":\"entry\",\"path\":\"/entry.jar\",\"max\":100}",
        "{\"repo\":-1,\"what\":\"entry\",\"path\":\"/entry.jar\",\"max\":100}",
        "{\"repo\":0.5,\"what\":\"entry\",\"path\":\"/entry.jar\",\"max\":100}",
        "{\"repo\":\"0\",\"what\":\"entry\",\"path\":\"/entry.jar\",\"max\":100}",
        "{\"repo\":0,\"what\":\"other\",\"path\":\"/entry.jar\",\"max\":100}",
        "{\"repo\":0,\"what\":\"entry\",\"path\":\"/index-v2.json\",\"max\":100}",
        "{\"repo\":0,\"what\":\"entry\",\"path\":\"/entry.jar\",\"max\":1048577}",
        "{\"repo\":0,\"what\":\"file\",\"path\":\"/../etc/passwd\",\"max\":100}",
        "{\"repo\":0,\"what\":\"file\",\"path\":\"//evil.example/a.apk\",\"max\":100}",
        "{\"repo\":0,\"what\":\"file\",\"path\":\"/a.png\",\"max\":8388609}",
        "{\"repo\":0,\"what\":\"file\",\"path\":\"/a.apk\",\"max\":2147483649}",
        "{\"repo\":0,\"what\":\"file\",\"path\":\"/a.apk\",\"max\":0}",
        "{\"repo\":0,\"what\":\"file\",\"path\":\"/a.apk\",\"max\":1.5}",
        NULL };
    char err[32];
    for (int i = 0; bad[i]; i++) {
        int op = ask(sv[0], (uint32_t)i + 1, bad[i], 2, err, sizeof err);
        CHECK(op == FR_ERR && !strcmp(err, "bad-request"));
        if (op != FR_ERR || strcmp(err, "bad-request")) fprintf(stderr, "  not refused: %s (%d %s)\n", bad[i], op, err);
    }
    const char *good = "{\"repo\":0,\"what\":\"entry\",\"path\":\"/entry.jar\",\"max\":100}";
    CHECK(ask(sv[0], 50, good, 1, err, sizeof err) == FR_ERR && !strcmp(err, "bad-request"));      /* one descriptor, not two */
    CHECK(ask(sv[0], 51, good, 0, err, sizeof err) == FR_ERR && !strcmp(err, "bad-request"));
    CHECK(ask(sv[0], 52, good, 2, err, sizeof err) == FR_ERR && !strcmp(err, "tls"));               /* a peer without TLS */
    doc_send(sv[0], FQ_END, 0, "{}", 2, NULL, 0);
    int stt;
    waitpid(p, &stt, 0);
    CHECK(WIFEXITED(stt) && WEXITSTATUS(stt) == 0);
    close(sv[0]);
    printf("fdroid-fetch-test: lord-fetch refuses bad FQ_FDROID requests and a peer without TLS: ok\n");
}

int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    unsetenv("LORDOS_SESSIOND");
    test_rules();
    test_exchange();
    test_helper(argc > 1 ? argv[1] : "build/lord-fetch");
    printf("fdroid-fetch-test: %d/%d ok\n", checks - fails, checks);
    return fails ? 1 : 0;
}
