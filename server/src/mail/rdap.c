/* rdap.c — RDAP's pure part (rdap.h). */
#include "rdap.h"
#include "rdap_data.h"
#include "../sec/json.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int rdap_domain_ok(const char *d) {
    if (!d) return 0;
    size_t n = strlen(d), lab = 0;
    int labels = 1;
    if (!n || n > 253 || d[0] == '.' || d[0] == '-' || d[n - 1] == '.' || d[n - 1] == '-') return 0;
    for (size_t i = 0; i < n; i++) {
        char c = d[i];
        if (c == '.') { if (!lab || d[i - 1] == '-') return 0; labels++; lab = 0; continue; }
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return 0;
        if (c == '-' && !lab) return 0;
        if (++lab > 63) return 0;
    }
    return labels >= 2;
}

static int cmp_tld(const void *k, const void *e) { return strcmp((const char *)k, ((const RdapTld *)e)->tld); }
static int cmp_host(const void *k, const void *e) { return strcmp((const char *)k, *(const char *const *)e); }

int rdap_url(const char *d, char *url, size_t cap) {
    if (!rdap_domain_ok(d)) return -1;
    const char *tld = strrchr(d, '.') + 1;
    const RdapTld *t = bsearch(tld, RDAP_TLDS, sizeof RDAP_TLDS / sizeof RDAP_TLDS[0], sizeof RDAP_TLDS[0], cmp_tld);
    if (!t) return -1;
    const char *b = RDAP_BASES[t->base];
    size_t bl = strlen(b);
    int n = snprintf(url, cap, "%s%sdomain/%s", b, bl && b[bl - 1] == '/' ? "" : "/", d);
    return n > 0 && (size_t)n < cap ? 0 : -1;
}

int rdap_host_allowed(const char *host) {
    if (!host || !*host) return 0;
    char low[256];
    size_t n = strlen(host);
    if (n >= sizeof low) return 0;
    for (size_t i = 0; i <= n; i++) low[i] = (char)tolower((unsigned char)host[i]);
    return bsearch(low, RDAP_HOSTS, sizeof RDAP_HOSTS / sizeof RDAP_HOSTS[0], sizeof RDAP_HOSTS[0], cmp_host) != NULL;
}

static int num(const char *s, int n, int *out) {
    int v = 0;
    for (int i = 0; i < n; i++) { if (!isdigit((unsigned char)s[i])) return 0; v = v * 10 + (s[i] - '0'); }
    *out = v;
    return 1;
}

int64_t rdap_date(const char *s) {
    if (!s || strlen(s) < 19) return 0;
    int Y, M, D, h, m, sec;
    if (!num(s, 4, &Y) || s[4] != '-' || !num(s + 5, 2, &M) || s[7] != '-' || !num(s + 8, 2, &D) || (s[10] != 'T' && s[10] != 't' && s[10] != ' ') ||
        !num(s + 11, 2, &h) || s[13] != ':' || !num(s + 14, 2, &m) || s[16] != ':' || !num(s + 17, 2, &sec)) return 0;
    if (Y < 1985 || Y > 2200 || M < 1 || M > 12 || D < 1 || D > 31 || h > 23 || m > 59 || sec > 60) return 0;
    const char *p = s + 19;
    if (*p == '.') { p++; while (isdigit((unsigned char)*p)) p++; }
    int off = 0;
    if (*p == '+' || *p == '-') {
        int oh, om;
        if (!num(p + 1, 2, &oh) || p[3] != ':' || !num(p + 4, 2, &om) || oh > 23 || om > 59) return 0;
        off = (oh * 60 + om) * 60 * (*p == '-' ? -1 : 1);
        if (p[6]) return 0;
    } else if ((*p == 'Z' || *p == 'z') ? p[1] != 0 : *p != 0) return 0;
    struct tm tm = { 0 };
    tm.tm_year = Y - 1900; tm.tm_mon = M - 1; tm.tm_mday = D; tm.tm_hour = h; tm.tm_min = m; tm.tm_sec = sec;
    time_t t = timegm(&tm);
    if (t == (time_t)-1) return 0;
    return (int64_t)t - off;
}

int64_t rdap_registered(const char *json, size_t len) {
    if (!json || !len || len > RDAP_MAX_BODY) return 0;
    JDoc d;
    if (json_parse(json, len, &d, NULL, 0)) return 0;
    int64_t t = 0;
    const JVal *ev = json_get(d.root, "events");
    for (const JVal *e = ev && ev->type == J_ARR ? ev->kid : NULL; e; e = e->next) {
        const char *a = json_str(e, "eventAction");
        if (!a || strcmp(a, "registration")) continue;
        t = rdap_date(json_str(e, "eventDate"));
        break;
    }
    json_free(&d);
    return t;
}
