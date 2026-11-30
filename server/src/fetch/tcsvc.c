/* tcsvc.c — the desktop styles catalog in lord-server (see tcsvc.h). */
#include "tcsvc.h"
#include "fetchproto.h"
#include "fetchspawn.h"
#include "themesget.h"
#include "../doc/wire.h"
#include "../pkg/crypto.h"
#include "../sec/json.h"
#include "../sec/netconn.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define SHOT_QUEUE 16
#define VERIFIED_MAX 64

typedef struct { char id[TC_ID_MAX + 1]; int which; } ShotReq;

typedef struct {
    int used, state, taken;                 /* state 0 running, 1 done, -1 failed; taken: the worker has it */
    char id[TC_ID_MAX + 1];
    TcFile zip;
    uint32_t seq;
    int fd;
    char sha[65], err[16];
} ZipJob;

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int inited, busy, want_catalog, checking;
static uint8_t key[32];
static char lordos_ver[48], fetch_bin[PATH_MAX], home_dir[PATH_MAX];
static TcCatalog *cat;                      /* the verified catalog in use, or NULL */
static char *cat_text;
static size_t cat_n;
static TcState st;                          /* the highest accepted */
static char last_error[24];
static ShotReq shots[SHOT_QUEUE];
static int nshots;
static char verified[VERIFIED_MAX][65];     /* screenshots checked against their SHA-256 in this session */
static int nverified;
static ZipJob zips[TCS_ZIPS];
static long long last_try;                  /* the last check started without the person forcing it */

static long long sys_now(void) { return (long long)time(NULL); }
static long long (*clock_fn)(void) = sys_now;
void tcs_set_clock(long long (*now)(void)) { clock_fn = now ? now : sys_now; }
static TcsFetchFn test_fetch;
void tcs_set_fetch(TcsFetchFn fn) { test_fetch = fn; }

static void hexsha(const uint8_t *data, size_t n, char out[65]) {
    uint8_t d[32];
    sha256(data, n, d);
    hex_encode(d, 32, out);
}

/* ---- the folder: ~/.local, ~/.local/share, ~/.local/share/lordos, …/themes-catalog[/shots], each ours, no link ---- */

static int cache_dir(char *out, size_t n, int make, int shots_too) {
    static const char *const parts[] = { ".local", ".local/share", ".local/share/lordos", TCS_DIR, TCS_DIR "/shots" };
    size_t count = shots_too ? 5 : 4;
    for (size_t i = 0; i < count; i++) {
        if (snprintf(out, n, "%s/%s", home_dir, parts[i]) >= (int)n) return -1;
        if (make && mkdir(out, 0700) && errno != EEXIST) return -1;
        struct stat s;
        if (lstat(out, &s) || !S_ISDIR(s.st_mode) || s.st_uid != getuid()) return -1;
        if (i >= 3 && (s.st_mode & 077)) chmod(out, 0700);
    }
    return 0;
}

/* a regular file of ours, at most max bytes → malloc'd (NUL-terminated) and *len, or NULL */
static char *read_file(const char *path, size_t max, size_t *len) {
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return NULL;
    struct stat s;
    char *b = NULL;
    if (!fstat(fd, &s) && S_ISREG(s.st_mode) && s.st_uid == getuid() && s.st_size > 0 && (size_t)s.st_size <= max &&
        (b = malloc((size_t)s.st_size + 1))) {
        ssize_t r = read(fd, b, (size_t)s.st_size);
        if (r != s.st_size) { free(b); b = NULL; }
        else { b[r] = 0; *len = (size_t)r; }
    }
    close(fd);
    return b;
}

