/* acomm_fetch_test.c — lord-fetch's FQ_ACOMM job (the Store's "Comerciales" origin; src/fetch/acget.c, acxchg.c, fetch.c),
 * no network:
 *  1. the exchange (acg_exchange) over a plain socket to a stand-in server: the request line and Host from the request
 *     only, a rule applied to the body (only the capture comes back) or to a 3xx's Location (no body read), "nomatch",
 *     the page cap, the APK streamed into the file (Content-Length, chunked, until close) with its cap, a github.com
 *     302 passed on (and refused from any other host, or as another 3xx), a 3xx refused for list/head, the headers-only
 *     check (Content-Length, Last-Modified, ETag; the body never read), a file that isn't empty, a bad status;
 *  2. build/lord-fetch itself: the FQ_ACOMM requests it must refuse (extra keys, another kind, a host or path outside the
 *     grammar, a regex outside the dialect, caps, the wrong number of descriptors) and a peer that doesn't speak TLS.
 *   build/acomm-fetch-test [path to build/lord-fetch] (run from server/) */
#include "../src/fetch/acget.h"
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

typedef struct { int fd; const char *answer; char request[4096]; size_t rlen; } Srv;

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

static char body[1 << 16];
static size_t body_n;

static int exchange(const AcgReq *r, const char *answer, int prefill, AcgResult *res, char *err, Srv *s) {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv)) return -2;
    memset(s, 0, sizeof *s);
    s->fd = sv[1];
    s->answer = answer;
    pthread_t th;
    pthread_create(&th, NULL, serve, s);
    int file = r->what == ACG_LIST || r->what == ACG_SIG || r->what == ACG_APK;
    int out = file ? memfd_create("t", MFD_CLOEXEC) : -1;
    if (prefill && out >= 0 && write(out, "x", 1) != 1) return -2;
    Conn *c = conn_new(sv[0], r->host[0] ? r->host : "x", 5000);
    err[0] = 0;
    int rc = acg_exchange(c, r, out, res, err, 24);
    conn_close(c);
    pthread_join(th, NULL);
    close(sv[1]);
    body_n = 0;
    body[0] = 0;
    if (out >= 0) {
        ssize_t k = pread(out, body, sizeof body - 1, 0);
        body_n = k > 0 ? (size_t)k : 0;
        body[body_n] = 0;
        close(out);
    }
    return rc;
}

static AcgReq page(const char *host, const char *path, int source, const char *re, const char *cap1, uint64_t max) {
    AcgReq r = { .what = ACG_PAGE, .source = source, .max = max };
    snprintf(r.host, sizeof r.host, "%s", host);
    snprintf(r.path, sizeof r.path, "%s", path);
    snprintf(r.regex, sizeof r.regex, "%s", re);
    snprintf(r.cap1, sizeof r.cap1, "%s", cap1);
    return r;
}
static AcgReq of(int what, const char *host, const char *path, uint64_t max) {
    AcgReq r = { .what = what, .max = max };
    snprintf(r.host, sizeof r.host, "%s", host);
    snprintf(r.path, sizeof r.path, "%s", path);
    return r;
}

