/* asjobs.c — the Store's Android section's jobs (see asjobs.h). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "asjobs.h"
#include "../fetch/fdget.h"
#include "../fetch/fetchproto.h"
#include "../fetch/fetchspawn.h"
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
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define QMAX 32
#define EVMAX 256
#define LINES_MAX (256u << 20)
#define ADMIN_WAIT_S 900

typedef struct {
    int id, kind, repo, akind, n;
    char pkg[AS_PKG_MAX + 1];
    long long code, size;
    char path[FD_PATH_MAX + 1], sha[65], signer[65];
    /* the admin step: set by the worker, sent by asj_poll, answered by asj_admin_reply */
    int want_admin, admin_id, admin_done, admin_ok;
    char admin_code[ASJ_ERR_MAX];
} Job;

/* A queue and its workers: the main one has one (refresh, load, install, remove: one at a time, and the admin step reads
 * running[0]); the pictures' has ASJ_ASSET_WORKERS, so an app page's icon and screenshots don't wait behind a run of
 * card icons fetched one at a time (ws235 e2e: ~1.2 s each). Each download is its own lord-fetch and its own .part. */
#define WORKERS_MAX 4
typedef struct { Job q[QMAX]; int n; int workers; Job *running[WORKERS_MAX]; Job cur[WORKERS_MAX]; pthread_cond_t cv; int started; } Queue;
typedef struct { Queue *q; int slot; } Worker;

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t admin_cv = PTHREAD_COND_INITIALIZER, idle_cv = PTHREAD_COND_INITIALIZER;
static Queue mainq = { .workers = 1, .cv = PTHREAD_COND_INITIALIZER }, assetq = { .workers = ASJ_ASSET_WORKERS, .cv = PTHREAD_COND_INITIALIZER };
_Static_assert(ASJ_ASSET_WORKERS >= 1 && ASJ_ASSET_WORKERS <= WORKERS_MAX, "asset workers");
static int inited, next_id = 1, wake_fd = -1;
static char home[PATH_MAX], store_path[PATH_MAX + 64], fetch_bin[PATH_MAX], fdroid_bin[PATH_MAX];
static const char *(*lang_fn)(void);
static int (*ready_fn)(void), (*running_fn)(void);
static int start_grace = ASJ_START_GRACE_S;
void asj_set_start_grace(int s) { start_grace = s > 0 ? s : ASJ_START_GRACE_S; }
static int (*admin_fn)(const char *, const char *, size_t);
static AsjFetchFn test_fetch;
static AsjAcommFn test_acomm;
void asj_set_acomm(AsjAcommFn fn) { test_acomm = fn; }
static uint8_t rel_key[32];
static int have_key;
/* "Comerciales": the verified list in use and the records (under mu; only the main worker replaces them) */
static AcList *clist;
static AsMeta *cmeta, *clatest;
static int ncmeta, nclatest;
static void comm_reload(int store);
static void comm_metas_reload(int store);
static int comm_refresh(int store, char err[ASJ_ERR_MAX]);
static void comm_check_updates(int store);
static char test_fp[AS_REPOS][65];
static const char *repo_fp(int r) { return test_fp[r][0] ? test_fp[r] : fdg_fingerprint(r); }
void asj_set_fingerprint(int repo, const char *fp) {
    if (repo >= 0 && repo < AS_REPOS) snprintf(test_fp[repo], sizeof test_fp[repo], "%s", fp ? fp : "");
}
static AsCatalog cat;                                   /* under mu */
static char cat_lang[16];
static int cat_loaded;
static char repo_err[AS_ORIGINS][ASJ_ERR_MAX];
static AsjEvent evs[EVMAX];
static int nev;

void asj_lock(void) { pthread_mutex_lock(&mu); }
void asj_unlock(void) { pthread_mutex_unlock(&mu); }
const AsCatalog *asj_catalog(void) { return &cat; }
int asj_inited(void) { return inited; }
void asj_set_fetch(AsjFetchFn fn) { test_fetch = fn; }
int asj_wake_fd(void) { return wake_fd; }

static long long now_ms(void) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000; }
static double mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + t.tv_nsec / 1e9; }

static const char *cur_lang(char out[16]) {
    const char *l = lang_fn ? lang_fn() : NULL;
    int ok = l && l[0] && strlen(l) < 16;
    for (const char *p = l; ok && *p; p++) ok = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || *p == '-' || *p == '_';
    snprintf(out, 16, "%s", ok ? l : "en");
    return out;
}

/* ---- events (under mu) ---- */

static void push_ev(const Job *j, int state, const char *phase, int pct, const char *file, const char *error) {
    if (nev == EVMAX) {                         /* full: the oldest progress goes, never an end */
        int drop = -1;
        for (int i = 0; i < nev && drop < 0; i++) if (!evs[i].state) drop = i;
        if (drop < 0) drop = 0;
        memmove(&evs[drop], &evs[drop + 1], (size_t)(nev - drop - 1) * sizeof evs[0]);
        nev--;
    }
    AsjEvent *e = &evs[nev++];
    memset(e, 0, sizeof *e);
    e->job = j->id;
    e->kind = j->kind;
    e->repo = j->repo;
    e->state = state;
    e->pct = pct;
    snprintf(e->pkg, sizeof e->pkg, "%s", j->pkg);
    snprintf(e->phase, sizeof e->phase, "%s", phase ? phase : "");
    snprintf(e->file, sizeof e->file, "%s", file ? file : "");
    snprintf(e->error, sizeof e->error, "%s", error ? error : "");
}
static void ev(const Job *j, int state, const char *phase, int pct, const char *file, const char *error) {
    pthread_mutex_lock(&mu);
    push_ev(j, state, phase, pct, file, error);
    pthread_mutex_unlock(&mu);
}

int asj_take(AsjEvent *out, int max) {
    pthread_mutex_lock(&mu);
    int n = nev < max ? nev : max;
    memcpy(out, evs, (size_t)n * sizeof *out);
    memmove(evs, evs + n, (size_t)(nev - n) * sizeof *evs);
    nev -= n;
    pthread_mutex_unlock(&mu);
    return n;
}

/* ---- files ---- */

static int open_store(void) { return as_open_dir(home); }

static int hash_fd(int fd, uint64_t *size, char hex[65]) {
    Sha256 h;
    sha256_init(&h);
    /* on the heap: a __thread buffer this size went into every thread's static TLS, and the watchdog's 64 KiB-stack
     * thread (wdog.c) could no longer be created (pthread_create EINVAL) */
    enum { BUF = 1 << 16 };
    char *buf = malloc(BUF);
    if (!buf) return -1;
    uint64_t n = 0;
    off_t off = 0;
    for (;;) {
        ssize_t r = pread(fd, buf, BUF, off);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) { free(buf); return -1; }
        if (r == 0) break;
        sha256_update(&h, buf, (size_t)r);
        n += (uint64_t)r;
        off += r;
    }
    free(buf);
    uint8_t d[32];
    sha256_final(&h, d);
    hex_encode(d, 32, hex);
    *size = n;
    return 0;
}

/* the file at dir/name has exactly size bytes and that SHA-256 (a regular file of ours, no link) */
static int file_matches(int dir, const char *name, long long size, const char *sha) {
    int fd = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return 0;
    struct stat st;
    uint64_t got = 0;
    char hex[65];
    int ok = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == getuid() && st.st_size == size && !hash_fd(fd, &got, hex) &&
             got == (uint64_t)size && !strcmp(hex, sha);
    close(fd);
    return ok;
}

static void rm_contents(int dir) {
    int d = dup(dir);
    DIR *dp = d >= 0 ? fdopendir(d) : NULL;
    if (!dp) { if (d >= 0) close(d); return; }
    for (struct dirent *e; (e = readdir(dp));) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        unlinkat(dir, e->d_name, 0);
    }
    closedir(dp);
}

/* ---- lord-fetch: one FQ_FDROID download into dir/name (created O_EXCL); → an O_RDONLY descriptor of it, or -1 with err.
 * The body is checked by the caller through that descriptor, after lord-fetch has exited (no other writer left). ---- */
