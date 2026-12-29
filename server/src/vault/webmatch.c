/* webmatch.c — see webmatch.h. */
#include "webmatch.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ---- names ---- */

static int is_digit(char c) { return c >= '0' && c <= '9'; }
static int host_char(char c) { return (c >= 'a' && c <= 'z') || is_digit(c) || c == '-' || c == '_'; }

/* four numbers with no zero in front, as browsers write them */
static int ipv4(const char *h) {
    for (int i = 0; i < 4; i++) {
        int v = 0, n = 0;
        if (*h == '0' && is_digit(h[1])) return 0;
        for (; is_digit(*h); h++) { v = v * 10 + (*h - '0'); if (++n > 3) return 0; }
        if (!n || v > 255 || *h != (i < 3 ? '.' : 0)) return 0;
        h++;
    }
    return 1;
}

/* a browser reads a name whose last label is a number (12, 0x7f) as an address: only the four plain ones are taken */
static int last_is_number(const char *h) {
    const char *l = strrchr(h, '.');
    l = l ? l + 1 : h;
    if (!*l) return 0;
    if (l[0] == '0' && l[1] == 'x') { for (l += 2; *l; l++) if (!is_digit(*l) && !(*l >= 'a' && *l <= 'f')) return 0; return 1; }
    for (; *l; l++) if (!is_digit(*l)) return 0;
    return 1;
}

/* a plain name or address, already in lower case and ASCII */
static int name_ok(WebAddr *a) {
    const char *h = a->host;
    size_t len = strlen(h), lab = 0;
    if (!len) return 0;
    if (h[0] == '[') {                                      /* [::1]: hexadecimal groups; its form isn't corrected, only compared */
        if (len < 4 || h[len - 1] != ']') return 0;
        int col = 0;
        for (size_t i = 1; i + 1 < len; i++) {
            if (h[i] == ':') col++;
            else if (!is_digit(h[i]) && !(h[i] >= 'a' && h[i] <= 'f')) return 0;
        }
        a->addr = 1;
        a->local = !strcmp(h, "[::1]");
        return col >= 2 && col <= 7 && len <= 41;
    }
    for (size_t i = 0; i <= len; i++) {
        if (h[i] == '.' || !h[i]) { if (!lab || lab > 63) return 0; lab = 0; continue; }    /* no empty label, so no dot at either end */
        if (!host_char(h[i])) return 0;
        lab++;
    }
    if (ipv4(h)) { a->addr = 1; a->local = !strncmp(h, "127.", 4); return 1; }
    if (last_is_number(h)) return 0;
    a->local = !strcmp(h, "localhost") || (len > 10 && !strcmp(h + len - 10, ".localhost"));
    return 1;
}

/* ":port" or nothing, up to its NUL */
static int port_of(const char *p, WebAddr *a) {
    int def = a->https ? 443 : 80, v = 0, n = 0;
    a->port = def;
    a->plain = 1;
    if (!*p) return 0;
    if (*p++ != ':') return -1;
    if (*p == '0' || !*p) return -1;
    for (; is_digit(*p); p++) { v = v * 10 + (*p - '0'); if (++n > 5) return -1; }
    if (*p || v < 1 || v > 65535) return -1;
    a->port = v;
    a->plain = v == def;
    return 0;
}

static size_t host_len(const char *s) {
    if (*s == '[') { const char *e = strchr(s, ']'); return e ? (size_t)(e - s) + 1 : 0; }
    return strcspn(s, ":");
}

int web_origin(const char *t, WebAddr *a) {
    memset(a, 0, sizeof *a);
    if (!t || strlen(t) >= WEB_ORIGIN) return -1;
    if (!strncmp(t, "https://", 8)) { a->https = 1; t += 8; }
    else if (!strncmp(t, "http://", 7)) t += 7;
    else return -1;
    size_t n = host_len(t);
    if (!n || n >= WEB_HOST) return -1;
    memcpy(a->host, t, n);
    if (!name_ok(a) || port_of(t + n, a)) return -1;
    if (t[n] && a->plain) return -1;                        /* a browser never writes the port it is anyway */
    return a->https || a->local ? 0 : -1;
}

/* ---- xn-- (RFC 3492) ---- */

