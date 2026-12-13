/* acxchg.c — lord-fetch's FQ_ACOMM exchange on a connection that is up (see acget.h): one GET; the body streamed into the
 * file lord-server gave (list, sig, apk) or read into memory and matched (page), the Location header matched (page from
 * a 3xx), or only the headers read (head). Caps checked as the bytes come. */
#include "acget.h"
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

#define ACG_DEADLINE_S (3 * 3600)
/* a fixed, generic browser-like User-Agent: some vendors' servers answer 400 to a bare one (LordOS-bridge's list check of
 * 2026-12-13); it names no person, version or machine and is the same for everyone */
#define ACG_USER_AGENT "Mozilla/5.0 (X11; Linux x86_64)"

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

/* the header's value when line is "<name>: value\r\n" (case-insensitive name), trimmed, into out (≤ cap-1 bytes; a longer
 * value is refused); 1 found, 0 another header, -1 too long */
static int header(const char *line, const char *name, char *out, size_t cap) {
    size_t nl = strlen(name);
    if (strncasecmp(line, name, nl) || line[nl] != ':') return 0;
    const char *v = line + nl + 1;
    while (*v == ' ' || *v == '\t') v++;
    size_t k = strcspn(v, "\r\n");
    while (k && (v[k - 1] == ' ' || v[k - 1] == '\t')) k--;
    if (k >= cap) return -1;
    memcpy(out, v, k);
    out[k] = 0;
    return 1;
}

/* where the body goes: a file (fd ≥ 0) or a buffer of at most cap bytes */
typedef struct { int fd; char *buf; size_t len, cap; } Sink;

static int sink_put(Sink *s, const char *p, size_t n) {
    if (s->fd >= 0) return put(s->fd, p, n) ? -2 : 0;
    if (n > s->cap - s->len) return -3;
    memcpy(s->buf + s->len, p, n);
    s->len += n;
    return 0;
}

/* up to want bytes of the body → s; 0, -1 (connection), -2 (write), -3 (too big for the buffer) */
static int copy_body(Conn *c, Sink *s, uint64_t want, uint64_t *done, long long end) {
    char buf[65536];
    while (want) {
        if (now_s() > end) return -1;
        size_t k = want < sizeof buf ? (size_t)want : sizeof buf;
        ssize_t r = conn_read_some(c, buf, k);
        if (r <= 0) return -1;
        int e = sink_put(s, buf, (size_t)r);
        if (e) return e;
        want -= (uint64_t)r;
        *done += (uint64_t)r;
    }
    return 0;
}