/* written aside (O_EXCL), then renamed into place */
static int write_file(const char *dir, const char *name, const void *data, size_t n) {
    char p[PATH_MAX + 64], tmp[PATH_MAX + 80];
    if (snprintf(p, sizeof p, "%s/%s", dir, name) >= (int)sizeof p || snprintf(tmp, sizeof tmp, "%s/.%s.new", dir, name) >= (int)sizeof tmp) return -1;
    unlink(tmp);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return -1;
    const char *c = data;
    size_t off = 0;
    while (off < n) {
        ssize_t w = write(fd, c + off, n - off);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) break;
        off += (size_t)w;
    }
    int ok = off == n && !fsync(fd);
    close(fd);
    if (!ok || rename(tmp, p)) { unlink(tmp); return -1; }
    return 0;
}

/* The cached pair, checked in full: the signature, the format, and the state (never older than what was accepted). */
static void load_cache(void) {
    char dir[PATH_MAX], p[PATH_MAX + 64];
    if (cache_dir(dir, sizeof dir, 0, 0)) return;
    size_t n = 0, sn = 0, stn = 0;
    snprintf(p, sizeof p, "%s/state.json", dir);
    char *stt = read_file(p, 512, &stn);
    TcState s;
    if (stt && !tc_state_parse(stt, stn, &s)) st = s;
    free(stt);
    snprintf(p, sizeof p, "%s/catalog.json", dir);
    char *text = read_file(p, TC_CATALOG_MAX, &n);
    snprintf(p, sizeof p, "%s/catalog.json.sig", dir);
    char *sig = read_file(p, TC_SIG_MAX, &sn);
    TcCatalog *c = text && sig ? malloc(sizeof *c) : NULL;
    char why[160] = "", sha[65] = "";
    int ok = c && !tc_sig_verify((const uint8_t *)text, n, sig, sn, key) && !tc_parse(text, n, c, why, sizeof why);
    if (ok) {
        hexsha((const uint8_t *)text, n, sha);
        if (st.sequence && (c->sequence < st.sequence || (c->sequence == st.sequence && strcmp(sha, st.sha256)))) {
            fprintf(stderr, "themes-catalog: the cached catalog (%u) is older than the one accepted (%u): not used\n", c->sequence, st.sequence);
            ok = 0;
        }
    } else if (text || sig) fprintf(stderr, "themes-catalog: the cached catalog doesn't verify%s%s: not used\n", why[0] ? ": " : "", why);
    if (ok) {
        if (!st.sequence || c->sequence > st.sequence) { st.sequence = c->sequence; memcpy(st.sha256, sha, 65); }
        free(cat);
        free(cat_text);
        cat = c;
        cat_text = text;
        cat_n = n;
        text = NULL;
        c = NULL;
    }
    free(c);
    free(text);
    free(sig);
}

int tcs_init(const char *bindir, const char *home, const uint8_t k[32], const char *lordos) {
    pthread_mutex_lock(&mu);
    int rc = 0;
    if (!inited) {
        if (!bindir || !home || home[0] != '/' || !k || snprintf(fetch_bin, sizeof fetch_bin, "%s/lord-fetch", bindir) >= (int)sizeof fetch_bin ||
            snprintf(home_dir, sizeof home_dir, "%s", home) >= (int)sizeof home_dir) rc = -1;
        else {
            memcpy(key, k, 32);
            snprintf(lordos_ver, sizeof lordos_ver, "%s", lordos ? lordos : "");
            load_cache();
            inited = 1;
        }
    }
    pthread_mutex_unlock(&mu);
    return rc;
}

void tcs_reset(void) {
    pthread_mutex_lock(&mu);
    free(cat);
    free(cat_text);
    cat = NULL;
    cat_text = NULL;
    cat_n = 0;
    memset(&st, 0, sizeof st);
    last_error[0] = 0;
    nshots = nverified = 0;
    for (int i = 0; i < TCS_ZIPS; i++) { if (zips[i].used && zips[i].state == 1 && zips[i].fd >= 0) close(zips[i].fd); memset(&zips[i], 0, sizeof zips[i]); }
    inited = want_catalog = checking = 0;
    last_try = 0;
    pthread_mutex_unlock(&mu);
}

