/* oauthcbp.c — see oauthcbp.h. */
#include "oauthcbp.h"

#include <ctype.h>
#include <string.h>

static int hexv(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

/* percent-decodes [s, s+n) into out (cap); '+' is a space (form encoding). -1: bad escape, NUL, or too long */
static int pdecode(const char *s, size_t n, char *out, size_t cap) {
    size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        int c = (unsigned char)s[i];
        if (c == '%') {
            if (i + 2 >= n) return -1;
            int h = hexv((unsigned char)s[i + 1]), l = hexv((unsigned char)s[i + 2]);
            if (h < 0 || l < 0) return -1;
            c = h << 4 | l;
            i += 2;
        } else if (c == '+') c = ' ';
        if (!c || k + 1 >= cap) return -1;
        out[k++] = (char)c;
    }
    out[k] = 0;
    return 0;
}

/* what an authorization code may hold: printable ASCII without space, quotes, backslash, angle brackets or & */
static int code_ok(const char *s) {
    if (!*s) return 0;
    for (; *s; s++) { unsigned char c = (unsigned char)*s; if (c <= 0x20 || c >= 0x7f || strchr("\"'\\<>&", c)) return 0; }
    return 1;
}
static int state_ok(const char *s) {
    size_t n = strlen(s);
    if (n < 16 || n > OAUTHCB_STATE_MAX) return 0;
    for (; *s; s++) if (!isalnum((unsigned char)*s) && *s != '-' && *s != '_') return 0;
    return 1;
}
static int error_ok(const char *s) {
    if (!*s || strlen(s) > 64) return 0;
    for (; *s; s++) if (!(*s >= 'a' && *s <= 'z') && *s != '_') return 0;
    return 1;
}

int oauthcb_parse(const char *req, size_t len, CbResult *out) {
    memset(out, 0, sizeof *out);
    if (len > OAUTHCB_REQ_MAX) return CB_BAD;
    if (memchr(req, 0, len)) return CB_BAD;
    /* the end of the headers */
    const char *end = NULL;
    for (size_t i = 0; i + 3 < len; i++) if (req[i] == '\r' && req[i + 1] == '\n' && req[i + 2] == '\r' && req[i + 3] == '\n') { end = req + i; break; }
    if (!end) {
        /* not a GET at all, already: no need to wait for more */
        if (len >= 4 && memcmp(req, "GET ", 4)) return CB_BAD;
        if (len < 4 && memcmp(req, "GET ", len)) return CB_BAD;
        return len >= OAUTHCB_REQ_MAX ? CB_BAD : CB_MORE;
    }
    if (len < 4 || memcmp(req, "GET ", 4)) return CB_BAD;
    const char *le = memchr(req, '\r', (size_t)(end - req) + 1);
    if (!le || le[1] != '\n') return CB_BAD;
    /* "GET <target> HTTP/1.x" */
    const char *tgt = req + 4, *sp = memchr(tgt, ' ', (size_t)(le - tgt));
    if (!sp || sp == tgt) return CB_BAD;
    size_t vl = (size_t)(le - sp - 1);
    if (!(vl == 8 && (!memcmp(sp + 1, "HTTP/1.1", 8) || !memcmp(sp + 1, "HTTP/1.0", 8)))) return CB_BAD;
    for (const char *p = tgt; p < sp; p++) if ((unsigned char)*p <= 0x20 || (unsigned char)*p >= 0x7f) return CB_BAD;
    /* the headers: "Name: value" lines, at most OAUTHCB_HEADERS, no bare CR or LF, no control bytes but tab */
    int nh = 0;
    for (const char *h = le + 2; h < end + 2; ) {
        const char *e = h;
        while (e < end && *e != '\r') e++;
        if (e == h) break;
        if (e[0] != '\r' || e[1] != '\n') return CB_BAD;
        if (++nh > OAUTHCB_HEADERS) return CB_BAD;
        const char *colon = memchr(h, ':', (size_t)(e - h));
        if (!colon || colon == h) return CB_BAD;
        for (const char *p = h; p < e; p++) { unsigned char c = (unsigned char)*p; if ((c < 0x20 && c != '\t') || c == 0x7f || c == '\n') return CB_BAD; }
        for (const char *p = h; p < colon; p++) if (*p == ' ' || *p == '\t') return CB_BAD;
        h = e + 2;
    }
    /* the path: "/" only */
    const char *q = memchr(tgt, '?', (size_t)(sp - tgt));
    size_t pl = (size_t)((q ? q : sp) - tgt);
    if (pl != 1 || tgt[0] != '/') return CB_NOTFOUND;
    if (!q) return CB_BAD;
    int seen_code = 0, seen_state = 0, seen_error = 0, seen_desc = 0, n = 0;
    char desc[512] = "";
    for (const char *p = q + 1; p < sp; ) {
        const char *amp = memchr(p, '&', (size_t)(sp - p));
        const char *pe = amp ? amp : sp;
        if (pe == p) { p = pe + 1; continue; }                 /* "&&" */
        if (++n > OAUTHCB_PARAMS) return CB_BAD;
        const char *eq = memchr(p, '=', (size_t)(pe - p));
        const char *ke = eq ? eq : pe;
        char key[32];
        if (pdecode(p, (size_t)(ke - p), key, sizeof key)) { p = pe + (amp ? 1 : 0); if (!amp) break; continue; }   /* a long unknown key */
        const char *v = eq ? eq + 1 : pe;
        size_t vn = (size_t)(pe - v);
        if (!strcmp(key, "code")) {
            if (seen_code++ || pdecode(v, vn, out->code, sizeof out->code) || !code_ok(out->code)) return CB_BAD;
        } else if (!strcmp(key, "state")) {
            if (seen_state++ || pdecode(v, vn, out->state, sizeof out->state) || !state_ok(out->state)) return CB_BAD;
        } else if (!strcmp(key, "error")) {
            if (seen_error++ || pdecode(v, vn, out->error, sizeof out->error) || !error_ok(out->error)) return CB_BAD;
        } else if (!strcmp(key, "error_description")) {
            if (seen_desc++) return CB_BAD;
            if (pdecode(v, vn, desc, sizeof desc)) desc[0] = 0;  /* only a code is read from it */
        }
        if (!amp) break;
        p = amp + 1;
    }
    if (!seen_state) return CB_BAD;
    if (seen_error) {
        out->code[0] = 0;
        const char *a = strstr(desc, "AADSTS");
        if (a) {
            size_t k = 6;
            memcpy(out->aadsts, "AADSTS", 6);
            for (a += 6; isdigit((unsigned char)*a) && k < sizeof out->aadsts - 1; a++) out->aadsts[k++] = *a;
            out->aadsts[k] = 0;
            if (k == 6) out->aadsts[0] = 0;
        }
        return CB_ERROR;
    }
    return seen_code ? CB_CODE : CB_BAD;
}
