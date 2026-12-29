/* wplinks.c — see wplinks.h. */
#include "wplinks.h"
#include "wpone.h"
#include "../fsprotect.h"
#include "../pkg/crypto.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *const ends[] = { "gone", "other", "removed" };
enum { GONE, OTHER, REMOVED };
/* wpext.c's own words (tests/webpw_test.c compares them) */
static const struct { const char *id, *name; } progs[] = { { "chromium", "Chromium" }, { "google-chrome", "Google Chrome" }, { "firefox-esr", "Firefox" } };

static int hexed(const char *s, size_t n) { return strlen(s) == n && strspn(s, "0123456789abcdef") == n; }
static void digits(const unsigned char *b, size_t n, char *o) { for (size_t i = 0; i < n; i++) snprintf(o + 2 * i, 3, "%02x", b[i]); }

void wl_hash(const char *key, char out[65]) {
    unsigned char h[32];
    sha256(key, strlen(key), h);
    digits(h, 32, out);
}
int wl_mark(char out[33]) {
    unsigned char r[16];
    out[0] = 0;
    if (getrandom(r, sizeof r, 0) != sizeof r) return -1;
    digits(r, 16, out);
    return 0;
}

/* ---- the text ---- */

/* the word at *p, up to a space; NULL when there is none. *p goes after that space */
static char *word(char **p) {
    char *w = *p, *e = w ? strchr(w, ' ') : NULL;
    if (!e || e == w) return NULL;
    *e = 0;
    *p = e + 1;
    return w;
}
static int link_line(WLinks *w, char *p, int old) {
    char *h = word(&p), *m = h ? word(&p) : NULL, *at = m ? word(&p) : NULL, *g = old ? "-" : at ? word(&p) : NULL, t[WL_NAME] = "", *e;
    if (!at || !g || w->n == WL_MAX || !hexed(h, 64) || !wv_text(p, t, sizeof t) || !t[0] || wl_line(w, h)) return -1;
    WLink l = { .prog = "" };
    for (size_t i = 0; i < sizeof progs / sizeof *progs; i++) if (!strcmp(g, progs[i].id)) l.prog = progs[i].id;
    if (!l.prog[0] && strcmp(g, "-")) return -1;
    memcpy(l.hash, h, 65);
    memcpy(l.name, t, sizeof l.name);
    if (hexed(m, 32)) memcpy(l.mark, m, 33);
    else for (int i = 0; i < 3; i++) if (!strcmp(m, ends[i])) l.end = ends[i];
    errno = 0;
    l.at = strtoll(at, &e, 10);
    if (errno || *e || l.at < 0 || (!l.mark[0] && !l.end)) return -1;
    w->l[w->n++] = l;
    return 0;
}
static int parse(WLinks *w, char *t) {
    int k = 0, old = 0;
    for (char *line = t, *e; (e = strchr(line, '\n')); line = e + 1, k++) {
        *e = 0;
        if (!k) { old = !strcmp(line, "lordos-browsers 1"); if (!old && strcmp(line, "lordos-browsers 2")) return -1; }
        else if (!strcmp(line, "end")) return k > 1 && !e[1] ? 0 : -1;
        else if (k == 1) {
            char *p = line, *a = word(&p), *m = a ? word(&p) : NULL;
            if (m && !strcmp(a, "main") && !strcmp(m, "-") && !strcmp(p, "-")) continue;        /* not known yet when it was written */
            if (!m || strcmp(a, "main") || !hexed(m, 32) || (strcmp(p, "lvault") && !hexed(p, 32))) return -1;
            memcpy(w->main, m, 33);
            snprintf(w->whose, sizeof w->whose, "%s", p);
        } else if (strncmp(line, "link ", 5) || link_line(w, line + 5, old)) return -1;
    }
    return -1;                                              /* it was cut */
}
int wl_parse(WLinks *w, const char *text, size_t n) {
    memset(w, 0, sizeof *w);
    char *t = n && n < WL_TEXT && !memchr(text, 0, n) ? malloc(n + 1) : NULL;
    if (!t) return -1;
    memcpy(t, text, n);
    t[n] = 0;
    int r = parse(w, t);
    free(t);
    if (r) memset(w, 0, sizeof *w);
    return r;
}
int wl_text(const WLinks *w, char *out, size_t cap) {
    size_t o = 0;
    int k = snprintf(out, cap, "lordos-browsers 2\nmain %s %s\n", w->main[0] ? w->main : "-", w->main[0] ? w->whose : "-");
    for (int i = 0; i <= w->n; i++) {
        if (k < 0 || (o += (size_t)k) >= cap) return -1;
        const WLink *l = &w->l[i];
        k = i == w->n ? snprintf(out + o, cap - o, "end\n") : snprintf(out + o, cap - o, "link %s %s %lld %s %s\n", l->hash, l->end ? l->end : l->mark, l->at, l->prog && l->prog[0] ? l->prog : "-", l->name);
    }
    return k < 0 || o + (size_t)k >= cap ? -1 : (int)(o + (size_t)k);
}