/* ---- fetching: lord-fetch over the Store's connector (or the tests' stand-in) ---- */

/* why: "<step or lord-fetch's code>[ <detail>] (<host>)" for the log; never a path or a query string (a release asset's
 * redirect is a signed address) */
static void set_why(char *why, size_t wn, const char *step, const char *detail, const char *host) {
    char d[48];
    size_t k = 0;
    for (const char *p = detail ? detail : ""; *p && k < sizeof d - 1; p++) d[k++] = (unsigned char)*p >= 0x20 && (unsigned char)*p < 0x7f ? *p : '?';
    d[k] = 0;
    snprintf(why, wn, "%s%s%s (%s)", step, d[0] ? " " : "", d, host && host[0] ? host : TF_HOST);
}

/* One FQ_THEMES request: 1 with *fd (a sealed memfd), 2 with location (a redirect), -1 failed with why (set_why). */
static int fetch_once(FetchHelper *h, int what, const char *host, const char *path, size_t max, int *fd, char *loc, size_t ln, char *why, size_t wn) {
    *fd = -1;
    why[0] = 0;
    const char *at = what == TF_ASSET ? host : TF_HOST;
    if (test_fetch) {
        char step[48] = "";
        int rc = test_fetch(what, host, path, max, fd, loc, ln, step, sizeof step);
        if (rc != 1 && rc != 2) set_why(why, wn, step[0] ? step : "failed", NULL, at);
        return rc;
    }
    if (h->fd < 0 && fetch_helper_start(fetch_bin, h)) { set_why(why, wn, "helper", "didn't start", at); return -1; }
    int s = fetch_connect(NC_STORE, at);
    if (s < 0) { set_why(why, wn, s == -2 ? "dns" : "connect", NULL, at); return -1; }
    JBuf b;
    jb_init(&b);
    if (what == TF_ASSET) {
        jb_printf(&b, "{\"what\":%d,\"host\":", what);
        jb_str(&b, host);
        jb_raw(&b, ",\"path\":");
        jb_str(&b, path);
        jb_printf(&b, ",\"max\":%zu}", max);
    } else jb_printf(&b, "{\"what\":%d}", what);
    static uint32_t serial;
    uint32_t id = ++serial;
    int sent = !b.oom && b.p && doc_send(h->fd, FQ_THEMES, id, b.p, b.n, &s, 1) == 0;
    jb_free(&b);
    close(s);
    struct pollfd p = { h->fd, POLLIN, 0 };
    DocMsg m;
    if (!sent) { set_why(why, wn, "helper", "send", at); fetch_helper_stop(h); return -1; }
    if (poll(&p, 1, TF_TIMEOUT_MS + 30000) != 1) { set_why(why, wn, "timeout", NULL, at); fetch_helper_stop(h); return -1; }
    if (doc_recv(h->fd, &m)) { set_why(why, wn, "helper", "no answer", at); fetch_helper_stop(h); return -1; }
    int rc = -1;
    if (m.h.id == id && m.h.op == FR_THEMES && m.nfds == 1 && m.json) {
        JDoc d;
        long sz = doc_check_sealed(m.fds[0], 0);
        if (!json_parse(m.json, m.len, &d, NULL, 0)) {
            double bytes = json_num(d.root, "bytes", -1);
            if (sz >= 0 && bytes == (double)sz && (size_t)sz <= max) { *fd = m.fds[0]; m.fds[0] = -1; m.nfds = 0; rc = 1; }
            else set_why(why, wn, "answer", sz < 0 ? "not sealed" : (size_t)sz > max ? "over the size" : "bytes", at);
            json_free(&d);
        }
    } else if (m.h.id == id && m.h.op == FR_REDIRECT && !m.nfds && m.json) {
        JDoc d;
        if (!json_parse(m.json, m.len, &d, NULL, 0)) {
            const char *l = json_str(d.root, "location");
            if (l && strlen(l) < ln) { snprintf(loc, ln, "%s", l); rc = 2; }
            else set_why(why, wn, "redirect", l ? "too long" : "no location", at);
            json_free(&d);
        }
    } else if (m.h.id == id && m.h.op == FR_ERR && m.json) {
        JDoc d;
        if (!json_parse(m.json, m.len, &d, NULL, 0)) {          /* lord-fetch's code: tls, cert, http, status NNN, big, redirect, … */
            const char *e = json_str(d.root, "error");
            set_why(why, wn, e && e[0] ? e : "error", json_str(d.root, "detail"), at);
            json_free(&d);
        }
    }
    if (rc < 0 && !why[0]) set_why(why, wn, "answer", "unexpected", at);
    doc_msg_free(&m);
    return rc;
}

