/* urlclean.c — unwrapping link redirectors and removing tracking parameters (urlclean.h). */
#include "urlclean.h"
#include "safety_data.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

int url_host_under(const char *host, const char *domain) {
    size_t hl = strlen(host), dl = strlen(domain);
    if (!dl || hl < dl) return 0;
    if (hl == dl) return !strcmp(host, domain);
    return host[hl - dl - 1] == '.' && !strcmp(host + hl - dl, domain);
}

void url_base_domain(const char *host, char *out, size_t cap) {
    if (!cap) return;
    out[0] = 0;
    if (!host || !*host) return;
    char h[256];
    size_t n = 0;
    for (const char *c = host; *c && n + 1 < sizeof h; c++) h[n++] = (char)tolower((unsigned char)*c);
    h[n] = 0;
    while (n && h[n - 1] == '.') h[--n] = 0;
    if (!n) return;
    /* an IP address or a single label: itself */
    int labels = 1;
    for (size_t i = 0; i < n; i++) if (h[i] == '.') labels++;
    int keep = 2;
    for (int i = 0; SAFETY_SUFFIX2[i]; i++) if (url_host_under(h, SAFETY_SUFFIX2[i]) && strcmp(h, SAFETY_SUFFIX2[i])) { keep = 3; break; }
    const char *p = h + n;
    int seen = 0;
    while (p > h) { p--; if (*p == '.' && ++seen == keep) { p++; break; } }
    if (labels <= keep) p = h;
    size_t l = strlen(p);
    if (l >= cap) l = cap - 1;
    memcpy(out, p, l);
    out[l] = 0;
}

/* ---- a URL split into its parts (pointers into the string) ---- */

typedef struct { const char *s; size_t n; } Span;
typedef struct { Span scheme, auth, path, query, frag; int has_q, has_f; char host[256]; } Url;

static int split(const char *u, Url *o) {
    memset(o, 0, sizeof *o);
    const char *c = strstr(u, "://");
    if (!c) return 0;
    size_t sl = (size_t)(c - u);
    if (!((sl == 4 && !strncasecmp(u, "http", 4)) || (sl == 5 && !strncasecmp(u, "https", 5)))) return 0;
    o->scheme = (Span){ u, sl };
    const char *a = c + 3, *e = a + strcspn(a, "/?#");
    o->auth = (Span){ a, (size_t)(e - a) };
    const char *pe = e + strcspn(e, "?#");
    o->path = (Span){ e, (size_t)(pe - e) };
    if (*pe == '?') {
        o->has_q = 1;
        const char *q = pe + 1, *qe = q + strcspn(q, "#");
        o->query = (Span){ q, (size_t)(qe - q) };
        pe = qe;
    }
    if (*pe == '#') { o->has_f = 1; o->frag = (Span){ pe + 1, strlen(pe + 1) }; }
    /* host: after the last @, before a port */
    const char *hs = a;
    for (const char *x = a; x < e; x++) if (*x == '@') hs = x + 1;
    const char *he = e;
    if (*hs != '[') for (const char *x = hs; x < e; x++) if (*x == ':') { he = x; break; }
    size_t hl = (size_t)(he - hs);
    if (!hl || hl >= sizeof o->host) return 0;
    for (size_t i = 0; i < hl; i++) o->host[i] = (char)tolower((unsigned char)hs[i]);
    o->host[hl] = 0;
    return 1;
}

static int hexv(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

/* the percent-decoded value; NULL when it holds a control character or is too long */
static char *pdecode(const char *s, size_t n) {
    if (n > URLCLEAN_MAX_LEN) return NULL;
    char *o = malloc(n + 1);
    if (!o) return NULL;
    size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '%' && i + 2 < n && hexv(s[i + 1]) >= 0 && hexv(s[i + 2]) >= 0) {
            c = (unsigned char)(hexv(s[i + 1]) * 16 + hexv(s[i + 2]));
            i += 2;
        }
        if (c < 0x20 || c == 0x7f) { free(o); return NULL; }
        o[k++] = (char)c;
    }
    o[k] = 0;
    return o;
}