/* ---- the file ---- */

/* the folder, this user's and nobody else's to enter; -1 with errno ENOENT when there is none. make: it is made (what holds it is there
 * since lord-vault started, vault/vclient.c) */
static int folder(int make) {
    char p[PATH_MAX];
    struct stat st;
    const char *home = getenv("HOME");
    errno = EINVAL;
    if (!home || home[0] != '/' || snprintf(p, sizeof p, "%s" VAULTS_DIR, home) >= (int)sizeof p || (make && mkdir(p, 0700) && errno != EEXIST)) return -1;
    int d = open(p, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (d >= 0 && (fstat(d, &st) || st.st_uid != geteuid() || ((st.st_mode & 077) && fchmod(d, 0700)))) { close(d); errno = EPERM; return -1; }
    return d;
}
int wl_read(WLinks *w) {
    char b[WL_TEXT];
    struct stat st;
    size_t n = 0;
    ssize_t k = 0;
    memset(w, 0, sizeof *w);
    int d = folder(0);
    if (d < 0) return errno == ENOENT ? 0 : -1;
    int f = openat(d, "links", O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC), none = f < 0 && errno == ENOENT;
    close(d);
    if (f < 0) return none ? 0 : -1;
    if (fstat(f, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 022)) { close(f); return -1; }
    while (n < sizeof b && ((k = read(f, b + n, sizeof b - n)) > 0 || (k < 0 && errno == EINTR))) if (k > 0) n += (size_t)k;
    close(f);
    return k ? -1 : wl_parse(w, b, n);
}
int wl_write(const WLinks *w) {
    char b[WL_TEXT];
    int n = wl_text(w, b, sizeof b), d = n < 0 ? -1 : folder(1), r = -1;
    if (d < 0) return -1;
    unlinkat(d, "links.new", 0);                            /* one that was cut */
    int f = openat(d, "links.new", O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (f >= 0) {
        int at = 0;
        for (ssize_t k; at < n && ((k = write(f, b + at, (size_t)(n - at))) > 0 || (k < 0 && errno == EINTR)); ) if (k > 0) at += (int)k;
        r = at == n && !fsync(f) ? 0 : -1;
        close(f);
        if (!r) r = renameat(d, "links.new", d, "links");
        if (r) unlinkat(d, "links.new", 0); else fsync(d);
    }
    close(d);
    return r;
}

/* ---- the list ---- */

WLink *wl_line(WLinks *w, const char *id) {
    for (int i = 0; strlen(id) >= 16 && i < w->n; i++) if (!strncmp(w->l[i].hash, id, 16)) return &w->l[i];
    return NULL;
}
WLink *wl_find(WLinks *w, const char *hash) {
    WLink *l = wl_line(w, hash);
    return l && !l->end && (strlen(hash) == 16 || !strcmp(l->hash, hash)) ? l : NULL;
}
void wl_drop(WLinks *w, WLink *l) {
    memmove(l, l + 1, (size_t)(&w->l[--w->n] - l) * sizeof *l);
    memset(&w->l[w->n], 0, sizeof *l);
}
void wl_name(const WLinks *w, const char *browser, char out[WL_NAME]) {
    for (int k = 1; k <= WL_MAX + 1; k++) {
        int had = 0;
        snprintf(out, WL_NAME, k > 1 ? "%.40s %d" : "%.40s", browser, k);
        for (int i = 0; i < w->n; i++) had |= !strcmp(w->l[i].name, out);
        if (!had) return;
    }
}
const char *wl_prog(const char *browser) {
    for (size_t i = 0; i < sizeof progs / sizeof *progs; i++) if (!strcmp(browser, progs[i].name)) return progs[i].id;
    return "";
}
static int over(WLink *l, int why) { l->end = ends[why]; l->mark[0] = 0; return 1; }
void wl_gone(WLink *l) { over(l, GONE); }
int wl_settle(WLinks *w, const char *whose, char (*marks)[33], int n) {
    int r = 0, new = whose[0] && strcmp(w->whose, whose);
    for (int i = 0; i < w->n; i++) {
        WLink *l = &w->l[i];
        int first = w->main[0] && !strcmp(l->mark, w->main), in = first && !new;
        for (int k = 0; k < n && !in; k++) in = !strcmp(marks[k], l->mark);
        if (!l->end && !in) r = over(l, first ? OTHER : REMOVED);
    }
    if (new && !wl_mark(w->main)) { snprintf(w->whose, sizeof w->whose, "%s", whose); r = 1; }
    return r;
}