int acg_exchange(Conn *c, const AcgReq *rq, int out, AcgResult *res, char *err, size_t errlen) {
    memset(res, 0, sizeof *res);
    res->length = -1;
    AcgReq r = *rq;
    if (!acg_request_ok(&r)) return fail(err, errlen, "bad-request");
    int to_file = r.what == ACG_LIST || r.what == ACG_SIG || r.what == ACG_APK;
    if (to_file) {
        struct stat st;
        if (out < 0 || fstat(out, &st) || !S_ISREG(st.st_mode) || st.st_size != 0) return fail(err, errlen, "bad-request");
    }
    AcRe re;
    if (r.what == ACG_PAGE && ac_re_compile(r.regex, strstr(r.regex, "{{1}}") != NULL, &re, NULL, 0)) return fail(err, errlen, "bad-request");
    long long end = now_s() + ACG_DEADLINE_S;
    if (conn_printf(c, "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: " ACG_USER_AGENT "\r\nAccept: */*\r\nAccept-Encoding: identity\r\n"
                       "Connection: close\r\n\r\n", r.path, r.host)) return fail(err, errlen, "http");
    size_t ll;
    char *line = conn_line(c, &ll, 8192);
    if (!line) return fail(err, errlen, "http");
    int maj = 0, mn = 0, code = 0;
    int ok = sscanf(line, "HTTP/%d.%d %d", &maj, &mn, &code) == 3;
    free(line);
    if (!ok || code < 100 || code > 999) return fail(err, errlen, "http");
    res->status = code;
    long long clen = -1;
    int chunked = 0, done = 0, have_loc = 0;
    size_t total = 0;
    char modified[256] = "", etag[512] = "";
    for (int n = 0; n < 200 && !done; n++) {
        line = conn_line(c, &ll, 16384);
        if (!line) return fail(err, errlen, "http");
        total += ll;
        if (total > 64 * 1024) { free(line); return fail(err, errlen, "http"); }
        if (!strcmp(line, "\r\n") || !strcmp(line, "\n")) { free(line); done = 1; break; }
        char v[64];
        int h;
        if ((h = header(line, "Content-Length", v, sizeof v))) {
            unsigned long long cl;
            if (h < 0 || clen >= 0 || http_content_length(v, &cl) || cl > (unsigned long long)LLONG_MAX) { free(line); return fail(err, errlen, "http"); }
            clen = (long long)cl;
        } else if ((h = header(line, "Transfer-Encoding", v, sizeof v))) {
            if (h < 0 || strcasecmp(v, "chunked")) { free(line); return fail(err, errlen, "http"); }
            chunked = 1;
        } else if ((h = header(line, "Location", res->location, sizeof res->location))) {
            if (h < 0 || have_loc) { free(line); return fail(err, errlen, "http"); }    /* one Location, never a long one */
            have_loc = 1;
        } else if (header(line, "Last-Modified", modified, sizeof modified) < 0 || header(line, "ETag", etag, sizeof etag) < 0) {
            modified[0] = etag[0] = 0;
        }
        free(line);
    }
    if (!done) return fail(err, errlen, "http");
    acg_clean_header(modified, res->modified, sizeof res->modified);
    acg_clean_header(etag, res->etag, sizeof res->etag);
    res->length = clen;
    int redirect = code == 301 || code == 302 || code == 303 || code == 307 || code == 308;
    if (r.what == ACG_PAGE && r.source == 1) {
        /* the rule reads the Location header of a 3xx; the body isn't read */
        if (!redirect || !have_loc) return fail(err, errlen, redirect ? "http" : "status");
        size_t off, len;
        if (!ac_re_match(&re, res->location, strlen(res->location), r.cap1[0] ? r.cap1 : NULL, &off, &len) ||
            !ac_capture_ok(res->location + off, len)) return fail(err, errlen, "nomatch");
        memcpy(res->capture, res->location + off, len);
        res->capture[len] = 0;
        return 0;
    }
    if (redirect) {
        if (r.what == ACG_APK && code == 302 && have_loc && !strcmp(r.host, "github.com")) return 1;    /* lord-server decides */
        return fail(err, errlen, "redirect");
    }
    if (code != 200) return fail(err, errlen, "status");
    if (r.what == ACG_HEAD) return 0;                   /* the headers only; the connection is closed */
    Sink s = { .fd = to_file ? out : -1 };
    if (!to_file) {
        s.cap = (size_t)r.max;
        s.buf = malloc(s.cap + 1);
        if (!s.buf) return fail(err, errlen, "http");
    }
    int rc = 0;
    if (chunked) {
        for (;;) {
            line = conn_line(c, &ll, 1024);
            if (!line) { rc = -1; break; }
            unsigned long long sz;
            int bad = http_chunk_size(line, &sz);
            free(line);
            if (bad) { rc = -1; break; }
            if (sz == 0) break;
            if (sz > r.max || res->bytes > r.max - sz) { rc = -3; break; }
            if ((rc = copy_body(c, &s, sz, &res->bytes, end))) break;
            line = conn_line(c, &ll, 16);
            int crlf = line && (!strcmp(line, "\r\n") || !strcmp(line, "\n"));
            free(line);
            if (!crlf) { rc = -1; break; }
        }
    } else if (clen >= 0) {
        if ((unsigned long long)clen > r.max) rc = -3;
        else rc = copy_body(c, &s, (uint64_t)clen, &res->bytes, end);
    } else {
        char buf[65536];
        for (;;) {
            if (now_s() > end) { rc = -1; break; }
            ssize_t k = conn_read_some(c, buf, sizeof buf);
            if (k <= 0) break;
            if ((uint64_t)k > r.max || res->bytes > r.max - (uint64_t)k) { rc = -3; break; }
            if ((rc = sink_put(&s, buf, (size_t)k))) break;
            res->bytes += (uint64_t)k;
        }
    }
    if (rc) { free(s.buf); return fail(err, errlen, rc == -2 ? "write" : rc == -3 ? "big" : "http"); }
    if (r.what != ACG_PAGE) return 0;
    size_t off, len;
    int hit = ac_re_match(&re, s.buf, s.len, r.cap1[0] ? r.cap1 : NULL, &off, &len) && ac_capture_ok(s.buf + off, len);
    if (hit) { memcpy(res->capture, s.buf + off, len); res->capture[len] = 0; }
    free(s.buf);
    return hit ? 0 : fail(err, errlen, "nomatch");
}