/* an asset of the catalog by its URL (one redirect from github.com to GitHub's file host allowed): 0 with *fd, -1 with
 * why (the step that failed and its host, never the signed address) */
static int fetch_asset(FetchHelper *h, const char *url, size_t max, int *fd, char *why, size_t wn) {
    char host[256], path[TF_PATH_MAX + 1], loc[4096];
    *fd = -1;
    if (!tf_split(url, host, sizeof host, path, sizeof path)) { set_why(why, wn, "address", NULL, "catalog"); return -1; }
    int rc = fetch_once(h, TF_ASSET, host, path, max, fd, loc, sizeof loc, why, wn);
    if (rc == 2) {
        char from[256];
        snprintf(from, sizeof from, "%s", host);
        if (strcmp(host, "github.com") || !tf_redirect_ok(loc, host, sizeof host, path, sizeof path)) {
            set_why(why, wn, "redirect", "refused", from);
            return -1;
        }
        rc = fetch_once(h, TF_ASSET, host, path, max, fd, loc, sizeof loc, why, wn);
        if (rc == 2) set_why(why, wn, "redirect", "a second one", host);
    }
    if (rc != 1) { if (*fd >= 0) close(*fd); *fd = -1; if (!why[0]) set_why(why, wn, "failed", NULL, host); return -1; }
    return 0;
}

/* a memfd's bytes (at most max) → malloc'd, NUL-terminated */
static char *memfd_bytes(int fd, size_t max, size_t *n) {
    struct stat s;
    if (fstat(fd, &s) || s.st_size < 0 || (size_t)s.st_size > max) return NULL;
    char *b = malloc((size_t)s.st_size + 1);
    if (!b) return NULL;
    size_t off = 0;
    while (off < (size_t)s.st_size) {
        ssize_t r = pread(fd, b + off, (size_t)s.st_size - off, (off_t)off);
        if (r <= 0) { free(b); return NULL; }
        off += (size_t)r;
    }
    b[off] = 0;
    *n = off;
    return b;
}

/* the SHA-256 of a memfd's bytes, read in pieces */
static int memfd_sha(int fd, size_t *size, char out[65]) {
    Sha256 h;
    sha256_init(&h);
    static uint8_t buf[1 << 16];
    off_t off = 0;
    for (;;) {
        ssize_t r = pread(fd, buf, sizeof buf, off);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) return -1;
        if (!r) break;
        sha256_update(&h, buf, (size_t)r);
        off += r;
    }
    uint8_t d[32];
    sha256_final(&h, d);
    hex_encode(d, 32, out);
    *size = (size_t)off;
    return 0;
}

/* detail: why a fetch failed (set_why), for "network" */
static void set_error(const char *e, const char *detail) {
    pthread_mutex_lock(&mu);
    snprintf(last_error, sizeof last_error, "%s", e);
    pthread_mutex_unlock(&mu);
    if (e[0]) fprintf(stderr, "themes-catalog: %s%s%s\n", !strcmp(e, "signature") ? "signature doesn't verify" : !strcmp(e, "older") ? "an older catalog was refused"
            : !strcmp(e, "replay") ? "a catalog with the same sequence and other bytes was refused" : !strcmp(e, "format") ? "the catalog doesn't pass the format check"
            : "couldn't fetch the catalog", detail && detail[0] ? ": " : "", detail ? detail : "");
}

