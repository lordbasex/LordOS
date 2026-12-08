/* fdxchg.c — lord-fetch's FQ_FDROID exchange on a connection that is up (see fdget.h): one GET, the body streamed into
 * the file lord-server gave, with the cap checked as it comes (Content-Length, chunked, or until the server closes). */
#include "fdget.h"
#include "../mail/http.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define FDG_DEADLINE_S (3 * 3600)           /* the whole exchange; every read also has the connection's own timeout */

static int fail(char *err, size_t n, const char *code) { snprintf(err, n, "%s", code); return -1; }

static long long now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (long long)t.tv_sec; }

static int put(int fd, const char *p, size_t n) {
    while (n) {
        ssize_t w = write(fd, p, n);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return -1;
        p += w;
        n -= (size_t)w;
    }
    return 0;
}

/* the header's value when line is "<name>: value\r\n" (case-insensitive name), trimmed, into out; 1 found */
static int header(const char *line, const char *name, char *out, size_t cap) {
    size_t nl = strlen(name);
    if (strncasecmp(line, name, nl) || line[nl] != ':') return 0;
    const char *v = line + nl + 1;
    while (*v == ' ' || *v == '\t') v++;
    size_t k = strcspn(v, "\r\n");
    while (k && (v[k - 1] == ' ' || v[k - 1] == '\t')) k--;
    if (k >= cap) k = cap - 1;
    memcpy(out, v, k);
    out[k] = 0;
    return 1;
}

/* up to want bytes of the body → out; 0, -1 (connection), -2 (write) */
static int copy_body(Conn *c, int out, uint64_t want, uint64_t *done, long long end) {
    char buf[65536];
    while (want) {
        if (now_s() > end) return -1;
        size_t k = want < sizeof buf ? (size_t)want : sizeof buf;
        ssize_t r = conn_read_some(c, buf, k);
        if (r <= 0) return -1;
        if (put(out, buf, (size_t)r)) return -2;
        want -= (uint64_t)r;
        *done += (uint64_t)r;
    }
    return 0;
}

int fdg_exchange(Conn *c, int repo, int what, const char *path, uint64_t max, int out, uint64_t *bytes, int *status,
                 char *err, size_t errlen) {
    *bytes = 0;
    *status = 0;
    char up[FDG_URLPATH_MAX];
    struct stat st;
    if (!fdg_request_ok(repo, what, path, max) || fdg_url_path(repo, path, up, sizeof up) ||
        fstat(out, &st) || !S_ISREG(st.st_mode) || st.st_size != 0) return fail(err, errlen, "bad-request");
    long long end = now_s() + FDG_DEADLINE_S;
    if (conn_printf(c, "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: LordOS\r\nAccept: */*\r\nAccept-Encoding: identity\r\n"
                       "Connection: close\r\n\r\n", up, fdg_host(repo))) return fail(err, errlen, "http");
    size_t ll;
    char *line = conn_line(c, &ll, 8192);
    if (!line) return fail(err, errlen, "http");
    int maj = 0, mn = 0, code = 0;
    int ok = sscanf(line, "HTTP/%d.%d %d", &maj, &mn, &code) == 3;
    free(line);
    if (!ok || code < 100 || code > 999) return fail(err, errlen, "http");
    *status = code;
    long long clen = -1;
    int chunked = 0, done = 0;
    size_t total = 0;
    for (int n = 0; n < 200 && !done; n++) {
        line = conn_line(c, &ll, 16384);
        if (!line) return fail(err, errlen, "http");
        total += ll;
        if (total > 64 * 1024) { free(line); return fail(err, errlen, "http"); }
        if (!strcmp(line, "\r\n") || !strcmp(line, "\n")) { free(line); done = 1; break; }
        char v[64];
        if (header(line, "Content-Length", v, sizeof v)) {
            unsigned long long cl;
            if (http_content_length(v, &cl) || cl > (unsigned long long)LLONG_MAX) { free(line); return fail(err, errlen, "http"); }
            clen = (long long)cl;
        }
        if (header(line, "Transfer-Encoding", v, sizeof v)) {
            if (strcasecmp(v, "chunked")) { free(line); return fail(err, errlen, "http"); }   /* nothing but plain chunks */
            chunked = 1;
        }
        free(line);
    }
    if (!done) return fail(err, errlen, "http");
    if (code >= 300 && code < 400) return fail(err, errlen, "redirect");
    if (code != 200) return fail(err, errlen, "status");
    int rc = 0;
    if (chunked) {
        for (;;) {
            line = conn_line(c, &ll, 1024);
            if (!line) return fail(err, errlen, "http");
            unsigned long long sz;
            int bad = http_chunk_size(line, &sz);
            free(line);
            if (bad) return fail(err, errlen, "http");
            if (sz == 0) break;                         /* trailers are not read: the connection closes */
            if (sz > max || *bytes > max - sz) return fail(err, errlen, "big");
            if ((rc = copy_body(c, out, sz, bytes, end))) break;
            line = conn_line(c, &ll, 16);
            int crlf = line && (!strcmp(line, "\r\n") || !strcmp(line, "\n"));
            free(line);
            if (!crlf) return fail(err, errlen, "http");
        }
    } else if (clen >= 0) {
        if ((unsigned long long)clen > max) return fail(err, errlen, "big");
        rc = copy_body(c, out, (uint64_t)clen, bytes, end);
    } else {
        char buf[65536];
        for (;;) {
            if (now_s() > end) { rc = -1; break; }
            ssize_t r = conn_read_some(c, buf, sizeof buf);
            if (r <= 0) break;
            if ((uint64_t)r > max || *bytes > max - (uint64_t)r) return fail(err, errlen, "big");
            if (put(out, buf, (size_t)r)) { rc = -2; break; }
            *bytes += (uint64_t)r;
        }
    }
    if (rc == -2) return fail(err, errlen, "write");
    if (rc) return fail(err, errlen, "http");
    return 0;
}