static int utf8(const char *s, size_t n, uint32_t *cp) {
    const uint8_t *b = (const uint8_t *)s;
    int k = b[0] < 0x80 ? 1 : (b[0] & 0xe0) == 0xc0 ? 2 : (b[0] & 0xf0) == 0xe0 ? 3 : (b[0] & 0xf8) == 0xf0 ? 4 : 0;
    if (!k || (size_t)k > n) return 0;
    uint32_t v = k == 1 ? b[0] : b[0] & (0x7f >> k);
    for (int i = 1; i < k; i++) { if ((b[i] & 0xc0) != 0x80) return 0; v = v << 6 | (b[i] & 0x3f); }
    static const uint32_t least[5] = { 0, 0, 0x80, 0x800, 0x10000 };
    if (v < least[k] || v > 0x10ffff || (v >= 0xd800 && v < 0xe000)) return 0;
    *cp = v;
    return k;
}

static uint32_t adapt(uint32_t d, uint32_t pts, int first) {
    uint32_t k = 0;
    d = first ? d / 700 : d / 2;
    for (d += d / pts; d > 455; k += 36) d /= 35;
    return k + 36 * d / (d + 38);
}

int web_puny(const char *s, size_t len, char *out, size_t cap) {
    uint32_t cp[64];
    int n = 0, ascii = 1;
    size_t o = 0;
    for (size_t i = 0; i < len;) {
        int k = n < 64 ? utf8(s + i, len - i, &cp[n]) : 0;
        if (!k) return -1;
        if (cp[n] >= 0x80) ascii = 0;
        n++;
        i += (size_t)k;
    }
    if (!n) return -1;
#define PUT(c) do { if (o + 1 >= cap) return -1; out[o++] = (char)(c); } while (0)
    if (!ascii) { PUT('x'); PUT('n'); PUT('-'); PUT('-'); }
    int b = 0;
    for (int i = 0; i < n; i++) if (cp[i] < 0x80) { PUT(cp[i]); b++; }
    if (!ascii) {
        if (b) PUT('-');
        uint32_t c = 128, delta = 0, bias = 72;
        for (int h = b, first = 1; h < n; delta++, c++) {
            uint32_t m = 0xffffffff;
            for (int i = 0; i < n; i++) if (cp[i] >= c && cp[i] < m) m = cp[i];
            if (m - c > (0xffffffffu - delta) / (uint32_t)(h + 1)) return -1;
            delta += (m - c) * (uint32_t)(h + 1);
            c = m;
            for (int i = 0; i < n; i++) {
                if (cp[i] < c) delta++;
                if (cp[i] != c) continue;
                uint32_t q = delta;
                for (uint32_t k = 36;; k += 36) {
                    uint32_t t = k <= bias ? 1 : k >= bias + 26 ? 26 : k - bias;
                    if (q < t) break;
                    uint32_t d = t + (q - t) % (36 - t);
                    PUT(d < 26 ? 'a' + d : '0' + d - 26);
                    q = (q - t) / (36 - t);
                }
                PUT(q < 26 ? 'a' + q : '0' + q - 26);
                bias = adapt(delta, (uint32_t)++h, first);
                first = 0;
                delta = 0;
            }
        }
    }
#undef PUT
    out[o] = 0;
    return (int)o;
}

int web_saved(const char *t, WebAddr *a) {
    char in[WEB_HOST + 16];
    memset(a, 0, sizeof *a);
    if (!t || strlen(t) > 2048) return -1;
    while (*t == ' ') t++;
    size_t len = strlen(t);
    while (len && t[len - 1] == ' ') len--;
    for (size_t i = 0; i < len; i++) if ((uint8_t)t[i] <= 0x20 || t[i] == '\\' || t[i] == 0x7f) return -1;
    size_t s = strcspn(t, ":/?#");
    a->https = 1;
    if (s < len && !strncmp(t + s, "://", 3)) {
        if (s == 5 && !strncasecmp(t, "https", 5)) a->https = 1;
        else if (s == 4 && !strncasecmp(t, "http", 4)) a->https = 0;
        else return -1;
        t += s + 3;
        len -= s + 3;
    } else if (s < len && t[s] == ':' && !(s + 1 < len && is_digit(t[s + 1])) && t[0] != '[') return -1;     /* mailto:, javascript: */
    size_t n = 0;
    while (n < len && !strchr("/?#", t[n])) n++;
    if (!n || n >= sizeof in) return -1;
    memcpy(in, t, n);
    in[n] = 0;
    if (strpbrk(in, "@%")) return -1;
    size_t h = host_len(in), o = 0;
    if (!h) return -1;
    char port[16];
    if (n - h >= sizeof port) return -1;
    memcpy(port, in + h, n - h + 1);
    if (!strcmp(port, ":")) port[0] = 0;
    in[h] = 0;
    for (char *l = in; l;) {                                /* each label, in lower case and ASCII */
        char *dot = in[0] == '[' ? NULL : strchr(l, '.');
        if (dot) *dot = 0;
        for (char *c = l; *c; c++) if (*c >= 'A' && *c <= 'Z') *c = (char)(*c + 32);
        int k = web_puny(l, strlen(l), a->host + o, sizeof a->host - o);
        if (k < 0) return -1;
        o += (size_t)k;
        if (!dot) break;
        if (o + 2 >= sizeof a->host) return -1;
        a->host[o++] = '.';
        l = dot + 1;
    }
    a->host[o] = 0;
    return name_ok(a) && !port_of(port, a) ? 0 : -1;
}