static void check_catalog(FetchHelper *h) {
    int fd = -1, sfd = -1;
    char loc[16], fwhy[128] = "";
    size_t n = 0, sn = 0;
    char *text = NULL, *sig = NULL;
    if (fetch_once(h, TF_CATALOG, NULL, NULL, TC_CATALOG_MAX, &fd, loc, sizeof loc, fwhy, sizeof fwhy) == 1) {
        text = memfd_bytes(fd, TC_CATALOG_MAX, &n);
        if (text && fetch_once(h, TF_SIG, NULL, NULL, TC_SIG_MAX, &sfd, loc, sizeof loc, fwhy, sizeof fwhy) == 1) sig = memfd_bytes(sfd, TC_SIG_MAX, &sn);
    }
    if (fd >= 0) close(fd);
    if (sfd >= 0) close(sfd);
    if (!text || !sig) { set_error("network", fwhy); free(text); free(sig); return; }
    TcCatalog *c = malloc(sizeof *c);
    char why[160] = "", sha[65];
    pthread_mutex_lock(&mu);
    uint8_t k[32];
    memcpy(k, key, 32);
    TcState prev = st;
    pthread_mutex_unlock(&mu);
    if (!c || tc_sig_verify((const uint8_t *)text, n, sig, sn, k)) { set_error("signature", NULL); free(c); free(text); free(sig); return; }
    if (tc_parse(text, n, c, why, sizeof why)) {
        fprintf(stderr, "themes-catalog: %s\n", why);
        set_error("format", NULL);
        free(c); free(text); free(sig);
        return;
    }
    hexsha((const uint8_t *)text, n, sha);
    int acc = tc_accept(c, sha, &prev);
    if (acc) { set_error(acc == -1 ? "older" : "replay", NULL); free(c); free(text); free(sig); return; }
    long long now = clock_fn();
    if (c->updated > now + 86400) fprintf(stderr, "themes-catalog: the catalog says it was made in the future (the clock?)\n");
    char dir[PATH_MAX];
    int same = prev.sequence == c->sequence;
    TcState next = { .sequence = c->sequence, .checked = now };
    memcpy(next.sha256, sha, 65);
    char sbuf[256];
    size_t sl = tc_state_format(&next, sbuf, sizeof sbuf);
    pthread_mutex_lock(&mu);
    int dir_ok = !cache_dir(dir, sizeof dir, 1, 0);
    pthread_mutex_unlock(&mu);
    int wrote = dir_ok && (same || (!write_file(dir, "catalog.json", text, n) && !write_file(dir, "catalog.json.sig", sig, sn))) && sl &&
                !write_file(dir, "state.json", sbuf, sl);
    if (!wrote) fprintf(stderr, "themes-catalog: the verified catalog couldn't be kept on disk\n");
    pthread_mutex_lock(&mu);
    st = next;
    last_error[0] = 0;
    if (!same || !cat) {
        free(cat);
        free(cat_text);
        cat = c;
        cat_text = text;
        cat_n = n;
        c = NULL;
        text = NULL;
        nverified = 0;
    }
    pthread_mutex_unlock(&mu);
    if (!same) fprintf(stderr, "themes-catalog: catalog %u verified and in use\n", next.sequence);
    free(c);
    free(text);
    free(sig);
}