static int download_once(Job *j, int repo, int what, const char *path, uint64_t max, int dir, const char *name, uint64_t expect,
                         char err[ASJ_ERR_MAX], int *timedout) {
    *timedout = 0;
    snprintf(err, ASJ_ERR_MAX, "android.net");
    if (!fdg_request_ok(repo, what, path, max)) return -1;
    unlinkat(dir, name, 0);
    int wfd = openat(dir, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (wfd < 0) { if (errno == ENOSPC) snprintf(err, ASJ_ERR_MAX, "android.noSpace"); return -1; }
    int rfd = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    struct stat a, b;
    if (rfd < 0 || fstat(wfd, &a) || fstat(rfd, &b) || a.st_ino != b.st_ino || a.st_dev != b.st_dev) {
        if (rfd >= 0) close(rfd);
        close(wfd);
        unlinkat(dir, name, 0);
        return -1;
    }
    int ok = 0;
    if (test_fetch) {
        int r = test_fetch(repo, what, path, max, wfd);
        close(wfd);
        ok = r == 0;
        if (r == ETIMEDOUT) *timedout = 1;
    } else {
        FetchHelper h = { -1, 0 };
        int sock = -1;
        char why[200];
        /* every way it can fail says so in lord-server's log (compositor.log; ws237 e2e: a failed first refresh left no
         * line, as only lord-fetch's own errors were written) */
        if (fetch_helper_start(fetch_bin, &h)) {
            fprintf(stderr, "android store: lord-fetch couldn't start (%s)\n", fetch_bin[0] ? fetch_bin : "not installed");
            snprintf(err, ASJ_ERR_MAX, "android.helperMissing");
            close(wfd);
        } else if ((sock = fetch_connect_why(NC_ANDROID_STORE, fdg_host(repo), why, sizeof why)) < 0) {
            fprintf(stderr, "android store: %s%s: couldn't connect: %s\n", fdg_host(repo), path, why);
            if (sock == FETCH_CONNECT_TIMEOUT) *timedout = 1;
            close(wfd);
        } else {
            JBuf jb;
            jb_init(&jb);
            jb_printf(&jb, "{\"repo\":%d,\"what\":", repo);
            jb_str(&jb, fdg_what_name(what));
            jb_raw(&jb, ",\"path\":");
            jb_str(&jb, path);
            jb_printf(&jb, ",\"max\":%llu}", (unsigned long long)max);
            int fds[2] = { sock, wfd };
            static uint32_t serial;
            uint32_t id = __atomic_add_fetch(&serial, 1, __ATOMIC_RELAXED);
            int sent = !jb.oom && jb.p && doc_send(h.fd, FQ_FDROID, id, jb.p, jb.n, fds, 2) == 0;
            jb_free(&jb);
            close(sock);
            close(wfd);
            double end = mono() + 3 * 3600 + 60;
            int last = -1;
            if (!sent) fprintf(stderr, "android store: %s%s: the request couldn't be sent to lord-fetch\n", fdg_host(repo), path);
            while (sent) {
                struct pollfd p = { h.fd, POLLIN, 0 };
                int r = poll(&p, 1, 500);
                if (r < 0 && errno == EINTR) continue;
                if (r < 0 || mono() > end) { fprintf(stderr, "android store: %s%s: no answer from lord-fetch\n", fdg_host(repo), path); break; }
                if (r == 0) {
                    if (j && expect) {
                        struct stat s;
                        int pct = !fstat(rfd, &s) ? (int)((uint64_t)s.st_size * 100 / expect) : 0;
                        if (pct > 99) pct = 99;
                        if (pct != last) { last = pct; ev(j, 0, "download", pct, NULL, NULL); }
                    }
                    continue;
                }
                DocMsg m;
                if (doc_recv(h.fd, &m)) { fprintf(stderr, "android store: %s%s: lord-fetch ended without an answer\n", fdg_host(repo), path); break; }
                if (m.h.id == id && m.h.op == FR_FDROID && !m.nfds && m.json) ok = 1;
                else if (m.h.op == FR_ERR && m.json) {
                    JDoc d;
                    if (!json_parse(m.json, m.len, &d, NULL, 0)) {
                        const char *e = json_str(d.root, "error"), *dt = json_str(d.root, "detail");
                        fprintf(stderr, "android store: %s%s: %s %s\n", fdg_host(repo), path, e ? e : "?", dt ? dt : "");
                        if (e && !strcmp(e, "write")) snprintf(err, ASJ_ERR_MAX, "android.noSpace");
                        json_free(&d);
                    }
                }
                doc_msg_free(&m);
                break;
            }
        }
        fetch_helper_stop(&h);                 /* it has exited (or was killed): nobody else holds the file */
    }
    if (!ok) { close(rfd); unlinkat(dir, name, 0); return -1; }
    return rfd;
}

/* one download; a refresh's (the entry and the index) is tried once more when the connection timed out: ws237 e2e, the
 * session's first F-Droid refresh failed after ~28 s (its cause unknown; consistent with two addresses at 15 s each),
 * the next one worked */
static int download(Job *j, int repo, int what, const char *path, uint64_t max, int dir, const char *name, uint64_t expect,
                    char err[ASJ_ERR_MAX]) {
    int timedout = 0;
    int fd = download_once(j, repo, what, path, max, dir, name, expect, err, &timedout);
    if (fd < 0 && timedout && (what == FDG_ENTRY || what == FDG_INDEX)) {
        fprintf(stderr, "android store: %s%s: timed out; trying once more\n", fdg_host(repo), path);
        fd = download_once(j, repo, what, path, max, dir, name, expect, err, &timedout);
    }
    return fd;
}

/* ---- lord-fdroid ---- */

/* runs lord-fdroid with argv, stdin in_fd, fd 3 fd3 (or none), its output in a memfd → 0 with *out (malloc'd) / *n; -1
 * with err (android.helperMissing when it can't start, else bad_code) */
static int run_fdroid(char *const argv[], int in_fd, int fd3, char **out, size_t *n, const char *bad_code, char err[ASJ_ERR_MAX]) {
    *out = NULL;
    *n = 0;
    struct stat st;
    if (stat(fdroid_bin, &st) || !S_ISREG(st.st_mode) || (st.st_uid != 0 && st.st_uid != geteuid()) || (st.st_mode & 022)) {
        snprintf(err, ASJ_ERR_MAX, "android.helperMissing");
        return -1;
    }
    int mem = memfd_create("lordos-fdroid-out", MFD_CLOEXEC);
    if (mem < 0) { snprintf(err, ASJ_ERR_MAX, "android.helperMissing"); return -1; }
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, in_fd, 0);
    posix_spawn_file_actions_adddup2(&fa, mem, 1);
    if (fd3 >= 0) posix_spawn_file_actions_adddup2(&fa, fd3, 3);
    posix_spawn_file_actions_addclosefrom_np(&fa, fd3 >= 0 ? 4 : 3);
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    sigset_t none, all;
    sigemptyset(&none);
    sigfillset(&all);
    posix_spawnattr_setsigmask(&at, &none);
    posix_spawnattr_setsigdefault(&at, &all);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
    char *envp[] = { NULL };
    pid_t pid;
    int e = posix_spawn(&pid, fdroid_bin, &fa, &at, argv, envp);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    if (e) { close(mem); snprintf(err, ASJ_ERR_MAX, "android.helperMissing"); return -1; }
    int status = 0;
    double end = mono() + 150;
    for (;;) {
        pid_t w = waitpid(pid, &status, WNOHANG);
        if (w == pid) break;
        if (w < 0 && errno != EINTR) { status = -1; break; }
        if (mono() > end) { kill(pid, SIGKILL); waitpid(pid, &status, 0); status = -1; break; }
        struct timespec ts = { 0, 20 * 1000 * 1000 };
        nanosleep(&ts, NULL);
    }
    int code = status >= 0 && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    off_t size = lseek(mem, 0, SEEK_END);
    if (code || size <= 0 || (uint64_t)size > LINES_MAX) {
        close(mem);
        if (code) fprintf(stderr, "android store: lord-fdroid %s ended with %d\n", argv[1] ? argv[1] : "", code);
        snprintf(err, ASJ_ERR_MAX, "%s", code == 127 ? "android.helperMissing" : bad_code);
        return -1;
    }
    char *b = malloc((size_t)size + 1);
    size_t have = 0;
    while (b && have < (size_t)size) {
        ssize_t r = pread(mem, b + have, (size_t)size - have, (off_t)have);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        have += (size_t)r;
    }
    close(mem);
    if (!b || have != (size_t)size) { free(b); snprintf(err, ASJ_ERR_MAX, "%s", bad_code); return -1; }
    b[have] = 0;
    *out = b;
    *n = have;
    return 0;
}

/* ---- refresh and load ---- */

/* the line index of repository r's cached pair in lang (built with lord-fdroid when it isn't there or doesn't match the
 * state) into c; 0 ok, -1 with err */