void web_text(const WebAddr *a, char *out) {
    int n = snprintf(out, WEB_ORIGIN, "%s://%s", a->https ? "https" : "http", a->host);
    if (!a->plain) snprintf(out + n, WEB_ORIGIN - (size_t)n, ":%d", a->port);
}

/* ---- the suffix list ---- */

/* The rules are kept in the text itself, in ASCII, and found through a table of their places. */
static struct { char *text; uint32_t *slot; uint32_t mask; int n; } psl;

static uint32_t hash(const char *s) { uint32_t h = 2166136261u; for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u; return h ^ h >> 15; }

void web_psl_drop(void) { free(psl.text); free(psl.slot); memset(&psl, 0, sizeof psl); }
int  web_psl_ready(void) { return psl.n > 0; }

int web_psl_load(char *text, size_t len) {
    size_t cap = len * 2 + 64, o = 1;                       /* place 0 is "nothing" */
    char *out = len && len <= WEB_PSL_MAX && !memchr(text, 0, len) ? malloc(cap) : NULL;
    uint32_t size = 1u << 16, n = 0, *slot = out ? calloc(size, sizeof *slot) : NULL;
    int icann = 0, bad = !slot;
    if (out) out[0] = 0;
    for (char *l = text, *end = text + len; !bad && l < end;) {
        char *nl = memchr(l, '\n', (size_t)(end - l));
        size_t k = (size_t)((nl ? nl : end) - l);
        l[k] = 0;                                           /* (there is a NUL after the last) */
        if (strstr(l, "===BEGIN ICANN DOMAINS===")) icann = 1;
        if (l[0] && strncmp(l, "//", 2)) {
            size_t w = strcspn(l, " \t\r"), at = o;
            l[w] = 0;
            char *p = l;
            if (*p == '!') { bad |= o + 2 >= cap; if (!bad) out[o++] = *p++; }
            for (; w && !bad && *p;) {
                size_t d = strcspn(p, ".");
                int q = d == 1 && *p == '*' ? (o + 2 < cap ? (out[o] = '*', out[o + 1] = 0, 1) : -1) : web_puny(p, d, out + o, cap - o);
                if (q < 0) { bad = 1; break; }
                o += (size_t)q;
                p += d;
                if (*p == '.') { if (o + 2 >= cap) bad = 1; else { out[o++] = '.'; p++; } }
            }
            if (w && !bad) {
                out[o++] = 0;
                if (++n > size / 2) { bad = 1; break; }
                uint32_t i = hash(out + at) & (size - 1);
                while (slot[i]) i = (i + 1) & (size - 1);
                slot[i] = (uint32_t)at;
            }
        }
        l += k + 1;
    }
    free(text);
    /* half a list would make strangers neighbours: it has its header and thousands of rules, or it isn't one */
    if (bad || !icann || n < 1000) { free(out); free(slot); return -1; }
    web_psl_drop();
    psl.text = out;
    psl.slot = slot;
    psl.mask = size - 1;
    psl.n = (int)n;
    return 0;
}

static int rule(const char *pre, const char *name) {
    char r[WEB_HOST + 4];
    snprintf(r, sizeof r, "%s%s", pre, name);
    for (uint32_t i = hash(r) & psl.mask; psl.slot[i]; i = (i + 1) & psl.mask) if (!strcmp(psl.text + psl.slot[i], r)) return 1;
    return 0;
}