/* shots/ at most TCS_SHOTS_MAX: the oldest go first */
static void prune_shots(const char *dir) {
    for (int round = 0; round < 64; round++) {
        DIR *d = opendir(dir);
        if (!d) return;
        long long total = 0, oldest_t = 0;
        char oldest[NAME_MAX + 1] = "";
        struct dirent *e;
        while ((e = readdir(d))) {
            if (e->d_name[0] == '.') continue;
            struct stat s;
            if (fstatat(dirfd(d), e->d_name, &s, AT_SYMLINK_NOFOLLOW) || !S_ISREG(s.st_mode)) continue;
            total += s.st_size;
            if (!oldest[0] || s.st_mtime < oldest_t) { oldest_t = s.st_mtime; snprintf(oldest, sizeof oldest, "%s", e->d_name); }
        }
        if (total > (long long)TCS_SHOTS_MAX && oldest[0]) unlinkat(dirfd(d), oldest, 0);
        closedir(d);
        if (total <= (long long)TCS_SHOTS_MAX || !oldest[0]) return;
    }
}

static const char *shot_ext(const TcFile *f) {
    size_t l = strlen(f->url);
    return l > 4 && !strcmp(f->url + l - 4, ".jpg") ? "jpg" : "png";
}

static void get_shot(FetchHelper *h, const ShotReq *q) {
    TcFile f;
    pthread_mutex_lock(&mu);
    const TcTheme *t = cat ? tc_find(cat, q->id) : NULL;
    int have = t && t->shot[q->which].have;
    if (have) f = t->shot[q->which];
    pthread_mutex_unlock(&mu);
    if (!have) return;
    int fd = -1;
    char why[128] = "";
    if (fetch_asset(h, f.url, f.size, &fd, why, sizeof why)) { fprintf(stderr, "themes-catalog: a screenshot of %s couldn't be fetched: %s\n", q->id, why); return; }
    size_t size = 0;
    char sha[65];
    char *b = !memfd_sha(fd, &size, sha) && size == f.size && !strcmp(sha, f.sha256) ? memfd_bytes(fd, f.size, &size) : NULL;
    close(fd);
    if (!b) { fprintf(stderr, "themes-catalog: a screenshot of %s isn't what the catalog says (size or SHA-256): not kept\n", q->id); return; }
    char dir[PATH_MAX], name[80];
    pthread_mutex_lock(&mu);
    int ok = !cache_dir(dir, sizeof dir, 1, 1);
    pthread_mutex_unlock(&mu);
    snprintf(name, sizeof name, "%s.%s", f.sha256, shot_ext(&f));
    if (ok && !write_file(dir, name, b, size)) {
        pthread_mutex_lock(&mu);
        if (nverified < VERIFIED_MAX) memcpy(verified[nverified++], f.sha256, 65);
        pthread_mutex_unlock(&mu);
        prune_shots(dir);
    }
    free(b);
}

static void get_zip(FetchHelper *h, ZipJob *j) {
    int fd = -1;
    char err[16] = "", sha[65] = "", why[128] = "";
    size_t size = 0;
    if (fetch_asset(h, j->zip.url, j->zip.size, &fd, why, sizeof why)) snprintf(err, sizeof err, "network");
    else if (memfd_sha(fd, &size, sha) || size != j->zip.size) snprintf(err, sizeof err, "size");
    else if (strcmp(sha, j->zip.sha256)) snprintf(err, sizeof err, "hash");
    if (err[0] && fd >= 0) { close(fd); fd = -1; }
    if (!strcmp(err, "size")) snprintf(why, sizeof why, "%zu bytes, the catalog says %zu", size, (size_t)j->zip.size);
    if (!strcmp(err, "hash")) why[0] = 0;
    if (err[0]) fprintf(stderr, "themes-catalog: %s's archive was not used: %s%s%s\n", j->id, !strcmp(err, "hash") ? "its SHA-256 isn't the catalog's"
                        : !strcmp(err, "size") ? "its size isn't the catalog's" : "it couldn't be downloaded", why[0] ? ": " : "", why);
    pthread_mutex_lock(&mu);
    j->fd = fd;
    j->state = err[0] ? -1 : 1;
    snprintf(j->err, sizeof j->err, "%s", err);
    memcpy(j->sha, sha, 65);
    pthread_mutex_unlock(&mu);
}