/* the address a redirector's link carries, or NULL */
static char *unwrap(const char *u) {
    Url p;
    if (!split(u, &p) || !p.has_q) return NULL;
    for (size_t r = 0; r < sizeof SAFETY_REDIRECTORS / sizeof SAFETY_REDIRECTORS[0]; r++) {
        const SafetyRedirector *rd = &SAFETY_REDIRECTORS[r];
        if (!url_host_under(p.host, rd->host)) continue;
        size_t pl = strlen(rd->path);
        if (pl && (p.path.n < pl || strncmp(p.path.s, rd->path, pl))) continue;
        /* each parameter it may carry the address in, in the list's order */
        const char *ps = rd->params;
        while (*ps) {
            size_t nl = strcspn(ps, " ");
            const char *q = p.query.s, *qe = q + p.query.n;
            while (q < qe) {
                const char *amp = memchr(q, '&', (size_t)(qe - q));
                const char *ie = amp ? amp : qe;
                const char *eq = memchr(q, '=', (size_t)(ie - q));
                if (eq && (size_t)(eq - q) == nl && !strncasecmp(q, ps, nl)) {
                    char *v = pdecode(eq + 1, (size_t)(ie - eq - 1));
                    Url in;
                    if (v && split(v, &in)) return v;
                    free(v);
                }
                q = amp ? amp + 1 : qe;
            }
            ps += nl;
            while (*ps == ' ') ps++;
        }
    }
    return NULL;
}

static int tracking_param(const char *name, size_t n) {
    char low[64];
    if (!n || n >= sizeof low) return 0;
    for (size_t i = 0; i < n; i++) low[i] = (char)tolower((unsigned char)name[i]);
    low[n] = 0;
    for (int i = 0; SAFETY_TRACK_PARAMS[i]; i++) {
        const char *t = SAFETY_TRACK_PARAMS[i];
        size_t tl = strlen(t);
        if (tl && t[tl - 1] == '*') { if (n >= tl - 1 && !strncmp(low, t, tl - 1)) return 1; }
        else if (!strcmp(low, t)) return 1;
    }
    return 0;
}

/* the URL without its tracking parameters (malloc) */
static char *strip(const char *u, int *removed) {
    Url p;
    size_t ul = strlen(u);
    char *o = malloc(ul + 1);
    if (!o) return NULL;
    if (!split(u, &p) || !p.has_q) { memcpy(o, u, ul + 1); return o; }
    size_t k = (size_t)(p.query.s - u);          /* everything up to and with the '?' */
    memcpy(o, u, k);
    size_t qstart = k;
    const char *q = p.query.s, *qe = q + p.query.n;
    int kept = 0;
    while (q < qe) {
        const char *amp = memchr(q, '&', (size_t)(qe - q));
        const char *ie = amp ? amp : qe;
        const char *eq = memchr(q, '=', (size_t)(ie - q));
        size_t nl = (size_t)((eq ? eq : ie) - q);
        if (tracking_param(q, nl)) (*removed)++;
        else if (ie > q) {
            if (kept++) o[k++] = '&';
            memcpy(o + k, q, (size_t)(ie - q));
            k += (size_t)(ie - q);
        }
        q = amp ? amp + 1 : qe;
    }
    if (!kept) k = qstart - 1;                   /* no query left: drop the '?' */
    if (p.has_f) { o[k++] = '#'; memcpy(o + k, p.frag.s, p.frag.n); k += p.frag.n; }
    o[k] = 0;
    return o;
}

char *url_clean(const char *url, int *params, int *redirs) {
    if (!url) return NULL;
    if (strlen(url) > URLCLEAN_MAX_LEN) return strdup(url);
    char *cur = strdup(url);
    if (!cur) return NULL;
    for (int hop = 0; hop < URLCLEAN_MAX_HOPS; hop++) {
        char *in = unwrap(cur);
        if (!in) break;
        /* canonical form, as html.c keeps links: no blanks anywhere */
        size_t k = 0;
        for (char *c = in; *c; c++) if ((unsigned char)*c > 0x20) in[k++] = *c;
        in[k] = 0;
        free(cur);
        cur = in;
        if (redirs) (*redirs)++;
    }
    int removed = 0;
    char *out = strip(cur, &removed);
    free(cur);
    if (params) *params += removed;
    return out;
}
