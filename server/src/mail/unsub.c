/* unsub.c — List-Unsubscribe and List-Unsubscribe-Post (unsub.h). */
#include "unsub.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

int unsub_host_ok(const char *h) {
    if (!h || !*h) return 0;
    size_t n = strlen(h);
    if (n > UNSUB_HOST_MAX) return 0;
    if (h[0] == '[') {
        if (h[n - 1] != ']' || n < 4) return 0;
        for (size_t i = 1; i + 1 < n; i++) if (!isxdigit((unsigned char)h[i]) && h[i] != ':' && h[i] != '.') return 0;
        return 1;
    }
    if (h[0] == '.' || h[0] == '-' || h[n - 1] == '.' || h[n - 1] == '-') return 0;
    for (size_t i = 0; i < n; i++) {
        char c = h[i];
        if (!(islower((unsigned char)c) || isdigit((unsigned char)c) || c == '-' || c == '.')) return 0;
        if (c == '.' && h[i + 1] == '.') return 0;
    }
    return 1;
}

int unsub_url_ok(const char *url, char *host, size_t hcap, char *path, size_t pcap) {
    if (!url || strncasecmp(url, "https://", 8)) return -1;
    size_t n = strlen(url);
    if (n >= UNSUB_URL_MAX || n <= 8) return -1;
    for (size_t i = 0; i < n; i++) { unsigned char c = (unsigned char)url[i]; if (c <= 0x20 || c >= 0x7f) return -1; }
    const char *p = url + 8, *e = p;
    while (*e && *e != '/' && *e != '?' && *e != '#') e++;
    size_t al = (size_t)(e - p);
    if (!al || memchr(p, '@', al) || al >= hcap) return -1;
    char auth[UNSUB_HOST_MAX + 8];
    if (al >= sizeof auth) return -1;
    memcpy(auth, p, al);
    auth[al] = 0;
    for (char *c = auth; *c; c++) *c = (char)tolower((unsigned char)*c);
    /* the port: none or 443 */
    char *colon = auth[0] == '[' ? strstr(auth, "]:") : strrchr(auth, ':');
    if (colon) {
        char *port = auth[0] == '[' ? colon + 2 : colon + 1;
        if (strcmp(port, "443")) return -1;
        if (auth[0] == '[') colon[1] = 0; else *colon = 0;
    }
    if (!unsub_host_ok(auth)) return -1;
    snprintf(host, hcap, "%s", auth);
    const char *q = *e ? e : "/";
    const char *hash = strchr(q, '#');
    size_t ql = hash ? (size_t)(hash - q) : strlen(q);
    if (ql + 2 > pcap) return -1;
    size_t o = 0;
    if (*q != '/') path[o++] = '/';
    memcpy(path + o, q, ql);
    path[o + ql] = 0;
    return 0;
}

/* the next <uri> of a List-Unsubscribe value into out; the rest after it, or NULL */
static const char *next_uri(const char *s, char *out, size_t cap) {
    const char *lt = strchr(s, '<');
    if (!lt) return NULL;
    const char *gt = strchr(lt + 1, '>');
    if (!gt) return NULL;
    size_t n = (size_t)(gt - lt - 1);
    /* folded header lines may leave spaces inside: they are dropped */
    size_t o = 0;
    for (size_t i = 0; i < n && o + 1 < cap; i++) if (lt[1 + i] != ' ' && lt[1 + i] != '\t' && lt[1 + i] != '\r' && lt[1 + i] != '\n') out[o++] = lt[1 + i];
    out[o] = 0;
    if (n >= cap) out[0] = 0;              /* too long: not usable */
    return gt + 1;
}

int unsub_parse(const char *lu, const char *post, UnsubInfo *out) {
    memset(out, 0, sizeof *out);
    if (!lu || !*lu) return -1;
    char uri[UNSUB_URL_MAX];
    int k = 0;
    for (const char *p = lu; p && k < 8; k++) {
        p = next_uri(p, uri, sizeof uri);
        if (!p) break;
        if (!uri[0]) continue;
        char h[UNSUB_HOST_MAX + 2], pa[UNSUB_URL_MAX + 2];
        if (!out->https[0] && !unsub_url_ok(uri, h, sizeof h, pa, sizeof pa)) snprintf(out->https, sizeof out->https, "%s", uri);
        else if (!out->mailto[0] && !strncasecmp(uri, "mailto:", 7)) {
            char a[256], ss[300], bb[600];
            if (!unsub_mailto(uri, a, sizeof a, ss, sizeof ss, bb, sizeof bb)) snprintf(out->mailto, sizeof out->mailto, "%s", uri);
        }
    }
    if (out->https[0] && post) {
        /* exactly "List-Unsubscribe=One-Click" (spaces around it allowed) */
        const char *v = post;
        while (*v == ' ' || *v == '\t') v++;
        size_t vl = strlen(v);
        while (vl && (v[vl - 1] == ' ' || v[vl - 1] == '\t' || v[vl - 1] == '\r' || v[vl - 1] == '\n')) vl--;
        out->one_click = vl == 26 && !strncasecmp(v, "List-Unsubscribe=One-Click", 26);
    }
    return out->https[0] || out->mailto[0] ? 0 : -1;
}

static int hexv(int c) { return isdigit(c) ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1; }

/* percent-decodes [s, e) into out; lines: keep \r\n / \n (the body), else no control characters at all. 0 ok */
static int pdecode(const char *s, const char *e, char *out, size_t cap, int lines) {
    size_t o = 0;
    for (const char *p = s; p < e; p++) {
        int c = (unsigned char)*p;
        if (c == '%') {
            if (e - p < 3 || hexv((unsigned char)p[1]) < 0 || hexv((unsigned char)p[2]) < 0) return -1;
            c = hexv((unsigned char)p[1]) * 16 + hexv((unsigned char)p[2]);
            p += 2;
        }
        if (c == 0 || (c < 0x20 && !(lines && (c == '\n' || c == '\r'))) || c == 0x7f) return -1;
        if (o + 1 >= cap) return -1;
        out[o++] = (char)c;
    }
    out[o] = 0;
    return 0;
}

int unsub_mailto(const char *uri, char *addr, size_t acap, char *subject, size_t scap, char *body, size_t bcap) {
    addr[0] = subject[0] = body[0] = 0;
    if (!uri || strncasecmp(uri, "mailto:", 7)) return -1;
    const char *a = uri + 7, *q = strchr(a, '?');
    const char *ae = q ? q : a + strlen(a);
    if (pdecode(a, ae, addr, acap, 0)) return -1;
    /* one plain address */
    const char *at = strchr(addr, '@');
    if (!at || at == addr || !at[1] || strchr(at + 1, '@') || strpbrk(addr, " ,;<>\"()[]\\")) return -1;
    for (const char *p = q ? q + 1 : NULL; p && *p;) {
        const char *amp = strchr(p, '&');
        const char *pe = amp ? amp : p + strlen(p);
        const char *eq = memchr(p, '=', (size_t)(pe - p));
        if (eq) {
            size_t kl = (size_t)(eq - p);
            if (kl == 7 && !strncasecmp(p, "subject", 7)) { if (pdecode(eq + 1, pe, subject, scap, 0)) return -1; }
            else if (kl == 4 && !strncasecmp(p, "body", 4)) { if (pdecode(eq + 1, pe, body, bcap, 1)) return -1; }
            /* any other field (cc, bcc, headers) is ignored: the mail goes only to the list's address */
        }
        p = amp ? amp + 1 : NULL;
    }
    return 0;
}