const char *web_site(const char *host) {
    if (!psl.n || !host || strlen(host) >= WEB_HOST) return NULL;
    const char *before = NULL;                              /* the name with one more label: what is registered under a suffix */
    const char *lab[128];
    int n = 0;
    for (const char *p = host; p && n < 128; p = strchr(p, '.') ? strchr(p, '.') + 1 : NULL) lab[n++] = p;
    if (n == 128) return NULL;
    /* the longest rule wins, an exception over all */
    for (int i = 0; i < n; i++) {
        if (rule("!", lab[i])) return lab[i];               /* the suffix is one label less: this is what is registered */
        if (rule("", lab[i]) || (i + 1 < n && rule("*.", lab[i + 1]))) return before;
        before = lab[i];
    }
    return NULL;                                            /* no rule knows it */
}

/* ---- the comparison ---- */

int web_compare(const WebAddr *s, const WebAddr *p) {
    if (!p->https && !p->local) return WM_NONE;
    if (!strcmp(s->host, p->host)) {
        if (s->https && !p->https) return s->plain && p->plain ? WM_INSECURE : WM_NONE;
        if (s->https == p->https) return s->port == p->port ? WM_EXACT : WM_NONE;
        return s->plain && p->plain ? WM_EXACT : WM_NONE;       /* http → https, default ports */
    }
    if (!s->https || !p->https || !s->plain || !p->plain || s->addr || p->addr) return WM_NONE;
    const char *a = web_site(s->host), *b = web_site(p->host);
    return a && b && !strcmp(a, b) ? WM_SITE : WM_NONE;
}

/* where t is in s as a word of its own, between dots or hyphens (or the ends) */
static int word_in(const char *s, const char *t) {
    size_t n = strlen(t);
    for (const char *p = s; (p = strstr(p, t)); p++)
        if ((p == s || p[-1] == '.' || p[-1] == '-') && (!p[n] || p[n] == '.' || p[n] == '-')) return 1;
    return 0;
}

/* a is b with one letter changed, added, taken away or two swapped */
static int one_off(const char *a, size_t na, const char *b, size_t nb) {
    size_t i = 0, k = 0;
    if (na > nb + 1 || nb > na + 1) return 0;
    while (i < na && i < nb && a[i] == b[i]) i++;
    while (k < na - i && k < nb - i && a[na - 1 - k] == b[nb - 1 - k]) k++;
    size_t ra = na - i - k, rb = nb - i - k;
    return (ra <= 1 && rb <= 1 && ra + rb) || (ra == 2 && rb == 2 && a[i] == b[i + 1] && a[i + 1] == b[i]);
}

/* the letters of a (an xn-- label's plain ones) are b's, less one to three: the ones that were changed for others that look the same */
static int swapped(const char *a, size_t na, const char *b, size_t nb) {
    if (na < 5 || memcmp(a, "xn--", 4)) return 0;
    a += 4;
    na -= 4;
    while (na && a[na - 1] != '-') na--;
    if (na) na--;
    if (!na || na >= nb || nb - na > 3) return 0;
    size_t i = 0;
    for (size_t k = 0; k < nb && i < na; k++) if (a[i] == b[k]) i++;
    return i == na;
}

/* the registrable domain, or its last two labels where no list says: good enough to warn, never to fill */
static const char *about(const char *host) {
    const char *r = web_site(host), *a = host, *b = NULL;
    if (r) return r;
    for (const char *q = host; (q = strchr(q, '.')); q++) { if (b) a = b; b = q + 1; }
    return a;
}

int web_alike(const WebAddr *s, const WebAddr *p) {
    if (s->addr || p->addr || s->local || p->local || !strcmp(s->host, p->host)) return 0;
    const char *a = about(s->host), *b = about(p->host);
    size_t na = strcspn(a, "."), nb = strcspn(b, ".");
    if (!a[na] || na < 3 || !strcmp(a, b)) return 0;
    char dash[WEB_HOST];
    snprintf(dash, sizeof dash, "%s", a);
    for (char *c = dash; *c; c++) if (*c == '.') *c = '-';
    if (word_in(p->host, a) || word_in(p->host, dash)) return 1;
    return (na >= 5 && one_off(b, nb, a, na)) || swapped(b, nb, a, na);
}

const char *web_kind(int k) { return k == WM_EXACT ? "exact" : k == WM_SITE ? "site" : k == WM_INSECURE ? "insecure" : ""; }
