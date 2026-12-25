/* handsgrant.c — Hands' persistent grant: the switch, the ceilings and the token (handsgrant.h). */
#include "handsgrant.h"
#include "hands.h"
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

static struct {
    const HandsGrantHost *h;
    int loaded;
    HandsGrant g;
    int has_hash;
    uint8_t hash[32];
    int pending;
    unsigned gen;                       /* of the change that waits: a yes applies only the one it was given for */
    HandsGrant want;
    double asked_at;
    unsigned applied;                   /* how many times the grant in force changed (handsgrant_applied) */
} S = { .g = { 0, { HANDS_L_APPROVE, HANDS_L_APPROVE, HANDS_L_READONLY }, 0, { 0, 0 }, 0, { { 0, 0, "" } } } };

/* no grant yet: off, every ceiling `approve` but Alma's, which is `readonly` (approved 2026-12-03: what a new grant
 * starts from; a ceiling the person already has in a stored grant is never changed here), Alma not let in */
static void defaults(void) {
    S.g.on = 0;
    for (int i = 0; i < 3; i++) S.g.level[i] = HANDS_L_APPROVE;
    S.g.level[HANDS_K_ALMA] = HANDS_L_READONLY;
    S.g.alma = 0;
    S.g.android[0] = S.g.android[1] = 0;
    S.g.napps = 0;
    S.has_hash = 0;
    explicit_bzero(S.hash, sizeof S.hash);
}

/* the whole file at most: its lines, and every app with the longest name */
#define GRANT_TEXT_MAX (512 + HDR_ALWAYS * (HDR_PKG_MAX + 24))

/* the apps of g, but for a kind whose Android switch is off in it (or everything, when it is off) */
static void apps_keep(HandsGrant *g, const HandsGrant *from) {
    int n = 0;
    for (int i = 0; i < from->napps; i++) if (g->on && g->android[from->app[i].kind]) g->app[n++] = from->app[i];
    g->napps = n;
}

static int dir_of(char *out, size_t n) {
    const char *home = S.h && S.h->home ? S.h->home() : NULL;
    if (!home || home[0] != '/' || strlen(home) + sizeof HANDSGRANT_DIR + 16 >= n) return -1;
    snprintf(out, n, "%s" HANDSGRANT_DIR, home);
    return 0;
}

static int mkdirs(const char *dir) {
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s", dir);
    for (char *s = p + 1; *s; s++)
        if (*s == '/') { *s = 0; if (mkdir(p, 0700) && errno != EEXIST) return -1; *s = '/'; }
    if (mkdir(p, 0700) && errno != EEXIST) return -1;
    return chmod(p, 0700);
}

static int hexval(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
static int unhex(const char *s, uint8_t *out, size_t n) {
    if (!s || strlen(s) != n * 2) return -1;
    for (size_t i = 0; i < n; i++) {
        int a = hexval(s[2 * i]), b = hexval(s[2 * i + 1]);
        if (a < 0 || b < 0) return -1;
        out[i] = (uint8_t)(a << 4 | b);
    }
    return 0;
}
static void tohex(const uint8_t *in, size_t n, char *out) {
    static const char d[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) { out[2 * i] = d[in[i] >> 4]; out[2 * i + 1] = d[in[i] & 15]; }
    out[2 * n] = 0;
}

/* a small regular file of ours, whole: its length, or -1 (missing, a link, not ours, too long) */
static ssize_t slurp(const char *path, char *buf, size_t n) {
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat st;
    ssize_t r = -1;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == getuid() && st.st_size < (off_t)n) {
        r = read(fd, buf, n - 1);
        if (r >= 0) buf[r] = 0;
    }
    close(fd);
    return r;
}