static void *worker(void *arg) {
    (void)arg;
    FetchHelper h = { -1, 0 };
    for (;;) {
        pthread_mutex_lock(&mu);
        int task = 0;
        ShotReq q;
        ZipJob *z = NULL;
        if (want_catalog) { want_catalog = 0; checking = 1; task = 1; }
        else {
            for (int i = 0; i < TCS_ZIPS && !z; i++) if (zips[i].used && !zips[i].state && !zips[i].taken) z = &zips[i];
            if (z) { z->taken = 1; task = 3; }
            else if (nshots) { q = shots[0]; memmove(shots, shots + 1, (size_t)(nshots - 1) * sizeof shots[0]); nshots--; task = 2; }
        }
        if (!task) { busy = 0; pthread_mutex_unlock(&mu); break; }
        pthread_mutex_unlock(&mu);
        if (task == 1) {
            check_catalog(&h);
            pthread_mutex_lock(&mu);
            checking = 0;
            pthread_mutex_unlock(&mu);
        } else if (task == 2) get_shot(&h, &q);
        else get_zip(&h, z);
    }
    if (!test_fetch) fetch_helper_stop(&h);
    return NULL;
}

/* with mu held */
static void start_worker(void) {
    if (busy) return;
    busy = 1;
    pthread_t th;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&th, &a, worker, NULL)) busy = 0;
    pthread_attr_destroy(&a);
}

int tcs_refresh(int force) {
    pthread_mutex_lock(&mu);
    if (!inited) { pthread_mutex_unlock(&mu); return -1; }
    long long now = clock_fn();
    int due = force || !st.checked || st.checked > now + 60 || now - st.checked >= TCS_MIN_INTERVAL || last_error[0];
    /* a failure retried by itself only after the same interval (no retry storm): only the person's Try Again forces it */
    if (!force && last_try && now - last_try < TCS_MIN_INTERVAL && now >= last_try) due = 0;
    if (due && !want_catalog && !checking) { want_catalog = 1; last_try = now; start_worker(); }
    int rc = busy;
    pthread_mutex_unlock(&mu);
    return rc;
}

void tcs_status(TcsStatus *s) {
    pthread_mutex_lock(&mu);
    memset(s, 0, sizeof *s);
    s->inited = inited;
    s->busy = want_catalog || checking;
    s->have = cat != NULL;
    s->sequence = cat ? cat->sequence : 0;
    s->checked = st.checked;
    snprintf(s->error, sizeof s->error, "%s", last_error);
    pthread_mutex_unlock(&mu);
}

char *tcs_clean(void) {
    pthread_mutex_lock(&mu);
    char *r = cat ? tc_clean_json(cat_text, cat_n, cat, clock_fn(), lordos_ver) : NULL;
    pthread_mutex_unlock(&mu);
    return r;
}

int tcs_lookup(const char *id, TcTheme *out) {
    pthread_mutex_lock(&mu);
    const TcTheme *t = cat ? tc_find(cat, id) : NULL;
    if (t) *out = *t;
    pthread_mutex_unlock(&mu);
    return t ? 0 : -1;
}

int tcs_revoked(const char *id, const char *sha) {
    pthread_mutex_lock(&mu);
    int r = cat ? tc_revoked(cat, id, sha) : 0;
    pthread_mutex_unlock(&mu);
    return r;
}

/* the file is ours, regular, the catalog's size and SHA-256 */
static int shot_file_ok(const char *path, const TcFile *f) {
    size_t n = 0;
    char *b = read_file(path, TC_SHOT_MAX, &n);
    char sha[65] = "";
    if (b) hexsha((const uint8_t *)b, n, sha);
    free(b);
    return b && n == f->size && !strcmp(sha, f->sha256);
}