static void test_exchange(void) {
    Srv s;
    AcgResult res;
    char err[32];
    const char *SIG = "\"url\": \"https://updates\\.example\\.org/a-([0-9]{1,3}\\.[0-9]{1,3})\\.apk\"";
    AcgReq r = page("updates.example.org", "/android/latest.json", 0, SIG, "", 4096);
    int rc = exchange(&r, "HTTP/1.1 200 OK\r\nContent-Length: 70\r\n\r\n{\"url\": \"https://updates.example.org/a-8.37.apk\", \"secret\": \"page text\"}xx", 0, &res, err, &s);
    CHECK(rc == 0 && !strcmp(res.capture, "8.37"));
    CHECK(!strncmp(s.request, "GET /android/latest.json HTTP/1.1\r\nHost: updates.example.org\r\n", 61));
    CHECK(!strstr(s.request, "Cookie") && strstr(s.request, "User-Agent: Mozilla/5.0 (X11; Linux x86_64)\r\n"));
    rc = exchange(&r, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n10\r\n\"url\": \"https://\r\n24\r\nupdates.example.org/a-1.2.apk\" more\r\n0\r\n\r\n", 0, &res, err, &s);
    CHECK(rc == 0 && !strcmp(res.capture, "1.2"));
    rc = exchange(&r, "HTTP/1.1 200 OK\r\n\r\nnothing to see", 0, &res, err, &s);
    CHECK(rc == -1 && !strcmp(err, "nomatch"));
    r.max = 16;
    rc = exchange(&r, "HTTP/1.1 200 OK\r\nContent-Length: 70\r\n\r\n{\"url\": \"https://updates.example.org/a-8.37.apk\"}", 0, &res, err, &s);
    CHECK(rc == -1 && !strcmp(err, "big"));
    rc = exchange(&r, "HTTP/1.1 200 OK\r\n\r\n{\"url\": \"https://updates.example.org/a-8.37.apk\"}", 0, &res, err, &s);
    CHECK(rc == -1 && !strcmp(err, "big"));
    r.max = 4096;
    rc = exchange(&r, "HTTP/1.1 302 Found\r\nLocation: https://evil.example/\r\n\r\n", 0, &res, err, &s);
    CHECK(rc == -1 && !strcmp(err, "redirect"));
    rc = exchange(&r, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n", 0, &res, err, &s);
    CHECK(rc == -1 && !strcmp(err, "status") && res.status == 404);
    /* a capture outside the charset is no capture */
    AcgReq wide = page("updates.example.org", "/x", 0, "v=\"([a-z/.]{1,20})\"", "", 4096);
    rc = exchange(&wide, "HTTP/1.1 200 OK\r\n\r\nv=\"a/../b\"", 0, &res, err, &s);
    CHECK(rc == -1 && !strcmp(err, "nomatch"));
    /* the Location of a 3xx (no body read) */
    AcgReq loc = page("mullvad.example.net", "/apk/latest", 1, "^https://cdn\\.example\\.net/r/([0-9]{4}\\.[0-9]{1,2})/M-\\1\\.apk$", "", 65536);
    rc = exchange(&loc, "HTTP/1.1 302 Found\r\nLocation: https://cdn.example.net/r/2025.14/M-2025.14.apk\r\nContent-Length: 5\r\n\r\nhello", 0, &res, err, &s);
    CHECK(rc == 0 && !strcmp(res.capture, "2025.14"));
    rc = exchange(&loc, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok", 0, &res, err, &s);
    CHECK(rc == -1 && !strcmp(err, "status"));
    rc = exchange(&loc, "HTTP/1.1 302 Found\r\nLocation: https://cdn.example.net/r/2025.14/M-2025.15.apk\r\n\r\n", 0, &res, err, &s);
    CHECK(rc == -1 && !strcmp(err, "nomatch"));
    rc = exchange(&loc, "HTTP/1.1 302 Found\r\nLocation: https://a/\r\nLocation: https://b/\r\n\r\n", 0, &res, err, &s);
    CHECK(rc == -1 && !strcmp(err, "http"));
    /* step 2: {{1}} is the first capture, literally */
    AcgReq st2 = page("github.com", "/O/r/releases/expanded_assets/7.1(2)", 0, "href=\"/O/r/releases/download/{{1}}/(M-[0-9._]{1,12}\\.apk)\"", "7.1(2)", 262144);
    rc = exchange(&st2, "HTTP/1.1 200 OK\r\n\r\n<a href=\"/O/r/releases/download/7.1X2Y/M-0.apk\"><a href=\"/O/r/releases/download/7.1(2)/M-7.1_2.apk\">", 0, &res, err, &s);
    CHECK(rc == 0 && !strcmp(res.capture, "M-7.1_2.apk"));
    /* the APK into the file */
    AcgReq apk = of(ACG_APK, "updates.example.org", "/a.apk", 1000);
    rc = exchange(&apk, "HTTP/1.1 200 OK\r\nContent-Length: 6\r\nLast-Modified: Mon, 07 Dec 2026 10:00:00 GMT\r\nETag: \"abc\"\r\n\r\nPK\x03\x04zz", 0, &res, err, &s);
    CHECK(rc == 0 && body_n == 6 && res.bytes == 6 && res.length == 6 && !strcmp(res.modified, "Mon, 07 Dec 2026 10:00:00 GMT") && !strcmp(res.etag, "\"abc\""));
    rc = exchange(&apk, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n2\r\nde\r\n0\r\n\r\n", 0, &res, err, &s);
    CHECK(rc == 0 && body_n == 5 && !strcmp(body, "abcde"));
    rc = exchange(&apk, "HTTP/1.1 200 OK\r\n\r\nuntil close", 0, &res, err, &s);
    CHECK(rc == 0 && !strcmp(body, "until close"));
    apk.max = 4;
    rc = exchange(&apk, "HTTP/1.1 200 OK\r\nContent-Length: 6\r\n\r\nabcdef", 0, &res, err, &s);
    CHECK(rc == -1 && !strcmp(err, "big") && body_n == 0);
    rc = exchange(&apk, "HTTP/1.1 200 OK\r\n\r\nabcdef", 0, &res, err, &s);
    CHECK(rc == -1 && !strcmp(err, "big"));
    apk.max = 1000;
    rc = exchange(&apk, "HTTP/1.1 200 OK\r\nContent-Length: 1\r\n\r\nx", 1, &res, err, &s);
    CHECK(rc == -1 && !strcmp(err, "bad-request") && !s.rlen);                     /* a file that isn't empty */
    rc = exchange(&apk, "HTTP/1.1 302 Found\r\nLocation: https://objects.githubusercontent.com/x\r\n\r\n", 0, &res, err, &s);
    CHECK(rc == -1 && !strcmp(err, "redirect"));                                    /* only from github.com */
    AcgReq gh = of(ACG_APK, "github.com", "/O/r/releases/download/v1/a.apk", 1000);
    rc = exchange(&gh, "HTTP/1.1 302 Found\r\nLocation: https://release-assets.githubusercontent.com/a?sig=1\r\n\r\n", 0, &res, err, &s);
    CHECK(rc == 1 && !strcmp(res.location, "https://release-assets.githubusercontent.com/a?sig=1") && body_n == 0);
    rc = exchange(&gh, "HTTP/1.1 301 Moved\r\nLocation: https://release-assets.githubusercontent.com/a\r\n\r\n", 0, &res, err, &s);
    CHECK(rc == -1 && !strcmp(err, "redirect"));                                    /* exactly a 302 */
    AcgReq asset = of(ACG_APK, "release-assets.githubusercontent.com", "/a?sig=1&x=%2F", 1000);
    rc = exchange(&asset, "HTTP/1.1 302 Found\r\nLocation: https://elsewhere.example/\r\n\r\n", 0, &res, err, &s);
    CHECK(rc == -1 && !strcmp(err, "redirect"));                                    /* never a second hop */
    rc = exchange(&asset, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok", 0, &res, err, &s);
    CHECK(rc == 0 && !strcmp(body, "ok") && strstr(s.request, "GET /a?sig=1&x=%2F HTTP/1.1\r\nHost: release-assets.githubusercontent.com\r\n"));
    /* the headers only */
    AcgReq head = of(ACG_HEAD, "www.example.com", "/android/current/App.apk", 0);
    rc = exchange(&head, "HTTP/1.1 200 OK\r\nContent-Length: 168748407\r\nLast-Modified: Tue, 08 Dec 2026 01:02:03 GMT\r\n\r\nPK... never read", 0, &res, err, &s);
    CHECK(rc == 0 && res.length == 168748407 && !strcmp(res.modified, "Tue, 08 Dec 2026 01:02:03 GMT") && !res.etag[0] && body_n == 0);
    CHECK(!strncmp(s.request, "GET /android/current/App.apk HTTP/1.1\r\n", 39));
    rc = exchange(&head, "HTTP/1.1 302 Found\r\nLocation: https://cdn.example/x\r\n\r\n", 0, &res, err, &s);
    CHECK(rc == -1 && !strcmp(err, "redirect"));
    rc = exchange(&head, "HTTP/1.1 200 OK\r\nLast-Modified: bad\x01value\r\n\r\n", 0, &res, err, &s);
    CHECK(rc == 0 && res.length == -1 && !res.modified[0]);
    /* the list's fixed address */
    AcgReq ls = { .what = ACG_LIST };
    snprintf(ls.arch, sizeof ls.arch, "amd64");
    rc = exchange(&ls, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\n{}", 0, &res, err, &s);
    CHECK(rc == 0 && !strcmp(body, "{}") && !strncmp(s.request, "GET /android/commercial-amd64.json HTTP/1.1\r\nHost: lordos.org\r\n", 61));
    rc = exchange(&ls, "HTTP/1.1 301 Moved\r\nLocation: https://www.lordos.org/x\r\n\r\n", 0, &res, err, &s);
    CHECK(rc == -1 && !strcmp(err, "redirect"));
    /* requests refused before anything is sent */
    AcgReq badp = page("updates.example.org", "/../x", 0, SIG, "", 4096);
    rc = exchange(&badp, "HTTP/1.1 200 OK\r\n\r\n", 0, &res, err, &s);
    CHECK(rc == -1 && !strcmp(err, "bad-request") && !s.rlen);
    AcgReq badre = page("updates.example.org", "/x", 0, "a.(b)", "", 4096);
    rc = exchange(&badre, "HTTP/1.1 200 OK\r\n\r\n", 0, &res, err, &s);
    CHECK(rc == -1 && !strcmp(err, "bad-request") && !s.rlen);
}

static int ask(int ch, uint32_t id, const char *req, int nfds, char *err, size_t en) {
    int pair[2];
    socketpair(AF_UNIX, SOCK_STREAM, 0, pair);
    int file = memfd_create("t", MFD_CLOEXEC);
    int fds[2] = { pair[0], file };
    int rc = doc_send(ch, FQ_ACOMM, id, req, strlen(req), nfds ? fds : NULL, nfds);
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
    if (access(bin, X_OK)) { printf("acomm-fetch-test: lord-fetch skipped: needs %s\n", bin); return; }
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
    struct { const char *req; int nfds; } bad[] = {
        { "{}", 1 }, { "not json", 1 }, { "{\"what\":\"list\"}", 2 },
        { "{\"what\":\"list\",\"arch\":\"x86\"}", 2 },
        { "{\"what\":\"list\",\"arch\":\"amd64\",\"host\":\"evil.example\"}", 2 },
        { "{\"what\":\"list\",\"arch\":\"amd64\"}", 1 },                                       /* no file */
        { "{\"what\":\"head\",\"host\":\"a.example\",\"path\":\"/x\"}", 2 },                     /* a file for head */
        { "{\"what\":\"head\",\"host\":\"10.0.0.1\",\"path\":\"/x\"}", 1 },
        { "{\"what\":\"head\",\"host\":\"a.example:8443\",\"path\":\"/x\"}", 1 },
        { "{\"what\":\"head\",\"host\":\"a.example\",\"path\":\"/a/../x\"}", 1 },
        { "{\"what\":\"head\",\"host\":\"objects.githubusercontent.com\",\"path\":\"/x\"}", 1 },
        { "{\"what\":\"apk\",\"host\":\"a.example\",\"path\":\"/a.apk\",\"max\":2147483649}", 2 },
        { "{\"what\":\"apk\",\"host\":\"a.example\",\"path\":\"/a.apk\",\"max\":0}", 2 },
        { "{\"what\":\"apk\",\"host\":\"a.example\",\"path\":\"/a.apk?x=%2f..\",\"max\":10}", 2 },
        { "{\"what\":\"page\",\"host\":\"a.example\",\"path\":\"/x\",\"source\":\"body\",\"regex\":\"a+(b)\",\"cap1\":\"\",\"max\":10}", 1 },
        { "{\"what\":\"page\",\"host\":\"a.example\",\"path\":\"/x\",\"source\":\"body\",\"regex\":\"(b)\",\"cap1\":\"\",\"max\":1048577}", 1 },
        { "{\"what\":\"page\",\"host\":\"a.example\",\"path\":\"/x\",\"source\":\"head\",\"regex\":\"(b)\",\"cap1\":\"\",\"max\":10}", 1 },
        { "{\"what\":\"page\",\"host\":\"a.example\",\"path\":\"/x\",\"source\":\"body\",\"regex\":\"x{{1}}(b)\",\"cap1\":\"\",\"max\":10}", 1 },
        { "{\"what\":\"page\",\"host\":\"a.example\",\"path\":\"/x\",\"source\":\"body\",\"regex\":\"(b)\",\"cap1\":\"1\",\"max\":10}", 1 },
        { "{\"what\":\"page\",\"host\":\"a.example\",\"path\":\"/x\",\"source\":\"body\",\"regex\":\"(b)\",\"cap1\":\"\",\"max\":10,\"url\":\"x\"}", 1 },
        { "{\"what\":\"other\",\"host\":\"a.example\",\"path\":\"/x\"}", 1 },
        { NULL, 0 } };
    char err[32];
    for (int i = 0; bad[i].req; i++) {
        int op = ask(sv[0], (uint32_t)i + 1, bad[i].req, bad[i].nfds, err, sizeof err);
        CHECK(op == FR_ERR && !strcmp(err, "bad-request"));
        if (op != FR_ERR || strcmp(err, "bad-request")) fprintf(stderr, "  not refused: %s (%d %s)\n", bad[i].req, op, err);
    }
    CHECK(ask(sv[0], 60, "{\"what\":\"head\",\"host\":\"a.example\",\"path\":\"/x\"}", 1, err, sizeof err) == FR_ERR && !strcmp(err, "tls"));
    CHECK(ask(sv[0], 61, "{\"what\":\"list\",\"arch\":\"amd64\"}", 2, err, sizeof err) == FR_ERR && !strcmp(err, "tls"));
    doc_send(sv[0], FQ_END, 0, "{}", 2, NULL, 0);
    int stt;
    waitpid(p, &stt, 0);
    CHECK(WIFEXITED(stt) && WEXITSTATUS(stt) == 0);
    close(sv[0]);
    printf("acomm-fetch-test: lord-fetch refuses bad FQ_ACOMM requests and a peer without TLS: ok\n");
}

int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    unsetenv("LORDOS_SESSIOND");
    test_exchange();
    test_helper(argc > 1 ? argv[1] : "build/lord-fetch");
    printf("acomm-fetch-test: %d/%d ok\n", checks - fails, checks);
    return fails ? 1 : 0;
}