/* the whole text into dir/name through a temporary file and a rename (0600) */
static int spit(const char *dir, const char *name, const char *text) {
    char p[PATH_MAX], t[PATH_MAX];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    snprintf(t, sizeof t, "%s/%s.new", dir, name);
    unlink(t);
    int fd = open(t, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return -1;
    size_t n = strlen(text);
    int ok = write(fd, text, n) == (ssize_t)n && !fsync(fd);
    if (close(fd)) ok = 0;
    if (!ok || rename(t, p)) { unlink(t); return -1; }
    return 0;
}

/* the grant file's whole text for these values (the one form load() takes): its length, or 0 */
static size_t grant_text(const HandsGrant *g, const uint8_t *hash, char *out, size_t n) {
    char hex[65] = "-";
    if (hash) tohex(hash, 32, hex);
    int w = snprintf(out, n, "lordos-hands-grant 3\non=%d\nother=%s\nclaude=%s\nalma=%s\nalma-use=%d\nandroid-other=%d\nandroid-claude=%d\ntoken=%s\n",
                     g->on ? 1 : 0, hands_level_word(g->level[0]), hands_level_word(g->level[1]), hands_level_word(g->level[2]), g->alma ? 1 : 0,
                     g->android[HANDS_K_OTHER] ? 1 : 0, g->android[HANDS_K_CLAUDE] ? 1 : 0, hex);
    if (w <= 0 || (size_t)w >= n) return 0;
    size_t k = (size_t)w;
    for (int i = 0; i < g->napps; i++) {
        w = snprintf(out + k, n - k, "app=%s %s %s\n", hands_kind_word(g->app[i].kind), g->app[i].ask ? "ask" : "free", g->app[i].pkg);
        if (w <= 0 || (size_t)w >= n - k) return 0;
        k += (size_t)w;
    }
    return k;
}
/* the same for the file's second form (before "Use Android apps", 2026-12-25): read, never written */
static size_t grant_text_v2(const HandsGrant *g, const uint8_t *hash, char *out, size_t n) {
    char hex[65] = "-";
    if (hash) tohex(hash, 32, hex);
    int w = snprintf(out, n, "lordos-hands-grant 2\non=%d\nother=%s\nclaude=%s\nalma=%s\nalma-use=%d\ntoken=%s\n", g->on ? 1 : 0,
                     hands_level_word(g->level[0]), hands_level_word(g->level[1]), hands_level_word(g->level[2]), g->alma ? 1 : 0, hex);
    return w > 0 && (size_t)w < n ? (size_t)w : 0;
}
/* the same for the file's first form (version 1, before "Let Alma use this computer"): read, never written */
static size_t grant_text_v1(const HandsGrant *g, const uint8_t *hash, char *out, size_t n) {
    char hex[65] = "-";
    if (hash) tohex(hash, 32, hex);
    int w = snprintf(out, n, "lordos-hands-grant 1\non=%d\nother=%s\nclaude=%s\nalma=%s\ntoken=%s\n", g->on ? 1 : 0,
                     hands_level_word(g->level[0]), hands_level_word(g->level[1]), hands_level_word(g->level[2]), hex);
    return w > 0 && (size_t)w < n ? (size_t)w : 0;
}

/* the "app=<other|claude> <ask|free> <package>" lines at the end of a version 3 file: 0, or -1 (then the file is "off") */
static int load_apps(const char *p, HandsGrant *g) {
    g->napps = 0;
    while (*p) {
        const char *e = strchr(p, '\n');
        char line[HDR_PKG_MAX + 32], kind[8], ask[8];
        HandsDroidAlways a = { 0, 0, "" };
        if (!e || (size_t)(e - p) >= sizeof line || g->napps >= HDR_ALWAYS) return -1;
        memcpy(line, p, (size_t)(e - p));
        line[e - p] = 0;
        if (sscanf(line, "app=%7[a-z] %7[a-z] %200s", kind, ask, a.pkg) != 3 || !hdr_pkg_ok(a.pkg)) return -1;
        a.kind = !strcmp(kind, "claude") ? HANDS_K_CLAUDE : !strcmp(kind, "other") ? HANDS_K_OTHER : -1;
        a.ask = !strcmp(ask, "ask") ? 1 : !strcmp(ask, "free") ? 0 : -1;
        if (a.kind < 0 || a.ask < 0 || !g->on || !g->android[a.kind]) return -1;
        g->app[g->napps++] = a;
        p = e + 1;
    }
    return 0;
}

/* the grant file: exactly these nine lines, in this order, then the apps; anything else is "off" (fail closed)
 *   lordos-hands-grant 3 / on=0|1 / other=<level> / claude=<level> / alma=<level> / alma-use=0|1 /
 *   android-other=0|1 / android-claude=0|1 / token=<64 hex of the SHA-256>|- / app=<other|claude> <ask|free> <package> …
 * A file of version 2 (without the Android lines, as written before 2026-12-25) is still taken, strictly in its own
 * form, "Use Android apps" off for everyone. So is one of version 1:
 * A file of version 1 (the six lines without alma-use, as written before 2026-12-03) is still taken, strictly in its
 * own form: the switch and the ceilings as they were, "Let Alma use this computer" off. It is written again as
 * version 3 at the person's next confirmed change. */
static void load(void) {
    defaults();
    char dir[PATH_MAX], p[PATH_MAX + 16], buf[GRANT_TEXT_MAX];
    if (dir_of(dir, sizeof dir)) return;
    snprintf(p, sizeof p, "%s/grant", dir);
    if (slurp(p, buf, sizeof buf) <= 0) return;
    char lv[3][16], tok[80];
    int on = -1, use = 0, ver = 3, ao = 0, ac = 0, used = 0;
#define LV3 lv[0], lv[1], lv[2]
    if (!strncmp(buf, "lordos-hands-grant 1\n", 21)) {
        ver = 1;
        if (sscanf(buf, "lordos-hands-grant 1\non=%d\nother=%15[a-z]\nclaude=%15[a-z]\nalma=%15[a-z]\ntoken=%79[0-9a-f-]\n", &on, LV3, tok) != 5) return;
    } else if (!strncmp(buf, "lordos-hands-grant 2\n", 21)) {
        ver = 2;
        if (sscanf(buf, "lordos-hands-grant 2\non=%d\nother=%15[a-z]\nclaude=%15[a-z]\nalma=%15[a-z]\nalma-use=%d\ntoken=%79[0-9a-f-]\n", &on, LV3, &use, tok) != 6) return;
    } else if (sscanf(buf, "lordos-hands-grant 3\non=%d\nother=%15[a-z]\nclaude=%15[a-z]\nalma=%15[a-z]\nalma-use=%d\nandroid-other=%d\nandroid-claude=%d\n"
                      "token=%79[0-9a-f-]%n", &on, LV3, &use, &ao, &ac, tok, &used) != 8 || buf[used++] != '\n') return;
#undef LV3
    HandsGrant g = { on == 1, { hands_level_of(lv[0]), hands_level_of(lv[1]), hands_level_of(lv[2]) }, use == 1, { 0, 0 }, 0, { { 0, 0, "" } } };
    g.android[HANDS_K_OTHER] = ao == 1;
    g.android[HANDS_K_CLAUDE] = ac == 1;
    if ((on != 0 && on != 1) || (use != 0 && use != 1) || (ao != 0 && ao != 1) || (ac != 0 && ac != 1) || !g.level[0] || !g.level[1] || !g.level[2]) return;
    if (ver == 3 && load_apps(buf + used, &g)) return;
    uint8_t h[32];
    int has = !unhex(tok, h, 32);
    if (!has && strcmp(tok, "-")) return;
    if (g.on && !has) return;                   /* on without a token was never written by us */
    /* strictly: the file must be, byte for byte, what store() writes for these values (sscanf alone forgives spaces,
     * signs and blank lines) */
    static char again[GRANT_TEXT_MAX];
    if (!(ver == 1 ? grant_text_v1 : ver == 2 ? grant_text_v2 : grant_text)(&g, has ? h : NULL, again, sizeof again) || strcmp(again, buf)) return;
    S.g = g;
    S.has_hash = has && g.on;
    if (S.has_hash) memcpy(S.hash, h, 32);
}

static void ensure(void) {
    if (S.loaded || !S.h) return;
    char dir[PATH_MAX];
    if (dir_of(dir, sizeof dir)) return;        /* the home isn't known yet */
    S.loaded = 1;
    load();
    if (S.h->apply) S.h->apply(&S.g, 0);
}

void handsgrant_init(const HandsGrantHost *h) {
    S.h = h;
    S.loaded = 0;
    S.pending = 0;
    defaults();
}

void handsgrant_refresh(void) { ensure(); if (S.loaded && S.h && S.h->apply) S.h->apply(&S.g, 0); }

void handsgrant_reload(void) { S.loaded = 0; S.pending = 0; S.applied++; defaults(); ensure(); }

unsigned handsgrant_applied(void) { return S.applied; }

const HandsGrant *handsgrant_get(void) { ensure(); return &S.g; }

int handsgrant_lockable(void) { return S.h && S.h->lockable && S.h->lockable() ? 1 : 0; }

static double now(void) { return S.h && S.h->now ? S.h->now() : 0; }

int handsgrant_ask(const HandsGrant *w) {
    ensure();
    if (!w || !S.loaded) return -1;
    for (int i = 0; i < 3; i++) if (w->level[i] < HANDS_L_READONLY || w->level[i] > HANDS_L_FULL) return -1;
    if (!handsgrant_lockable()) return -2;
    HandsGrant want = *w;
    want.on = w->on ? 1 : 0;
    want.alma = w->alma ? 1 : 0;
    for (int i = 0; i < 2; i++) want.android[i] = w->android[i] ? 1 : 0;
    want.napps = 0;
    if (want.on == S.g.on && want.alma == S.g.alma && !memcmp(want.android, S.g.android, sizeof want.android) && !memcmp(want.level, S.g.level, sizeof want.level)) return -3;
    S.want = want;
    S.pending = 1;
    S.gen++;
    S.asked_at = now();
    return 0;
}

unsigned handsgrant_gen(void) { return handsgrant_pending(NULL, NULL) ? S.gen : 0; }

void handsgrant_cancel(void) { S.pending = 0; }

int handsgrant_pending(HandsGrant *want, int *left_s) {
    if (S.pending && now() - S.asked_at > HANDSGRANT_WAIT_MS) S.pending = 0;
    if (!S.pending) return 0;
    if (want) *want = S.want;
    if (left_s) *left_s = (int)((HANDSGRANT_WAIT_MS - (now() - S.asked_at)) / 1000);
    return 1;
}

static int store(const HandsGrant *g, const uint8_t *hash) {
    static char text[GRANT_TEXT_MAX];
    char dir[PATH_MAX];
    if (dir_of(dir, sizeof dir) || mkdirs(dir) || !grant_text(g, hash, text, sizeof text)) return -1;
    return spit(dir, "grant", text);
}

/* (an account with no password: nothing to confirm with) the stored grant may still be turned off or lowered, at once
 * and without a password, never turned on or raised: 1 applied, 0 nothing to do, -1 not a lowering, -2 not written */
int handsgrant_lower(const HandsGrant *w) {
    ensure();
    if (!w || !S.loaded) return -1;
    HandsGrant g = *w;
    g.on = w->on ? 1 : 0;
    g.alma = w->alma ? 1 : 0;
    if (g.on && !S.g.on) return -1;
    if (g.alma && !S.g.alma) return -1;         /* letting Alma in is never a lowering */
    for (int i = 0; i < 2; i++) { g.android[i] = w->android[i] ? 1 : 0; if (g.android[i] && !S.g.android[i]) return -1; }
    apps_keep(&g, &S.g);
    for (int i = 0; i < 3; i++) if (g.level[i] < HANDS_L_READONLY || g.level[i] > S.g.level[i]) return -1;
    if (g.on == S.g.on && g.alma == S.g.alma && !memcmp(g.android, S.g.android, sizeof g.android) && !memcmp(g.level, S.g.level, sizeof g.level)) return 0;
    S.pending = 0;
    if (store(&g, g.on && S.has_hash ? S.hash : NULL)) return -2;
    if (!g.on) {
        char dir[PATH_MAX], p[PATH_MAX + 16];
        if (!dir_of(dir, sizeof dir)) { snprintf(p, sizeof p, "%s/token", dir); unlink(p); }
        S.has_hash = 0;
        explicit_bzero(S.hash, sizeof S.hash);
    }
    S.g = g;
    S.applied++;
    if (S.h->apply) S.h->apply(&S.g, 1);
    return 1;
}

int handsgrant_verified(unsigned gen) {
    ensure();
    if (!handsgrant_pending(NULL, NULL) || !S.loaded || !gen || gen != S.gen) return 0;
    S.pending = 0;
    HandsGrant g = S.want;
    apps_keep(&g, &S.g);
    char dir[PATH_MAX], p[PATH_MAX + 16];
    if (dir_of(dir, sizeof dir) || mkdirs(dir)) return -1;
    snprintf(p, sizeof p, "%s/token", dir);
    uint8_t hash[32];
    int has = 0;
    if (g.on && S.g.on && S.has_hash) { memcpy(hash, S.hash, 32); has = 1; }     /* a level changed: the token stays */
    else if (g.on) {
        uint8_t raw[32];
        char hex[HANDSGRANT_TOKEN_HEX + 2];
        if (getrandom(raw, sizeof raw, 0) != (ssize_t)sizeof raw) return -1;
        tohex(raw, 32, hex);
        sha256(hex, HANDSGRANT_TOKEN_HEX, hash);
        hex[HANDSGRANT_TOKEN_HEX] = '\n'; hex[HANDSGRANT_TOKEN_HEX + 1] = 0;
        int w = spit(dir, "token", hex);
        explicit_bzero(raw, sizeof raw);
        explicit_bzero(hex, sizeof hex);
        if (w) return -1;
        has = 1;
    }
    if (store(&g, has ? hash : NULL)) { if (g.on && !S.g.on) unlink(p); return -1; }
    if (!g.on) unlink(p);                       /* off: the token is gone, and what was issued no longer matches */
    S.g = g;
    S.has_hash = has;
    if (has) memcpy(S.hash, hash, 32); else explicit_bzero(S.hash, sizeof S.hash);
    S.applied++;
    if (S.h->apply) S.h->apply(&S.g, 1);
    return 1;
}

static int app_store(HandsGrant *g) {
    if (store(g, S.has_hash ? S.hash : NULL)) return -1;
    S.g = *g;
    if (S.h->apply) S.h->apply(&S.g, 0);
    return 0;
}
int handsgrant_app_add(int kind, const char *pkg, int ask) {
    ensure();
    if (!S.loaded || !S.g.on || !handsgrant_lockable() || (kind != HANDS_K_OTHER && kind != HANDS_K_CLAUDE) || !S.g.android[kind] || !hdr_pkg_ok(pkg) ||
        hdr_class(pkg) == HDR_PERSON) return -1;
    static HandsGrant g;
    g = S.g;
    int i = 0;
    while (i < g.napps && (g.app[i].kind != kind || strcmp(g.app[i].pkg, pkg))) i++;
    if (i >= HDR_ALWAYS) return -1;
    if (i == g.napps) g.napps++;
    g.app[i].kind = kind;
    g.app[i].ask = !!ask;
    snprintf(g.app[i].pkg, sizeof g.app[i].pkg, "%s", pkg);
    return app_store(&g);
}
int handsgrant_app_drop(int kind, const char *pkg) {
    ensure();
    if (!S.loaded || !pkg) return -1;
    static HandsGrant g;
    g = S.g;
    for (int i = 0; i < g.napps; i++)
        if (g.app[i].kind == kind && !strcmp(g.app[i].pkg, pkg)) {
            memmove(&g.app[i], &g.app[i + 1], sizeof g.app[0] * (size_t)(g.napps - i - 1));
            g.napps--;
            return app_store(&g);
        }
    return -1;
}

int handsgrant_token_ok(const char *hex) {
    ensure();
    /* only where the grant could have been confirmed: in a session where nothing can be confirmed Hands is the session's alone
     * (Settings says so), and a token left from another session opens nothing */
    if (!handsgrant_lockable()) return 0;
    if (!hex || !S.g.on || !S.has_hash || strlen(hex) != HANDSGRANT_TOKEN_HEX) return 0;
    for (int i = 0; i < HANDSGRANT_TOKEN_HEX; i++) if (hexval(hex[i]) < 0) return 0;
    uint8_t h[32];
    sha256(hex, HANDSGRANT_TOKEN_HEX, h);
    unsigned char d = 0;
    for (int i = 0; i < 32; i++) d |= (unsigned char)(h[i] ^ S.hash[i]);
    return d == 0;
}

/* ---- the peer ---- */

void handsgrant_tty_name(long tty_nr, char *out, size_t n) {
    if (!n) return;
    out[0] = 0;
    if (tty_nr <= 0) return;
    unsigned long t = (unsigned long)tty_nr, major = (t >> 8) & 0xfff, minor = (t & 0xff) | ((t >> 12) & 0xfff00);
    if (major >= 136 && major <= 143) snprintf(out, n, "pts/%lu", (major - 136) * 1048576UL + minor);
    else if (major == 4 && minor < 64) snprintf(out, n, "tty%lu", minor);
}

/* the base name of a program path, only [A-Za-z0-9._-] (anything else '_'), cut to the buffer */
static void base_of(const char *path, char *out, size_t n) {
    const char *b = strrchr(path, '/');
    b = b ? b + 1 : path;
    size_t o = 0;
    for (; *b && o + 1 < n; b++) {
        char c = *b;
        int ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        out[o++] = ok ? c : '_';
    }
    out[o] = 0;
}

static int exe_base(const char *proc, long pid, char *out, size_t n) {
    char link[PATH_MAX], exe[PATH_MAX];
    snprintf(link, sizeof link, "%s/%ld/exe", proc, pid);
    ssize_t l = readlink(link, exe, sizeof exe - 1);
    out[0] = 0;
    if (l <= 0) return -1;
    exe[l] = 0;
    char *del = strstr(exe, " (deleted)");
    if (del && !del[10]) *del = 0;
    base_of(exe, out, n);
    return 0;
}

/* /proc/<pid>/stat's parent: its pid, and the terminal's number; 0 unknown */
static long stat_parent(const char *proc, long pid, long *tty) {
    char p[PATH_MAX], buf[1024];
    snprintf(p, sizeof p, "%s/%ld/stat", proc, pid);
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    ssize_t r = fd >= 0 ? read(fd, buf, sizeof buf - 1) : -1;
    if (fd >= 0) close(fd);
    if (r <= 0) return 0;
    buf[r] = 0;
    /* "pid (comm) state ppid pgrp session tty_nr …": comm may hold spaces and parentheses, so from the last ')' */
    char *e = strrchr(buf, ')');
    long ppid = 0, pgrp = 0, sess = 0, t = 0;
    char state = 0;
    if (!e || sscanf(e + 1, " %c %ld %ld %ld %ld", &state, &ppid, &pgrp, &sess, &t) != 5) return 0;
    if (tty) *tty = t;
    return ppid > 0 ? ppid : 0;
}

int handsgrant_peer(const char *proc, long pid, HandsPeer *out) {
    memset(out, 0, sizeof *out);
    if (pid <= 0) return -1;
    if (!proc) proc = "/proc";
    long tty = 0, ppid = stat_parent(proc, pid, &tty);
    if (!ppid) return -1;
    exe_base(proc, pid, out->program, sizeof out->program);
    if (ppid > 1) {
        /* the parent's program: its whole path for the person to see, its base name for the kind and the log. Read, then
         * the parent looked at again: a process that left in between (its pid given to another) names nobody */
        char link[PATH_MAX], exe[PATH_MAX];
        snprintf(link, sizeof link, "%s/%ld/exe", proc, ppid);
        ssize_t l = readlink(link, exe, sizeof exe - 1);
        if (l > 0 && stat_parent(proc, pid, NULL) == ppid) {
            exe[l] = 0;
            char *del = strstr(exe, " (deleted)");
            if (del && !del[10]) *del = 0;
            base_of(exe, out->parent, sizeof out->parent);
            if (exe[0] == '/' && hands_text_ok(exe, strlen(exe), sizeof out->parent_path - 1, 0)) snprintf(out->parent_path, sizeof out->parent_path, "%s", exe);
        }
    }
    handsgrant_tty_name(tty, out->tty, sizeof out->tty);
    return 0;
}

/* the kind a connection that presented the token has, from what lord-server read itself, never from the name on the
 * wire: started by a program whose file is named exactly "claude" → Claude Code; anything else → other. Nothing here
 * ever gives "alma": Alma is lord-server's own client (hands.h "Alma"), never a connection. (A program of the same account can still name
 * its own file "claude": the limit docs/HANDS.md states; the parent's whole path is shown to the person.) */
int handsgrant_kind(const HandsPeer *p) {
    return p && !strcmp(p->parent, "claude") ? HANDS_K_CLAUDE : HANDS_K_OTHER;
}

size_t handsgrant_peer_line(const HandsPeer *p, char *out, size_t n) {
    int w = snprintf(out, n, "program=%s parent=%s tty=%s", p->program[0] ? p->program : "-", p->parent[0] ? p->parent : "-",
                     p->tty[0] ? p->tty : "-");
    return w < 0 ? 0 : (size_t)w < n ? (size_t)w : n - 1;
}

int handsgrant_program_ok(const char *proc, long pid, const char *self) {
    char me[PATH_MAX], want[PATH_MAX], link[PATH_MAX];
    if (pid <= 0) return 0;
    if (!proc) proc = "/proc";
    if (!self) {
        ssize_t l = readlink("/proc/self/exe", me, sizeof me - 1);
        if (l <= 0) return 0;
        me[l] = 0;
        self = me;
    }
    const char *b = strrchr(self, '/');
    if (!b) return 0;
    if ((size_t)snprintf(want, sizeof want, "%.*s/lordos-mcp", (int)(b - self), self) >= sizeof want) return 0;
    if ((size_t)snprintf(link, sizeof link, "%s/%ld/exe", proc, pid) >= sizeof link) return 0;
    /* the file the process runs against the installed file itself, by device and inode: a path's text says less (a
     * replaced file reads "(deleted)", another mount namespace spells it differently) */
    struct stat a, w;
    if (stat(link, &a) || stat(want, &w)) return 0;
    return S_ISREG(a.st_mode) && S_ISREG(w.st_mode) && a.st_dev == w.st_dev && a.st_ino == w.st_ino;
}