int tcs_shot(const char *id, int which, char *path, size_t n) {
    if (which < 0 || which > 1 || !id) return -1;
    pthread_mutex_lock(&mu);
    const TcTheme *t = inited && cat ? tc_find(cat, id) : NULL;
    TcFile f;
    int have = t && t->shot[which].have, known = 0;
    if (have) f = t->shot[which];
    char dir[PATH_MAX];
    int dir_ok = have && !cache_dir(dir, sizeof dir, 0, 1);
    for (int i = 0; have && i < nverified && !known; i++) known = !strcmp(verified[i], f.sha256);
    pthread_mutex_unlock(&mu);
    if (!have) return -1;
    if (dir_ok && snprintf(path, n, "%s/%s.%s", dir, f.sha256, shot_ext(&f)) < (int)n) {
        struct stat s;
        if (!lstat(path, &s) && S_ISREG(s.st_mode) && s.st_uid == getuid() && (size_t)s.st_size == f.size) {
            if (known) return 1;
            if (shot_file_ok(path, &f)) {
                pthread_mutex_lock(&mu);
                if (nverified < VERIFIED_MAX) memcpy(verified[nverified++], f.sha256, 65);
                pthread_mutex_unlock(&mu);
                return 1;
            }
            unlink(path);           /* not what the catalog says: fetched again */
        }
    }
    path[0] = 0;
    pthread_mutex_lock(&mu);
    int queued = 0;
    for (int i = 0; i < nshots && !queued; i++) queued = shots[i].which == which && !strcmp(shots[i].id, id);
    if (!queued && nshots < SHOT_QUEUE) {
        snprintf(shots[nshots].id, sizeof shots[nshots].id, "%s", id);
        shots[nshots++].which = which;
        start_worker();
    }
    pthread_mutex_unlock(&mu);
    return 0;
}

int tcs_zip_start(const char *id, char *err, size_t errlen) {
    pthread_mutex_lock(&mu);
    const TcTheme *t = inited && cat && tc_id_ok(id) ? tc_find(cat, id) : NULL;
    int job = 0;
    if (!t) snprintf(err, errlen, "unknown");
    else if (t->official || !t->zip.have) snprintf(err, errlen, "official");
    else if (tc_revoked(cat, id, t->zip.sha256)) snprintf(err, errlen, "revoked");
    else if (lordos_ver[0] && tc_version_cmp(t->min_lordos, lordos_ver) > 0) snprintf(err, errlen, "newer");
    else {
        for (int i = 0; i < TCS_ZIPS && !job; i++) if (!zips[i].used) job = i + 1;
        if (!job) snprintf(err, errlen, "busy");
        else {
            ZipJob *z = &zips[job - 1];
            memset(z, 0, sizeof *z);
            z->used = 1;
            z->fd = -1;
            snprintf(z->id, sizeof z->id, "%s", id);
            z->zip = t->zip;
            z->seq = cat->sequence;
            start_worker();
        }
    }
    pthread_mutex_unlock(&mu);
    return job;
}

int tcs_zip_poll(int job, int *fd, char sha[65], uint32_t *seq, char *err, size_t errlen) {
    if (job < 1 || job > TCS_ZIPS) { snprintf(err, errlen, "unknown"); return -1; }
    pthread_mutex_lock(&mu);
    ZipJob *z = &zips[job - 1];
    int rc = !z->used ? -1 : z->state;
    if (!z->used) snprintf(err, errlen, "unknown");
    else if (rc == 1) { *fd = z->fd; memcpy(sha, z->sha, 65); *seq = z->seq; }
    else if (rc == -1) snprintf(err, errlen, "%s", z->err);
    if (rc) memset(z, 0, sizeof *z);
    pthread_mutex_unlock(&mu);
    return rc;
}

int tcs_wait(int ms) {
    for (int i = 0; i < ms / 10 + 1; i++) {
        pthread_mutex_lock(&mu);
        int b = busy;
        pthread_mutex_unlock(&mu);
        if (!b) return 0;
        struct timespec ts = { 0, 10 * 1000 * 1000 };
        nanosleep(&ts, NULL);
    }
    return -1;
}