static int load_repo(int store, int r, const char *lang, AsCatalog *c, char err[ASJ_ERR_MAX]) {
    const char *id = fdg_id(r), *fp = repo_fp(r);
    int rd = as_subdir(store, id);
    if (rd < 0) { snprintf(err, ASJ_ERR_MAX, "android.noSpace"); return -1; }
    long long sts = 0, ets = 0;
    char ssha[65], esha[65], why[200], name[40];
    snprintf(name, sizeof name, "lines-%s", lang);
    if (as_state_load(rd, &sts, ssha)) { close(rd); err[0] = 0; return 1; }          /* never fetched: nothing to show */
    size_t n = 0;
    char *lines = as_read_small(rd, name, LINES_MAX, &n);
    int ok = 0;
    if (lines) {
        AsCatalog t = { 0 };
        ok = !as_catalog_add(&t, r, lines, n, fp, &ets, esha, why, sizeof why) && ets == sts && !strcmp(esha, ssha);
        as_catalog_free(&t);
        if (!ok) { free(lines); lines = NULL; }
    }
    if (!lines) {
        /* this language's lines from the cached pair: lord-fdroid checks the signature and the index's hash again */
        int jf = openat(rd, "entry.jar", O_RDONLY | O_NOFOLLOW | O_CLOEXEC), xf = openat(rd, "index-v2.json", O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
        char *argv[] = { "lord-fdroid", (char *)fp, (char *)lang, NULL };
        int rc = jf >= 0 && xf >= 0 ? run_fdroid(argv, jf, xf, &lines, &n, "android.signature", err) : (snprintf(err, ASJ_ERR_MAX, "android.signature"), -1);
        if (jf >= 0) close(jf);
        if (xf >= 0) close(xf);
        if (rc) { close(rd); return -1; }
        AsCatalog t = { 0 };
        ok = !as_catalog_add(&t, r, lines, n, fp, &ets, esha, why, sizeof why) && ets == sts && !strcmp(esha, ssha);
        as_catalog_free(&t);
        if (!ok) { fprintf(stderr, "android store: %s: %s\n", id, why); free(lines); close(rd); snprintf(err, ASJ_ERR_MAX, "android.signature"); return -1; }
        if (as_write_file(rd, name, lines, n)) fprintf(stderr, "android store: %s: the line index couldn't be kept\n", id);
    }
    close(rd);
    int bad = as_catalog_add(c, r, lines, n, fp, &ets, esha, why, sizeof why);
    free(lines);
    if (bad) { snprintf(err, ASJ_ERR_MAX, "android.signature"); return -1; }
    err[0] = 0;
    return 0;
}

static void load_all(int store) {
    comm_reload(store);
    char lang[16];
    cur_lang(lang);
    AsCatalog c = { 0 };
    char errs[AS_REPOS_PUBLIC][ASJ_ERR_MAX];
    for (int r = 0; r < AS_REPOS_PUBLIC; r++) {
        errs[r][0] = 0;
        if (as_repo_on(store, r)) load_repo(store, r, lang, &c, errs[r]);
    }
    pthread_mutex_lock(&mu);
    as_catalog_free(&cat);
    cat = c;
    snprintf(cat_lang, sizeof cat_lang, "%s", lang);
    cat_loaded = 1;
    for (int r = 0; r < AS_REPOS_PUBLIC; r++) if (errs[r][0] && !repo_err[r][0]) snprintf(repo_err[r], ASJ_ERR_MAX, "%s", errs[r]);
    pthread_mutex_unlock(&mu);
}

static int refresh_repo(int store, int r, char err[ASJ_ERR_MAX]) {
    const char *id = fdg_id(r), *fp = repo_fp(r);
    int rd = as_subdir(store, id), td = as_subdir(store, "tmp");
    char tjar[48], tidx[48];
    snprintf(tjar, sizeof tjar, "%s.entry.jar", id);
    snprintf(tidx, sizeof tidx, "%s.index-v2.json", id);
    int rc = -1, jf = -1, xf = -1;
    char *out = NULL;
    size_t n = 0;
    if (rd < 0 || td < 0) { snprintf(err, ASJ_ERR_MAX, "android.noSpace"); goto end; }
    jf = download(NULL, r, FDG_ENTRY, "/entry.jar", FDG_ENTRY_MAX, td, tjar, 0, err);
    if (jf < 0) goto end;
    char *argv_e[] = { "lord-fdroid", "--entry", (char *)fp, NULL };
    if (run_fdroid(argv_e, jf, -1, &out, &n, "android.signature", err)) goto end;
    FdLine *l = malloc(sizeof *l);
    int good = l && n >= 2 && out[n - 1] == '\n' && !fdline_parse(out, n - 1, l) && l->type == 'N' && !strcmp(l->f[0], fp);
    long long ts = good ? strtoll(l->f[1], NULL, 10) : 0, isize = good ? strtoll(l->f[4], NULL, 10) : 0;
    char isha[65] = "";
    if (good) memcpy(isha, l->f[3], 65);
    free(l);
    free(out);
    out = NULL;
    if (!good || isize <= 0 || (uint64_t)isize > FDG_INDEX_MAX) { snprintf(err, ASJ_ERR_MAX, "android.signature"); goto end; }
    long long sts = 0;
    char ssha[65];
    as_state_load(rd, &sts, ssha);
    if (as_replay_check(ts, as_floor_load(store, id, fp), sts)) {
        fprintf(stderr, "android store: %s: the signed entry (%lld) is older than the one already read: refused (replay?)\n", id, ts);
        snprintf(err, ASJ_ERR_MAX, "android.replay");
        goto end;
    }
    if (as_floor_raise(store, id, fp, ts)) { snprintf(err, ASJ_ERR_MAX, "android.noSpace"); goto end; }
    if (!file_matches(rd, "index-v2.json", isize, isha)) {
        xf = download(NULL, r, FDG_INDEX, "/index-v2.json", (uint64_t)isize, td, tidx, 0, err);
        if (xf < 0) goto end;
        uint64_t got = 0;
        char hex[65];
        if (hash_fd(xf, &got, hex) || got != (uint64_t)isize || strcmp(hex, isha)) {
            fprintf(stderr, "android store: %s: index-v2.json isn't the one the signed entry names\n", id);
            snprintf(err, ASJ_ERR_MAX, "android.hash");
            unlinkat(td, tidx, 0);
            goto end;
        }
        if (renameat(td, tidx, rd, "index-v2.json")) { unlinkat(td, tidx, 0); snprintf(err, ASJ_ERR_MAX, "android.noSpace"); goto end; }
        close(xf);
        xf = -1;
    }
    if (renameat(td, tjar, rd, "entry.jar")) { snprintf(err, ASJ_ERR_MAX, "android.noSpace"); goto end; }
    close(jf);
    jf = -1;
    if (as_state_save(rd, ts, isha)) { snprintf(err, ASJ_ERR_MAX, "android.noSpace"); goto end; }
    /* the line index in the session's language is built and checked by load_repo (its E line must name this entry) */
    err[0] = 0;
    rc = 0;
end:
    free(out);
    if (jf >= 0) close(jf);
    if (xf >= 0) close(xf);
    if (td >= 0) { unlinkat(td, tjar, 0); unlinkat(td, tidx, 0); close(td); }
    if (rd >= 0) close(rd);
    return rc;
}

static void do_refresh(Job *j) {
    int store = open_store();
    if (store < 0) { ev(j, -1, NULL, -1, NULL, "android.noSpace"); return; }
    int first = -1;
    for (int r = 0; r < AS_REPOS_PUBLIC; r++) {
        if (!as_repo_on(store, r)) continue;
        ev(j, 0, fdg_id(r), -1, NULL, NULL);
        char err[ASJ_ERR_MAX];
        int bad = refresh_repo(store, r, err);
        if (bad) fprintf(stderr, "android store: %s: the refresh failed: %s\n", fdg_id(r), err);
        pthread_mutex_lock(&mu);
        snprintf(repo_err[r], ASJ_ERR_MAX, "%s", bad ? err : "");
        if (bad && first < 0) first = r;
        pthread_mutex_unlock(&mu);
    }
    if (as_repo_on(store, AS_REPO_COMM) && have_key && ac_arch()) {
        ev(j, 0, "commercial", -1, NULL, NULL);
        char err[ASJ_ERR_MAX];
        int bad = comm_refresh(store, err);
        /* no list published for this machine yet: quiet, the cached list (if any) stays in use */
        if (bad && !strcmp(err, "android.noList")) { bad = 0; fprintf(stderr, "android store: commercial: no list published for %s\n", ac_arch()); }
        else if (bad) fprintf(stderr, "android store: commercial: the refresh failed: %s\n", err);
        pthread_mutex_lock(&mu);
        snprintf(repo_err[AS_REPO_COMM], ASJ_ERR_MAX, "%s", bad ? err : "");
        /* its failure shows on its own row in Settings; it never fails the repositories' refresh */
        pthread_mutex_unlock(&mu);
    }
    load_all(store);
    /* the vendors asked only when the person asked (Refresh, Store → Updates): never with the daily refresh */
    if (j->n && clist) { ev(j, 0, "updates", -1, NULL, NULL); comm_check_updates(store); }
    close(store);
    char e[ASJ_ERR_MAX] = "";
    pthread_mutex_lock(&mu);
    if (first >= 0) memcpy(e, repo_err[first], sizeof e);
    pthread_mutex_unlock(&mu);
    if (e[0]) ev(j, -1, NULL, -1, NULL, e);
    else ev(j, 1, NULL, -1, NULL, NULL);
}

/* ---- assets ---- */

static void prune_assets(int ad) {
    for (int round = 0; round < 64; round++) {
        int d = dup(ad);
        DIR *dp = d >= 0 ? fdopendir(d) : NULL;
        if (!dp) { if (d >= 0) close(d); return; }
        long long total = 0, oldest_t = LLONG_MAX;
        char oldest[300] = "";
        for (struct dirent *e; (e = readdir(dp));) {
            struct stat st;
            if (e->d_name[0] == '.' || fstatat(ad, e->d_name, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode)) continue;
            total += st.st_size;
            if (st.st_mtime < oldest_t) { oldest_t = st.st_mtime; snprintf(oldest, sizeof oldest, "%s", e->d_name); }
        }
        closedir(dp);
        if (total <= AS_ASSETS_MAX || !oldest[0]) return;
        unlinkat(ad, oldest, 0);
    }
}

static void do_asset(Job *j) {
    int store = open_store(), ad = store >= 0 ? as_subdir(store, "assets") : -1, td = store >= 0 ? as_subdir(store, "tmp") : -1;
    char name[100], part[120], file[sizeof store_path + 128], err[ASJ_ERR_MAX] = "android.noSpace";
    int ok = ad >= 0 && td >= 0 && !as_asset_name(j->sha, j->path, name, sizeof name);
    if (ok && file_matches(ad, name, j->size, j->sha)) {
        utimensat(ad, name, NULL, AT_SYMLINK_NOFOLLOW);              /* used now: the last to go */
    } else if (ok) {
        snprintf(part, sizeof part, "asset-%d.part", j->id);
        int fd = download(NULL, j->repo, FDG_FILE, j->path, (uint64_t)j->size, td, part, 0, err);
        uint64_t got = 0;
        char hex[65];
        ok = fd >= 0 && !hash_fd(fd, &got, hex) && got == (uint64_t)j->size && !strcmp(hex, j->sha);
        if (fd >= 0 && !ok) snprintf(err, sizeof err, "android.hash");
        if (fd >= 0) close(fd);
        if (ok && renameat(td, part, ad, name)) { ok = 0; snprintf(err, sizeof err, "android.noSpace"); }
        unlinkat(td, part, 0);
        if (ok) prune_assets(ad);
    }
    snprintf(file, sizeof file, "%s/assets/%s", store_path, name);
    if (ok) ev(j, 1, NULL, -1, file, NULL);
    else ev(j, -1, NULL, -1, NULL, err);
    if (ad >= 0) close(ad);
    if (td >= 0) close(td);
    if (store >= 0) close(store);
}

/* ---- install and remove ---- */

static int wait_android(Job *j) {
    if (ready_fn && ready_fn()) return 0;
    ev(j, 0, "waiting", -1, NULL, NULL);
    double t0 = mono(), end = t0 + ASJ_WAIT_ANDROID_S, gone = 0;
    int seen = 0;
    while (mono() < end) {
        struct timespec ts = { 0, 250 * 1000 * 1000 };
        nanosleep(&ts, NULL);
        if (ready_fn && ready_fn()) return 0;
        if (!running_fn) continue;
        double now = mono();
        if (running_fn()) { seen = 1; gone = 0; }
        else if (seen) {
            /* it ran and stopped: the person stopped it (or it failed); never waited out */
            if (!gone) gone = now;
            else if (now - gone >= ASJ_GONE_S) { fprintf(stderr, "android store: %s: Android stopped while the job waited for it\n", j->pkg); return -1; }
        } else if (now - t0 >= start_grace) {
            fprintf(stderr, "android store: %s: Android didn't start within %d s\n", j->pkg, start_grace);
            return -1;
        }
    }
    fprintf(stderr, "android store: %s: Android's launcher wasn't up within %d s\n", j->pkg, ASJ_WAIT_ANDROID_S);
    return -1;
}

/* hands the admin request to the main thread and waits for its answer; 1 OK with ok_code, 0 ERR (code in out), -1 none */
static int admin_step(Job *j, const char *ok_code, char out[ASJ_ERR_MAX]) {
    pthread_mutex_lock(&mu);
    j->want_admin = 1;
    j->admin_id = 0;
    j->admin_done = 0;
    pthread_mutex_unlock(&mu);
    if (wake_fd >= 0) { uint64_t one = 1; if (write(wake_fd, &one, sizeof one) < 0) { /* already set */ } }
    struct timespec dl;
    clock_gettime(CLOCK_REALTIME, &dl);
    dl.tv_sec += ADMIN_WAIT_S;
    pthread_mutex_lock(&mu);
    while (!j->admin_done) if (pthread_cond_timedwait(&admin_cv, &mu, &dl) == ETIMEDOUT) break;
    int done = j->admin_done, ok = j->admin_ok;
    snprintf(out, ASJ_ERR_MAX, "%s", j->admin_code);
    j->want_admin = 0;
    j->admin_id = -1;                            /* a late answer is dropped */
    pthread_mutex_unlock(&mu);
    if (!done) return -1;
    return ok && !strcmp(out, ok_code) ? 1 : 0;
}

/* an admin error code as the Store shows it: one of the closed list, else the fallback */
static void admin_code_of(const char *got, const char *fallback, char out[ASJ_ERR_MAX]) {
    static const char *const known[] = { "android.apkMismatch", "android.notRunning", "android.installRefused",
                                         "android.installUnconfirmed", "android.installFailed", "android.removeRefused",
                                         "android.removeFailed", "android.busy", "android.badArgs", "android.noSpace",
                                         "android.helperMissing", "android.leftovers", NULL };
    for (int i = 0; known[i]; i++) if (!strcmp(got, known[i])) { snprintf(out, ASJ_ERR_MAX, "%s", got); return; }
    snprintf(out, ASJ_ERR_MAX, "%s", fallback);
}

/* the origin pkg's installed.tsv record names (its repo id), or "" when there is none */
static void installed_origin(int store, const char *pkg, char repo[16]) {
    repo[0] = 0;
    AsInst *all = store >= 0 ? calloc(AS_INSTALLED_MAX, sizeof *all) : NULL;
    int k = all ? as_installed_load(store, all, AS_INSTALLED_MAX) : 0;
    for (int i = 0; i < k; i++) if (!strcmp(all[i].pkg, pkg)) snprintf(repo, 16, "%s", all[i].repo);
    free(all);
}

/* pkg's commercial records (meta.tsv, latest.tsv) dropped: the app isn't (or no longer) the commercial origin's */
static void comm_meta_drop(int store, const char *pkg) {
    int cd = store >= 0 ? as_subdir(store, "commercial") : -1;
    if (cd < 0) return;
    as_meta_set(cd, "meta.tsv", NULL, pkg);
    as_meta_set(cd, "latest.tsv", NULL, pkg);
    close(cd);
    comm_metas_reload(store);
}

/* One version (j: repo, pkg, code, size, path, sha, signer): download, checks, the admin step. 1 installed, else 0 with
 * err. Progress events go out; the end's is the caller's. */
static int install_one(Job *j, char err[ASJ_ERR_MAX]) {
    int store = open_store(), ad = store >= 0 ? as_subdir(store, "apk") : -1;
    char part[AS_PKG_MAX + 64], final[AS_PKG_MAX + 40], got[ASJ_ERR_MAX];
    snprintf(err, ASJ_ERR_MAX, "android.noSpace");
    int fd = -1, hf = -1, ok = 0, staged = 0;
    char *out = NULL;
    size_t n = 0;
    if (ad < 0 || as_apk_name(j->pkg, j->code, final, sizeof final)) goto end;
    snprintf(part, sizeof part, ".%s.part", final);
    /* an app updates only from the origin it was installed from: one the commercial origin installed never takes an
     * F-Droid or IzzyOnDroid version (it is removed first), before anything is fetched */
    char was[16];
    installed_origin(store, j->pkg, was);
    if (!strcmp(was, "commercial")) {
        fprintf(stderr, "android store: %s: installed from the commercial origin; refused from %s\n", j->pkg, as_origin_id(j->repo));
        snprintf(err, ASJ_ERR_MAX, "android.otherOrigin");
        goto end;
    }
    ev(j, 0, "download", 0, NULL, NULL);
    fd = download(j, j->repo, FDG_FILE, j->path, (uint64_t)j->size, ad, part, (uint64_t)j->size, err);
    if (fd < 0) goto end;
    ev(j, 0, "verify", -1, NULL, NULL);
    uint64_t size = 0;
    char hex[65];
    if (hash_fd(fd, &size, hex) || size != (uint64_t)j->size || strcmp(hex, j->sha)) { snprintf(err, ASJ_ERR_MAX, "android.hash"); goto end; }
    /* the APK's own identity, read by the sandboxed lord-fdroid from a descriptor of its own (no shared offset) */
    hf = openat(ad, part, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    struct stat a, b;
    if (hf < 0 || fstat(hf, &a) || fstat(fd, &b) || a.st_ino != b.st_ino || a.st_dev != b.st_dev) { snprintf(err, ASJ_ERR_MAX, "android.apkMismatch"); goto end; }
    char *argv[] = { "lord-fdroid", "--apk", NULL };
    if (run_fdroid(argv, hf, -1, &out, &n, "android.apkMismatch", err)) goto end;
    char ppkg[AS_PKG_MAX + 1], psig[65], plin[FD_LINEAGE_MAX][65];
    long long pcode = 0;
    int pmin = -1, nlin = 0;
    /* the index's signer: the one Android 16 verifies, or an older certificate whose rotation to it verified */
    /* microG's two packages (M2): the APK's own signer must be microG's certificate, exactly (no rotation), whatever the
     * index's signer field says (it lists the Google certificate microG presents) */
    const char *pin = as_signer_pin(j->repo, j->pkg);
    if (as_parse_p(out, n, ppkg, &pcode, psig, &pmin, plin, &nlin) || strcmp(ppkg, j->pkg) || pcode != j->code ||
        (pin ? strcmp(psig, pin) != 0 : (!j->signer[0] || !as_p_signer_ok(j->signer, psig, (const char (*)[65])plin, nlin)))) {
        fprintf(stderr, "android store: %s %lld: the APK isn't the one the signed index names (package, versionCode or signer)\n", j->pkg, j->code);
        snprintf(err, ASJ_ERR_MAX, "android.apkMismatch");
        goto end;
    }
    if (pmin > AS_SDK) { snprintf(err, ASJ_ERR_MAX, "android.incompatible"); goto end; }
    unlinkat(ad, final, 0);
    if (renameat2(ad, part, ad, final, RENAME_NOREPLACE)) { snprintf(err, ASJ_ERR_MAX, "android.noSpace"); goto end; }
    staged = 1;
    if (wait_android(j)) { snprintf(err, ASJ_ERR_MAX, "android.notRunning"); goto end; }
    ev(j, 0, "install", -1, NULL, NULL);
    int r = admin_step(j, "android.installed", got);
    if (r == 1) {
        if (as_installed_set(store, j->pkg, j->code, as_origin_id(j->repo), now_ms())) fprintf(stderr, "android store: %s: installed, but the record couldn't be written\n", j->pkg);
        comm_meta_drop(store, j->pkg);        /* a stale commercial record (an app once installed there) says nothing now */
        ok = 1;
    } else if (r == 0) admin_code_of(got, "android.installFailed", err);
    else snprintf(err, ASJ_ERR_MAX, "android.installUnconfirmed");
end:
    free(out);
    if (fd >= 0) close(fd);
    if (hf >= 0) close(hf);
    if (ad >= 0) { unlinkat(ad, part, 0); if (staged || ok) unlinkat(ad, final, 0); close(ad); }
    if (store >= 0) close(store);
    return ok;
}

static int install_comm(Job *j, char err[ASJ_ERR_MAX]);
static void do_install(Job *j) {
    char err[ASJ_ERR_MAX];
    if (j->repo == AS_REPO_COMM ? install_comm(j, err) : install_one(j, err)) ev(j, 1, NULL, -1, NULL, NULL);
    else ev(j, -1, NULL, -1, NULL, err);
}

/* 1 removed, else 0 with err (progress events only) */
static int remove_one(Job *j, char err[ASJ_ERR_MAX]) {
    char got[ASJ_ERR_MAX];
    int ok = 0;
    snprintf(err, ASJ_ERR_MAX, "android.notRunning");
    if (!wait_android(j)) {
        ev(j, 0, "remove", -1, NULL, NULL);
        int r = admin_step(j, "android.removed", got);
        if (r == 1) {
            int store = open_store();
            if (store < 0 || as_installed_set(store, j->pkg, 0, NULL, 0)) fprintf(stderr, "android store: %s: removed, but the record couldn't be updated\n", j->pkg);
            int cd = store >= 0 ? as_subdir(store, "commercial") : -1;
            if (cd >= 0) { as_meta_set(cd, "meta.tsv", NULL, j->pkg); as_meta_set(cd, "latest.tsv", NULL, j->pkg); close(cd); comm_metas_reload(store); }
            if (store >= 0) close(store);
            ok = 1;
        } else if (r == 0) admin_code_of(got, "android.removeFailed", err);
        else snprintf(err, ASJ_ERR_MAX, "android.installUnconfirmed");
    }
    return ok;
}

static void do_remove(Job *j) {
    char err[ASJ_ERR_MAX];
    if (remove_one(j, err)) ev(j, 1, NULL, -1, NULL, NULL);
    else ev(j, -1, NULL, -1, NULL, err);
}

/* ---- microG (LordOS-bridge docs/proto/microg-eval.md, X10+/X11+/M2; approved 2026-12-08) ----
 * One job for the person's switch, so its two installs (or removals) are one click's: on fetches microG's own repository
 * (its pinned key; only gms and vending are read from it), then installs microG Services and microG Companion, newest
 * compatible version each, every APK's signer microG's certificate exactly; off removes those of the two the Store
 * installed from microG's repository, Companion first. The choice itself (admin.c android-microg) is the SDK's step. */
static void microg_sub(Job *j, int sub) { pthread_mutex_lock(&mu); j->akind = sub; pthread_mutex_unlock(&mu); }

static void do_microg(Job *j) {
    static const char *const order[2] = { "com.google.android.gms", "com.android.vending" };
    char err[ASJ_ERR_MAX] = "android.noSpace";
    int ok = 0, store = open_store();
    if (store < 0) goto end;
    if (j->n) {
        ev(j, 0, "source", -1, NULL, NULL);
        if (refresh_repo(store, AS_REPO_MICROG, err)) { fprintf(stderr, "android store: microg: the refresh failed: %s\n", err); goto end; }
        char lang[16];
        cur_lang(lang);
        AsCatalog c = { 0 };
        if (load_repo(store, AS_REPO_MICROG, lang, &c, err)) { if (!err[0]) snprintf(err, ASJ_ERR_MAX, "android.signature"); as_catalog_free(&c); goto end; }
        Job plan[2];
        for (int i = 0; i < 2; i++) {
            const AsApp *a = as_find(&c, AS_REPO_MICROG, order[i]);
            const AsVer *v = NULL;
            for (int k = 0; a && k < a->nv && !v; k++) if (as_compat(&a->v[k], AS_SDK) == AS_OK) v = &a->v[k];
            if (!v) { snprintf(err, ASJ_ERR_MAX, a ? "android.incompatible" : "android.unknownApp"); as_catalog_free(&c); goto end; }
            plan[i] = *j;
            snprintf(plan[i].pkg, sizeof plan[i].pkg, "%s", order[i]);
            plan[i].repo = AS_REPO_MICROG;
            plan[i].code = as_code(v->code);
            plan[i].size = strtoll(v->size, NULL, 10);
            snprintf(plan[i].path, sizeof plan[i].path, "%s", v->path);
            snprintf(plan[i].sha, sizeof plan[i].sha, "%s", v->sha);
            snprintf(plan[i].signer, sizeof plan[i].signer, "%s", AS_MICROG_CERT);
        }
        as_catalog_free(&c);
        /* update (j->n == 2): only what is older than microG's newest; nothing to do says so (QA M-2) */
        int skip[2] = { 0, 0 };
        if (j->n == 2) {
            AsInst *all = calloc(AS_INSTALLED_MAX, sizeof *all);
            int k = all ? as_installed_load(store, all, AS_INSTALLED_MAX) : 0;
            for (int i = 0; i < 2; i++) skip[i] = as_microg_current(all, k, plan[i].pkg, plan[i].code);
            free(all);
            if (skip[0] && skip[1]) {
                microg_sub(j, 0);
                ev(j, 0, "uptodate", -1, NULL, NULL);
                ok = 1;
                goto end;
            }
        }
        for (int i = 0; i < 2; i++) {
            if (skip[i]) continue;
            pthread_mutex_lock(&mu);
            snprintf(j->pkg, sizeof j->pkg, "%s", plan[i].pkg);
            j->repo = plan[i].repo; j->code = plan[i].code; j->size = plan[i].size;
            memcpy(j->path, plan[i].path, sizeof j->path);
            memcpy(j->sha, plan[i].sha, sizeof j->sha);
            memcpy(j->signer, plan[i].signer, sizeof j->signer);
            j->akind = ASJ_INSTALL;
            pthread_mutex_unlock(&mu);
            if (!install_one(j, err)) goto end;
        }
        ok = 1;
    } else {
        AsInst *all = calloc(AS_INSTALLED_MAX, sizeof *all);
        int k = all ? as_installed_load(store, all, AS_INSTALLED_MAX) : -1;
        if (k < 0) { free(all); goto end; }
        /* each of the two is tried, whatever the other gave (QA M-3: a refused Companion left Services behind); the
         * first failure is the job's error, and what is still installed stays in installed.tsv for the card to list */
        ok = 1;
        char first[ASJ_ERR_MAX] = "";
        for (int i = 1; i >= 0; i--) {
            int have = 0;
            for (int x = 0; x < k; x++) if (!strcmp(all[x].pkg, order[i]) && !strcmp(all[x].repo, "microg")) have = 1;
            if (!have) continue;
            pthread_mutex_lock(&mu);
            snprintf(j->pkg, sizeof j->pkg, "%s", order[i]);
            j->repo = AS_REPO_MICROG;
            j->akind = ASJ_REMOVE;
            pthread_mutex_unlock(&mu);
            char e1[ASJ_ERR_MAX];
            if (!remove_one(j, e1)) { ok = 0; if (!first[0]) snprintf(first, sizeof first, "%s", e1); }
        }
        if (!ok) snprintf(err, ASJ_ERR_MAX, "%s", first);
        free(all);
    }
end:
    if (store >= 0) close(store);
    microg_sub(j, 0);
    if (ok) ev(j, 1, NULL, -1, NULL, NULL);
    else ev(j, -1, NULL, -1, NULL, err);
}

static void do_load(Job *j) {
    int store = open_store();
    if (store >= 0) { load_all(store); close(store); }
    ev(j, store >= 0 ? 1 : -1, NULL, -1, NULL, store >= 0 ? NULL : "android.noSpace");
}

/* ---- "Comerciales": official vendor APKs from the release-signed list (acomm.h; approved 2026-12-08, C1–C8) ---- */

/* one FQ_ACOMM request through lord-fetch (or the test's stand-in): 0 done (res), 1 a redirect (res->location: only an apk
 * asked of github.com), -1 failed with err. wfd: the file the body goes into (list, sig, apk; the caller closes it); rfd:
 * a reader of it for the progress (or -1) */
static int acomm_request(Job *j, const AcgReq *rq, int wfd, int rfd, uint64_t expect, AcgResult *res, char err[ASJ_ERR_MAX]) {
    memset(res, 0, sizeof *res);
    res->length = -1;
    snprintf(err, ASJ_ERR_MAX, "android.net");
    AcgReq r = *rq;
    int want_file = r.what == ACG_LIST || r.what == ACG_SIG || r.what == ACG_APK;
    if (!acg_request_ok(&r) || want_file != (wfd >= 0)) { snprintf(err, ASJ_ERR_MAX, "android.badArgs"); return -1; }
    int rc = -1;
    if (test_acomm) rc = test_acomm(&r, wfd, res, err);
    else {
        FetchHelper h = { -1, 0 };
        char why[200];
        int sock = -1;
        if (fetch_helper_start(fetch_bin, &h)) {
            fprintf(stderr, "android store: lord-fetch couldn't start (%s)\n", fetch_bin[0] ? fetch_bin : "not installed");
            snprintf(err, ASJ_ERR_MAX, "android.helperMissing");
            return -1;
        }
        if ((sock = fetch_connect_why(NC_ANDROID_STORE, r.host, why, sizeof why)) < 0) {
            fprintf(stderr, "android store: commercial: %s: couldn't connect: %s\n", r.host, why);
            fetch_helper_stop(&h);
            return -1;
        }
        char *json = malloc(16384);
        int jn = json ? acg_request_json(&r, json, 16384) : -1;
        int fds[2] = { sock, wfd };
        static uint32_t serial;
        uint32_t id = __atomic_add_fetch(&serial, 1, __ATOMIC_RELAXED);
        int sent = jn > 0 && doc_send(h.fd, FQ_ACOMM, id, json, (size_t)jn, fds, want_file ? 2 : 1) == 0;
        free(json);
        close(sock);
        double end = mono() + 3 * 3600 + 60;
        int last = -1;
        while (sent) {
            struct pollfd p = { h.fd, POLLIN, 0 };
            int pr = poll(&p, 1, 500);
            if (pr < 0 && errno == EINTR) continue;
            if (pr < 0 || mono() > end) { fprintf(stderr, "android store: commercial: %s: no answer from lord-fetch\n", r.host); break; }
            if (pr == 0) {
                if (j && rfd >= 0) {
                    struct stat s;
                    int pct = expect && !fstat(rfd, &s) ? (int)((uint64_t)s.st_size * 100 / expect) : -1;
                    if (pct > 99) pct = 99;
                    if (pct != last && pct >= 0) { last = pct; ev(j, 0, "download", pct, NULL, NULL); }
                }
                continue;
            }
            DocMsg m;
            if (doc_recv(h.fd, &m)) { fprintf(stderr, "android store: commercial: %s: lord-fetch ended without an answer\n", r.host); break; }
            JDoc d;
            int parsed = m.json && m.h.id == id && !json_parse(m.json, m.len, &d, NULL, 0);
            if (parsed && m.h.op == FR_ACOMM && !m.nfds) {
                const char *cap = json_str(d.root, "capture"), *mod = json_str(d.root, "modified"), *et = json_str(d.root, "etag");
                const JVal *b = json_get(d.root, "bytes"), *l = json_get(d.root, "length");
                if (cap && strlen(cap) <= AC_CAPTURE_MAX) snprintf(res->capture, sizeof res->capture, "%s", cap);
                if (b && b->type == J_NUM && b->num >= 0) res->bytes = (uint64_t)b->num;
                if (l && l->type == J_NUM && l->num >= -1 && l->num < 9e18) res->length = (long long)l->num;
                acg_clean_header(mod, res->modified, sizeof res->modified);
                acg_clean_header(et, res->etag, sizeof res->etag);
                rc = 0;
            } else if (parsed && m.h.op == FR_REDIRECT && !m.nfds) {
                const char *loc = json_str(d.root, "location");
                if (loc && strlen(loc) < sizeof res->location) { snprintf(res->location, sizeof res->location, "%s", loc); rc = 1; }
            } else if (parsed && m.h.op == FR_ERR) {
                const char *e = json_str(d.root, "error"), *dt = json_str(d.root, "detail");
                fprintf(stderr, "android store: commercial: %s: %s %s\n", r.host, e ? e : "?", dt ? dt : "");
                if (e && !strcmp(e, "nomatch")) snprintf(err, ASJ_ERR_MAX, "android.noUpdateInfo");
                else if (e && !strcmp(e, "status") && dt && !strcmp(dt, "404") && (r.what == ACG_LIST || r.what == ACG_SIG))
                    snprintf(err, ASJ_ERR_MAX, "android.noList");   /* nothing published (yet) for this machine: not a failure */
                else if (e && !strcmp(e, "write")) snprintf(err, ASJ_ERR_MAX, "android.noSpace");
                else if (e && !strcmp(e, "big")) snprintf(err, ASJ_ERR_MAX, "android.tooBig");
            }
            if (parsed) json_free(&d);
            doc_msg_free(&m);
            break;
        }
        fetch_helper_stop(&h);                     /* it has exited: nobody else holds the file */
    }
    if (rc == 0 && r.what == ACG_PAGE && !ac_capture_ok(res->capture, strlen(res->capture))) {
        snprintf(err, ASJ_ERR_MAX, "android.noUpdateInfo");
        rc = -1;
    }
    if (rc == 1 && (r.what != ACG_APK || strcmp(r.host, "github.com"))) rc = -1;   /* a redirect only where it may be one */
    return rc;
}

/* a file for lord-fetch to write into: dir/name created O_EXCL (any leftover removed first); the writer, and *rfd a reader
 * of the same file; -1 */
static int new_part(int dir, const char *name, int *rfd) {
    unlinkat(dir, name, 0);
    int wfd = openat(dir, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (wfd < 0) return -1;
    *rfd = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    struct stat a, b;
    if (*rfd < 0 || fstat(wfd, &a) || fstat(*rfd, &b) || a.st_ino != b.st_ino || a.st_dev != b.st_dev) {
        if (*rfd >= 0) close(*rfd);
        close(wfd);
        unlinkat(dir, name, 0);
        return -1;
    }
    return wfd;
}

/* the list (verified with the release key, then parsed for this machine) from bytes; NULL with why */
static AcList *comm_check(const char *text, size_t n, const char *sig, size_t sn, char *why, size_t wn) {
    if (!have_key || ac_sig_verify((const uint8_t *)text, n, sig, sn, rel_key)) { snprintf(why, wn, "signature"); return NULL; }
    AcList *l = malloc(sizeof *l);
    if (!l) { snprintf(why, wn, "memory"); return NULL; }
    if (ac_parse(text, n, ac_arch(), l, why, wn)) { free(l); return NULL; }
    return l;
}
static void comm_free(AcList *l) { if (l) { ac_free(l); free(l); } }

/* the cached list, checked again in full (signature, format, the state's sequence and SHA-256): NULL when none */
static AcList *comm_load(int store, long long *checked) {
    int cd = as_subdir(store, "commercial");
    if (cd < 0) return NULL;
    size_t n = 0, sn = 0, tn = 0;
    char *text = as_read_small(cd, "list.json", AC_LIST_MAX, &n), *sig = as_read_small(cd, "list.json.sig", AC_SIG_MAX, &sn);
    char *st = as_read_small(cd, "state", 256, &tn);
    close(cd);
    AcList *l = NULL;
    uint32_t seq = 0;
    char sha[65], why[160];
    if (text && sig && st && !ac_state_parse(st, tn, &seq, sha, checked)) {
        l = comm_check(text, n, sig, sn, why, sizeof why);
        if (l && (l->sequence != seq || strcmp(l->sha256, sha))) { comm_free(l); l = NULL; }
        else if (!l) fprintf(stderr, "android store: commercial: the cached list fails its check (%s)\n", why);
    }
    free(text);
    free(sig);
    free(st);
    return l;
}

static void comm_metas_reload(int store) {
    int cd = as_subdir(store, "commercial");
    AsMeta *m = calloc(AS_META_MAX, sizeof *m), *la = calloc(AS_META_MAX, sizeof *la);
    int nm = cd >= 0 && m ? as_meta_load(cd, "meta.tsv", m, AS_META_MAX) : 0, nl = cd >= 0 && la ? as_meta_load(cd, "latest.tsv", la, AS_META_MAX) : 0;
    if (cd >= 0) close(cd);
    pthread_mutex_lock(&mu);
    free(cmeta);
    free(clatest);
    cmeta = m;
    ncmeta = nm;
    clatest = la;
    nclatest = nl;
    pthread_mutex_unlock(&mu);
}

/* the list and the records read again (load_all) */
static void comm_reload(int store) {
    long long checked = 0;
    AcList *l = as_repo_on(store, AS_REPO_COMM) ? comm_load(store, &checked) : NULL;
    pthread_mutex_lock(&mu);
    comm_free(clist);
    clist = l;
    (void)checked;
    pthread_mutex_unlock(&mu);
    comm_metas_reload(store);
}

/* the cached list.json + .sig alone (no state): when they verify, its sequence and SHA-256 (else *seq untouched) */
static void comm_cached_floor(int cd, uint32_t *seq, char sha[65]) {
    size_t n = 0, sn = 0;
    char *text = as_read_small(cd, "list.json", AC_LIST_MAX, &n), *sig = as_read_small(cd, "list.json.sig", AC_SIG_MAX, &sn), why[160];
    AcList *l = text && sig ? comm_check(text, n, sig, sn, why, sizeof why) : NULL;
    if (l) {
        *seq = l->sequence;
        memcpy(sha, l->sha256, 65);
        comm_free(l);
    }
    free(text);
    free(sig);
}

/* the list and its signature from lordos.org, checked, kept: 0, or -1 with err (android.net, android.signature,
 * android.replay, android.noSpace) */
static int comm_refresh(int store, char err[ASJ_ERR_MAX]) {
    const char *arch = ac_arch();
    int td = as_subdir(store, "tmp"), cd = as_subdir(store, "commercial"), rc = -1;
    char *text = NULL, *sig = NULL;
    snprintf(err, ASJ_ERR_MAX, "android.noSpace");
    if (td < 0 || cd < 0) goto end;
    snprintf(err, ASJ_ERR_MAX, "android.incompatible");
    if (!arch) goto end;
    static const char *const names[2] = { "commercial.json", "commercial.json.sig" };
    size_t n = 0, sn = 0;
    for (int k = 0; k < 2; k++) {
        AcgReq r = { .what = k ? ACG_SIG : ACG_LIST };
        snprintf(r.arch, sizeof r.arch, "%s", arch);
        int rfd = -1, wfd = new_part(td, names[k], &rfd);
        if (wfd < 0) { snprintf(err, ASJ_ERR_MAX, "android.noSpace"); goto end; }
        AcgResult res;
        int got = acomm_request(NULL, &r, wfd, -1, 0, &res, err);
        close(wfd);
        close(rfd);
        if (got != 0) { if (got > 0) snprintf(err, ASJ_ERR_MAX, "android.net"); goto end; }
        char *b = as_read_small(td, names[k], k ? AC_SIG_MAX : AC_LIST_MAX, k ? &sn : &n);
        unlinkat(td, names[k], 0);
        if (!b) { snprintf(err, ASJ_ERR_MAX, "android.signature"); goto end; }
        if (k) sig = b; else text = b;
    }
    char why[160];
    AcList *l = comm_check(text, n, sig, sn, why, sizeof why);
    if (!l) { fprintf(stderr, "android store: commercial: the list was refused (%s)\n", why); snprintf(err, ASJ_ERR_MAX, "android.signature"); goto end; }
    size_t tn = 0;
    char *st = as_read_small(cd, "state", 256, &tn), psha[65] = "";
    uint32_t pseq = 0;
    long long pchk = 0;
    if (!st || ac_state_parse(st, tn, &pseq, psha, &pchk)) {
        /* no state (deleted, corrupt): the floor is the cached list's own sequence when it still verifies, never 0 */
        pseq = 0;
        psha[0] = 0;
        comm_cached_floor(cd, &pseq, psha);
        if (pseq) fprintf(stderr, "android store: commercial: no valid state; the cached list's sequence %u is the floor\n", pseq);
    }
    free(st);
    int acc = ac_accept(l->sequence, l->sha256, pseq, psha);
    if (acc) {
        fprintf(stderr, "android store: commercial: the list (sequence %u) is older than the one accepted (%u): refused (replay?)\n", l->sequence, pseq);
        snprintf(err, ASJ_ERR_MAX, "android.replay");
        comm_free(l);
        goto end;
    }
    char state[160];
    int sl = snprintf(state, sizeof state, "%u %s %lld\n", l->sequence, l->sha256, (long long)time(NULL));
    snprintf(err, ASJ_ERR_MAX, "android.noSpace");
    /* the state last: a crash between the files leaves a state that names the old list, which then fails its check */
    if (as_write_file(cd, "list.json", text, n) || as_write_file(cd, "list.json.sig", sig, sn) || as_write_file(cd, "state", state, (size_t)sl)) {
        comm_free(l);
        goto end;
    }
    comm_free(l);
    err[0] = 0;
    rc = 0;
end:
    free(text);
    free(sig);
    if (td >= 0) { unlinkat(td, "commercial.json", 0); unlinkat(td, "commercial.json.sig", 0); close(td); }
    if (cd >= 0) close(cd);
    return rc;
}

/* The rule's steps of e, in order (each step's request rebuilt here from the verified entry): 0 with the captures, -1 with
 * err (android.noUpdateInfo when a step found nothing) */
static int comm_rule(Job *j, const AcEntry *e, char caps[2][AC_CAPTURE_MAX + 1], int *ncaps, char err[ASJ_ERR_MAX]) {
    *ncaps = 0;
    for (int i = 0; i < e->nsteps; i++) {
        const AcStep *s = &e->steps[i];
        AcgReq r = { .what = ACG_PAGE, .source = s->source, .max = s->max };
        const char *cp[1] = { caps[0] };
        if (strlen(s->host) >= sizeof r.host || strlen(s->regex) >= sizeof r.regex ||
            ac_build_path(s->path, cp, i, r.path, sizeof r.path)) { snprintf(err, ASJ_ERR_MAX, "android.noUpdateInfo"); return -1; }
        snprintf(r.host, sizeof r.host, "%s", s->host);
        snprintf(r.regex, sizeof r.regex, "%s", s->regex);
        if (i) snprintf(r.cap1, sizeof r.cap1, "%s", caps[0]);
        if (j) ev(j, 0, "check", -1, NULL, NULL);
        AcgResult res;
        if (acomm_request(j, &r, -1, -1, 0, &res, err) != 0) {
            if (!strcmp(err, "android.badArgs")) snprintf(err, ASJ_ERR_MAX, "android.noUpdateInfo");
            return -1;
        }
        snprintf(caps[i], AC_CAPTURE_MAX + 1, "%s", res.capture);
        (*ncaps)++;
    }
    return 0;
}

static void caps_join(char caps[2][AC_CAPTURE_MAX + 1], int n, char *out, size_t cap) {
    snprintf(out, cap, "%s%s%s", n > 0 ? caps[0] : "", n > 1 ? "|" : "", n > 1 ? caps[1] : "");
}

/* the latest version of one installed app (its rule, or its fixed URL's headers) → latest.tsv */
static void comm_check_one(int cd, const AcEntry *e) {
    AsMeta m;
    memset(&m, 0, sizeof m);
    snprintf(m.pkg, sizeof m.pkg, "%s", e->pkg);
    m.length = -1;
    char err[ASJ_ERR_MAX];
    if (e->fixed) {
        AcgReq r = { .what = ACG_HEAD };
        snprintf(r.host, sizeof r.host, "%s", e->host);
        snprintf(r.path, sizeof r.path, "%s", e->path);
        AcgResult res;
        if (acomm_request(NULL, &r, -1, -1, 0, &res, err)) return;      /* a failed check keeps the last answer */
        m.length = res.length;
        snprintf(m.modified, sizeof m.modified, "%s", res.modified);
        snprintf(m.etag, sizeof m.etag, "%s", res.etag);
    } else {
        char caps[2][AC_CAPTURE_MAX + 1] = { "", "" };
        int n = 0;
        if (comm_rule(NULL, e, caps, &n, err)) return;
        caps_join(caps, n, m.caps, sizeof m.caps);
    }
    if (as_meta_set(cd, "latest.tsv", &m, NULL)) fprintf(stderr, "android store: commercial: %s: the check couldn't be kept\n", e->pkg);
}

/* asks the vendor of every app the Store installed from the list (one request, or the rule's steps, per app) */
static void comm_check_updates(int store) {
    int cd = as_subdir(store, "commercial");
    AsInst *all = calloc(AS_INSTALLED_MAX, sizeof *all);
    int k = all && cd >= 0 ? as_installed_load(store, all, AS_INSTALLED_MAX) : 0;
    for (int i = 0; i < k; i++) {
        if (strcmp(all[i].repo, "commercial")) continue;
        const AcEntry *e = clist ? ac_find(clist, all[i].pkg) : NULL;    /* the main worker is the only writer of clist */
        if (e) comm_check_one(cd, e);
    }
    free(all);
    if (cd >= 0) close(cd);
    comm_metas_reload(store);
}

/* the APK of e at (host, path) into ad/part: one 302 from github.com to a release asset host followed for a "github"
 * entry; → a reader of the file, or -1 with err. res: the final answer's headers, host: where it came from */
static int comm_download(Job *j, const AcEntry *e, const char *path, int ad, const char *part, uint64_t expect, AcgResult *res,
                         char host[254], char err[ASJ_ERR_MAX]) {
    AcgReq r = { .what = ACG_APK, .max = (uint64_t)e->max_size };
    snprintf(r.host, sizeof r.host, "%s", e->host);
    snprintf(r.path, sizeof r.path, "%s", path);
    for (int hop = 0; hop < 2; hop++) {
        int rfd = -1, wfd = new_part(ad, part, &rfd);
        if (wfd < 0) { snprintf(err, ASJ_ERR_MAX, "android.noSpace"); return -1; }
        int got = acomm_request(j, &r, wfd, rfd, expect, res, err);
        close(wfd);
        if (got == 0) { size_t hl = strnlen(r.host, 253); memcpy(host, r.host, hl); host[hl] = 0; return rfd; }
        close(rfd);
        unlinkat(ad, part, 0);
        char h[256], p[ACG_REDIRECT_PATH_MAX + 1];
        if (got != 1 || hop || !acg_redirect_ok(e->github, r.host, res->location, h, sizeof h, p, sizeof p)) {
            if (got == 1) { fprintf(stderr, "android store: commercial: %s: a redirect that isn't allowed: refused\n", e->pkg); snprintf(err, ASJ_ERR_MAX, "android.net"); }
            return -1;
        }
        snprintf(r.host, sizeof r.host, "%s", h);
        snprintf(r.path, sizeof r.path, "%s", p);
    }
    return -1;
}

static int same_file(const struct stat *a, const struct stat *b) {
    return a->st_ino == b->st_ino && a->st_dev == b->st_dev && a->st_size == b->st_size && a->st_mtim.tv_sec == b->st_mtim.tv_sec &&
           a->st_mtim.tv_nsec == b->st_mtim.tv_nsec && a->st_ctim.tv_sec == b->st_ctim.tv_sec && a->st_ctim.tv_nsec == b->st_ctim.tv_nsec;
}

/* One commercial install (j: pkg, repo AS_REPO_COMM, code 0 = the latest): 1 installed, else 0 with err */
static int install_comm(Job *j, char err[ASJ_ERR_MAX]) {
    int store = open_store(), ad = store >= 0 ? as_subdir(store, "apk") : -1, cd = store >= 0 ? as_subdir(store, "commercial") : -1;
    char part[AS_PKG_MAX + 32], final[AS_PKG_MAX + 40], got[ASJ_ERR_MAX], path[AC_PATH_MAX + 1], host[254] = "", sha[65] = "";
    char caps[2][AC_CAPTURE_MAX + 1] = { "", "" };
    snprintf(err, ASJ_ERR_MAX, "android.noSpace");
    snprintf(part, sizeof part, ".comm-%s.part", j->pkg);
    final[0] = 0;
    int fd = -1, hf = -1, ok = 0, staged = 0, ncaps = 0;
    char *out = NULL;
    size_t n = 0;
    if (ad < 0 || cd < 0) goto end;
    const AcEntry *e = clist ? ac_find(clist, j->pkg) : NULL;
    if (!e) { snprintf(err, ASJ_ERR_MAX, "android.unknownApp"); goto end; }
    /* an app updates only from the origin it was installed from: one F-Droid, IzzyOnDroid or microG's repository
     * installed is refused here (removed first), before any vendor is asked; its stale commercial records go */
    char origin[16];
    installed_origin(store, j->pkg, origin);
    if (origin[0] && strcmp(origin, "commercial")) {
        fprintf(stderr, "android store: commercial: %s: installed from %s; refused\n", j->pkg, origin);
        comm_meta_drop(store, j->pkg);
        snprintf(err, ASJ_ERR_MAX, "android.otherOrigin");
        goto end;
    }
    if (!e->fixed && comm_rule(j, e, caps, &ncaps, err)) goto end;
    const char *cp[2] = { caps[0], caps[1] };
    if (ac_build_path(e->path, cp, ncaps, path, sizeof path)) { snprintf(err, ASJ_ERR_MAX, "android.noUpdateInfo"); goto end; }
    /* the progress against the size seen at the last install or check, when one is known */
    long long expect = 0;
    pthread_mutex_lock(&mu);
    const AsMeta *was = as_meta_find(clatest, nclatest, j->pkg);
    if (!was) was = as_meta_find(cmeta, ncmeta, j->pkg);
    if (was && was->length > 0) expect = was->length;
    pthread_mutex_unlock(&mu);
    ev(j, 0, expect ? "download" : "fetch", expect ? 0 : -1, NULL, NULL);
    AcgResult res;
    fd = comm_download(j, e, path, ad, part, (uint64_t)expect, &res, host, err);
    if (fd < 0) goto end;
    ev(j, 0, "verify", -1, NULL, NULL);
    struct stat before, after, hst;
    uint64_t size = 0;
    if (fstat(fd, &before) || hash_fd(fd, &size, sha) || (long long)size != (long long)before.st_size) { snprintf(err, ASJ_ERR_MAX, "android.hash"); goto end; }
    hf = openat(ad, part, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (hf < 0 || fstat(hf, &hst) || hst.st_ino != before.st_ino || hst.st_dev != before.st_dev) { snprintf(err, ASJ_ERR_MAX, "android.apkMismatch"); goto end; }
    char *argv[] = { "lord-fdroid", "--apk-verify", NULL };
    if (run_fdroid(argv, hf, -1, &out, &n, "android.apkMismatch", err)) goto end;
    /* the bytes lord-fdroid verified are the ones hashed: nothing wrote the file in between */
    if (fstat(fd, &after) || !same_file(&before, &after)) { snprintf(err, ASJ_ERR_MAX, "android.hash"); goto end; }
    AcVerify v;
    if (ac_parse_verify(out, n, &v)) { fprintf(stderr, "android store: commercial: %s: lord-fdroid's answer refused\n", j->pkg); snprintf(err, ASJ_ERR_MAX, "android.apkMismatch"); goto end; }
    long long inst = 0;
    AsInst *all = calloc(AS_INSTALLED_MAX, sizeof *all);
    int k = all ? as_installed_load(store, all, AS_INSTALLED_MAX) : 0;
    for (int i = 0; i < k; i++) if (!strcmp(all[i].pkg, j->pkg)) inst = all[i].code;
    free(all);
    const char *why = ac_decide(clist, e, &v, (long long)size, sha, inst);
    if (why) {
        fprintf(stderr, "android store: commercial: %s %lld from %s: refused (%s)\n", j->pkg, v.code, host, why);
        snprintf(err, ASJ_ERR_MAX, "%s", why);
        goto end;
    }
    if (as_apk_name(j->pkg, v.code, final, sizeof final)) goto end;
    unlinkat(ad, final, 0);
    if (renameat2(ad, part, ad, final, RENAME_NOREPLACE)) { snprintf(err, ASJ_ERR_MAX, "android.noSpace"); goto end; }
    staged = 1;
    pthread_mutex_lock(&mu);                  /* asj_poll builds the admin request from these */
    j->code = v.code;
    j->size = (long long)size;
    memcpy(j->sha, sha, sizeof j->sha);
    pthread_mutex_unlock(&mu);
    if (wait_android(j)) { snprintf(err, ASJ_ERR_MAX, "android.notRunning"); goto end; }
    ev(j, 0, "install", -1, NULL, NULL);
    int r = admin_step(j, "android.installed", got);
    if (r == 1) {
        if (as_installed_set(store, j->pkg, v.code, "commercial", now_ms())) fprintf(stderr, "android store: %s: installed, but the record couldn't be written\n", j->pkg);
        AsMeta m;
        memset(&m, 0, sizeof m);
        snprintf(m.pkg, sizeof m.pkg, "%s", j->pkg);
        caps_join(caps, ncaps, m.caps, sizeof m.caps);
        m.length = e->fixed ? res.length : -1;
        if (e->fixed) {
            snprintf(m.modified, sizeof m.modified, "%s", res.modified);
            snprintf(m.etag, sizeof m.etag, "%s", res.etag);
        }
        AsMeta la = m;
        snprintf(m.sha, sizeof m.sha, "%s", sha);
        snprintf(m.host, sizeof m.host, "%s", host);
        if (as_meta_set(cd, "meta.tsv", &m, NULL) || as_meta_set(cd, "latest.tsv", &la, NULL)) fprintf(stderr, "android store: %s: installed, but its details couldn't be written\n", j->pkg);
        comm_metas_reload(store);
        fprintf(stderr, "android store: commercial: %s %lld installed from %s (sha256 %s)\n", j->pkg, v.code, host, sha);
        ok = 1;
    } else if (r == 0) admin_code_of(got, "android.installFailed", err);
    else snprintf(err, ASJ_ERR_MAX, "android.installUnconfirmed");
end:
    free(out);
    if (fd >= 0) close(fd);
    if (hf >= 0) close(hf);
    if (ad >= 0) { unlinkat(ad, part, 0); if ((staged || ok) && final[0]) unlinkat(ad, final, 0); close(ad); }
    if (cd >= 0) close(cd);
    if (store >= 0) close(store);
    return ok;
}

/* an entry's icon, from the verified list, into assets/<sha256>.png */
static void do_asset_comm(Job *j) {
    uint8_t *png = malloc(AC_ICON_MAX);
    long len = -1;
    pthread_mutex_lock(&mu);
    const AcEntry *e = clist ? ac_find(clist, j->pkg) : NULL;
    if (e && png) len = ac_icon(e, png, AC_ICON_MAX);
    pthread_mutex_unlock(&mu);
    int store = open_store(), ad = store >= 0 ? as_subdir(store, "assets") : -1;
    char name[80], file[sizeof store_path + 128], hex[65];
    int ok = 0;
    if (png && len > 0 && ad >= 0) {
        uint8_t d[32];
        sha256(png, (size_t)len, d);
        hex_encode(d, 32, hex);
        snprintf(name, sizeof name, "%s.png", hex);
        ok = file_matches(ad, name, len, hex) || !as_write_file(ad, name, png, (size_t)len);
    }
    if (ok) {
        snprintf(file, sizeof file, "%s/assets/%s", store_path, name);
        ev(j, 1, NULL, -1, file, NULL);
    } else ev(j, -1, NULL, -1, NULL, len > 0 ? "android.noSpace" : "android.unknownApp");
    free(png);
    if (ad >= 0) close(ad);
    if (store >= 0) close(store);
}

/* ---- the workers ---- */

static void *worker(void *arg) {
    Queue *q = ((Worker *)arg)->q;
    int w = ((Worker *)arg)->slot;
    for (;;) {
        pthread_mutex_lock(&mu);
        while (!q->n) pthread_cond_wait(&q->cv, &mu);
        q->cur[w] = q->q[0];
        memmove(&q->q[0], &q->q[1], (size_t)(q->n - 1) * sizeof q->q[0]);
        q->n--;
        q->running[w] = &q->cur[w];
        pthread_mutex_unlock(&mu);
        Job *j = &q->cur[w];
        switch (j->kind) {
        case ASJ_REFRESH: do_refresh(j); break;
        case ASJ_ASSET: if (j->repo == AS_REPO_COMM) do_asset_comm(j); else do_asset(j); break;
        case ASJ_INSTALL: do_install(j); break;
        case ASJ_REMOVE: do_remove(j); break;
        case ASJ_LOAD: do_load(j); break;
        case ASJ_MICROG: do_microg(j); break;
        }
        pthread_mutex_lock(&mu);
        q->running[w] = NULL;
        pthread_cond_broadcast(&idle_cv);
        pthread_mutex_unlock(&mu);
    }
    return NULL;
}

/* under mu: queues j (its id set here); 0 when full. A screenshot goes before the card icons waiting (only an app's page
 * asks for screenshots); everything else in order. */
static int enqueue(Queue *q, Job *j) {
    if (q->n >= QMAX) return 0;
    if (q->started < q->workers) {
        static Worker slots[2][WORKERS_MAX];
        Worker *wk = &slots[q == &assetq][0];
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
        for (int i = q->started; i < q->workers; i++) {
            pthread_t th;
            wk[i] = (Worker){ q, i };
            if (pthread_create(&th, &a, worker, &wk[i])) break;
            q->started = i + 1;
        }
        pthread_attr_destroy(&a);
        if (!q->started) return 0;
    }
    j->id = next_id++;
    if (next_id > 1 << 30) next_id = 1;
    int at = q->n;
    if (j->kind == ASJ_ASSET && j->akind == 1)
        for (int i = 0; i < q->n; i++) if (q->q[i].kind == ASJ_ASSET && q->q[i].akind == 0) { at = i; break; }
    memmove(&q->q[at + 1], &q->q[at], (size_t)(q->n - at) * sizeof q->q[0]);
    q->q[at] = *j;
    q->n++;
    pthread_cond_signal(&q->cv);
    return j->id;
}

/* under mu: a queued or running job of this kind in the main queue */
static Job *find_kind(int kind) {
    if (mainq.running[0] && mainq.running[0]->kind == kind) return mainq.running[0];
    for (int i = 0; i < mainq.n; i++) if (mainq.q[i].kind == kind) return &mainq.q[i];
    return NULL;
}

int asj_init(const AsjCfg *cfg) {
    if (inited) return 0;
    if (!cfg || !cfg->home || cfg->home[0] != '/' || snprintf(home, sizeof home, "%s", cfg->home) >= (int)sizeof home) return -1;
    snprintf(store_path, sizeof store_path, "%s/%s", home, AS_DIR);
    snprintf(fetch_bin, sizeof fetch_bin, "%s", cfg->fetch_bin ? cfg->fetch_bin : "");
    snprintf(fdroid_bin, sizeof fdroid_bin, "%s", cfg->fdroid_bin ? cfg->fdroid_bin : "");
    lang_fn = cfg->lang;
    ready_fn = cfg->android_ready;
    running_fn = cfg->android_running;
    admin_fn = cfg->admin_send;
    have_key = cfg->release_key != NULL;
    if (have_key) memcpy(rel_key, cfg->release_key, 32);
    if (wake_fd < 0) wake_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    int store = open_store();
    if (store >= 0) {
        /* what an earlier session left: unverified downloads and APKs between their check and the admin helper's copy */
        static const char *const sweep[] = { "tmp", "apk" };
        for (int i = 0; i < 2; i++) { int d = as_subdir(store, sweep[i]); if (d >= 0) { rm_contents(d); close(d); } }
        close(store);
    }
    inited = 1;
    return 0;
}

int asj_ensure_loaded(void) {
    if (!inited) return 0;
    char lang[16];
    cur_lang(lang);
    pthread_mutex_lock(&mu);
    int id = 0;
    if (!cat_loaded || strcmp(lang, cat_lang)) {
        Job *k = find_kind(ASJ_LOAD);
        if (!k) k = find_kind(ASJ_REFRESH);
        if (k) id = k->id;
        else {
            Job j = { .kind = ASJ_LOAD, .repo = -1 };
            id = enqueue(&mainq, &j);
            cat_loaded = 1;                     /* one load per language change */
            snprintf(cat_lang, sizeof cat_lang, "%s", lang);
        }
    }
    pthread_mutex_unlock(&mu);
    return id;
}

int asj_refresh_ex(int updates) {
    if (!inited) return 0;
    pthread_mutex_lock(&mu);
    Job *k = find_kind(ASJ_REFRESH);
    int id = k ? k->id : 0;
    /* a queued one takes the vendors' check too (a running one has read its flag already: a new one is queued) */
    if (k && updates && !k->n) {
        if (k != mainq.running[0]) k->n = 1;
        else { Job j = { .kind = ASJ_REFRESH, .repo = -1, .n = 1 }; id = enqueue(&mainq, &j); }
    }
    if (!id) { Job j = { .kind = ASJ_REFRESH, .repo = -1, .n = !!updates }; id = enqueue(&mainq, &j); }
    pthread_mutex_unlock(&mu);
    return id;
}
int asj_refresh(void) { return asj_refresh_ex(0); }

int asj_set_repo(int repo, int on) {
    if (!inited || ((repo < 0 || repo >= AS_REPOS_PUBLIC) && repo != AS_REPO_COMM)) return -1;
    int store = open_store();
    int r = store >= 0 ? as_repo_set(store, repo, on) : -1;
    if (store >= 0) close(store);
    if (r) return -1;
    pthread_mutex_lock(&mu);
    if (!on) repo_err[repo][0] = 0;
    cat_loaded = 0;
    pthread_mutex_unlock(&mu);
    asj_ensure_loaded();
    return 0;
}

int asj_asset(int repo, const char *pkg, int kind, int n, char err[ASJ_ERR_MAX]) {
    snprintf(err, ASJ_ERR_MAX, "android.unknownApp");
    if (!inited || !as_pkg_ok(pkg)) return 0;
    Job j = { .kind = ASJ_ASSET, .repo = repo, .akind = kind, .n = n };
    snprintf(j.pkg, sizeof j.pkg, "%s", pkg);
    if (repo == AS_REPO_COMM) {
        /* the icon from the verified list (no network); "Comerciales" has no screenshots */
        int id = 0;
        pthread_mutex_lock(&mu);
        const AcEntry *e = clist ? ac_find(clist, pkg) : NULL;
        if (e && kind == 0 && e->icon_b64 && !(id = enqueue(&assetq, &j))) snprintf(err, ASJ_ERR_MAX, "android.busy");
        pthread_mutex_unlock(&mu);
        if (id) err[0] = 0;
        return id;
    }
    pthread_mutex_lock(&mu);
    const AsApp *a = as_find(&cat, repo, pkg);
    const AsFile *f = !a ? NULL : kind == 0 ? (a->icon.path[0] ? &a->icon : NULL) : n >= 0 && n < a->nshots ? &a->shot[n] : NULL;
    int id = 0;
    if (f) {
        snprintf(j.path, sizeof j.path, "%s", f->path);
        snprintf(j.sha, sizeof j.sha, "%s", f->sha);
        j.size = strtoll(f->size, NULL, 10);
        if (j.size <= 0 || (uint64_t)j.size > FDG_ASSET_MAX) snprintf(err, ASJ_ERR_MAX, "android.tooBig");
        else if (!(id = enqueue(&assetq, &j))) snprintf(err, ASJ_ERR_MAX, "android.busy");
    }
    pthread_mutex_unlock(&mu);
    if (id) err[0] = 0;
    return id;
}

static int busy_locked(void) { return find_kind(ASJ_INSTALL) || find_kind(ASJ_REMOVE) || find_kind(ASJ_MICROG); }

int asj_microg(int on, char err[ASJ_ERR_MAX]) {
    snprintf(err, ASJ_ERR_MAX, "android.busy");
    if (!inited) { snprintf(err, ASJ_ERR_MAX, "android.incompatible"); return 0; }
    struct stat st;
    if (on && (stat(fdroid_bin, &st) || !S_ISREG(st.st_mode))) { snprintf(err, ASJ_ERR_MAX, "android.helperMissing"); return 0; }
    Job j = { .kind = ASJ_MICROG, .repo = AS_REPO_MICROG, .n = on == 2 ? 2 : !!on };     /* 2: update */
    snprintf(j.pkg, sizeof j.pkg, "com.google.android.gms");
    int id = 0;
    pthread_mutex_lock(&mu);
    if (!busy_locked()) id = enqueue(&mainq, &j);
    pthread_mutex_unlock(&mu);
    if (id) err[0] = 0;
    return id;
}

int asj_install(int repo, const char *pkg, long long code, char err[ASJ_ERR_MAX]) {
    snprintf(err, ASJ_ERR_MAX, "android.unknownApp");
    if (!inited || !as_pkg_ok(pkg) || code < 0) return 0;
    if (repo == AS_REPO_COMM) {
        /* "Comerciales": always the latest (code 0); everything else is decided once the APK is verified */
        if (code != 0 || !as_pkg_allowed(repo, pkg)) return 0;
        struct stat cst;
        if (stat(fdroid_bin, &cst) || !S_ISREG(cst.st_mode)) { snprintf(err, ASJ_ERR_MAX, "android.helperMissing"); return 0; }
        Job j = { .kind = ASJ_INSTALL, .repo = repo };
        snprintf(j.pkg, sizeof j.pkg, "%s", pkg);
        int id = 0;
        pthread_mutex_lock(&mu);
        if (!clist || !ac_find(clist, pkg)) {}
        else if (busy_locked()) snprintf(err, ASJ_ERR_MAX, "android.busy");
        else if (!(id = enqueue(&mainq, &j))) snprintf(err, ASJ_ERR_MAX, "android.busy");
        pthread_mutex_unlock(&mu);
        if (id) err[0] = 0;
        return id;
    }
    if (code == 0) return 0;
    /* M2: microG's repository only through the microG switch (asj_microg), its two names from nowhere else */
    if (repo < 0 || repo >= AS_REPOS_PUBLIC || !as_pkg_allowed(repo, pkg)) return 0;
    struct stat st;
    if (stat(fdroid_bin, &st) || !S_ISREG(st.st_mode)) { snprintf(err, ASJ_ERR_MAX, "android.helperMissing"); return 0; }
    Job j = { .kind = ASJ_INSTALL, .repo = repo, .code = code };
    snprintf(j.pkg, sizeof j.pkg, "%s", pkg);
    int id = 0;
    pthread_mutex_lock(&mu);
    const AsApp *a = as_find(&cat, repo, pkg);
    const AsVer *v = a ? as_find_version(a, code) : NULL;
    int c = v ? as_compat(v, AS_SDK) : -1;
    if (!v) {}
    else if (c == AS_TOO_BIG) snprintf(err, ASJ_ERR_MAX, "android.tooBig");
    else if (c != AS_OK) snprintf(err, ASJ_ERR_MAX, "android.incompatible");
    else if (!v->signer[0]) snprintf(err, ASJ_ERR_MAX, "android.apkMismatch");     /* no signer to compare: never installed */
    else if (busy_locked()) snprintf(err, ASJ_ERR_MAX, "android.busy");
    else {
        snprintf(j.path, sizeof j.path, "%s", v->path);
        snprintf(j.sha, sizeof j.sha, "%s", v->sha);
        snprintf(j.signer, sizeof j.signer, "%s", v->signer);
        j.size = strtoll(v->size, NULL, 10);
        if (!(id = enqueue(&mainq, &j))) snprintf(err, ASJ_ERR_MAX, "android.busy");
    }
    pthread_mutex_unlock(&mu);
    if (id) err[0] = 0;
    return id;
}

/* Android's own and LordOS's packages: never removed from the Store (lord-droid refuses them too) */
static int system_pkg(const char *p) {
    return !strncmp(p, "com.android.", 12) || !strncmp(p, "org.lineageos.", 14) || !strncmp(p, "org.lordos.", 11) ||
           !strcmp(p, "android") || !strncmp(p, "android.", 8);
}

int asj_remove(const char *pkg, int launcher_has, char err[ASJ_ERR_MAX]) {
    snprintf(err, ASJ_ERR_MAX, "android.notInstalled");
    if (!inited || !as_pkg_ok(pkg)) return 0;
    if (system_pkg(pkg)) { snprintf(err, ASJ_ERR_MAX, "android.removeRefused"); return 0; }
    int known = launcher_has;
    if (!known) {
        AsInst *all = calloc(AS_INSTALLED_MAX, sizeof *all);
        int k = all ? asj_installed(all, AS_INSTALLED_MAX) : 0;
        for (int i = 0; i < k; i++) if (!strcmp(all[i].pkg, pkg)) known = 1;
        free(all);
    }
    if (!known) return 0;
    Job j = { .kind = ASJ_REMOVE, .repo = -1 };
    snprintf(j.pkg, sizeof j.pkg, "%s", pkg);
    int id = 0;
    pthread_mutex_lock(&mu);
    if (busy_locked()) snprintf(err, ASJ_ERR_MAX, "android.busy");
    else if (!(id = enqueue(&mainq, &j))) snprintf(err, ASJ_ERR_MAX, "android.busy");
    pthread_mutex_unlock(&mu);
    if (id) err[0] = 0;
    return id;
}

int asj_installed(AsInst *out, int max) {
    if (!inited) return 0;
    int store = open_store();
    int k = store >= 0 ? as_installed_load(store, out, max) : 0;
    if (store >= 0) close(store);
    return k;
}

int asj_forget_installed(void) {
    AsInst one;
    if (!asj_installed(&one, 1)) return 0;
    pthread_mutex_lock(&mu);
    int busy = busy_locked(), store = busy ? -1 : open_store(), r = -1;
    if (store >= 0) { r = as_write_file(store, "installed.tsv", "", 0); close(store); }
    pthread_mutex_unlock(&mu);
    if (!busy && r) fprintf(stderr, "android store: Android was removed, but the record of its apps couldn't be cleared\n");
    return !busy && !r;
}

const AcList *asj_comm_list(void) { return clist; }

void asj_comm_info(const char *pkg, int *update, char latest[AC_CAPTURE_MAX + 1], char sha[65], char host[254]) {
    *update = 0;
    latest[0] = sha[0] = host[0] = 0;
    const AcEntry *e = clist ? ac_find(clist, pkg) : NULL;
    const AsMeta *in = as_meta_find(cmeta, ncmeta, pkg), *la = as_meta_find(clatest, nclatest, pkg);
    if (!e) return;
    if (la && la->caps[0]) { size_t k = strcspn(la->caps, "|"); if (k > AC_CAPTURE_MAX) k = AC_CAPTURE_MAX; memcpy(latest, la->caps, k); latest[k] = 0; }
    if (in) {
        *update = as_meta_update(e->fixed, in, la);
        snprintf(sha, 65, "%s", in->sha);
        snprintf(host, 254, "%s", in->host);
    }
}

void asj_repo(int repo, AsjRepo *o) {
    memset(o, 0, sizeof *o);
    if (repo == AS_REPO_COMM && inited) {
        int store = open_store();
        o->on = store >= 0 ? as_repo_on(store, repo) : 1;
        if (store >= 0) close(store);
        pthread_mutex_lock(&mu);
        if (clist && o->on) {
            o->updated = clist->updated * 1000;
            o->apps = clist->nentries;
            o->expired = ac_expired(clist, (long long)time(NULL));
        }
        snprintf(o->error, sizeof o->error, "%s", repo_err[repo]);
        pthread_mutex_unlock(&mu);
        return;
    }
    if (!inited || repo < 0 || repo >= AS_REPOS) return;
    int store = open_store();
    o->on = store >= 0 ? as_repo_on(store, repo) : 1;
    if (store >= 0) {
        int rd = as_subdir(store, fdg_id(repo));
        char sha[65];
        if (rd >= 0) { as_state_load(rd, &o->updated, sha); close(rd); }
        close(store);
    }
    pthread_mutex_lock(&mu);
    o->apps = o->on ? cat.apps_of[repo] : 0;
    snprintf(o->error, sizeof o->error, "%s", repo_err[repo]);
    pthread_mutex_unlock(&mu);
}

/* ---- the main thread ---- */

void asj_poll(void) {
    if (wake_fd >= 0) { uint64_t v; if (read(wake_fd, &v, sizeof v) < 0) { /* nothing to read */ } }
    if (!inited) return;
    pthread_mutex_lock(&mu);
    Job *j = mainq.running[0];
    if (j && j->want_admin && !j->admin_id) {
        char arg[AS_PKG_MAX + 128];
        int k = j->kind == ASJ_MICROG ? j->akind : j->kind;    /* microG's job: the step it is on */
        const char *action = k == ASJ_INSTALL ? "android-app-install" : "android-app-remove";
        int n = k == ASJ_INSTALL ? snprintf(arg, sizeof arg, "%s %lld %lld %s", j->pkg, j->code, j->size, j->sha)
                                  : snprintf(arg, sizeof arg, "%s", j->pkg);
        int id = admin_fn && n > 0 && (size_t)n < sizeof arg ? admin_fn(action, arg, (size_t)n) : -1;
        if (id > 0) j->admin_id = id;
        else {
            j->admin_id = -1;
            j->admin_done = 1;
            j->admin_ok = 0;
            snprintf(j->admin_code, sizeof j->admin_code, "%s", k == ASJ_INSTALL ? "android.installFailed" : "android.removeFailed");
            pthread_cond_broadcast(&admin_cv);
        }
    }
    pthread_mutex_unlock(&mu);
}

int asj_admin_reply(int id, const char *kind, const char *text) {
    if (id <= 0 || !inited) return 0;
    pthread_mutex_lock(&mu);
    Job *j = mainq.running[0];
    int ours = j && j->admin_id == id;
    if (ours && kind && (!strcmp(kind, "OK") || !strcmp(kind, "ERR"))) {
        size_t k = text ? strcspn(text, " \n") : 0;
        if (k >= sizeof j->admin_code) k = sizeof j->admin_code - 1;
        memcpy(j->admin_code, text ? text : "", k);
        j->admin_code[k] = 0;
        j->admin_ok = !strcmp(kind, "OK");
        j->admin_done = 1;
        pthread_cond_broadcast(&admin_cv);
    }
    pthread_mutex_unlock(&mu);
    return ours;
}

/* ---- tests ---- */

int asj_wait_idle(int ms) {
    struct timespec dl;
    clock_gettime(CLOCK_REALTIME, &dl);
    dl.tv_sec += ms / 1000;
    dl.tv_nsec += (long)(ms % 1000) * 1000000L;
    if (dl.tv_nsec >= 1000000000L) { dl.tv_sec++; dl.tv_nsec -= 1000000000L; }
    pthread_mutex_lock(&mu);
    int r = 0;
    for (;;) {
        int busy = mainq.n || assetq.n || mainq.running[0];
        for (int i = 0; i < ASJ_ASSET_WORKERS; i++) busy |= assetq.running[i] != NULL;
        if (!busy) break;
        if (pthread_cond_timedwait(&idle_cv, &mu, &dl) == ETIMEDOUT) { r = -1; break; }
    }
    pthread_mutex_unlock(&mu);
    return r;
}

void asj_reset(void) {
    pthread_mutex_lock(&mu);
    as_catalog_free(&cat);
    cat_loaded = 0;
    cat_lang[0] = 0;
    memset(repo_err, 0, sizeof repo_err);
    comm_free(clist);
    clist = NULL;
    free(cmeta);
    free(clatest);
    cmeta = clatest = NULL;
    ncmeta = nclatest = 0;
    nev = 0;
    inited = 0;
    pthread_mutex_unlock(&mu);
}
