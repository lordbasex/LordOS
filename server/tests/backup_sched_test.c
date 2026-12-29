/* backup_sched_test.c — Backups with several jobs and destinations (src/backup/backup.c; docs/BACKUP-JOBS.md 16.4, 16.5).
 *
 * today():   lord-server's status has the fields it always had, and the statuses the menu bar item and the window are built
 *            from (tests/fixtures/backup-status-jobs.json) have them too, of the same kind. It stays.
 * The rest:  the real backup.c with its threads and the real engine, each case in a process and a home of its own, with up to
 *            nine "disks" (folders). A disk can be out, full, silent for everything or only when it is written. The clock is moved
 *            by hand (skew): days pass at once. Two things are watched in every case: no call of the interface reads a disk, and
 *            nobody reads one with `mu` held.
 *
 * With an argument, only the cases whose name has it. LORD_TEST_STRIDE=n: one of each n points in "points". */
#include <pthread.h>
#include <time.h>
#include <string.h>
static _Thread_local int held, in_hook;     /* this thread has mu; it is in the test's own hook */
static void released(void), count_looks(void);
static int is_mu(pthread_mutex_t *m);
static int lock_(pthread_mutex_t *m) { int r = (pthread_mutex_lock)(m); if (is_mu(m)) held = 1; return r; }
static int unlock_(pthread_mutex_t *m) { int u = is_mu(m); if (u) { count_looks(); held = 0; } int r = (pthread_mutex_unlock)(m); if (u) released(); return r; }
static int cond_until(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *t);
#define SET(v, x) __atomic_store_n(&v, x, __ATOMIC_SEQ_CST)
static int no_memory;              /* the backup thread's copies of the marks fail */
static char *strdup_(const char *s) { return __atomic_load_n(&no_memory, __ATOMIC_SEQ_CST) ? NULL : strdup(s); }
#define pthread_mutex_lock(m) lock_(m)
#define pthread_mutex_unlock(m) unlock_(m)
#define pthread_cond_timedwait(c, m, t) cond_until(c, m, t)
#define strdup(s) strdup_(s)
#define nanosleep(a, b) ((void)(a), usleep(1000))      /* the check gets out of the way of a backup for a second each time */
#ifndef BACKUP_C
#define BACKUP_C "../src/backup/backup.c"
#endif
#include BACKUP_C
#undef strdup
#undef nanosleep
#undef pthread_mutex_lock
#undef pthread_mutex_unlock
#undef pthread_cond_timedwait
#pragma GCC diagnostic ignored "-Wformat-truncation"
#ifdef BK_OTHER_CASES
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#endif
#include <ftw.h>
#include <poll.h>
#include <sys/wait.h>
#include "fd_path.h"
static int is_mu(pthread_mutex_t *m) { return m == &mu; }
static int max_looks;                       /* with mu held */
static void count_looks(void) { if (nlooks > max_looks) max_looks = nlooks; }

static int fails, checks;
#define ONE_MORE(n) __atomic_add_fetch(&n, 1, __ATOMIC_RELAXED)
#define CHECK(c, ...) do { ONE_MORE(checks); if (!(c)) { if (ONE_MORE(fails) < 40) { fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } } while (0)

/* no virtual machines here */
#ifndef BK_OTHER_CASES
size_t vm_backup_hold(const char *rel) { (void)rel; return 0; }
int vm_dir_active(const char *dir, int (*alive)(long pid)) { (void)dir; (void)alive; return 0; }
#endif

static int rm_cb(const char *p, const struct stat *st, int flag, struct FTW *f) { (void)st; (void)flag; (void)f; return remove(p); }

/* every field of `a` is in `b`, and of the same kind (null where a value may not be known yet) */
static void has_all(const char *where, const JVal *a, const JVal *b) {
    for (const JVal *v = a->kid; v; v = v->next) {
        const JVal *w = json_get(b, v->key);
        CHECK(w, "%s: %s isn't there", where, v->key);
        if (!w) continue;
        CHECK(w->type == v->type || v->type == J_NULL || w->type == J_NULL, "%s: %s is of another kind", where, v->key);
        if (v->type == J_OBJ && w->type == J_OBJ) has_all(v->key, v, w);
    }
}

static void today(void) {
    char *s = backup_status_json(), err[128];
    JDoc st, fx;
    CHECK(s && !json_parse(s, strlen(s), &st, err, sizeof err), "the status is JSON");
    FILE *f = fopen("tests/fixtures/backup-status-jobs.json", "r");
    static char text[1 << 20];
    size_t n = f ? fread(text, 1, sizeof text - 1, f) : 0;
    if (f) fclose(f);
    int ok = s && n && !json_parse(text, n, &fx, err, sizeof err);
    CHECK(ok, "the statuses can be read (run from server/): %s", n ? err : "no file");
    if (!ok) { free(s); return; }
    int cases = 0;
    for (const JVal *c = fx.root->kid; c; c = c->next, cases++) has_all(c->key, st.root, json_get(c, "status"));
    CHECK(cases > 5, "%d cases", cases);
    json_free(&st);
    json_free(&fx);
    free(s);
}

/* ---- the clock ---- */
static volatile int at_point;               /* the settings change at the nth point ("points") */
static volatile long skew, asleep;           /* asleep: of it, what the computer slept */
#define LATER(s) __atomic_add_fetch(&skew, s, __ATOMIC_SEQ_CST)
time_t __real_time(time_t *t);
time_t __wrap_time(time_t *t);
time_t __wrap_time(time_t *t) { time_t v = __real_time(NULL) + __atomic_load_n(&skew, __ATOMIC_RELAXED); if (t) *t = v; return v; }
int __real_clock_gettime(clockid_t c, struct timespec *t);
int __wrap_clock_gettime(clockid_t c, struct timespec *t);
int __wrap_clock_gettime(clockid_t c, struct timespec *t) {
    int r = __real_clock_gettime(c, t);
    if (c == CLOCK_BOOTTIME) t->tv_sec += __atomic_load_n(&asleep, __ATOMIC_RELAXED);
    if (c == CLOCK_REALTIME) t->tv_sec += __atomic_load_n(&skew, __ATOMIC_RELAXED);
    return r;
}
static int cond_until(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *t) {
    struct timespec r = *t;
    r.tv_sec -= __atomic_load_n(&skew, __ATOMIC_RELAXED);
    if (r.tv_sec < 0) r.tv_sec = 0;
    return pthread_cond_timedwait(c, m, &r);
}

/* ---- the disks ---- */
#define NDISKS 9
enum { FINE, OUT, FULL, SILENT, SILENT_WRITING };
static char T[1024], H[1200];
static volatile int mode[NDISKS], waiting[NDISKS], broken[NDISKS];       /* broken: the engine's run fails there */
static volatile int lord_no[NDISKS];       /* lord.fs may not write there: as a disk that the system opens (/mnt, /srv) */
static _Thread_local int in_api;
static int on_interface, with_mu;
static char first_bad[300];
static volatile int cut_at, cut_n;          /* the power goes at the nth step of writing the settings; how many there were */

static int disk_of(const char *p) {
    size_t n = strlen(T);
    if (!n || !p || strncmp(p, T, n) || strncmp(p + n, "/d", 2) || p[n + 2] < '0' || p[n + 2] >= '0' + NDISKS || (p[n + 3] && p[n + 3] != '/')) return -1;
    return p[n + 2] - '0';
}
#define MODE(d) __atomic_load_n(&mode[d], __ATOMIC_SEQ_CST)
/* a disk that takes long for one kind of call: made-up busy ones */
static const char *volatile slow_call;
static volatile int slow_us, slow_home, dragged;
static void drag(const char *what, const char *p) {
    const char *s = __atomic_load_n(&slow_call, __ATOMIC_SEQ_CST);
    const char *w = s && mine ? strstr(s, what) : NULL;
    if (!w || (w > s && w[-1] != ' ') || (w[strlen(what)] && w[strlen(what)] != ' ')) return;
    if (p && (slow_home ? !strncmp(p, H, strlen(H)) : disk_of(p) >= 0)) __atomic_add_fetch(&dragged, 1, __ATOMIC_SEQ_CST), usleep((unsigned)__atomic_load_n(&slow_us, __ATOMIC_SEQ_CST));
}
static int touch(const char *what, const char *p, int writes) {
    char real[PATH_MAX];
    p = fd_path(p, real);
    drag(what, p);
    if (in_api && !__atomic_fetch_add(&on_interface, 1, __ATOMIC_RELAXED)) snprintf(first_bad, sizeof first_bad, "%s %.200s by a call of the interface", what, p ? p : "?");
    if (held && !in_hook && !__atomic_fetch_add(&with_mu, 1, __ATOMIC_RELAXED)) snprintf(first_bad, sizeof first_bad, "%s %.200s with mu held", what, p ? p : "?");
    int d = disk_of(p);
    if (d < 0) return 0;
    __atomic_add_fetch(&waiting[d], 1, __ATOMIC_SEQ_CST);
    while (MODE(d) == SILENT || (MODE(d) == SILENT_WRITING && writes)) usleep(500);
    __atomic_sub_fetch(&waiting[d], 1, __ATOMIC_SEQ_CST);
    if (MODE(d) == OUT) { errno = ENOENT; return -1; }
    if (MODE(d) == FULL && writes) { errno = ENOSPC; return -1; }
    return 0;
}
static void set_mode(int d, int m) { __atomic_store_n(&mode[d], m, __ATOMIC_SEQ_CST); }
static int waits(int d) { return __atomic_load_n(&waiting[d], __ATOMIC_SEQ_CST); }
static int cut(void) { int at = __atomic_load_n(&cut_at, __ATOMIC_SEQ_CST); return at && __atomic_add_fetch(&cut_n, 1, __ATOMIC_SEQ_CST) == at; }

#define WRAP(ret, bad, name, params, args, path, writes) ret __real_##name params; ret __wrap_##name params; \
    ret __wrap_##name params { return touch(#name, path, writes) ? bad : __real_##name args; }
WRAP(int, -1, stat, (const char *p, struct stat *s), (p, s), p, 0)
WRAP(int, -1, lstat, (const char *p, struct stat *s), (p, s), p, 0)
WRAP(int, -1, statvfs, (const char *p, struct statvfs *s), (p, s), p, 0)
WRAP(int, -1, access, (const char *p, int m), (p, m), p, 0)
WRAP(char *, NULL, realpath, (const char *p, char *o), (p, o), p, 0)
WRAP(DIR *, NULL, opendir, (const char *p), (p), p, 0)
WRAP(int, -1, mkdir, (const char *p, mode_t m), (p, m), p, 1)
WRAP(int, -1, unlink, (const char *p), (p), p, 0)
WRAP(FILE *, NULL, fopen, (const char *p, const char *m), (p, m), p, m[0] != 'r')
int __real_rename(const char *a, const char *b);
int __wrap_rename(const char *a, const char *b);
int __wrap_rename(const char *a, const char *b) { if (cut()) _exit(42); return touch("rename", b, 1) ? -1 : __real_rename(a, b); }
int __real_fsync(int fd);
int __wrap_fsync(int fd);
int __wrap_fsync(int fd) { if (cut()) _exit(42); return __real_fsync(fd); }
ssize_t __real_write(int fd, const void *b, size_t n);
ssize_t __wrap_write(int fd, const void *b, size_t n);
ssize_t __wrap_write(int fd, const void *b, size_t n) { if (n > 100 && cut()) { if (__real_write(fd, b, n / 2) < 0) { } _exit(42); } return __real_write(fd, b, n); }
int __real_open(const char *p, int f, ...);
int __wrap_open(const char *p, int f, ...);
int __wrap_open(const char *p, int f, ...) {
    va_list ap;
    va_start(ap, f);
    mode_t m = f & O_CREAT ? (mode_t)va_arg(ap, int) : 0;
    va_end(ap);
    if (f & O_CREAT && cut()) _exit(42);
    return touch("open", p, (f & (O_CREAT | O_WRONLY | O_RDWR)) != 0) ? -1 : __real_open(p, f, m);
}
int __real_openat(int d, const char *p, int f, ...);
int __wrap_openat(int d, const char *p, int f, ...);
int __wrap_openat(int d, const char *p, int f, ...) {
    va_list ap;
    char b[PATH_MAX];
    va_start(ap, f);
    mode_t m = f & O_CREAT ? (mode_t)va_arg(ap, int) : 0;
    va_end(ap);
    return touch("openat", fd_name(d, p, b), (f & (O_CREAT | O_WRONLY | O_RDWR)) != 0) ? -1 : __real_openat(d, p, f, m);
}
int __real_mkdirat(int d, const char *p, mode_t m);
int __wrap_mkdirat(int d, const char *p, mode_t m);
int __wrap_mkdirat(int d, const char *p, mode_t m) { char b[PATH_MAX]; return touch("mkdirat", fd_name(d, p, b), 1) ? -1 : __real_mkdirat(d, p, m); }
int __real_link(const char *a, const char *b);
int __wrap_link(const char *a, const char *b);
int __wrap_link(const char *a, const char *b) { return touch("link", b, 1) ? -1 : __real_link(a, b); }
int __real_unlinkat(int d, const char *p, int f);
int __wrap_unlinkat(int d, const char *p, int f);
int __wrap_unlinkat(int d, const char *p, int f) { char b[PATH_MAX]; return touch("unlinkat", fd_name(d, p, b), 0) ? -1 : __real_unlinkat(d, p, f); }
static const char *of_fd(int fd, char *b) { char p[64]; snprintf(p, sizeof p, "/proc/self/fd/%d", fd); return fd_path(p, b); }
int __real_syncfs(int fd);
int __wrap_syncfs(int fd);
int __wrap_syncfs(int fd) { char b[PATH_MAX]; return touch("syncfs", of_fd(fd, b), 0) ? -1 : __real_syncfs(fd); }
ssize_t __real_copy_file_range(int in, off_t *i, int out, off_t *o, size_t n, unsigned f);
ssize_t __wrap_copy_file_range(int in, off_t *i, int out, off_t *o, size_t n, unsigned f);
ssize_t __wrap_copy_file_range(int in, off_t *i, int out, off_t *o, size_t n, unsigned f) { char b[PATH_MAX]; return touch("copy_file_range", of_fd(out, b), 1) ? -1 : __real_copy_file_range(in, i, out, o, n, f); }
int __real_fsops_allowed(const char *p);
int __wrap_fsops_allowed(const char *p);
int __wrap_fsops_allowed(const char *p) { (void)touch("fsops_allowed", p, 0); return disk_of(p) >= 0 ? !lord_no[disk_of(p)] : __real_fsops_allowed(p); }

/* a source that takes long to be told about */
static volatile int slow_source;
int __real_bkj_source_check(const char *home_, const char *rel, char *e, size_t n);
int __wrap_bkj_source_check(const char *home_, const char *rel, char *e, size_t n);
int __wrap_bkj_source_check(const char *home_, const char *rel, char *e, size_t n) {
    CHECK(!held && !in_api, "a source is asked about by the interface, or with mu held");
    while (!mine && __atomic_load_n(&slow_source, __ATOMIC_SEQ_CST)) usleep(500);          /* (a run asks too: that one isn't held up) */
    return __real_bkj_source_check(home_, rel, e, n);
}

/* ---- the interface ---- */
static double worst;                        /* (several threads call the interface: the harness's own lock) */
static pthread_mutex_t worst_mu = PTHREAD_MUTEX_INITIALIZER;
static void took(double t) { pthread_mutex_lock(&worst_mu); if (t > worst) worst = t; pthread_mutex_unlock(&worst_mu); }
#define API(x) ({ double t_ = now_s(); in_api = 1; __auto_type r_ = (x); in_api = 0; took(now_s() - t_); r_; })
static void quiet_unlock(void) { int was = in_hook; in_hook = 1; unlock_(&mu); in_hook = was; }
#define IN(x) ({ lock_(&mu); __auto_type v_ = (x); quiet_unlock(); v_; })

/* ---- the runs: in which order, and that each one is given what is its own ---- */
static char ran[8192];                      /* "A0 B1 …": the job's place in the settings ("x": it was removed) and the disk */
static uint8_t keys[NDISKS][BKC_KEY];       /* the ones the disks have; zeros: it isn't known */
static int most_excl;                       /* exclusions the engine was given */
static char last_excl[300];
int __real_bk_snapshot(BkRun *r, time_t t);
int __wrap_bk_snapshot(BkRun *r, time_t t);
int __wrap_bk_snapshot(BkRun *r, time_t t) {
    static const uint8_t zero[BKC_KEY];
    Dest *d = r->ud;
    char mreal[PATH_MAX];
    int disk = disk_of(fd_path(r->machine, mreal)), job = -1, all = 0, enc = 0;
    lock_(&mu);
    for (int i = 0; i < set.njobs; i++) if (!strcmp(set.j[i].id, d->job)) job = i;
    int here = d->cf != NULL;
    if (here) {
        enc = d->cf->encrypt || d->enc;
        for (int i = 0; i < d->cj->nsrc && !d->cf->incl; i++) all |= d->cj->src[i].rel && !d->cj->src[i].rel[0];
    } else job = -1;
    size_t n = strlen(ran);
    snprintf(ran + n, sizeof ran - n, "%c%d ", job < 0 ? 'x' : 'A' + job, disk);
    CHECK(r->incl || !r->nincl, "the engine is given marks that aren't there: it would copy the whole home");
    /* (the settings may have changed since they were read; the "points" case does that) */
    if (here && !at_point) CHECK(all == !r->incl, "job %d on disk %d: %s", job, disk, all ? "marks where it is everything" : "everything where there are marks");
    if (here) CHECK(!enc || r->key || d->cancel, "job %d on disk %d: encrypted, and without a key", job, disk);
    if (r->key) CHECK(memcmp(r->key, zero, sizeof zero), "a key of zeros");
    if (r->key && memcmp(keys[disk], zero, sizeof zero)) CHECK(!memcmp(r->key, keys[disk], BKC_KEY), "disk %d is written with the key of another", disk);
    most_excl = r->nexcl;
    snprintf(last_excl, sizeof last_excl, "%s", r->nexcl ? r->excl[r->nexcl - 1] : "");
    quiet_unlock();
    if (__atomic_load_n(&broken[disk], __ATOMIC_SEQ_CST)) { snprintf(r->error, sizeof r->error, "backup.snapshotFailed"); return -1; }
    return __real_bk_snapshot(r, t);
}

static int events, bad_event;
static const char *never;                   /* no event may have it */
static void on_event(const char *j) { events++; if (never && strstr(j, never)) bad_event++; }
static void turn(int ms) {
    struct pollfd p = { backup_fd(), POLLIN, 0 };
    if (poll(&p, 1, ms) > 0) (void)API((backup_dispatch(on_event), 0));
}
static double slower = 1;
/* (cond is looked at with mu held) */
#define WAIT(cond, s) ({ int ok_ = 0; for (double e_ = now_s() + (s) * slower; !ok_ && now_s() < e_;) { ok_ = IN((cond) != 0); if (!ok_) turn(2); } ok_; })
static __thread char err[512];              /* (a change made at one of the points is another thread) */
static char jtext[1 << 20];

static const char *status(void) { char *j = API(backup_status_json()); snprintf(jtext, sizeof jtext, "%s", j ? j : ""); free(j); return jtext; }
static const char *from(const char *part) { const char *a = strstr(jtext, part); return a ? a : ""; }
/* the part of the status about one destination, or "" */
static const char *about(const char *id) {
    char k[40];
    static char out[16384];
    snprintf(k, sizeof k, "{\"id\":\"%s\",\"state\":", id);
    const char *a = strstr(status(), k), *b = a ? strstr(a + 1, "{\"id\":\"") : NULL;
    snprintf(out, sizeof out, "%.*s", a ? (int)(b ? b - a : (long)strlen(a)) : 0, a ? a : "");
    return out;
}
static int says(const char *id, const char *part) { return strstr(about(id), part) != NULL; }
#define SAYS(id, part, s) ({ int ok_ = 0; for (double e_ = now_s() + (s) * slower; !ok_ && now_s() < e_;) { ok_ = says(id, part); if (!ok_) turn(3); } ok_; })

__attribute__((format(printf, 1, 2)))
static void sh(const char *fmt, ...) {
    char c[8192];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(c, sizeof c, fmt, ap);
    va_end(ap);
    if (system(c)) { fprintf(stderr, "sh: %s\n", c); exit(2); }
}
static void put(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    if (!f || fputs(text, f) < 0 || fclose(f)) { perror(path); exit(2); }
}
static char *get(const char *path) {
    static char b[4][1 << 18];
    static int k;
    char *o = b[k++ % 4];
    FILE *f = fopen(path, "r");
    size_t n = f ? fread(o, 1, sizeof b[0] - 1, f) : 0;
    if (f) fclose(f);
    o[n] = 0;
    return o;
}
static char *in_home(const char *name) { static char p[PATH_MAX]; snprintf(p, sizeof p, "%s/%s", H, name); return p; }
static char *conf(const char *name) { static char p[4][PATH_MAX]; static int k; char *o = p[k++ % 4]; snprintf(o, PATH_MAX, "%s/.config/lordos/%s", H, name); return o; }
/* the thread that checked a place saves it after it is taken, a moment later than WAIT says: the file, once it has what the settings
 * are; as it is, when that doesn't come (it isn't ours to write, or it wasn't saved, which is for who asks to say) */
static char *saved(void) {
    static char is[1 << 18];                    /* (get's places are for who asked for them) */
    for (int i = 0; i < 200; i++) {
        char *jobs = NULL, *old = NULL;
        bgsave_flush(NULL);
        lock_(&mu);
        int no = settings >= SET_NEWER || texts(&jobs, &old);
        quiet_unlock();
        FILE *f = no ? NULL : fopen(conf("backup-jobs.json"), "r");
        is[f ? fread(is, 1, sizeof is - 1, f) : 0] = 0;
        if (f) fclose(f);
        int done = no || (jobs && !strcmp(is, jobs));
        free(jobs);
        free(old);
        if (done) break;
        usleep(10000);
    }
    return get(conf("backup-jobs.json"));
}

/* the thread that checked a place saves it after it is taken: a moment later than WAIT says */
static int saved_with(const char *s) { for (int i = 0; i < 500; i++) { if (strstr(saved(), s)) return 1; usleep(10000); } return 0; }

/* the settings as text: @3 is the fourth disk */
static char sent[1 << 19];
static int send_text(const char *text) {
    char *o = sent;
    for (const char *p = text; *p && o < sent + sizeof sent - PATH_MAX; p++) {
        if (*p == '@') { o += sprintf(o, "%s/d", T); continue; }
        *o++ = *p;
    }
    *o = 0;
    err[0] = 0;
    return API(backup_settings_set(sent, err, sizeof err));
}
static int set_jobs(const char *jobs) {
    static char t[1 << 19];
    snprintf(t, sizeof t, "{\"rev\":%d,\"pauseOnBattery\":false,\"off\":false,\"jobs\":%s}", IN(set.rev), jobs);
    return send_text(t);
}
static int pending(void) { for (const Pend *p = pends; p; p = p->next) if (p->st <= P_CHECKING) return 1; return 0; }
static int busy(void) {
    int a = work != W_NONE || rjob.pending;
    for (int i = 0; i < ndests; i++) a |= dests[i]->asked != 0 || dests[i]->run_look || dests[i]->del[0] || dests[i]->state != S_IDLE || dests[i]->disk.known < 2;
    return a;
}
static char *now_text(void) { char *j = API(backup_settings_json()); static char t[1 << 19]; snprintf(t, sizeof t, "%s", j ? j : ""); free(j); return t; }
/* the settings there are with one word changed, or without the object of that id */
static int resend(const char *a, const char *b) {
    static char t[1 << 19];
    char *s = now_text(), *p = strstr(s, a);
    if (!p) { CHECK(0, "%s isn't in the settings: %s", a, s); return -1; }
    snprintf(t, sizeof t, "%.*s%s%s", (int)(p - s), s, b, p + strlen(a));
    return send_text(t);
}
static int drop(const char *id) {
    static char t[1 << 19];
    char k[24], *s = now_text();
    snprintf(k, sizeof k, "{\"id\":\"%s\"", id);
    char *a = strstr(s, k), *b = a;
    if (!a) { if (!in_hook) CHECK(0, "%s isn't in the settings", id); return -1; }
    int depth = 0;
    do { if (*b == '{') depth++; if (*b == '}') depth--; b++; } while (depth);
    if (*b == ',') b++; else if (a[-1] == ',') a--;
    snprintf(t, sizeof t, "%.*s%s", (int)(a - s), s, b);
    return send_text(t);
}
#define JOB(name, src, dests) "{\"name\":\"" name "\",\"icon\":\"folder\",\"sources\":[" src "],\"exclude\":[],\"dests\":[" dests "]}"
#define DEST(path, iv, enc) "{\"path\":\"" path "\",\"include\":null,\"interval\":\"" iv "\",\"at\":null,\"encrypt\":" enc "}"
#define WHOLE "\"\""
/* one more destination of the first job, before the others */
static int add_dest_(const char *path) {
    char q[PATH_MAX + 200];
    snprintf(q, sizeof q, "\"dests\":[{\"path\":\"%s\",\"include\":null,\"interval\":\"manual\",\"at\":null,\"encrypt\":false}%s", path, IN(set.j[0].ndests) ? "," : "");
    return resend("\"dests\":[", q);
}

/* the id of a job (k -1) or of a destination, by its place */
static char *id_of(int i, int k) {
    static char o[16][BKJ_ID];
    static int n;
    char *r = o[n++ % 16];
    lock_(&mu);
    snprintf(r, BKJ_ID, "%s", i >= set.njobs ? "" : k < 0 ? set.j[i].id : k < set.j[i].ndests ? set.j[i].d[k].id : "");
    quiet_unlock();
    return r;
}
#define DD(i, k) dest_of(set.j[i].id, set.j[i].d[k].id)     /* with mu held */
static const BkAt *AT(int i, int k) { static BkAt a[4]; static int n; BkAt *r = &a[n++ % 4]; *r = (BkAt){ id_of(i, -1), k < 0 ? NULL : id_of(i, k), 0 }; return r; }
static const BkAt ALL = { NULL, NULL, 1 };

static void later(long s) { LATER(s); lock_(&mu); wake(); quiet_unlock(); }
static void forget_ran(void) { lock_(&mu); ran[0] = 0; quiet_unlock(); }
static const char *ran_now(void) { static char t[sizeof ran]; lock_(&mu); memcpy(t, ran, sizeof t); quiet_unlock(); return t; }
static int slots(void) { int n = 0; for (int i = 0; i < DESTS_MAX + 32; i++) n += secret_used[i]; return n; }
static int no_secrets(void) { const char *p = (const char *)secrets; for (size_t i = 0; i < sizeof secrets; i++) if (p[i]) return 0; return 1; }
static int run_all(void) { LATER(2); int r = API(backup_run_now_at(&ALL, err, sizeof err)); return r || !WAIT(!busy(), 20) ? -1 : 0; }

static const char SECRET[] = "THE-TEXT-NOBODY-MAY-READ";
static char found[PATH_MAX];
static int nclear, nfiles;
static int search_cb(const char *p, const struct stat *st, int flag, struct FTW *f) {
    char b[4096];
    if (flag != FTW_F || !S_ISREG(st->st_mode)) return 0;
    int fd = open(p, O_RDONLY);
    ssize_t n = fd >= 0 ? read(fd, b, sizeof b) : 0;
    if (fd >= 0) close(fd);
    if (f->level > 3) nfiles++;
    if (n > 0 && memmem(b, (size_t)n, SECRET, sizeof SECRET - 1)) { nclear++; snprintf(found, sizeof found, "%s", p); }
    return 0;
}
/* files of the backups of a disk with the home's text in the clear */
static int in_the_clear(int d) { char p[PATH_MAX]; nclear = nfiles = 0; snprintf(p, sizeof p, "%s/d%d", T, d); nftw(p, search_cb, 32, FTW_PHYS); return nclear; }
static int is_there(int d, const char *what) {
    char c[4096];
    snprintf(c, sizeof c, "[ -n \"$(find '%s/d%d' -path '%s' -print -quit)\" ]", T, d, what);
    return system(c) == 0;
}
#define ENDED "*-ana*/2*-*-*-[0-9][0-9][0-9][0-9][0-9][0-9]"

static pthread_mutex_t hmu = PTHREAD_MUTEX_INITIALIZER;
static int point;
static void (*change)(void);
static pthread_t me;
static int restless, restless_from;
static void released(void) {                /* a thread that isn't the interface's has let go of mu */
    if (restless && in_api && !in_hook && restless < 500) {      /* others go on changing the settings while the interface saves them */
        in_hook = 1; lock_(&mu); if (set.rev > restless_from) { restless++; set.rev++; } unlock_(&mu); in_hook = 0;
    }
    if (in_hook || pthread_equal(pthread_self(), me)) return;
    void (*fn)(void) = NULL;
    pthread_mutex_lock(&hmu);
    if (change && ++point == at_point) { fn = change; change = NULL; }
    pthread_mutex_unlock(&hmu);
    if (fn) { in_hook = 1; fn(); in_hook = 0; }
}

static void start(void) { if (backup_start(H, "ana")) { fprintf(stderr, "backup_start failed\n"); exit(2); } }

/* ---- the cases ---- */
#ifdef BK_OTHER_CASES                       /* the same harness with others: tests/backup_outside_cases.h */
#include BK_OTHER_CASES
#else
#define BK_TEST "backup-sched-test"

/* the fields of the new parts, both ways: what the window and the menu bar item are built from is what there is */
static void same_fields(const char *where, const JVal *a, const JVal *b) {
    for (const JVal *v = a ? a->kid : NULL; v; v = v->next) CHECK(json_get(b, v->key), "%s: %s isn't in the fixture", where, v->key);
    for (const JVal *v = b ? b->kid : NULL; v; v = v->next) CHECK(json_get(a, v->key), "%s: %s is only in the fixture", where, v->key);
}
static const JVal *fixture_first(const JDoc *fx, const char *list, int dest) {
    for (const JVal *c = fx->root->kid; c; c = c->next) {
        const JVal *l = json_get(json_get(c, "status"), list);
        for (const JVal *e = l ? l->kid : NULL; e; e = e->next) {
            if (!dest) return e;
            for (const JVal *d = json_get(e, "dests")->kid; d; d = d->next) if (json_get(d, "progress")->type == J_OBJ) return d;
        }
    }
    return NULL;
}
static void c_fields(void) {
    start();
    CHECK(now_text()[0], "the settings are known from the start");
    turn(200);
    CHECK(events > 0, "and it is told, though there is nothing in them");
    CHECK(WAIT(ndests == 0, 2), "a new home");
    CHECK(strstr(status(), "\"last\":{\"when\":0,\"ok\":1,") != NULL, "before any backup, none has failed: %.700s", jtext);
    today();
    CHECK(!set_jobs("[" JOB("Work", "\"Docs\"", DEST("@0", "manual", "false") "," DEST("@1", "manual", "false") "," DEST("@2/no", "manual", "false")) "]"), "%s", err);
    CHECK(WAIT(!pending() && ndests == 2, 5), "taken");
    CHECK(says(id_of(0, 0), "\"last\":{\"when\":0,\"ok\":1,"), "nor in any of them");
    set_mode(0, SILENT_WRITING);
    CHECK(!API(backup_run_now_at(AT(0, 0), err, sizeof err)), "%s", err);
    CHECK(WAIT(work == W_BACKUP, 5), "it copies");
    CHECK(SAYS(id_of(0, 0), "\"progress\":{", 3), "it says how far");
    JDoc st, fx;
    char *text = get("tests/fixtures/backup-status-jobs.json");
    (void)status();
    int ok = !json_parse(jtext, strlen(jtext), &st, NULL, 0) && !json_parse(text, strlen(text), &fx, NULL, 0);
    CHECK(ok, "both are JSON");
    if (!ok) return;
    const JVal *d = json_get(json_get(st.root, "jobs")->kid, "dests")->kid, *f = fixture_first(&fx, "jobs", 1);
    same_fields("jobs[].dests[]", d, f);
    same_fields("jobs[].dests[].last", json_get(d, "last"), json_get(f, "last"));
    same_fields("jobs[].dests[].progress", json_get(d, "progress"), json_get(f, "progress"));
    same_fields("now[]", json_get(st.root, "now")->kid, fixture_first(&fx, "now", 0));
    /* a folder of somebody else's backups on one of the disks */
    sh("mkdir -p '%s/d1/LordOS-Backups/other-ana/2026-01-01-000000'", T);
    long lk = API(backup_look_at(AT(0, 1), err, sizeof err));
    CHECK(lk > 0 && WAIT(DD(0, 1)->disk.seq >= lk, 5), "%s", err);
    JDoc s2;
    (void)status();
    if (!json_parse(jtext, strlen(jtext), &s2, NULL, 0)) {
        CHECK(json_get(s2.root, "found")->len == 1, "it is told: %s", from("\"found\""));
        same_fields("found[]", json_get(s2.root, "found")->kid, fixture_first(&fx, "found", 0));
        json_free(&s2);
    } else CHECK(0, "JSON");
    same_fields("choices[]", json_get(st.root, "choices")->kid, fixture_first(&fx, "choices", 0));
    json_free(&st);
    json_free(&fx);
    today();                                /* with jobs in it too */
    set_mode(0, FINE);
    CHECK(WAIT(!busy(), 10), "done");
}

/* what an `at` that doesn't exist gets: an error, and nothing is done to anybody */
static void c_at(void) {
    start();
    CHECK(!set_jobs("[" JOB("", WHOLE, DEST("@0", "manual", "false")) "," JOB("Work", "\"Docs\"", DEST("@1", "manual", "false") "," DEST("@2", "manual", "false")) "]"), "%s", err);
    CHECK(WAIT(!pending() && ndests == 3, 5) && !run_all(), "three backups: %s", err);
    CHECK(!strcmp(id_of(0, -1), BKJ_FIRST), "the first that covers the home is the first job");
    char a[BKJ_ID], b[BKJ_ID], id[BK_ID_LEN], p[PATH_MAX];
    snprintf(a, sizeof a, "%s", id_of(0, 0));
    snprintf(b, sizeof b, "%s", id_of(1, 0));
    lock_(&mu);
    snprintf(id, sizeof id, "%s", DD(0, 0)->disk.n ? DD(0, 0)->disk.ids[0] : "");
    for (int i = 0; i < ndests; i++) { memset(dests[i]->sec->key, 7, BKC_KEY); dests[i]->have_key = 1; }
    quiet_unlock();
    const BkAt bad[] = { { "ffffffff", NULL, 0 }, { "ffffffff", a, 0 }, { BKJ_FIRST, "ffffffff", 0 }, { BKJ_FIRST, b, 0 }, { NULL, a, 0 }, { NULL, NULL, 0 }, { "", "", 0 }, { BKJ_FIRST, a, 1 } };
    const char *one[1] = { "" };
    forget_ran();
#define NO(x, what) do { err[0] = 0; CHECK(API(x) && lerr_has(err, "backup.noSuchJob"), "%s with at %zu: '%s'", what, i, err); } while (0)
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        const BkAt *at = &bad[i];
        NO(backup_run_now_at(at, err, sizeof err) == -1, "run now");
        NO(backup_pause_at(at, 1, err, sizeof err) == -1, "pause");
        NO(backup_cancel_at(at, err, sizeof err) == -1, "cancel");
        NO(backup_lock_at(at, err, sizeof err) == -1, "lock");
        NO(backup_look_at(at, err, sizeof err) == 0, "look");
        NO(backup_list_json_at(at, err, sizeof err) == NULL, "list");
        NO(backup_ls_json_at(at, id, "", err, sizeof err) == NULL, "ls");
        NO(backup_restore_list_at(at, id, one, 1, 0, " (r)", NULL, err, sizeof err) == -1, "restore");
        NO(backup_delete_at(at, id, err, sizeof err) == -1, "delete");
        NO(backup_unlock_at(at, "a passphrase", 0, err, sizeof err) == -1, "unlock");
        NO(backup_unlock_at(at, "a passphrase", 1, err, sizeof err) == -1, "encrypt");
        NO(backup_snapshot_path_at(at, id, p, sizeof p, err, sizeof err) == -1, "path");
        CHECK(API(backup_looked_at(at, 1)) == 1, "nothing to wait for");
    }
    for (size_t i = 100; i < 101; i++) {    /* what isn't about several of them at once */
        NO(backup_list_json_at(&ALL, err, sizeof err) == NULL, "list of all");
        NO(backup_ls_json_at(&ALL, id, "", err, sizeof err) == NULL, "ls of all");
        NO(backup_restore_list_at(&ALL, id, one, 1, 0, " (r)", NULL, err, sizeof err) == -1, "restore of all");
        NO(backup_delete_at(&ALL, id, err, sizeof err) == -1, "delete of all");
        NO(backup_unlock_at(&ALL, "a passphrase", 1, err, sizeof err) == -1, "encrypt all");
        NO(backup_look_at(&ALL, err, sizeof err) == 0, "look at all");
        NO(backup_snapshot_path_at(&ALL, id, p, sizeof p, err, sizeof err) == -1, "path of all");
    }
    turn(50);
    lock_(&mu);
    for (int i = 0; i < ndests; i++) CHECK(!dests[i]->asked && !dests[i]->pause && !dests[i]->cancel && dests[i]->have_key && !dests[i]->del[0] && !dests[i]->open.want && dests[i]->disk.n == 1, "nothing was done to %d", i);
    CHECK(!rjob.pending && !ran[0], "nothing was asked of anybody");
    quiet_unlock();

    /* which ones: a job, one, everything, and the first one's as always */
    CHECK(!API(backup_pause_at(AT(1, -1), 1, err, sizeof err)) && IN(!DD(0, 0)->pause && DD(1, 0)->pause && DD(1, 1)->pause), "pause of a job");
    CHECK(!API(backup_pause_at(AT(1, 0), 0, err, sizeof err)) && IN(!DD(1, 0)->pause && DD(1, 1)->pause), "of one destination");
    CHECK(!API(backup_pause_at(NULL, 1, err, sizeof err)) && IN(DD(0, 0)->pause && DD(1, 0)->pause && DD(1, 1)->pause), "of everything");
    (void)API((backup_pause(0), 0));
    CHECK(IN(!DD(0, 0)->pause && DD(1, 0)->pause && DD(1, 1)->pause), "the command's is only the first one's");
    (void)API((backup_cancel(), 0));
    CHECK(IN(DD(1, 0)->pause && DD(1, 1)->pause), "and its cancel");
    CHECK(!API(backup_cancel_at(NULL, err, sizeof err)) && IN(!DD(1, 0)->pause && !DD(1, 1)->pause), "cancel of everything");
    (void)API((backup_lock(), 0));
    CHECK(IN(!DD(0, 0)->have_key && DD(1, 0)->have_key && DD(1, 1)->have_key), "the command's lock is only the first one's");
    CHECK(!API(backup_lock_at(AT(1, 1), err, sizeof err)) && IN(DD(1, 0)->have_key && !DD(1, 1)->have_key), "lock of one");
    CHECK(!API(backup_lock_at(NULL, err, sizeof err)) && IN(!DD(1, 0)->have_key) && WAIT(no_secrets(), 3), "lock of everything, and there is no key left");
    forget_ran();
    LATER(2);
    CHECK(!API(backup_run_now_at(AT(1, -1), err, sizeof err)) && WAIT(!busy() && !strcmp(ran, "B1 B2 "), 10), "run now of a job: %s", ran_now());
    forget_ran();
    LATER(2);
    CHECK(!API(backup_run_now_at(NULL, err, sizeof err)) && WAIT(!busy() && !strcmp(ran, "A0 "), 10), "run now, as always: %s", ran_now());

    /* what is asked of one is of that one */
    char *l = NULL;
    CHECK(WAIT(DD(1, 0)->disk.n == 2, 5) && (l = API(backup_list_json_at(AT(1, 0), err, sizeof err))), "its list");
    free(l);
    lock_(&mu); snprintf(id, sizeof id, "%s", DD(1, 0)->disk.ids[1]); quiet_unlock();
    CHECK(!API(backup_snapshot_path_at(AT(1, 0), id, p, sizeof p, err, sizeof err)) && disk_of(p) == 1 && strstr(p, id_of(1, -1)), "its path: %s", p);
    CHECK(API(backup_snapshot_path_at(AT(0, 0), "2020-01-01-000000", p, sizeof p, err, sizeof err)) == -1 && !err[0], "one that isn't there is no failure");
    char *ls = NULL;
    for (int i = 0; i < 1000 && !(ls = API(backup_ls_json_at(AT(1, 0), id, "", err, sizeof err))) && !err[0]; i++) turn(5);
    CHECK(ls && strstr(ls, "\"Docs\"") && !strstr(ls, "\"Pics\""), "what it copied: %s %s", ls ? ls : "", err);
    free(ls);
    CHECK(!API(backup_delete_at(AT(1, 0), id, err, sizeof err)) && WAIT(DD(1, 0)->disk.n == 1 && !busy(), 5) && IN(DD(0, 0)->disk.n) == 2 && IN(DD(1, 1)->disk.n) == 2, "one deleted, there: %s", err);
    CHECK(is_there(1, "*~*/job.json") && !is_there(0, "*/job.json"), "whose folder it is, but in the first one's");
}

static void c_order(void) {
    start();
#define JOBS(a, b, c, d) "[" JOB("", WHOLE, DEST("@0", a, "false") "," DEST("@1", b, "false")) "," JOB("Docs", "\"Docs\"", DEST("@0", c, "false")) "," JOB("Pics", "\"Pics\"", DEST("@2", d, "false")) "]"
    CHECK(!set_jobs(JOBS("manual", "manual", "manual", "manual")), "%s", err);
    CHECK(WAIT(!pending() && ndests == 4 && !busy(), 5), "taken and looked at");
    /* what is asked for: in the order it was */
    set_mode(0, SILENT_WRITING);
    CHECK(!API(backup_run_now_at(AT(0, 0), err, sizeof err)) && WAIT(work == W_BACKUP, 5), "%s", err);
    CHECK(!API(backup_run_now_at(AT(2, 0), err, sizeof err)) && !API(backup_run_now_at(AT(1, 0), err, sizeof err)) && !API(backup_run_now_at(AT(0, 1), err, sizeof err)), "%s", err);
    CHECK(API(backup_run_now_at(AT(0, 0), err, sizeof err)) == -1 && lerr_has(err, "backup.alreadyRunning"), "the one that copies: %s", err);
    CHECK(SAYS(id_of(2, 0), "\"state\":\"waiting\"", 3) && says(id_of(1, 0), "\"state\":\"waiting\"") && says(id_of(0, 0), "\"state\":\"running\""), "the others wait: %.300s", about(id_of(2, 0)));
    CHECK(strstr(status(), "\"now\":[{\"kind\":\"backup\",\"job\":\"00000000\"") != NULL, "what is being done");
    set_mode(0, FINE);
    CHECK(WAIT(!busy() && strlen(ran) == 12, 10) && !strcmp(ran_now(), "A0 C2 B0 A1 "), "in the order they were asked for: %s", ran_now());
    CHECK(strstr(status(), "\"now\":[]") != NULL, "and nothing now");

    /* what is due: the one that waits longest first, each by its own schedule */
    CHECK(!set_jobs("[]") && WAIT(!ndests && slots() == 0, 5), "all gone: %s", err);
    CHECK(!set_jobs(JOBS("hourly", "manual", "daily", "hourly")) && WAIT(!pending() && ndests == 4 && !busy(), 5), "%s", err);
    LATER(400);                             /* (none starts by itself in the first five minutes) */
    long t0 = time(NULL);
    lock_(&mu);
    DD(0, 0)->last_ok = t0 - 100; DD(0, 1)->last_ok = t0 - 900000; DD(1, 0)->last_ok = t0 - 86400 + 4000; DD(2, 0)->last_ok = t0 - 200;
    for (int i = 0; i < ndests; i++) dests[i]->next = 0;
    ran[0] = 0;
    wake();
    quiet_unlock();
    turn(100);
    CHECK(WAIT(!busy(), 5) && !ran_now()[0], "nobody is due: %s", ran_now());
    CHECK(WAIT(DD(0, 0)->next == t0 - 100 + 3600 && DD(1, 0)->next == t0 + 4000 && DD(0, 1)->next == 0, 5), "when each one is: %ld %ld %ld", (long)IN(DD(0, 0)->next) - t0, (long)IN(DD(1, 0)->next) - t0, (long)IN(DD(0, 1)->next));
    later(3450);                            /* only the third job */
    CHECK(WAIT(!busy() && ran[0], 10) && !strcmp(ran_now(), "C2 "), "the one that is due: %s", ran_now());
    forget_ran();
    later(90000);
    CHECK(WAIT(!busy() && strlen(ran) >= 9, 10) && !strcmp(ran_now(), "A0 B0 C2 "), "the longest first: %s", ran_now());
    /* what the person asks for, before what is due */
    forget_ran();
    set_mode(2, SILENT_WRITING);
    CHECK(!API(backup_run_now_at(AT(2, 0), err, sizeof err)) && WAIT(work == W_BACKUP, 5), "%s", err);
    later(90000);
    CHECK(!API(backup_run_now_at(AT(0, 1), err, sizeof err)), "%s", err);
    set_mode(2, FINE);
    CHECK(WAIT(!busy() && strlen(ran) >= 12, 10) && !strncmp(ran_now(), "C2 A1 A0 B0 ", 12), "asked for before due: %s", ran_now());
    /* another schedule, at once; and Backups off */
    forget_ran();
    CHECK(!resend("\"interval\":\"hourly\"", "\"interval\":\"weekly\""), "%s", err);
    CHECK(WAIT(DD(0, 0)->next > time(NULL) + 6 * 86400, 5), "weekly from now on");
    CHECK(!resend("\"off\":false", "\"off\":true") && WAIT(DD(0, 0)->next == 0 && DD(1, 0)->next == 0, 5), "off: nobody is due");
    later(30 * 86400);
    turn(200);
    CHECK(!ran_now()[0], "off: %s", ran_now());
    CHECK(!API(backup_run_now_at(AT(1, 0), err, sizeof err)) && WAIT(!busy() && !strcmp(ran, "B0 "), 10), "but when it is asked for: %s", ran_now());
    /* at an hour: from when the last one really was, not from its name */
    CHECK(!resend("\"off\":true", "\"off\":false") && !resend("\"interval\":\"weekly\",\"at\":null", "\"interval\":\"daily\",\"at\":\"04:30\""), "%s", err);
    lock_(&mu);
    long ok = time(NULL) - 7200, want = bkj_due(86400, 4 * 60 + 30, ok, 0, 0, 0, started_at, time(NULL));
    DD(0, 0)->last_ok = ok; DD(0, 0)->last_try = 0; DD(0, 0)->next = 0;
    wake();
    quiet_unlock();
    CHECK(want < time(NULL) || WAIT(DD(0, 0)->next == want, 5), "at half past four: %ld, not %ld", want, (long)IN(DD(0, 0)->next));

    /* the disks answer in another order than the person's: the places are the person's all the same (the first one is the command's) */
    for (int turn_ = 0; turn_ < 2; turn_++) {
        CHECK(!set_jobs("[" JOB("", WHOLE, DEST("@6", "manual", "false")) "]") && WAIT(!pending() && ndests == 1, 5), "%s", err);
        for (int i = 6; i < 9; i++) set_mode(i, SILENT);
        CHECK(!resend("\"dests\":[", "\"dests\":[" DEST("@7", "manual", "false") "," DEST("@8", "manual", "false") ",") && WAIT(waits(7) && waits(8), 5), "%s", err);
        char *w7 = strstr(now_text(), "/d7\""), *w8 = w7 ? strstr(w7, "/d8\"") : NULL;
        CHECK(w8 && strstr(w8, "/d6\""), "while they are checked: %s", now_text());
        set_mode(turn_ ? 7 : 8, FINE);
        CHECK(WAIT(ndests == 2, 5), "one answers");
        set_mode(turn_ ? 8 : 7, FINE);
        set_mode(6, FINE);
        CHECK(WAIT(!pending() && ndests == 3, 5) && IN(disk_of(set.j[0].d[0].path) == 7 && disk_of(set.j[0].d[1].path) == 8 && disk_of(set.j[0].d[2].path) == 6 && disk_of(first()->path) == 7), "in their places: %s", now_text());
    }
}

/* one is in trouble, and the others are always made, on time */
static void c_one_bad(void) {
    static const struct { const char *name; int mode, broken, ro; const char *says; } bads[] = {
        { "its disk is out", OUT, 0, 0, "\"state\":\"nodest\"" }, { "its disk is full", FULL, 0, 0, "\"state\":\"failed\"" },
        { "its disk doesn't answer", SILENT, 0, 0, "\"checking\":true" }, { "it fails", FINE, 1, 0, "\"error\":\"backup.snapshotFailed\"" },
        { "it can't be written", FINE, 0, 1, "\"state\":\"refused\",\"why\":\"backup.destUnwritable\"" },
    };
    start();
    CHECK(!set_jobs("[" JOB("", WHOLE, DEST("@0", "hourly", "false") "," DEST("@1", "hourly", "false")) "," JOB("Docs", "\"Docs\"", DEST("@2", "hourly", "false")) "]"), "%s", err);
    CHECK(WAIT(!pending() && ndests == 3, 5) && !run_all(), "all made: %s", err);
    LATER(400);
    for (size_t i = 0; i < sizeof bads / sizeof *bads; i++) {
        if (bads[i].ro && !getuid()) continue;
        __atomic_store_n(&broken[0], bads[i].broken, __ATOMIC_SEQ_CST);
        if (bads[i].ro) sh("chmod 555 '%s/d0'", T);
        set_mode(0, bads[i].mode);
        double t = now_s();
        lock_(&mu); ran[0] = 0; DD(0, 0)->last_ok = (DD(0, 1)->last_ok < DD(1, 0)->last_ok ? DD(0, 1)->last_ok : DD(1, 0)->last_ok) - 60; quiet_unlock();   /* the one that waits longest: its turn is the first */
        long ok0 = IN(DD(0, 0)->last_ok), ok1 = IN(DD(0, 1)->last_ok), ok2 = IN(DD(1, 0)->last_ok);
        later(3700);
        CHECK(WAIT(DD(0, 1)->last_ok > ok1 && DD(1, 0)->last_ok > ok2, 10), "%s: the others are made: %s", bads[i].name, ran_now());
        CHECK(now_s() - t < 5 * slower, "%s: and soon: %.1f s", bads[i].name, now_s() - t);
        CHECK(SAYS(id_of(0, 0), bads[i].says, 5), "%s: it says so (%s): %.700s", bads[i].name, bads[i].says, about(id_of(0, 0)));
        CHECK(SAYS(id_of(0, 1), "\"state\":\"idle\"", 5) && SAYS(id_of(1, 0), "\"state\":\"idle\"", 5), "%s: and nothing of the others", bads[i].name);
        CHECK(IN(DD(0, 0)->last_ok) == ok0, "%s: it wasn't made", bads[i].name);
        /* right again: it is made without being asked for */
        __atomic_store_n(&broken[0], 0, __ATOMIC_SEQ_CST);
        if (bads[i].ro) sh("chmod 755 '%s/d0'", T);
        set_mode(0, FINE);
        later(1000);
        CHECK(WAIT(DD(0, 0)->last_ok > ok0 && !busy(), 10) && says(id_of(0, 0), "\"state\":\"idle\""), "%s: once it is right, it is made: %.600s", bads[i].name, about(id_of(0, 0)));
        LATER(5);
    }
    /* everything is asked for: one that is away and one that is locked don't refuse it for the rest */
    CHECK(!resend("\"dests\":[", "\"dests\":[{\"path\":\"@4\",\"include\":null,\"interval\":\"manual\",\"at\":null,\"encrypt\":true},") && WAIT(!pending() && ndests == 4 && !busy(), 5), "%s", err);
    set_mode(0, OUT);
    LATER(2);
    forget_ran();
    CHECK(!API(backup_run_now_at(&ALL, err, sizeof err)), "run now of everything: %s", err);
    CHECK(WAIT(work == W_NONE && strlen(ran) == 6, 10) && !strcmp(ran_now(), "A1 B2 "), "the ones that can: %s", ran_now());
    CHECK(SAYS(id_of(0, 0), "\"state\":\"locked\"", 5) && SAYS(id_of(0, 1), "\"state\":\"nodest\"", 5), "and each of the others says why not");
    set_mode(0, FINE);
    CHECK(!drop(id_of(0, 0)), "%s", err);
    /* it stops answering in the middle: it is told, and then the others go */
    lock_(&mu); ran[0] = 0; silent_s = 0.6; DD(0, 0)->last_ok -= 5000; quiet_unlock();
    set_mode(0, SILENT_WRITING);
    later(3700);
    CHECK(WAIT(work == W_BACKUP && waits(0), 10), "it copies: %s", ran_now());
    set_mode(0, SILENT);
    int told = 0;
    for (double e = now_s() + 5 * slower; !told && now_s() < e; turn(10)) told = strstr(status(), "\"silent\":true") != NULL;
    CHECK(told, "a disk that says nothing in the middle of a copy: %.300s", from("\"now\""));
    set_mode(0, FINE);
    CHECK(WAIT(!busy() && strlen(ran) >= 9, 10) && !strstr(status(), "\"silent\":true"), "and it goes on: %s", ran_now());
}

/* Stop on a slow disk (docs/SYSTEM.md "On-disk layout"): in every phase, from what the window, the menu bar item and the command call, of a backup
 * that is overdue by hours. It ends soon, isn't due again until its next time, and "Back up now" works after it */
static void stop_as(int how) {
    if (how == 0) CHECK(!API(backup_cancel_at(AT(0, 0), err, sizeof err)), "%s", err);          /* the window */
    else if (how == 1) CHECK(!API(backup_cancel_at(NULL, err, sizeof err)), "%s", err);         /* the menu bar item */
    else (void)API((backup_cancel(), 0));                                                       /* the command */
}
static double stopped_in(int how) { double t = now_s(); stop_as(how); return WAIT(!busy(), 10) ? now_s() - t : 99; }
static void slow(const char *call, int us, int in_the_home) { slow_home = in_the_home; SET(dragged, 0); __atomic_store_n(&slow_us, us, __ATOMIC_SEQ_CST); __atomic_store_n(&slow_call, call, __ATOMIC_SEQ_CST); }
static void stops(int enc) {
    const struct { const char *name, *call; int us, home, phase, files; } P[] = {
        { "count", "lstat openat opendir", 4000, 1, BKP_COUNT, 0 }, { "copy", enc ? "openat lstat" : "link", 8000, 0, BKP_COPY, 20 },
        { "a large file", enc ? "none" : "copy_file_range", 60000, 0, BKP_COPY, 0 }, { "clean", enc ? "unlinkat openat opendir" : "unlinkat", 8000, 0, BKP_CLEAN, 0 }, { "save", "syncfs", 2500000, 0, BKP_SAVE, 0 },
    };
    static const char *const hows[] = { "the window", "the menu bar item", "the command" };
    start();
    sh("cd '%s' && for d in $(seq 12); do mkdir Docs/$d; for f in $(seq 40); do echo $d $f > Docs/$d/$f; done; done", H);
    CHECK(!set_jobs(enc ? "[" JOB("", WHOLE, DEST("@0", "hourly", "true")) "]" : "[" JOB("", WHOLE, DEST("@0", "hourly", "false")) "]"), "%s", err);
    CHECK(WAIT(!pending() && ndests == 1, 5), "taken");
    if (enc) CHECK(!API(backup_unlock_at(AT(0, 0), "a passphrase", 1, err, sizeof err)) && WAIT(DD(0, 0)->have_key, 10), "%s", err);
    CHECK(WAIT(!busy(), 10) && !run_all() && IN(DD(0, 0)->last_ok), "the first one: %s", err);
    double most = 0;
    for (size_t p = 0; p < sizeof P / sizeof *P; p++) for (int how = 0; how < 3; how++) {
        if (!strcmp(P[p].call, "none") || (enc && P[p].phase == BKP_SAVE)) continue;
        const char *w = P[p].name, *h = hows[how];
        if (P[p].us == 60000) sh("rm -f '%s/zz'; head -c 60M /dev/zero | tr '\\0' x > '%s/zz'", H, H);
        if (P[p].phase == BKP_CLEAN && enc) sh("rm -r '%s/Docs/%d'", H, how + 1);
        else if (P[p].phase == BKP_CLEAN) sh("cd \"$(dirname \"$(find '%s/d0' -maxdepth 4 -name '2*-*-*-*' | head -1)\")\"; cp -al \"$(ls -d 2*-*-*-* | tail -1)\" .deleting-2020-01-01-00000%d", T, how);
        slow(P[p].call, P[p].us, P[p].home);
        forget_ran();
        later(5 * 3600);                    /* overdue by hours: it begins by itself */
        int there = WAIT(work == W_BACKUP && DD(0, 0)->run.phase == P[p].phase && (!P[p].files || DD(0, 0)->prog.files > (unsigned)P[p].files) && dragged > (P[p].phase == BKP_SAVE || (enc && P[p].phase == BKP_CLEAN) ? 0 : 12), 15);
        CHECK(there, "%s: it gets there: %s, phase %d", w, ran_now(), IN(DD(0, 0)->phase));
        if (P[p].us == 60000) CHECK(WAIT(DD(0, 0)->prog.bytes > 4u << 20 && strstr(DD(0, 0)->cur_file, "zz"), 10), "in the large file");
        if (P[p].phase == BKP_SAVE) {       /* the kernel's: it can't be cut, and it is said */
            stop_as(how);
            CHECK(says(id_of(0, 0), "\"phase\":\"save\",\"stopping\":true"), "%s from %s: it says that it is stopping: %.500s", w, h, about(id_of(0, 0)));
            CHECK(WAIT(!busy(), 10), "and it ends");
        } else {
            double t = stopped_in(how);
            if (t > most) most = t;
            CHECK(t < 0.5 * slower, "%s from %s: stopped in %.2f s", w, h, t);
        }
        /* made already when it was cleaning, or saving */
        int made = P[p].phase == BKP_CLEAN || (P[p].phase == BKP_SAVE && IN(DD(0, 0)->last.ok) == 1);
        CHECK(IN(DD(0, 0)->last.ok) == (made ? 1 : -1) && !says(id_of(0, 0), "\"stopping\":true") && says(id_of(0, 0), "\"state\":\"idle\""), "%s from %s: %.600s", w, h, about(id_of(0, 0)));
        /* not again at once, nor in a while, though it is overdue by hours */
        slow(NULL, 0, 0);
        for (int i = 0; i < 5; i++) { turn(30); later(11 * 60); }
        turn(100);
        CHECK(!strcmp(ran_now(), "A0 ") && !IN(work), "%s from %s: it doesn't begin again: %s", w, h, ran_now());
        time_t next = IN(DD(0, 0)->next), now = time(NULL);
        CHECK(next > now && next <= now + 3600, "%s from %s: the next one is in %ld s", w, h, (long)(next - now));
        if (how == 0) { later(6 * 60); CHECK(WAIT(!strcmp(ran, "A0 A0 ") && !busy() && DD(0, 0)->last.ok == 1, 15), "%s: at its time it is made: %s", w, ran_now()); }
        else CHECK(!run_all() && !strcmp(ran_now(), "A0 A0 ") && IN(DD(0, 0)->last.ok) == 1, "%s from %s: Back up now after it: %s", w, h, ran_now());
        if (!enc) CHECK(!is_there(0, "*/.inprogress-*") && !is_there(0, "*/.deleting-*") && !is_there(0, "*/.resume-*"), "%s from %s: nothing of it is left", w, h);
    }
    /* Pause in each, for a while, and it goes on */
    for (size_t p = 0; p < sizeof P / sizeof *P; p++) {
        if (!strcmp(P[p].call, "none") || P[p].phase == BKP_SAVE || (P[p].phase == BKP_CLEAN && enc)) continue;
        if (P[p].us == 60000) sh("rm -f '%s/zz'; head -c 60M /dev/zero | tr '\\0' y > '%s/zz'", H, H);
        if (P[p].phase == BKP_CLEAN) sh("cd \"$(dirname \"$(find '%s/d0' -maxdepth 4 -name '2*-*-*-*' | head -1)\")\"; cp -al \"$(ls -d 2*-*-*-* | tail -1)\" .deleting-2020-01-01-000009", T);
        slow(P[p].call, P[p].us, P[p].home);
        forget_ran();
        later(5 * 3600);
        CHECK(WAIT(work == W_BACKUP && DD(0, 0)->run.phase == P[p].phase && (!P[p].files || DD(0, 0)->prog.files > (unsigned)P[p].files) && dragged > (P[p].phase == BKP_SAVE || (enc && P[p].phase == BKP_CLEAN) ? 0 : 12), 15), "%s", P[p].name);
        double t0 = now_s();
        CHECK(!API(backup_pause_at(NULL, 1, err, sizeof err)) && WAIT(DD(0, 0)->state == S_PAUSED, 5), "%s", err);
        double t = now_s() - t0;
        if (t > most) most = t;
        CHECK(t < 0.5 * slower, "%s: paused in %.2f s", P[p].name, t);
        turn(100);
        slow(NULL, 0, 0);
        CHECK(!API(backup_pause_at(NULL, 0, err, sizeof err)) && WAIT(!busy() && DD(0, 0)->last.ok == 1, 15) && !strcmp(ran_now(), "A0 "), "%s: resumed, and it ends: %s", P[p].name, ran_now());
    }
    printf("    the longest a Stop or a Pause took: %.0f ms\n", most * 1e3);
    /* stopped while the disk is looked at, before it begins: it isn't begun when the disk answers */
    set_mode(0, SILENT);
    forget_ran();
    later(5 * 3600);
    CHECK(WAIT(waits(0), 5), "it is looked at");
    stop_as(1);
    turn(50);
    set_mode(0, FINE);
    turn(300);
    later(20 * 60);
    CHECK(WAIT(!waits(0) && work == W_NONE, 5) && !ran_now()[0], "stopped before it began: %s", ran_now());
}
static void c_stop(void) { stops(0); }
static void c_stop_sealed(void) { stops(1); }
/* and it is remembered: the next session doesn't begin it at once either */
static void c_stop_kept(void) {
    start();
    CHECK(!set_jobs("[" JOB("", WHOLE, DEST("@0", "hourly", "false")) "]") && WAIT(!pending() && ndests == 1 && !busy(), 10) && !run_all(), "%s", err);
    sh("head -c 60M /dev/zero | tr '\\0' x > '%s/zz'", H);
    slow("copy_file_range", 60000, 0);
    LATER(5 * 3600);
    lock_(&mu); wake(); quiet_unlock();
    CHECK(WAIT(work == W_BACKUP && DD(0, 0)->phase == BKP_COPY, 10) && stopped_in(0) < 1 * slower, "stopped");
    int there = 0;
    for (int i = 0; i < 500 && !there; i++) { usleep(10000); const char *t = strstr(get(in_home(".local/state/lordos/backup-state.json")), "\"stopped\":"); there = t && t[10] != '0'; }
    CHECK(there, "it is remembered: %s", get(in_home(".local/state/lordos/backup-state.json")));
}
static void c_stop_kept_again(void) {
    LATER(5 * 3600 + 600);                  /* the other session's clock went on, and ten minutes */
    start();
    CHECK(WAIT(ndests == 1 && DD(0, 0)->disk.known == 2, 5), "it is there");
    turn(500);
    CHECK(!ran_now()[0] && !IN(work), "it isn't begun: %s", ran_now());
    later(3600);
    CHECK(WAIT(!strcmp(ran, "A0 ") && !busy() && DD(0, 0)->last.ok == 1, 10), "but at its time: %s", ran_now());
}

/* late is of a computer that is on: a night off, or asleep, isn't a fault of the backups */
static int is_late(int i, int k) { char id[BKJ_ID]; snprintf(id, sizeof id, "%s", id_of(i, k)); return says(id, "\"late\":true"); }
static void c_late(void) {
    start();
    CHECK(!set_jobs("[" JOB("", WHOLE, DEST("@0", "hourly", "false") "," DEST("@1", "manual", "false")) "," JOB("Docs", "\"Docs\"", DEST("@2", "daily", "false")) "]"), "%s", err);
    CHECK(WAIT(!pending() && ndests == 3, 5) && !run_all(), "all made: %s", err);
    LATER(3000);
    CHECK(!API(backup_pause_at(NULL, 1, err, sizeof err)), "%s", err);      /* so that none is made by itself here */
    later(3 * 3600);
    CHECK(is_late(0, 0) && !is_late(0, 1) && !is_late(1, 0), "hours on, and none made: only the hourly one: %.400s", about(id_of(0, 0)));
    /* asleep for a night: when it wakes up, none has had a chance */
    lock_(&mu); for (int i = 0; i < ndests; i++) dests[i]->last_ok = time(NULL) - 60; quiet_unlock();
    CHECK(!is_late(0, 0), "up to date");
    __atomic_add_fetch(&asleep, 9 * 3600, __ATOMIC_SEQ_CST);
    later(9 * 3600);
    CHECK(!is_late(0, 0), "just woken up: %.400s", about(id_of(0, 0)));
    later(1500);
    CHECK(!is_late(0, 0), "nor while it hasn't had a fair chance");
    later(600);
    CHECK(is_late(0, 0), "then it is");
    /* off for a night: the session has just started */
    lock_(&mu); started_at = time(NULL); woke_at = 0; quiet_unlock();
    CHECK(!is_late(0, 0), "just started");
    later(LATE_CHANCE + 1);
    CHECK(is_late(0, 0), "and not made since");
    /* one that isn't there has a week */
    set_mode(2, OUT);
    CHECK(API(backup_look_at(AT(1, 0), err, sizeof err)) > 0 && SAYS(id_of(1, 0), "\"available\":false", 5), "out");
    later(4 * 86400);
    CHECK(!is_late(1, 0), "four days away");
    later(4 * 86400);
    CHECK(is_late(1, 0), "eight");
    /* waiting behind another one isn't late: it is about to be made */
    set_mode(2, FINE);
    set_mode(1, SILENT_WRITING);
    CHECK(!API(backup_run_now_at(AT(0, 1), err, sizeof err)) && WAIT(work == W_BACKUP, 5), "%s", err);
    CHECK(!API(backup_pause_at(NULL, 0, err, sizeof err)) && SAYS(id_of(0, 0), "\"state\":\"waiting\"", 5) && !is_late(0, 0), "waiting: %.400s", about(id_of(0, 0)));
    set_mode(1, FINE);
    CHECK(WAIT(!busy() && strlen(ran) >= 18, 10) && !is_late(0, 0) && !is_late(1, 0), "made: %s", ran_now());
}

/* what is removed while something of it is going on */
static void c_removed(void) {
    start();
    CHECK(!set_jobs("[" JOB("", WHOLE, DEST("@0", "manual", "false") "," DEST("@1", "manual", "false")) "," JOB("Docs", "\"Docs\"", DEST("@2", "manual", "false")) "]"), "%s", err);
    CHECK(WAIT(!pending() && ndests == 3 && !busy(), 5), "taken");
    char a0[BKJ_ID], b[BKJ_ID], q[PATH_MAX];
    snprintf(a0, sizeof a0, "%s", id_of(0, 0));
    set_mode(0, SILENT_WRITING);
    CHECK(!API(backup_run_now_at(AT(0, 0), err, sizeof err)) && WAIT(work == W_BACKUP && waits(0), 5), "%s", err);
    CHECK(!API(backup_run_now_at(AT(0, 1), err, sizeof err)), "%s", err);
    CHECK(!drop(a0), "removed while it copies: %s", err);
    CHECK(!strstr(now_text(), a0) && !strstr(status(), a0) && strstr(jtext, "\"now\":[]"), "it is gone at once, though its disk says nothing");
    CHECK(IN(slots()) == 3 && IN(working != NULL), "what the thread uses is there until it ends");
    set_mode(0, FINE);
    CHECK(WAIT(!busy() && !strcmp(ran, "A1 "), 10), "it goes no further, and the next one goes: %s", ran_now());
    CHECK(WAIT(slots() == 2 && ndests == 2, 5), "and what was used is given back: %d", IN(slots()));
    CHECK(!is_there(0, ENDED) && is_there(1, ENDED), "its backup wasn't ended");
    CHECK(!strstr(status(), a0) && !strstr(saved(), a0), "and nothing of it comes back");

    /* a job, while its disk is looked at: the late answer changes nothing */
    set_mode(2, SILENT);
    snprintf(b, sizeof b, "%s", id_of(1, -1));
    CHECK(API(backup_look_at(AT(1, 0), err, sizeof err)) > 0 && WAIT(waits(2), 5), "looked at");
    CHECK(!drop(b), "%s", err);
    set_mode(2, FINE);
    CHECK(WAIT(slots() == 1 && nlooks == 0, 5), "the look ends");
    CHECK(!strstr(now_text(), b) && !strstr(saved(), b), "the job stays gone, here and in the file");

    /* one being checked is seen, isn't saved, keeps its id when it is sent back, and is backed up as soon as it is taken */
    set_mode(3, SILENT);
    CHECK(!add_dest_("@3") && WAIT(waits(3), 5), "%s", err);
    CHECK(strstr(now_text(), "\"pending\":true") && !strstr(saved(), "/d3") && strstr(status(), "\"pending\":true,\"ok\":false"), "being checked: seen, and not saved");
    char mid[BKJ_ID] = "", *s = now_text(), *m = strstr(s, "/d3\"");
    while (m && m > s && strncmp(m, "{\"id\":\"", 7)) m--;
    if (m) snprintf(mid, sizeof mid, "%.8s", m + 7);
    CHECK(!resend("\"pauseOnBattery\":false", "\"pauseOnBattery\":true") && !resend("\"pauseOnBattery\":true", "\"pauseOnBattery\":false"), "sent back as it came: %s", err);
    CHECK(!API(backup_run_now_at(&(BkAt){ BKJ_FIRST, mid, 0 }, err, sizeof err)), "run now, for when it is taken: %s", err);
    set_mode(3, FINE);
    CHECK(WAIT(!pending() && ndests == 2 && !busy() && DD(0, 0)->last.ok == 1 && DD(0, 0)->last.id[0], 10) && !strcmp(id_of(0, 0), mid), "taken where it was put, with its id, and backed up: %s %s", id_of(0, 0), mid);
    CHECK(strstr(saved(), mid) != NULL, "and saved");
    /* and one that isn't in the next settings is forgotten */
    set_mode(4, SILENT);
    CHECK(!add_dest_("@4") && WAIT(waits(4), 5), "%s", err);
    char pid[BKJ_ID] = "";
    m = strstr(s = now_text(), "/d4\"");
    while (m && m > s && strncmp(m, "{\"id\":\"", 7)) m--;
    if (m) snprintf(pid, sizeof pid, "%.8s", m + 7);
    CHECK(!drop(pid) && !strstr(now_text(), "/d4"), "forgotten: %s", err);
    set_mode(4, FINE);
    CHECK(WAIT(nlooks == 0, 5) && !strstr(now_text(), "/d4") && !strstr(saved(), "/d4"), "and its answer changes nothing");

    /* a restore from one that is removed goes on */
    const char *one[1] = { "Docs" };
    char id[BK_ID_LEN];
    lock_(&mu); snprintf(id, sizeof id, "%s", DD(0, 0)->disk.n ? DD(0, 0)->disk.ids[0] : ""); quiet_unlock();
    set_mode(3, SILENT);
    CHECK(!API(backup_restore_list_at(AT(0, 0), id, one, 1, 0, " (r)", NULL, err, sizeof err)) && WAIT(work == W_RESTORE, 5), "%s", err);
    CHECK(!drop(mid), "%s", err);
    set_mode(3, FINE);
    CHECK(WAIT(rres.done && !busy(), 10) && IN(rres.ok), "it ends: %s", rres.error);
    CHECK(WAIT(slots() == 1, 5), "and is given back");
    /* everything; a restore needs one, and the command makes the first job again */
    CHECK(!set_jobs("[]") && WAIT(!ndests && !slots() && no_secrets(), 5), "%s", err);
    CHECK(is_there(1, ENDED), "removing never deletes a backup");
    CHECK(API(backup_run_now_at(NULL, err, sizeof err)) == -1 && lerr_has(err, "backup.noDestination"), "without any: %s", err);
    snprintf(q, sizeof q, "{\"dest\":\"%s/d1\",\"interval\":\"daily\",\"pauseOnBattery\":false,\"encrypt\":false,\"exclude\":[\"Pics\"]}", T);
    CHECK(!API(backup_configure(q, err, sizeof err)) && WAIT(ndests == 1 && !pending(), 5) && !strcmp(id_of(0, -1), BKJ_FIRST), "the command makes the first job again: %s", err);
    CHECK(WAIT(DD(0, 0)->disk.known == 2 && DD(0, 0)->disk.n == 1, 5) && IN(DD(0, 0)->cf->interval) == 86400, "which goes on with its backups");
}

/* a restore doesn't wait for a backup of another destination, which goes on afterwards; and the pause of one isn't the others' */
static void c_aside(void) {
    start();
    CHECK(!set_jobs("[" JOB("", WHOLE, DEST("@0", "manual", "false") "," DEST("@1", "manual", "false")) "," JOB("Docs", "\"Docs\"", DEST("@2", "hourly", "false")) "]"), "%s", err);
    CHECK(WAIT(!pending() && ndests == 3 && !busy(), 5), "taken");
    CHECK(!API(backup_run_now_at(AT(0, 1), err, sizeof err)) && WAIT(!busy() && DD(0, 1)->disk.n == 1, 10), "one to restore from: %s", err);
    char id[BK_ID_LEN];
    const char *one[1] = { "Pics" };
    lock_(&mu); snprintf(id, sizeof id, "%s", DD(0, 1)->disk.ids[0]); quiet_unlock();
    forget_ran();
    never = "backup.interrupted";
    set_mode(0, SILENT_WRITING);
    CHECK(!API(backup_run_now_at(AT(0, 0), err, sizeof err)) && WAIT(work == W_BACKUP && waits(0), 5), "%s", err);
    CHECK(API(backup_restore_list(id, one, 1, 0, " (r)", NULL, err, sizeof err)) == -1 && lerr_has(err, "backup.busy"), "the command's, of the one that copies, is refused as always: %s", err);
    CHECK(!API(backup_restore_list_at(AT(0, 1), id, one, 1, 0, " (r)", NULL, err, sizeof err)), "of another one it isn't: %s", err);
    CHECK(API(backup_restore_list_at(AT(0, 1), id, one, 1, 0, " (r)", NULL, err, sizeof err)) == -1 && lerr_has(err, "backup.busy"), "one restore at a time: %s", err);
    set_mode(0, FINE);
    CHECK(WAIT(rres.done, 10) && IN(rres.ok) && !strcmp(rres.dest, id_of(0, 1)), "restored");
    CHECK(WAIT(!busy() && DD(0, 0)->last.id[0], 10) && !strcmp(ran_now(), "A0 A0 "), "then the copy goes on: %s", ran_now());
    CHECK(IN(DD(0, 0)->last.ok) == 1 && !bad_event, "and nobody is told that it was interrupted (%d)", bad_event);

    /* paused in the middle: another one goes meanwhile */
    forget_ran();
    LATER(2);
    set_mode(0, SILENT_WRITING);
    CHECK(!API(backup_run_now_at(AT(0, 0), err, sizeof err)) && WAIT(work == W_BACKUP && waits(0), 5), "%s", err);
    CHECK(!API(backup_pause_at(AT(0, 0), 1, err, sizeof err)), "%s", err);
    set_mode(0, FINE);
    CHECK(SAYS(id_of(0, 0), "\"state\":\"paused\"", 5), "paused: %.300s", about(id_of(0, 0)));
    CHECK(!API(backup_run_now_at(AT(1, 0), err, sizeof err)) && WAIT(DD(1, 0)->last.id[0], 10), "the other one is made: %s", ran_now());
    CHECK(says(id_of(0, 0), "\"state\":\"paused\""), "and it is still paused: %.300s", about(id_of(0, 0)));
    CHECK(!API(backup_pause_at(AT(0, 0), 0, err, sizeof err)) && WAIT(!busy() && DD(0, 0)->disk.n == 2, 10), "until it isn't: %s", ran_now());
    CHECK(!bad_event, "nobody is told");
    never = NULL;

    /* Stop: it is told, and one that was due doesn't begin again at once */
    forget_ran();
    set_mode(2, SILENT_WRITING);
    later(4000);
    CHECK(WAIT(work == W_BACKUP && waits(2), 10), "due");
    CHECK(!API(backup_cancel_at(NULL, err, sizeof err)), "%s", err);
    set_mode(2, FINE);
    CHECK(WAIT(work == W_NONE && DD(1, 0)->last.ok == -1, 10), "stopped");
    turn(200);
    CHECK(!strcmp(ran_now(), "B2 "), "and it stays so: %s", ran_now());
    later(3700);
    CHECK(WAIT(!busy() && DD(1, 0)->last.ok == 1, 10), "until its next time: %s", ran_now());

    /* what it copies changes while it copies: it stops, and goes on with what is asked for now */
    forget_ran();
    LATER(2);
    set_mode(0, SILENT_WRITING);
    CHECK(!API(backup_run_now_at(AT(0, 0), err, sizeof err)) && WAIT(work == W_BACKUP && waits(0), 5), "%s", err);
    CHECK(!resend("\"exclude\":[]", "\"exclude\":[\"Pics\"]"), "%s", err);
    set_mode(0, FINE);
    CHECK(WAIT(!busy() && DD(0, 0)->disk.n == 3, 10) && !strcmp(ran_now(), "A0 A0 "), "once more: %s", ran_now());
    lock_(&mu); snprintf(id, sizeof id, "%s", DD(0, 0)->disk.n ? DD(0, 0)->disk.ids[DD(0, 0)->disk.n - 1] : ""); quiet_unlock();
    char p[100];
    snprintf(p, sizeof p, "*/%s/Pics/b.txt", id);
    CHECK(!is_there(0, p), "without what was just excluded");
}

static void c_encrypted(void) {
    start();
    sh("printf '%s work' > '%s/Docs/a.txt'; printf '%s photo' > '%s/Pics/b.txt'", SECRET, H, SECRET, H);
    CHECK(!set_jobs("[" JOB("", WHOLE, DEST("@0", "manual", "true") "," DEST("@1", "manual", "true") "," DEST("@2", "manual", "false")) "," JOB("Docs", "\"Docs\"", DEST("@3", "manual", "true")) "]"), "%s", err);
    CHECK(WAIT(!pending() && ndests == 4 && !busy(), 5), "taken");
    CHECK(!API(backup_run_now_at(&ALL, err, sizeof err)) && WAIT(work == W_NONE && DD(0, 2)->last.id[0], 10), "%s", err);
    CHECK(SAYS(id_of(0, 0), "\"state\":\"locked\"", 3) && SAYS(id_of(1, 0), "\"state\":\"locked\"", 3) && !strcmp(ran_now(), "A2 "), "those to be encrypted wait, the rest doesn't: %s", ran_now());
    CHECK(!in_the_clear(0) && !in_the_clear(1) && !in_the_clear(3) && in_the_clear(2), "and nothing of them is written");
    forget_ran();
    LATER(2);
    static const char *const pass[] = { "the first passphrase", "the second passphrase" };
    for (int i = 0; i < 2; i++) {
        CHECK(!API(backup_unlock_at(AT(0, i), pass[i], 1, err, sizeof err)), "%s", err);
        CHECK(SAYS(id_of(0, i), "\"unlock\":{\"done\":true,\"ok\":true", 10), "set up: %.900s", about(id_of(0, i)));
        lock_(&mu); memcpy(keys[i], DD(0, i)->sec->key, BKC_KEY); quiet_unlock();
    }
    CHECK(memcmp(keys[0], keys[1], BKC_KEY), "each with its own key");
    CHECK(WAIT(!strcmp(ran, "A0 A1 ") && work == W_NONE, 10), "what waited for a passphrase goes on with it: %s", ran_now());
    CHECK(!API(backup_unlock_at(AT(1, 0), pass[0], 1, err, sizeof err)) && WAIT(DD(1, 0)->have_key && !busy(), 10), "the same passphrase in another one: %s", err);
    lock_(&mu); memcpy(keys[3], DD(1, 0)->sec->key, BKC_KEY); quiet_unlock();
    CHECK(memcmp(keys[0], keys[3], BKC_KEY), "isn't the same key");
    for (int d = 0; d < 4; d++) CHECK((d == 2) == (in_the_clear(d) != 0) && nfiles, "disk %d: %d of %d in the clear, %s", d, nclear, nfiles, found);

    /* Lock, one and all: no key is left anywhere, once what was copying with it ends */
    CHECK(!API(backup_lock_at(AT(0, 0), err, sizeof err)) && IN(!DD(0, 0)->have_key && DD(0, 1)->have_key), "one");
    CHECK(says(id_of(0, 0), "\"locked\":true") && says(id_of(0, 1), "\"locked\":false"), "it says so");
    LATER(2);
    set_mode(1, SILENT_WRITING);
    CHECK(!API(backup_run_now_at(AT(0, 1), err, sizeof err)) && WAIT(work == W_BACKUP && waits(1), 5), "%s", err);
    CHECK(!API(backup_lock_at(NULL, err, sizeof err)), "%s", err);
    CHECK(API(backup_unlock_at(AT(0, 1), pass[0], 0, err, sizeof err)) == -1 && lerr_has(err, "backup.busy"), "not another key for what is copying: %s", err);
    set_mode(1, FINE);
    CHECK(WAIT(work == W_NONE && !chk_of && no_secrets(), 10), "no key and no passphrase is left in memory");
    CHECK(IN(DD(0, 1)->last.ok) == 1 && !in_the_clear(1), "the one that was copying ended with its own copy of the key: %s", found);

    /* all with one passphrase: it opens those that are of it, and says it of each one */
    CHECK(!API(backup_unlock_at(&ALL, pass[0], 0, err, sizeof err)), "%s", err);
    CHECK(SAYS(id_of(0, 0), "\"unlock\":{\"done\":true,\"ok\":true", 10) && SAYS(id_of(1, 0), "\"unlock\":{\"done\":true,\"ok\":true", 10), "two of them");
    CHECK(SAYS(id_of(0, 1), "\"unlock\":{\"done\":true,\"ok\":false,\"error\":\"backup.wrongPassphrase\"}", 10), "not the third: %.900s", about(id_of(0, 1)));
    CHECK(IN(!DD(0, 1)->have_key && !memcmp(DD(0, 0)->sec->key, keys[0], BKC_KEY) && !memcmp(DD(1, 0)->sec->key, keys[3], BKC_KEY)), "each its own");
    CHECK(says(id_of(0, 2), "\"unlock\":null"), "the one in the clear wasn't asked");
    /* an answer that comes when it was locked again, or removed, opens nothing */
    CHECK(!API(backup_lock_at(NULL, err, sizeof err)), "%s", err);
    set_mode(0, SILENT);
    CHECK(!API(backup_unlock_at(AT(0, 0), pass[0], 0, err, sizeof err)) && WAIT(DD(0, 0)->open.going && waits(0) && !DD(0, 0)->sec->pass[0], 5), "%s", err);
    CHECK(!API(backup_lock_at(AT(0, 0), err, sizeof err)), "%s", err);
    CHECK(API(backup_unlock_at(AT(0, 1), pass[1], 0, err, sizeof err)) == 0 && SAYS(id_of(0, 1), "\"unlock\":{\"done\":true,\"ok\":true", 10), "a silent disk doesn't hold another one's: %.900s", about(id_of(0, 1)));
    set_mode(0, FINE);
    CHECK(WAIT(!DD(0, 0)->open.going, 10) && IN(!DD(0, 0)->have_key) && says(id_of(0, 0), "backup.interrupted"), "Lock won: %.900s", about(id_of(0, 0)));
    /* the same, before its thread has read what was typed */
    CHECK(!API(backup_unlock_at(AT(0, 0), pass[0], 0, err, sizeof err)) && !API(backup_lock_at(AT(0, 0), err, sizeof err)), "%s", err);
    CHECK(WAIT(!DD(0, 0)->open.going && !DD(0, 0)->open.want, 10) && IN(!DD(0, 0)->have_key) && says(id_of(0, 0), "backup.interrupted"), "Lock won at once: %.900s", about(id_of(0, 0)));
    /* what is encrypted stays so, whatever the settings say */
    CHECK(IN(DD(0, 0)->cf->encrypt) && !resend("\"encrypt\":true", "\"encrypt\":false") && IN(DD(0, 0)->cf->encrypt), "%s", err);
    set_mode(0, SILENT);
    CHECK(!API(backup_unlock_at(AT(0, 0), pass[0], 0, err, sizeof err)) && WAIT(DD(0, 0)->open.going, 5), "%s", err);
    CHECK(!drop(id_of(0, 0)), "%s", err);
    set_mode(0, FINE);
    CHECK(WAIT(slots() == 3 && ndests == 3, 10), "removed while it opened");
    /* its key goes at once, not when a disk that says nothing lets go of it */
    CHECK(IN(DD(0, 0)->have_key) && !no_secrets(), "the other one is open");
    set_mode(1, SILENT);
    CHECK(backup_look_at(AT(0, 0), err, sizeof err) > 0 && WAIT(waits(1), 5) && !drop(id_of(0, 0)) && slots() == 3 && no_secrets(), "removed with its disk silent: %s", err);
    set_mode(1, FINE);
    CHECK(WAIT(slots() == 2, 10), "and nothing holds it");
    CHECK(!API(backup_lock_at(NULL, err, sizeof err)) && WAIT(no_secrets() && !chk_of, 10), "and nothing is left");
    char *o = saved();
    CHECK(!strstr(o, "passphrase") && !strstr(get(conf("backup.json")), "passphrase"), "nor is it saved");
}

/* sources and destinations that only the disk can judge, and what is saved */
static void c_choices(void) {
    start();
    sh("ln -s /tmp '%s/link'; mkdir -p '%s/Docs/deep'", H, H);
    CHECK(!set_jobs("[" JOB("", WHOLE, DEST("@0", "manual", "false")) "," JOB("Links", "\"link\"", DEST("@1", "manual", "false")) "," JOB("Docs", "\"Docs/deep\",\"nope\"", DEST("@2", "manual", "false")) "]"), "%s", err);
    CHECK(WAIT(!pending(), 5), "answered");
    CHECK(strstr(status(), "\"path\":\"link\",\"source\":true,\"pending\":false,\"ok\":false,\"error\":\"backup.sourceOutside\"") != NULL, "what the walk can't get to: %.600s", from("\"choices\""));
    CHECK(from("\"path\":\"nope\",\"source\":true,\"pending\":false,\"ok\":false,\"error\":\"backup.sourceMissing\"")[0], "what isn't there");
    CHECK(from("\"path\":\"Docs/deep\",\"source\":true,\"pending\":false,\"ok\":true,\"error\":\"\"")[0], "what is right");
    CHECK(WAIT(set.njobs == 2 && ndests == 2 && slots() == 2, 5), "a job that has none isn't one: %d", IN(set.njobs));
    char *f = saved();
    CHECK(strstr(f, "Docs/deep") && !strstr(f, "nope") && !strstr(f, "link") && !strstr(f, "Links") && !strstr(f, "/d1"), "none of it is saved: %s", f);
    /* a wider source takes the place of what is in it; a mark under one that is refused goes with it, and is never "everything" */
    CHECK(!resend("\"sources\":[\"Docs/deep\"]", "\"sources\":[\"Docs\",\"Docs/deep\"]") && WAIT(!pending(), 5), "%s", err);
    CHECK(strstr(now_text(), "\"sources\":[\"Docs\"]") != NULL, "%s", now_text());
    char a[PATH_MAX], b[2 * PATH_MAX], q[PATH_MAX];
    snprintf(a, sizeof a, "\"sources\":[\"Docs\"],\"exclude\":[],\"dests\":[{\"id\":\"%s\"", id_of(1, 0));
    snprintf(b, sizeof b, "\"sources\":[\"Docs\",\"gone\"],\"exclude\":[],\"dests\":[{\"path\":\"@3\",\"include\":[\"gone/x\"],\"interval\":\"manual\",\"at\":null,\"encrypt\":false},"
             "{\"path\":\"@5\",\"include\":[\"gone\",\"Docs\"],\"interval\":\"manual\",\"at\":null,\"encrypt\":false},{\"id\":\"%s\"", id_of(1, 0));
    CHECK(!resend(a, b) && WAIT(!pending(), 5), "%s", err);
    lock_(&mu);
    char d3[BKJ_ID] = "", d5[BKJ_ID] = "";
    for (int i = 0; i < ndests; i++) {
        const Dest *d = dests[i];
        int k = disk_of(d->path);
        if (k == 3) { snprintf(d3, sizeof d3, "%s", d->id); CHECK(d->cf->incl && !d->cf->nincl, "it has nothing to copy, not everything"); }
        if (k == 5) { snprintf(d5, sizeof d5, "%s", d->id); CHECK(d->cf->nincl == 1 && !strcmp(d->cf->incl[0], "Docs"), "only the mark of what was refused goes"); }
    }
    quiet_unlock();
    CHECK(d5[0], "it was taken");
    if (d3[0]) {
        forget_ran();
        CHECK(!API(backup_run_now_at(&(BkAt){ id_of(1, -1), d3, 0 }, err, sizeof err)) && WAIT(!busy() && dest_of(NULL, d3)->last.when, 5) && !ran_now()[0] && says(d3, "backup.sourceMissing"), "and nothing is copied: %s", ran_now());
        char *g = strdup(now_text());
        CHECK(strstr(g, "\"include\":[]") && !send_text(g) && dest_of(NULL, d3) && !dest_of(NULL, d3)->cf->nincl && dest_of(NULL, d3)->cf->incl, "it goes back as it came: %s", err);
        free(g);
        CHECK(resend("\"include\":[\"Docs\"]", "\"include\":[]") == -1 && lerr_has(err, "backup.badConfig"), "only the one that had it: %s", err);
        CHECK(resend("\"dests\":[", "\"dests\":[{\"path\":\"@6\",\"include\":[],\"interval\":\"manual\",\"at\":null,\"encrypt\":false},") == -1 && lerr_has(err, "backup.badConfig"), "nor a new one: %s", err);
        CHECK(!drop(d3), "%s", err);
    }
    f = strdup(now_text());
    CHECK(!send_text(f), "what is left can be saved again: %s", err);
    free(f);
    /* destinations: today's reasons, one twice by two names, and a name that couldn't be saved */
    static const struct { const char *path, *code; } no[] = { { "@4/none", "backup.destMissing" }, { "@4/file", "backup.destMissing" }, { "@4/name", "backup.destTwice" }, { "@4/ctl", "backup.badDest" } };
    sh("touch '%s/d4/file'; ln -s ../d0 '%s/d4/name'; d=$(printf 'x\\001y'); mkdir '%s/d4/'\"$d\"; ln -s \"$d\" '%s/d4/ctl'", T, T, T, T);
    for (size_t i = 0; i < sizeof no / sizeof *no; i++) {
        CHECK(!add_dest_(no[i].path) && WAIT(!pending(), 5), "%s", err);
        CHECK(strstr(status(), no[i].code) != NULL && IN(set.j[0].ndests) == 1, "%s: %s, %.600s", no[i].path, no[i].code, from("\"choices\""));
    }
    CHECK(!add_dest_(H) && WAIT(!pending(), 5) && strstr(status(), "backup.destInHome"), "the home itself: %.600s", from("\"choices\""));

    /* a new job and its destination have their ids as soon as they are asked for, though nothing of it has been told yet */
    __atomic_store_n(&slow_source, 1, __ATOMIC_SEQ_CST);
    set_mode(6, SILENT);
    CHECK(!resend("\"jobs\":[", "\"jobs\":[" JOB("New", "\"Pics\"", DEST("@6", "manual", "false")) ","), "%s", err);
    char *w = now_text(), *nj = strstr(w, "\"name\":\"New\"");
    CHECK(nj && strstr(nj, "\"sources\":[],\"pending\":[\"Pics\"]") && strstr(nj, "\"dests\":[{\"id\":\"") && strspn(nj - 10, "0123456789abcdef") == 8, "%s", w);
    char newid[BKJ_ID] = "";
    if (nj) snprintf(newid, sizeof newid, "%.8s", nj - 10);
    CHECK(!strstr(saved(), "New"), "and it isn't saved yet");
    __atomic_store_n(&slow_source, 0, __ATOMIC_SEQ_CST);
    set_mode(6, FINE);
    CHECK(WAIT(!pending() && ndests == 4, 5) && saved_with(newid), "it keeps it: %d", IN(ndests));
    CHECK(!drop(newid), "%s", err);

    /* what is refused at once changes nothing */
    char *was = strdup(now_text());
    int rev = IN(set.rev);
    CHECK(set_jobs("[{\"name\":\"x\"}]") == -1 && err[0], "not the settings: %s", err);
    CHECK(set_jobs("[" JOB("x", "\"../etc\"", DEST("@0", "manual", "false")) "]") == -1 && lerr_has(err, "backup.badPath"), "%s", err);
    CHECK(set_jobs("[" JOB("x", WHOLE, DEST("@0", "manual", "false") "," DEST("@0", "manual", "false")) "]") == -1 && lerr_has(err, "backup.destTwice"), "%s", err);
    snprintf(a, sizeof a, "\"id\":\"%s\"", id_of(1, -1));
    CHECK(resend(a, "\"id\":\"12345678\"") == -1 && lerr_has(err, "backup.noSuchJob"), "%s", err);
    snprintf(a, sizeof a, "\"id\":\"%s\"", id_of(0, 0));
    snprintf(q, sizeof q, "\"id\":\"%s\"", id_of(1, 0));
    CHECK(resend(a, "\"id\":\"87654321\"") == -1 && lerr_has(err, "backup.noSuchJob"), "%s", err);
    CHECK(resend(a, q) == -1 && err[0], "one of another job: %s", err);
    snprintf(a, sizeof a, "\"rev\":%d", rev);
    snprintf(b, sizeof b, "\"rev\":%d", rev - 1);
    CHECK(resend(a, b) == -1 && lerr_has(err, "backup.changedMeanwhile"), "%s", err);
    CHECK(!strcmp(was, now_text()), "nothing changed: %s\n%s", was, now_text());
    free(was);
    f = strdup(now_text());
    CHECK(!send_text(f) && !IN(pending()) && IN(set.rev) == rev + 1 && WAIT(ndests == slots(), 5), "and as they came, nothing is new: %s", err);
    free(f);
}

/* The sources of a job are changed: until the disk has answered for all the new ones the job goes on as it was, in memory, in what is
 * copied and in the file; and if one is refused nothing that was taken out is lost */
static char *part_of(char *text, const char *id) { char k[24]; snprintf(k, sizeof k, "{ \"id\": \"%s\"", id); char *a = strstr(text, k), *b = a ? strstr(a, "] }") : NULL; if (b) b[3] = 0; return a ? a : ""; }
static int sources(const char *job, const char *want) {
    char t[2000] = "";
    lock_(&mu);
    const BkjJob *j = job_of(job);
    for (int i = 0; j && i < j->nsrc; i++) snprintf(t + strlen(t), sizeof t - strlen(t), "%s%s", i ? "|" : "", j->src[i].rel);
    quiet_unlock();
    if (!strcmp(t, want)) return 1;
    fprintf(stderr, "    the sources of %s are \"%s\", not \"%s\"\n", job, t, want);
    return 0;
}
#define SLOW(v) __atomic_store_n(&slow_source, v, __ATOMIC_SEQ_CST)
static void c_edited(void) {
    start();
    sh("ln -s /tmp '%s/link'; mkdir -p '%s/Docs/deep' '%s/Music'; echo x > '%s/Docs/deep/f'; echo x > '%s/Music/m'", H, H, H, H, H);
    CHECK(!set_jobs("[" JOB("", WHOLE, DEST("@0", "daily", "false")) "," JOB("Work", "\"Docs\"", "{\"path\":\"@1\",\"include\":[\"Docs/deep\"],\"interval\":\"weekly\",\"at\":null,\"encrypt\":false}," DEST("@2", "daily", "false")) "]"), "%s", err);
    CHECK(WAIT(!pending() && ndests == 3 && !busy(), 5), "answered");
    CHECK(!run_all() && is_there(1, "*/Docs/deep/f"), "%s", err);
    char *work = id_of(1, -1), d1[BKJ_ID], d2[BKJ_ID];
    snprintf(d1, sizeof d1, "%s", id_of(1, 0));
    snprintf(d2, sizeof d2, "%s", id_of(1, 1));

    /* a right one, while it is being asked about: a power cut would find the job as it was, and what is copied is what it had */
    SLOW(1);
    CHECK(resend("\"sources\":[\"Docs\"],\"exclude\":[],", "\"sources\":[\"Pics\"],\"exclude\":[],") == -1 && lerr_has(err, "backup.badPath"), "the marks are of the old source: %s", err);
    char *w = strdup(now_text()), *m = strstr(w, "\"sources\":[\"Docs\"]");
    CHECK(m != NULL, "%s", w);
    if (m) memcpy(m, "\"sources\":[\"Pics\"]", 18);
    m = strstr(w, "\"include\":[\"Docs/deep\"]");
    if (m) memcpy(m, "\"include\":[\"Pics/b.xy\"]", 23);
    CHECK(!send_text(w), "%s", err);
    char *f = part_of(saved(), work);
    CHECK(strstr(f, "\"sources\": [\"Docs\"]") && strstr(f, "\"include\": [\"Docs/deep\"]") && strstr(f, d1) && strstr(f, d2), "the file has the job as it was: %s", f);
    CHECK(strstr(now_text(), "\"sources\":[],\"pending\":[\"Pics\"]") && strstr(now_text(), "[\"Pics/b.xy\"]"), "the window is told what was asked for: %s", now_text());
    forget_ran();
    CHECK(!run_all() && strstr(ran_now(), "B1 ") && says(d1, "\"ok\":1") && says(d1, "\"files\":1,"), "a backup made meanwhile is of what it had: %s %.600s", ran_now(), about(d1));
    char *g = strdup(now_text());
    CHECK(!send_text(g) && sources(work, "Docs"), "sent again as it came it is the same: %s", err);
    CHECK(!strcmp(strstr(g, "\"jobs\""), strstr(now_text(), "\"jobs\"")), "%s\n%s", g, now_text());
    free(g);
    SLOW(0);
    CHECK(WAIT(!pending(), 5) && sources(work, "Pics"), "it is taken");
    f = part_of(saved(), work);
    CHECK(strstr(f, "\"sources\": [\"Pics\"]") && strstr(f, "\"include\": [\"Pics/b.xy\"]") && !strstr(f, "Docs"), "and the file says so: %s", f);
    /* the same again with one that is refused: a link, one that isn't there */
    static const struct { const char *rel, *code; } no[] = { { "link", "backup.sourceOutside" }, { "gone", "backup.sourceMissing" } };
    free(w);
    CHECK(!resend("\"sources\":[\"Pics\"],\"exclude\":[],\"dests\":[{", "\"sources\":[\"Pics\",\"Docs\"],\"exclude\":[],\"dests\":[{") && WAIT(!pending(), 5) && sources(work, "Pics|Docs"), "one more: %s", err);
    CHECK(!resend("[\"Pics/b.xy\"]", "[\"Docs/deep\"]") && !resend("\"sources\":[\"Pics\",\"Docs\"]", "\"sources\":[\"Docs\"]") && !pending() && sources(work, "Docs"), "%s", err);
    for (size_t i = 0; i < sizeof no / sizeof *no; i++) {
        char b[300];
        const char *a = "\"include\":[\"Docs/deep\"]";
        char *t = strdup(now_text()), *q = strstr(t, a), *o = strstr(t, "\"sources\":[\"Docs\"]");
        if (!q || !o) { CHECK(0, "%s", t); free(t); break; }
        char n[1 << 14];
        snprintf(n, sizeof n, "%.*s\"sources\":[\"%s\"]%.*s\"include\":[\"%s/x\"]%s", (int)(o - t), t, no[i].rel, (int)(q - o - 18), o + 18, no[i].rel, q + strlen(a));
        CHECK(!send_text(n) && WAIT(!pending(), 5), "%s", err);
        snprintf(b, sizeof b, "{\"job\":\"%s\",\"path\":\"%s\",\"source\":true,\"pending\":false,\"ok\":false,\"error\":\"%s\"}", work, no[i].rel, no[i].code);
        CHECK(strstr(status(), b) != NULL, "which one was refused is told: %.500s", from("\"choices\""));
        CHECK(sources(work, "Docs") && IN(set.njobs) == 2 && IN(ndests) == 3, "the job is as it was, with its destinations");
        f = part_of(saved(), work);
        CHECK(strstr(f, "\"sources\": [\"Docs\"]") && strstr(f, "\"include\": [\"Docs/deep\"]") && strstr(f, "\"include\": null") && strstr(f, d1) && strstr(f, d2), "in the file too: %s", f);
        free(t);
    }
    /* two in the place of one, and only one of them is right: what was there stays with it */
    CHECK(!resend("[\"Docs/deep\"]", "null") && !resend("\"sources\":[\"Docs\"]", "\"sources\":[\"Music\",\"link\"]") && WAIT(!pending(), 5), "%s", err);
    CHECK(sources(work, "Docs|Music"), "nothing is lost for the one that was refused");
    /* a narrower one of the same place: all of it is what it was, or only that */
    CHECK(!resend("\"sources\":[\"Docs\",\"Music\"]", "\"sources\":[\"Docs/deep\",\"link\"]") && WAIT(!pending(), 5) && sources(work, "Docs|Music"), "%s", err);
    CHECK(!resend("\"sources\":[\"Docs\",\"Music\"]", "\"sources\":[\"Docs/deep\"]") && WAIT(!pending(), 5) && sources(work, "Docs/deep"), "%s", err);
    /* another answer, or the settings sent again, while one is awaited */
    SLOW(1);
    CHECK(!resend("\"sources\":[\"Docs/deep\"]", "\"sources\":[\"Music\"]") && !resend("\"sources\":[],\"pending\":[\"Music\"]", "\"sources\":[\"Pics\"]"), "%s", err);
    CHECK(sources(work, "Docs/deep") && strstr(part_of(saved(), work), "Docs/deep"), "changed twice, it is still what it was");
    CHECK(!resend("\"sources\":[],\"pending\":[\"Pics\"]", "\"sources\":[\"Docs/deep\"]") && !pending() && sources(work, "Docs/deep"), "taken back: %s", err);
    SLOW(0);
    CHECK(WAIT(!pending() && !nlooks, 5) && sources(work, "Docs/deep"), "and who answers late changes nothing");

    /* the first job, with the folder deleted meanwhile, and the destination of today's functions with it */
    CHECK(!resend("\"sources\":[\"\"]", "\"sources\":[\"gone\"]") && WAIT(!pending(), 5), "%s", err);
    CHECK(sources(BKJ_FIRST, "") && !strcmp(id_of(0, -1), BKJ_FIRST) && strstr(get(conf("backup.json")), "\"dest\""), "is the first job, whole: %s", get(conf("backup.json")));
    bgsave_flush(NULL);
    CHECK(strstr(get(conf("backup.json")), "/d0\"") != NULL, "%s", get(conf("backup.json")));

    /* a destination and a source changed at once: the new disk is taken before the source is refused */
    SLOW(1);
    char *t = strdup(now_text()), n[1 << 14];
    char *q = strstr(t, "\"sources\":[\"Docs/deep\"]"), *o = q ? strstr(q, "/d1\",\"include\":null") : NULL;
    if (o) {
        snprintf(n, sizeof n, "%.*s\"sources\":[\"link\"]%.*s/d4\",\"include\":[\"link/x\"]%s", (int)(q - t), t, (int)(o - q - 23), q + 23, o + 19);
        CHECK(!send_text(n) && WAIT(DD(1, 0) && disk_of(DD(1, 0)->path) == 4, 5), "%s", err);
        CHECK(saved_with("/d4\", \"include\": null") && strstr(part_of(saved(), work), "/d4\", \"include\": null") != NULL, "it copies what the one before it did: %s", part_of(saved(), work));
    } else CHECK(0, "%s", t);
    SLOW(0);
    CHECK(WAIT(!pending(), 5) && sources(work, "Docs/deep") && !IN(DD(1, 0)->cf->incl), "and goes on doing it when the source is refused");
    free(t);
    /* a backup that is copying what was taken out stops when that is settled, not before */
    set_mode(4, SILENT_WRITING);
    LATER(2);
    CHECK(!API(backup_run_now_at(AT(1, 0), err, sizeof err)) && WAIT(working && waits(4), 5), "%s", err);
    SLOW(1);
    CHECK(!resend("\"sources\":[\"Docs/deep\"]", "\"sources\":[\"Music\"]") && !IN(working->cancel), "still what it was: %s", err);
    SLOW(0);
    CHECK(WAIT(!pending(), 5) && WAIT(working && working->cancel && working->aside, 5), "now it isn't");
    set_mode(4, FINE);
    CHECK(WAIT(!busy(), 5) && !run_all() && is_there(4, "*/Music/m"), "and the next one is of the new source");
}

/* the marks, when there is no memory for them; what an exclusion leaves out; and as many exclusions as there can be */
/* A folder that was chosen and is something else at the time of the backup: a link, or behind one. It isn't a good backup, the person is
 * told which one, the rest is copied, and what there was of it stays however old it is */
static int with_file(int d, const char *what) {
    char c[4096], o[32] = "";
    snprintf(c, sizeof c, "ls -d '%s/d%d/LordOS-Backups/'*-ana*/2*/%s 2>/dev/null | wc -l", T, d, what);
    FILE *f = popen(c, "r");
    if (f) { if (!fgets(o, sizeof o, f)) o[0] = 0; pclose(f); }
    return atoi(o);
}
static void c_source_link(void) {
    start();
    sh("mkdir -p '%s/other/Pics/in' '%s/Pics/in' '%s/Docs/in'; echo old > '%s/Pics/in/i'; echo old > '%s/Docs/in/i'; ln -s '%s/other' '%s/Docs/always'", T, H, H, H, H, T, H);
    CHECK(!set_jobs("[" JOB("Photos", "\"Pics\"", DEST("@0", "manual", "false")) "," JOB("Two", "\"Pics\",\"Docs\"", DEST("@1", "manual", "false"))
                    "," JOB("Marks", "\"Docs\"", "{\"path\":\"@2\",\"include\":[\"Docs/in\",\"Docs/always\",\"Docs/a.txt\"],\"interval\":\"manual\",\"at\":null,\"encrypt\":false}") "]")
          && WAIT(!pending() && ndests == 3 && !busy(), 5) && !run_all(), "%s", err);
    char one[BKJ_ID], two[BKJ_ID], three[BKJ_ID];
    snprintf(one, sizeof one, "%s", id_of(0, 0));
    snprintf(two, sizeof two, "%s", id_of(1, 0));
    snprintf(three, sizeof three, "%s", id_of(2, 0));
    CHECK(says(one, "\"ok\":1") && says(two, "\"ok\":1") && says(three, "\"ok\":1") && with_file(0, "Pics/b.txt") == 1 && with_file(1, "Pics/b.txt") == 1 && with_file(2, "Docs/in/i") == 1 && with_file(2, "Docs/always") == 1,
          "a mark that always was a link is copied as one: %.900s", about(three));
    long ok0 = IN(DD(0, 0)->last_ok), ok1 = IN(DD(1, 0)->last_ok);

    sh("mv '%s/Pics/b.txt' '%s/other/Pics/'; rm -r '%s/Pics' '%s/Docs/in'; ln -s '%s/other/Pics' '%s/Pics'; ln -s '%s/other' '%s/Docs/in'; echo new > '%s/other/Pics/new'; echo new > '%s/Docs/n'", H, T, H, H, T, H, T, H, T, H);
    /* sixty days, with a backup each: only the newest is kept of what is older than that, but for the last with the photos */
    for (int i = 0; i < 6; i++) { LATER(12 * 86400); CHECK(!run_all(), "%s", err); }
    CHECK(says(one, "\"ok\":0") && says(one, "\"error\":\"backup.sourceChanged path=Pics\"") && says(one, "\"state\":\"failed\""), "nothing was copied, and it says why: %.900s", about(one));
    CHECK(with_file(0, "") == 1 && with_file(0, "Pics/b.txt") == 1 && !is_there(0, "*/.inprogress-*") && IN(DD(0, 0)->last_ok) == ok0, "none was made, and the one there is stays");
    CHECK(says(two, "\"ok\":0") && says(two, "\"error\":\"backup.sourceChanged path=Pics\"") && says(two, "\"state\":\"failed\""), "one of two: %.900s", about(two));
    CHECK(with_file(1, "Docs/n") >= 2 && with_file(1, "Pics/b.txt") == 1 && with_file(1, "Pics") == 1, "the other is copied: %d; the photos stay: %d", with_file(1, "Docs/n"), with_file(1, "Pics/b.txt"));
    CHECK(IN(DD(1, 0)->last_ok) == ok1 && !IN(DD(1, 0)->last.id[0]), "the last good one is the first");
    CHECK(says(three, "\"error\":\"backup.sourceChanged path=Docs/in\"") && with_file(2, "Docs/in/i") == 1, "a mark inside a source that is a link now, and wasn't: %.900s", about(three));
    /* without room, neither: the one with the photos isn't the one that goes */
    lock_(&mu); char at[600]; snprintf(at, sizeof at, "%s", DD(1, 0)->machine); quiet_unlock();
    const char *const stay[] = { "Pics" };
    in_hook = 1;
    bk_thin(at, time(NULL), UINT64_MAX, stay, 1, NULL);
    in_hook = 0;
    CHECK(with_file(1, "") == 2 && with_file(1, "Pics/b.txt") == 1, "the newest and the last with the photos: %d, %d", with_file(1, ""), with_file(1, "Pics/b.txt"));

    /* the real folder again: a good one, and nothing is left of all that */
    sh("rm '%s/Pics' '%s/Docs/in'; cp -r '%s/other/Pics' '%s/Pics'; mkdir '%s/Docs/in'", H, H, T, H, H);
    LATER(5);
    CHECK(!run_all() && says(one, "\"ok\":1") && says(two, "\"ok\":1") && says(three, "\"ok\":1") && with_file(0, "Pics/new") == 1, "%.900s", about(two));
}

/* two of them at once, and names that a code line has to write another way: the window has both whole (sdk/errors.js) */
static void c_source_names(void) {
    start();
    sh("mkdir '%s/My 5%% photos' '%s/elsewhere'; echo p > '%s/My 5%% photos/p'", H, T, H);
    CHECK(!set_jobs("[" JOB("Two", "\"Pics\",\"My 5% photos\",\"Docs\"", DEST("@0", "manual", "false")) "]") && WAIT(!pending() && ndests == 1 && !busy(), 5) && !run_all() && says(id_of(0, 0), "\"ok\":1"), "%s", err);
    sh("rm -r '%s/Pics' '%s/My 5%% photos'; ln -s '%s/elsewhere' '%s/Pics'; ln -s '%s/elsewhere' '%s/My 5%% photos'", H, H, T, H, T, H);
    LATER(5);
    CHECK(!run_all() && says(id_of(0, 0), "\"ok\":0"), "%s", err);
    char line[400] = "", names[200] = "";
    const char *e = strstr(about(id_of(0, 0)), "backup.sourceChanged");
    if (e) snprintf(line, sizeof line, "%.*s", (int)strcspn(e, "\""), e);
    CHECK(lerr_param(line, "path", names, sizeof names) && strstr(names, "My 5% photos") && strstr(names, "Pics") && strlen(names) == strlen("Pics, My 5% photos"), "both are named: %s: %s", line, names);
    CHECK(!strchr(line + strlen("backup.sourceChanged "), ' '), "in one parameter: %s", line);
}

/* Our own folder on a disk is a link, or there is a name that isn't a date: nothing is written where the link leads, the others go on, and
 * the person is told */
static void c_odd_disk(void) {
    char host_[200], *n = NULL;
    start();
    CHECK(!set_jobs("[" JOB("", WHOLE, DEST("@0", "manual", "false") "," DEST("@1", "manual", "false") "," DEST("@2", "manual", "false") "," DEST("@3", "manual", "false")) "]") && WAIT(!pending() && !busy(), 5), "%s", err);
    lock_(&mu); snprintf(host_, sizeof host_, "%s", (n = strrchr(DD(0, 0)->machine, '/')) ? n + 1 : ""); quiet_unlock();
    sh("mkdir -p '%s/Pics/sub' '%s/d0/LordOS-Backups' '%s/elsewhere'; ln -s '%s/Pics' '%s/d0/LordOS-Backups/%s'; ln -s '%s/elsewhere' '%s/d1/LordOS-Backups'", H, T, T, H, T, host_, T, T);
    sh("mkdir -p '%s/d2/LordOS-Backups/%s/9999-12-31-235959/x' '%s/d2/LordOS-Backups/%s/2026-13-45-996199'; cd '%s' && find . | sort > ../before", T, host_, T, host_, H);
    double t0 = now_s();
    CHECK(!run_all(), "everything ends: %s", err);
    CHECK(now_s() - t0 < 10 * slower, "at once");
    for (int i = 0; i < 2; i++) CHECK(says(id_of(0, i), "\"state\":\"refused\",\"why\":\"backup.folderIsLink\"") && says(id_of(0, i), "\"count\":0"), "%.900s", about(id_of(0, i)));
    sh("cd '%s' && find . | grep -v .config | grep -v .local | sort > ../after; grep -v .config ../before | grep -v .local | cmp - ../after; [ -z \"$(ls -A '%s/elsewhere')\" ]", H, T);
    for (int i = 2; i < 4; i++) CHECK(says(id_of(0, i), "\"ok\":1") && says(id_of(0, i), "\"count\":1"), "the names that aren't of a backup don't count: %.900s", about(id_of(0, i)));
    CHECK(is_there(2, "*/9999-12-31-235959/x") && is_there(2, "*/2026-13-45-996199"), "nor are they deleted: they aren't ours");
    /* it is a folder again */
    sh("rm '%s/d0/LordOS-Backups/%s'", T, host_);
    LATER(5);
    CHECK(!run_all() && SAYS(id_of(0, 0), "\"ok\":1", 5), "%.900s", about(id_of(0, 0)));
}

/* Encryption is asked for while it copies in the clear, and where there are backups in the clear */
static void c_ask_encrypt(void) {
    const char *one[] = { "Docs/a.txt" };
    char id[BK_ID_LEN], a[BKJ_ID], b[BKJ_ID];
    start();
    sh("printf '%s work' > '%s/Docs/a.txt'; printf '%s photo' > '%s/Pics/b.txt'", SECRET, H, SECRET, H);
    CHECK(!set_jobs("[" JOB("", WHOLE, DEST("@0", "manual", "false") "," DEST("@1", "manual", "false")) "]") && WAIT(!pending() && !busy(), 5), "%s", err);
    snprintf(a, sizeof a, "%s", id_of(0, 0));
    snprintf(b, sizeof b, "%s", id_of(0, 1));
#define ENC(id, was, now) ({ char k_[24]; snprintf(k_, sizeof k_, "\"id\":\"%s\"", id); char *t_ = strdup(now_text()), *p_ = strstr(t_, k_), *q_ = p_ ? strstr(p_, "\"encrypt\":" was) : NULL; \
        static char o_[1 << 19]; snprintf(o_, sizeof o_, "%.*s\"encrypt\":" now "%s", (int)(q_ - t_), t_, q_ + strlen("\"encrypt\":" was)); free(t_); send_text(o_); })
    /* before a byte is written (its folder is being made) */
    set_mode(0, SILENT_WRITING);
    CHECK(!API(backup_run_now_at(AT(0, 0), err, sizeof err)) && WAIT(work == W_BACKUP && waits(0), 5), "%s", err);
    CHECK(!ENC(a, "false", "true") && IN(DD(0, 0)->cancel), "it is stopped at once: %s", err);
    CHECK(!API(backup_unlock_at(AT(0, 0), "a passphrase of mine", 1, err, sizeof err)), "and its passphrase is taken: %s", err);
    set_mode(0, FINE);
    CHECK(SAYS(a, "\"unlock\":{\"done\":true,\"ok\":true", 10) && WAIT(!busy() && DD(0, 0)->last.id[0], 10), "set up, and it goes on by itself: %.900s", about(a));
    CHECK(!in_the_clear(0) && nfiles && says(a, "\"encrypted\":true") && says(a, "\"ok\":1"), "not one file in the clear: %s", found);
    CHECK(strstr(saved(), "\"encrypt\": true, \"sealed\": true"), "%s", saved());
    CHECK(!ENC(a, "true", "false") && IN(DD(0, 0)->cf->encrypt && DD(0, 0)->cf->sealed), "and it stays so: %s", err);

    /* there are backups in the clear: it can't be set up there. Left without one, which only the person says, they are restored and it goes on */
    CHECK(!API(backup_run_now_at(AT(0, 1), err, sizeof err)) && WAIT(!busy() && DD(0, 1)->last.id[0], 10), "%s", err);
    snprintf(id, sizeof id, "%s", IN(DD(0, 1)->last.id));
    CHECK(!ENC(b, "false", "true") && says(b, "\"state\":\"locked\"") && says(b, "\"encrypted\":false") && says(b, "\"count\":1"), "asked for, and not so: %.900s", about(b));
    CHECK(strstr(strstr(saved(), b), "\"encrypt\": true }"), "it isn't sealed: %s", saved());
    LATER(5);
    (void)API(backup_run_now_at(AT(0, 1), err, sizeof err));
    turn(100);
    CHECK(WAIT(work == W_NONE, 5) && IN(DD(0, 1)->disk.n) == 1, "nothing more is written in the clear");
    CHECK(!API(backup_unlock_at(AT(0, 1), "a passphrase of mine", 1, err, sizeof err)) && SAYS(b, "\"ok\":false,\"error\":\"backup.plainBackupsExist\"", 10), "%.900s", about(b));
    sh("echo mine > '%s/Docs/a.txt'", H);
    CHECK(!API(backup_restore_list_at(AT(0, 1), id, one, 1, 1, " (r)", NULL, err, sizeof err)) && WAIT(rres.done && work == W_NONE, 10) && !IN(rres.ok) && !strcmp(rres.error, "backup.encAsked"), "what to do is said: %s %s", err, rres.error);
    CHECK(!ENC(b, "true", "false") && !IN(DD(0, 1)->cf->encrypt), "left without one: %s", err);
    LATER(5);
    CHECK(!API(backup_restore_list_at(AT(0, 1), id, one, 1, 1, " (r)", NULL, err, sizeof err)) && WAIT(rres.done && work == W_NONE, 10) && IN(rres.ok) == 1, "they are restored: %s %s", err, rres.error);
    sh("grep -q '%s' '%s/Docs/a.txt'", SECRET, H);
    CHECK(WAIT(!busy() && !DD(0, 1)->asked && DD(0, 1)->disk.n == 2, 10), "the one that waited goes on by itself: %.900s", about(b));
    LATER(5);
    CHECK(!API(backup_run_now_at(AT(0, 1), err, sizeof err)) && WAIT(!busy() && DD(0, 1)->disk.n == 3, 10) && says(b, "\"ok\":1"), "and it goes on, with the one that waited: %.900s", about(b));

    /* a disk that was encrypted isn't one that was only asked for: without its encryption.json it is a doubt, as before */
    sh("rm '%s/d0/LordOS-Backups/'*/encryption.json", T);
    CHECK(!API(backup_lock_at(NULL, err, sizeof err)), "%s", err);
    snprintf(id, sizeof id, "%s", IN(DD(0, 0)->disk.ids[0]));
    LATER(5);
    CHECK(!API(backup_restore_list_at(AT(0, 0), id, one, 1, 0, " (r)", NULL, err, sizeof err)) && WAIT(rres.done && work == W_NONE, 10) && !IN(rres.ok) && strstr(rres.error, "encUnreadable"), "%s %s", err, rres.error);
}
/* the same, and the computer goes off before the passphrase is there: what an interrupted copy left in the clear isn't kept beside the
 * encrypted ones */
static void c_ask_left(void) {
    start();
    sh("printf '%s work' > '%s/Docs/a.txt'", SECRET, H);
    CHECK(!set_jobs("[" JOB("", WHOLE, DEST("@0", "manual", "true")) "]") && WAIT(!pending() && !busy(), 5), "%s", err);
    CHECK(says(id_of(0, 0), "\"encrypted\":false") && !strstr(saved(), "sealed"), "%.900s", about(id_of(0, 0)));
    lock_(&mu); char at[600]; snprintf(at, sizeof at, "%s", DD(0, 0)->machine); quiet_unlock();
    sh("mkdir -p '%s/.inprogress-2026-01-01-000000/Docs' '%s/.resume-2026-01-01-000001'; cp '%s/Docs/a.txt' '%s/.inprogress-2026-01-01-000000/Docs/'; cp '%s/Docs/a.txt' '%s/.resume-2026-01-01-000001/'", at, at, H, at, H, at);
    CHECK(in_the_clear(0) == 2, "%d", nclear);
    CHECK(!API(backup_unlock_at(AT(0, 0), "a passphrase of mine", 1, err, sizeof err)) && SAYS(id_of(0, 0), "\"unlock\":{\"done\":true,\"ok\":true", 10) && !in_the_clear(0), "%s", found);
}

/* Whoever has the disk empties an encrypted destination, lets it be looked at, and leaves backups in the clear there: they are never
 * restored as the person's, whatever became of the settings meanwhile. What a disk holds says nothing about what it should be */
static int looks_twice(void) {
    for (int i = 0; i < 2; i++) { long l = API(backup_look_at(AT(0, 0), err, sizeof err)); if (l <= 0 || !WAIT(DD(0, 0)->disk.seq >= l, 5)) return 0; }
    return 1;
}
static void emptied_and_planted(const char *when) {
    char at[600];
    const char *one[] = { "Docs/a.txt" };
    lock_(&mu); snprintf(at, sizeof at, "%s", DD(0, 0)->machine); quiet_unlock();
    sh("rm -rf '%s'; mkdir '%s'; echo mine > '%s/Docs/a.txt'", at, at, H);
    CHECK(looks_twice(), "%s: %s", when, err);
    sh("mkdir -p '%s/2026-01-01-000000/Docs'; echo planted > '%s/2026-01-01-000000/Docs/a.txt'", at, at);
    CHECK(looks_twice() && IN(DD(0, 0)->disk.n) == 1, "%s: it is there", when);
    LATER(5);
    lock_(&mu); memset(&rres, 0, sizeof rres); quiet_unlock();
    int x = API(backup_restore_list_at(AT(0, 0), "2026-01-01-000000", one, 1, 1, " (r)", NULL, err, sizeof err));
    CHECK(x || (WAIT(rres.done && work == W_NONE, 10) && !IN(rres.ok) && rres.error[0]), "%s: it is restored", when);
    sh("grep -qx mine '%s/Docs/a.txt' || touch '%s/planted'", H, H);
    CHECK(access(in_home("planted"), F_OK), "%s: a file of whoever has the disk is in the home", when);
    int n = IN(DD(0, 0)->disk.n);
    (void)API(backup_run_now_at(AT(0, 0), err, sizeof err));
    turn(50);
    CHECK(WAIT(work == W_NONE, 5) && IN(DD(0, 0)->disk.n) == n, "%s: nor is anything written there in the clear", when);
}
static void set_up(void) {
    CHECK(!set_jobs("[" JOB("", WHOLE, DEST("@0", "manual", "true")) "]") && WAIT(!pending() && !busy(), 5), "%s", err);
    CHECK(!API(backup_unlock_at(AT(0, 0), "a passphrase of mine", 1, err, sizeof err)) && SAYS(id_of(0, 0), "\"unlock\":{\"done\":true,\"ok\":true", 10) && !run_all(), "%s", err);
}
static void c_planted(void) { start(); set_up(); emptied_and_planted("the same session"); CHECK(!API(backup_lock_at(NULL, err, sizeof err)), "%s", err); emptied_and_planted("locked"); }
static void c_planted_again(void) { start(); CHECK(WAIT(!busy(), 5), "answered"); emptied_and_planted("the next session"); }
/* what an older LordOS leaves of backup.json: its five fields */
static void c_planted_older(void) {
    char t[PATH_MAX + 200];
    snprintf(t, sizeof t, "{\n  \"dest\": \"%s/d0\",\n  \"interval\": \"daily\",\n  \"pauseOnBattery\": true,\n  \"encrypt\": false,\n  \"exclude\": []\n}\n", T);
    put(conf("backup.json"), t);
    start();
    CHECK(WAIT(!busy(), 5) && IN(DD(0, 0)->cf->encrypt), "encryption isn't turned off by an older one");
    emptied_and_planted("after an older LordOS");
}
static void c_planted_damaged(void) { put(conf("backup-jobs.json"), "{\"version\":1,"); start(); CHECK(WAIT(!busy(), 5) && IN(ndests) == 1, "from backup.json"); emptied_and_planted("the jobs' file was damaged"); }
static void c_planted_lost(void) { unlink(conf("backup-jobs.json")); start(); CHECK(WAIT(!busy(), 5) && IN(ndests) == 1, "from backup.json"); emptied_and_planted("the jobs' file was lost"); }

/* Backups that are on a disk and that no job here writes: of a job that was removed, of settings that were lost, of another computer.
 * They are told, a job can go on with them (or only restore from them), and none of them is lost by it */
static const char *found_now(void) { static char t[8192]; const char *a = (status(), from("\"found\":[")), *b = strstr(a, "],\"jobs\""); snprintf(t, sizeof t, "%.*s", b ? (int)(b - a) : 0, a); return t; }
static int look_again(int i, int k) { long l = API(backup_look_at(AT(i, k), err, sizeof err)); return l > 0 && WAIT(DD(i, k)->disk.seq >= l, 5); }
/* the destination (i, k) goes on with that folder; "": with its own */
static int carry_on(int i, int k, const char *folder) {
    char a[BKJ_ID + 16], *t = strdup(now_text()), *p, *q;
    static char o[1 << 19];
    snprintf(a, sizeof a, "\"id\":\"%s\"", id_of(i, k));
    p = strstr(t, a);
    if (!p || !(q = strstr(p, ",\"include\""))) { free(t); return -1; }
    char *was = strstr(p, ",\"folder\"");
    snprintf(o, sizeof o, "%.*s%s%s%s%s", (int)((was && was < q ? was : q) - t), t, folder[0] ? ",\"folder\":\"" : "", folder, folder[0] ? "\"" : "", q);
    free(t);
    return send_text(o);
}
static void c_found(void) {
    const char *one[] = { "Docs/a.txt" };
    char folder[200], id[BK_ID_LEN], was_id[BKJ_ID], q[400];
    start();
    CHECK(!set_jobs("[" JOB("", WHOLE, DEST("@0", "manual", "false")) "," JOB("Work", "\"Docs\"", DEST("@3", "manual", "true")) "]") && WAIT(!pending() && ndests == 2 && !busy(), 5), "%s", err);
    CHECK(!API(backup_unlock_at(AT(1, 0), "the passphrase", 1, err, sizeof err)) && WAIT(DD(1, 0)->have_key && !busy(), 10) && !run_all(), "%s", err);
    CHECK(look_again(1, 0) && !strcmp(found_now(), "\"found\":["), "its own isn't another's: %s", found_now());
    lock_(&mu); snprintf(folder, sizeof folder, "%s", strrchr(DD(1, 0)->machine, '/') + 1); snprintf(id, sizeof id, "%s", DD(1, 0)->disk.ids[0]); quiet_unlock();
    snprintf(was_id, sizeof was_id, "%s", id_of(1, -1));

    /* the job is removed, and made again */
    CHECK(!drop(id_of(1, -1)), "%s", err);
    CHECK(!resend("]}]}", "]}," JOB("Work again", "\"Docs\"", DEST("@3", "manual", "false")) "]}") && WAIT(!pending() && ndests == 2 && !busy(), 5), "%s", err);
    snprintf(q, sizeof q, "\"found\":[{\"dest\":\"%s\",\"folder\":\"%s\",\"name\":\"Work\",\"count\":1,\"last\":%ld,\"encrypted\":true}", id_of(1, 0), folder, (long)bk_id_time(id));
    CHECK(!strcmp(found_now(), q) && says(id_of(1, 0), "\"count\":0"), "what there was is told: %s, not %s", found_now(), q);
    CHECK(!carry_on(1, 0, folder) && WAIT(!pending() && ndests == 2 && !busy(), 5), "%s", err);
    CHECK(says(id_of(1, 0), "\"count\":1") && says(id_of(1, 0), "\"encrypted\":true,\"locked\":true") && !strcmp(found_now(), "\"found\":["), "it goes on with them: %.500s", about(id_of(1, 0)));
    char *f = saved();
    CHECK(strstr(f, folder) && strstr(f, "\"from\"") && strstr(f, id) && strstr(f, "\"sealed\": true"), "%s", f);
    CHECK(!API(backup_unlock_at(AT(1, 0), "the passphrase", 0, err, sizeof err)) && SAYS(id_of(1, 0), "\"unlock\":{\"done\":true,\"ok\":true", 10), "with its passphrase: %.900s", about(id_of(1, 0)));
    sh("rm '%s/Docs/a.txt'", H);
    CHECK(WAIT(work == W_NONE, 5) && !API(backup_restore_list_at(AT(1, 0), id, one, 1, 0, " (r)", NULL, err, sizeof err)) && WAIT(rres.done && work == W_NONE, 10) && IN(rres.ok) == 1, "restored: %s, %s; %.900s", err, rres.error, (status(), from("\"now\"")));
    sh("grep -q work '%s/Docs/a.txt'", H);
    LATER(5);
    CHECK(!run_all() && IN(DD(1, 0)->disk.n) == 2 && IN(DD(1, 0)->last.linked) == 1 && !in_the_clear(3), "the next one is linked from them: %.900s", about(id_of(1, 0)));
    char want[300];
    snprintf(want, sizeof want, "{\"v\":1,\"id\":\"%s\",\"name\":\"Work again\"}", was_id);
    CHECK(strstr(get((snprintf(q, sizeof q, "%s/d3/LordOS-Backups/%s/job.json", T, folder), q)), want), "the folder keeps its id: %s", get(q));

    /* it is only of one, and it is there */
    CHECK(!resend("]}]}", "]}," JOB("Third", "\"Pics\"", DEST("@3", "manual", "false") "," DEST("@0", "manual", "false")) "]}") && WAIT(!pending() && ndests == 4 && !busy(), 5), "%s", err);
    CHECK(carry_on(2, 0, folder) == -1 && lerr_has(err, "backup.folderInUse"), "not two in one: %s", err);
    CHECK(carry_on(2, 0, "../../home") == -1 && carry_on(2, 0, "a-b/c") == -1 && carry_on(2, 0, "ab") == -1 && carry_on(2, 0, "a-b~123") == -1 && carry_on(2, 0, "a-b~1234567G") == -1 && carry_on(2, 0, "-b") == -1 && carry_on(2, 0, "a-") == -1
          && lerr_has(err, "backup.badConfig"), "only names of ours: %s", err);
    CHECK(!carry_on(2, 0, "no-body") && WAIT(!pending(), 5) && strstr(status(), "\"error\":\"backup.folderGone\"") && IN(ndests) == 4 && !strstr(saved(), "no-body"), "one that isn't there: %s", err);
    sh("mkdir -p '%s/away/2026-01-01-000000'; ln -s '%s/away' '%s/d3/LordOS-Backups/a-link'", T, T, T);
    CHECK(!carry_on(2, 0, "a-link") && WAIT(!pending(), 5) && strstr(status(), "\"error\":\"backup.folderIsLink\"") && IN(ndests) == 4, "nor a link: %s", err);
    CHECK(look_again(2, 0) && !strstr(found_now(), "a-link"), "which isn't told: %s", found_now());
    /* and back to its own */
    CHECK(!carry_on(1, 0, "") && WAIT(!pending() && !busy(), 5) && says(id_of(1, 0), "\"count\":0") && strstr(found_now(), folder), "back: %s", found_now());
    CHECK(is_there(3, "*~*/2*-*/Docs/a.txt"), "and nothing was deleted");
}
/* the first job's settings damaged, or a new computer: the home is another one, and so are its name and the person's */
static void c_found_again(void) {
    put(conf("backup-jobs.json"), "{\"version\":1,");
    start();
    CHECK(WAIT(ndests == 1 && !busy(), 5) && strstr(status(), "\"settings\":\"damaged\""), "%.300s", jtext);
    CHECK(!add_dest_("@3") && WAIT(!pending() && ndests == 2 && !busy(), 5) && strstr(found_now(), "\"name\":\"Work again\",\"count\":2,"), "the lost job's are found: %s", found_now());
}
static void c_found_elsewhere(void) {
    const char *all[] = { "" };
    char *t;
    /* a home of a year on another computer, backed up without a passphrase: its last one is of yesterday */
    LATER(400L * 86400);
    start();
    time_t day = time(NULL) / 86400 * 86400;
    char ids[4][BK_ID_LEN];
    for (int i = 0; i < 4; i++) bk_id_make(day - (i ? 86400L * 7 * i : 3600 * 12), ids[i]);
    for (int i = 0; i < 4; i++) sh("mkdir -p '%s/d5/LordOS-Backups/old_laptop-maria/%s/Old'; echo %d > '%s/d5/LordOS-Backups/old_laptop-maria/%s/Old/o'", T, ids[i], i, T, ids[i]);
    /* what whoever has the disk can put beside it */
    sh("cd '%s/d5/LordOS-Backups' && mkdir -p 'x y-z/2026-01-01-000000' '.hidden-a/2026-01-01-000000' 'empty-ana' 'evil-ana~11111111/2026-01-01-000000' 'evil-ana~22222222/2026-01-01-000000' 'evil-ana~33333333/2026-01-01-000000' 'evil-ana~44444444/2026-01-01-000000' && "
       "echo '{\"v\":1,\"id\":\"99999999\",\"name\":\"not its id\"}' > evil-ana~11111111/job.json && ln -s /etc/passwd evil-ana~22222222/job.json && mkfifo evil-ana~33333333/job.json && "
       "printf '{\"v\":1,\"id\":\"44444444\",\"name\":\"%%0900d\"}' 1 > evil-ana~44444444/job.json", T);
    CHECK(!set_jobs("[" JOB("", WHOLE, DEST("@5", "hourly", "false")) "]") && WAIT(!pending() && ndests == 1 && DD(0, 0)->disk.known == 2, 5), "%s", err);
    t = strdup(found_now());
    CHECK(strstr(t, "{\"dest\"") && strstr(t, "\"folder\":\"old_laptop-maria\",\"name\":\"\",\"count\":4,") && strstr(t, "\"encrypted\":false"), "%s", t);
    CHECK(!strstr(t, "x y") && !strstr(t, "hidden") && !strstr(t, "empty") && !strstr(t, "not its id") && !strstr(t, "root") && !strstr(t, "0001") && strstr(t, "~33333333\",\"name\":\"\""), "what is told is ours, or nothing: %s", t);
    free(t);
    CHECK(!run_all() && IN(DD(0, 0)->disk.n) == 1, "it has begun in its own meanwhile: %s", err);
    CHECK(!carry_on(0, 0, "old_laptop-maria") && WAIT(!pending() && !busy() && DD(0, 0)->disk.n >= 4, 10), "%s", err);
    CHECK(strstr(found_now(), "-ana\",\"name\":\"\",\"count\":1,"), "its own is there to go back to: %s", found_now());
    CHECK(!strstr(get((saved(), conf("backup.json"))), "\"dest\""), "an older LordOS, which would begin another, has no destination: %s", get(conf("backup.json")));
    CHECK(!API(backup_restore_list_at(AT(0, 0), ids[0], all, 1, 0, " (r)", NULL, err, sizeof err)) && WAIT(rres.done && work == W_NONE, 10) && IN(rres.ok) == 1, "restored: %s %s", err, rres.error);
    sh("grep -qx 0 '%s/Old/o' && rm -r '%s/Old'", H, H);
    /* a week of backups of this home, which has none of it: the last of the other one stays, though a newer one is of the same day */
    for (int i = 0; i < 40; i++) { LATER(6 * 3600); CHECK(!run_all(), "%s", err); }
    for (int i = 0; i < 6; i++) { LATER(30L * 86400); CHECK(!run_all(), "%s", err); }
    char p[100];
    snprintf(p, sizeof p, "*/%s/Old/o", ids[0]);
    CHECK(is_there(5, p), "the last backup of the old computer is thinned out");
    lock_(&mu); char at[600]; snprintf(at, sizeof at, "%s", DD(0, 0)->machine); quiet_unlock();
    in_hook = 1;
    bk_thin(at, time(NULL), UINT64_MAX, NULL, 0, ids[0]);
    in_hook = 0;
    CHECK(is_there(5, p), "nor for want of room");
}
/* the next session goes on with the same folder */
static void c_found_next(void) {
    LATER(1000L * 86400);
    start();
    CHECK(WAIT(ndests == 1 && !busy(), 5) && IN(strstr(DD(0, 0)->machine, "/old_laptop-maria") != NULL) && says(id_of(0, 0), "\"count\":2"), "%.900s", about(id_of(0, 0)));
}

static void c_marks(void) {
    start();
    CHECK(!set_jobs("[{\"name\":\"\",\"icon\":\"home\",\"sources\":[\"\"],\"exclude\":[],\"dests\":[{\"path\":\"@0\",\"include\":[\"Docs\"],\"interval\":\"manual\",\"at\":null,\"encrypt\":false}]}]"), "%s", err);
    CHECK(WAIT(!pending() && ndests == 1 && !busy(), 5), "taken");
    SET(no_memory, 1);
    CHECK(!API(backup_run_now_at(NULL, err, sizeof err)) && WAIT(!busy() && DD(0, 0)->last.when, 5), "%s", err);
    CHECK(IN(DD(0, 0)->last.ok) == 0 && !ran_now()[0], "without memory for the marks there is no backup: %s", ran_now());
    SET(no_memory, 0);
    CHECK(!run_all() && !strcmp(ran_now(), "A0 ") && is_there(0, "*/Docs/a.txt") && !is_there(0, "*/Pics*"), "with it, what is marked: %s", ran_now());
    CHECK(!resend("\"exclude\":[]", "\"exclude\":[\"Docs\"]"), "%s", err);
    forget_ran();
    CHECK(!run_all() && !ran_now()[0] && says(id_of(0, 0), "\"error\":\"backup.allExcluded\""), "all of it excluded isn't \"it isn't there\": %.900s", about(id_of(0, 0)));
    CHECK(!resend("\"exclude\":[\"Docs\"]", "\"exclude\":[]") && !resend("\"include\":[\"Docs\"]", "\"include\":[\"Docs\",\"Lost\"]"), "%s", err);
    CHECK(!run_all() && says(id_of(0, 0), "\"missing\":[\"Lost\"]") && says(id_of(0, 0), "\"ok\":1"), "one that isn't there is told: %.900s", about(id_of(0, 0)));
    CHECK(!resend("\"include\":[\"Docs\",\"Lost\"]", "\"include\":[\"Lost\"]"), "%s", err);
    CHECK(!run_all() && says(id_of(0, 0), "\"error\":\"backup.sourceMissing\""), "none of them: %.900s", about(id_of(0, 0)));
    char x[4096] = "\"exclude\":[";
    for (int i = 0; i < BKJ_EXCLUDES; i++) snprintf(x + strlen(x), sizeof x - strlen(x), "%s\"no%d\"", i ? "," : "", i);
    strcat(x, "]");
    /* (as a folder the one it is written to first stays there, whoever saves meanwhile) */
    sh("echo x > '%s/no%d'; d='%s/.local/state/lordos'; mkdir -p \"$d\"; rm -f \"$d/backup-state.json.new\"; mkdir \"$d/backup-state.json.new\"; echo x > \"$d/other\"", H, BKJ_EXCLUDES - 1, H);
    CHECK(!resend("\"exclude\":[]", x) && !resend("\"include\":[\"Lost\"]", "\"include\":null") && !run_all(), "%s", err);
    int own = (int)(sizeof default_excl / sizeof *default_excl) - 1;
    CHECK(IN(most_excl) == own + BKJ_EXCLUDES && !strcmp(last_excl, "no55") && !is_there(0, "*/no55"), "all of them count: %d of %d, %s", IN(most_excl), own + BKJ_EXCLUDES, last_excl);
    CHECK(is_there(0, "*/Pics/b.txt") && is_there(0, "*/.local/state/lordos/other") && !is_there(0, "*backup-state.json*"), "and what is remembered of the disks isn't copied");
}

/* a change of the settings, or of a disk, at every point where a thread lets go of mu */
static uint8_t the_key[BKC_KEY];
static int stride = 1;
static void x_none(void) { }
static void x_job(void) { drop(id_of(1, -1)); }
static void x_dest(void) { drop(id_of(0, 1)); }
static void x_first(void) { drop(id_of(0, 0)); }
static void x_all(void) { set_jobs("[]"); }
static void x_when(void) { resend("\"interval\":\"manual\"", "\"interval\":\"daily\""); }
static void x_excl(void) { resend("\"exclude\":[]", "\"exclude\":[\"Pics\"]"); }
static void x_lock(void) { backup_lock_at(NULL, NULL, 0); }
static void x_out(void) { set_mode(1, OUT); }
static void x_other(void) { char a[PATH_MAX], q[PATH_MAX]; snprintf(a, sizeof a, "%s/d0", T); snprintf(q, sizeof q, "%s/d3", T); resend(a, q); }
static const struct { const char *name; void (*fn)(void); int hurts; } changes[] = {      /* hurts: bits of the disks whose backup may not be there */
    { "nothing", x_none, 0 }, { "a job is removed", x_job, 4 }, { "the encrypted one is removed", x_dest, 2 }, { "the first one is removed", x_first, 1 },
    { "all of them are", x_all, 7 }, { "another schedule", x_when, 0 }, { "another exclusion", x_excl, 0 }, { "Lock", x_lock, 2 },
    { "a disk is taken out", x_out, 2 }, { "another folder instead of the first", x_other, 1 },
};
static int at_rest(void) {
    if (work != W_NONE || pending()) return 0;
    for (int i = 0; i < ndests; i++) if ((dests[i]->asked && dests[i]->state != S_LOCKED && dests[i]->state != S_NODEST) || dests[i]->run_look) return 0;
    return 1;
}
static void c_points(void) {
    start();
    static const char base[] = "[" JOB("", WHOLE, DEST("@0", "manual", "false") "," DEST("@1", "manual", "true")) "," JOB("Docs", "\"Docs\"", DEST("@2", "manual", "false")) "]";
    CHECK(!set_jobs(base) && WAIT(!pending() && ndests == 3 && !busy(), 5), "%s", err);
    CHECK(!API(backup_unlock_at(AT(0, 1), "the passphrase", 1, err, sizeof err)) && WAIT(DD(0, 1)->have_key && !busy(), 10), "%s", err);
    lock_(&mu); memcpy(the_key, DD(0, 1)->sec->key, BKC_KEY); memcpy(keys[1], the_key, BKC_KEY); quiet_unlock();
    char folder[3][PATH_MAX];
    int all = 0;
    for (size_t c = 0; c < sizeof changes / sizeof *changes; c++) {
        enum { POINTS = 2000 };                 /* more than there are: a backup asks at each file whether it goes on */
        int k = 1, made = 0;
        for (; k < POINTS; k += stride) {
            set_mode(1, FINE);
            CHECK(WAIT(work == W_NONE && !chk_of && !nlooks, 20), "%s at point %d: everything ends", changes[c].name, k);
            sh("rm -rf '%s'/d[023]/LordOS-Backups; find '%s'/d1/LordOS-Backups/* -mindepth 1 -maxdepth 1 -name '2*' -exec rm -rf {} +; printf '%s %d' > '%s/Docs/a.txt'; printf '%s %d' > '%s/Pics/b.txt'", T, T, SECRET, k, H, SECRET, k, H);
            CHECK(!set_jobs(base), "%s", err);
            CHECK(WAIT(!pending() && ndests == 3 && !busy(), 10), "%s at point %d: the settings are as before", changes[c].name, k);
            lock_(&mu);
            memcpy(DD(0, 1)->sec->key, the_key, BKC_KEY);
            DD(0, 1)->have_key = 1;
            for (int i = 0; i < 3; i++) snprintf(folder[i], sizeof folder[i], "%s", (i == 2 ? DD(1, 0) : DD(0, i))->machine);
            quiet_unlock();
            pthread_mutex_lock(&hmu);
            point = 0; at_point = k; change = changes[c].fn;
            pthread_mutex_unlock(&hmu);
            CHECK(!API(backup_run_now_at(&ALL, err, sizeof err)), "%s", err);
            CHECK(WAIT(at_rest(), 20), "%s at point %d: it ends", changes[c].name, k);
            WAIT(!nlooks && !chk_of, 10);
            pthread_mutex_lock(&hmu);
            int hit = !change;
            change = NULL;
            at_point = 0;
            pthread_mutex_unlock(&hmu);
            CHECK(WAIT(at_rest() && !nlooks, 20), "%s at point %d: and rests", changes[c].name, k);
            set_mode(1, FINE);
            CHECK(!in_the_clear(1), "%s at point %d: %s is in the clear", changes[c].name, k, found);
            for (int i = 0; i < 3; i++) {
                int n = 0;
                char (*ids)[BK_ID_LEN] = list_of(folder[i], &n);
                CHECK(n >= 1 || (hit && changes[c].hurts & 1 << i), "%s at point %d: the backup on disk %d wasn't made (%s)", changes[c].name, k, i, ran_now());
                if (i == 1 && n) {
                    BkCheck b = { .machine = folder[1], .after = "", .key = the_key };
                    CHECK(!bk_check(&b) && !b.nwrong && !b.errors && b.files >= 2, "%s at point %d: the encrypted one is readable with its key (%zu wrong)", changes[c].name, k, (size_t)b.nwrong);
                    bk_check_free(&b);
                    made++;
                }
                free(ids);
            }
            CHECK(IN(slots()) == IN(ndests), "%s at point %d: %d places for keys, %d destinations", changes[c].name, k, IN(slots()), IN(ndests));
            forget_ran();
            LATER(2);
            if (!hit) break;
        }
        if (!c) all = k;
        CHECK(k > 20 && k >= all / 2 && k < POINTS, "%s: every point was tried (%d of %d)", changes[c].name, k, all);
        printf("    %-38s at %3d points, %3d encrypted ones read back\n", changes[c].name, (k + stride - 1) / stride, made);
    }
    CHECK(!set_jobs("[]") && WAIT(!slots() && no_secrets(), 10), "and no key is left");
}

/* what is saved is the newest, whoever put it, and nobody saves again for as long as others change things */
static void another_name(void) {
    lock_(&mu);
    snprintf(set.j[0].name, sizeof set.j[0].name, "Name %d", ++set.rev);
    unlock_(&mu);
    CHECK(!save_config(), "saved");
}
static void c_saving(void) {
    start();
    CHECK(!set_jobs("[" JOB("", WHOLE, DEST("@0", "manual", "false")) "]") && WAIT(!pending() && !busy(), 5), "%s", err);
    int k = 1, hit = 1;
    for (; hit && k < 60; k++) {
        CHECK(!set_jobs("[" JOB("", WHOLE, DEST("@0", "manual", "false")) "]") && WAIT(!pending() && ndests == 1 && !nlooks, 5), "%s", err);
        pthread_mutex_lock(&hmu); point = 0; at_point = k; change = another_name; pthread_mutex_unlock(&hmu);
        CHECK(!resend("\"dests\":[", "\"dests\":[" DEST("@1", "manual", "false") ",") && WAIT(!pending() && ndests == 2 && !nlooks && !busy(), 5), "%s", err);
        pthread_mutex_lock(&hmu); hit = !change; change = NULL; at_point = 0; pthread_mutex_unlock(&hmu);
        char want[40];
        snprintf(want, sizeof want, "\"rev\": %d,", (int)IN(set.rev));
        CHECK(saved_with(want), "changed at point %d: the newest is saved, %s: %.200s", k, want, saved());
    }
    CHECK(k > 5 && k < 60, "every point was tried: %d", k);
    restless_from = (int)IN(set.rev);
    restless = 1;
    CHECK(!resend("\"interval\":\"manual\"", "\"interval\":\"daily\""), "%s", err);
    int times = restless;
    restless = 0;
    CHECK(times > 1 && times < 10, "saved again and again: %d", times);
}

/* as many as there can be, with every disk silent; and the status of all of them */
static void c_many(void) {
    start();
    static char t[1 << 19];
    size_t n = 0;
    sh("for i in 0 1 2 3 4 5 6 7; do for j in 0 1 2 3 4 5 6 7 8 9 a b c d e f; do mkdir -p '%s'/d$i/$j; done; done", T);
    n += (size_t)snprintf(t + n, sizeof t - n, "[");
    for (int i = 0; i < BKJ_JOBS; i++) {
        n += (size_t)snprintf(t + n, sizeof t - n, "%s{\"name\":\"Job %d\",\"icon\":\"code\",\"sources\":[\"Docs\"],\"exclude\":[],\"dests\":[", i ? "," : "", i);
        for (int k = 0; k < BKJ_DESTS; k++) n += (size_t)snprintf(t + n, sizeof t - n, "%s{\"path\":\"@%d/%x\",\"include\":null,\"interval\":\"daily\",\"at\":\"%02d:30\",\"encrypt\":false}", k ? "," : "", k, i, i);
        n += (size_t)snprintf(t + n, sizeof t - n, "]}");
    }
    snprintf(t + n, sizeof t - n, "]");
    CHECK(!set_jobs(t), "%s", err);
    CHECK(WAIT(!pending() && ndests == DESTS_MAX && !busy(), 60), "all of them taken: %d", IN(ndests));
    for (int i = 0; i < 8; i++) set_mode(i, SILENT);
    lock_(&mu); for (int i = 0; i < ndests; i++) look(dests[i]); quiet_unlock();
    CHECK(WAIT(nlooks == LOOKS_MAX, 5), "%d threads", IN(nlooks));
    CHECK(strlen(status()) > 50000, "the status is answered");
    lock_(&mu);
    for (int i = 0; i < ndests; i++) {
        dests[i]->last.nmissing = BK_MISSING;
        for (int k = 0; k < BK_MISSING; k++) { memset(dests[i]->last.missing[k], 'm', 200); dests[i]->last.missing[k][200] = 0; }
    }
    quiet_unlock();
    JDoc d;
    (void)status();
    int ok = !json_parse(jtext, strlen(jtext), &d, NULL, 0);
    CHECK(ok && strlen(jtext) <= STATUS_MAX, "at most 256 KB: %zu", strlen(jtext));
    if (ok) json_free(&d);
    CHECK(API(backup_run_now_at(&ALL, err, sizeof err)) == 0, "%s", err);
    for (int i = 0; i < 8; i++) set_mode(i, FINE);
    CHECK(WAIT(!busy() && nlooks == 0, 60), "all of them made");
    CHECK(max_looks <= LOOKS_MAX, "never more than %d threads: %d", LOOKS_MAX, max_looks);
    lock_(&mu);
    ok = 0;
    for (int i = 0; i < ndests; i++) ok += dests[i]->last.ok == 1 && dests[i]->last.id[0];
    quiet_unlock();
    CHECK(ok == DESTS_MAX, "%d of them", ok);
}

/* ---- the starts: another process for each, in the same home ---- */
static void old_file(const char *interval) {
    char t[PATH_MAX + 200];
    snprintf(t, sizeof t, "{\n  \"dest\": \"%s/d0\",\n  \"interval\": \"%s\",\n  \"pauseOnBattery\": false,\n  \"encrypt\": false,\n  \"exclude\": [\"Pics\"]\n}\n", T, interval);
    put(conf("backup.json"), t);
}
static void s_first(void) {                 /* from the version before */
    sh("mkdir -p '%s/.config/lordos'", H);
    old_file("daily");
    start();
    CHECK(WAIT(ndests == 1 && !busy(), 5) && strstr(now_text(), "\"exclude\":[\"Pics\"]"), "%s", now_text());
    CHECK(IN(DD(0, 0)->cf->interval) == 86400 && !strcmp(id_of(0, -1), BKJ_FIRST), "its schedule");
    CHECK(strstr(saved(), id_of(0, 0)) && strstr(get(conf("backup.json")), "\"jobs\""), "both files are written: %s", get(conf("backup.json")));
    CHECK(!resend("]}]}", "]}," JOB("Docs", "\"Docs\"", DEST("@1", "manual", "false")) "]}") && WAIT(!pending() && ndests == 2, 5), "one more: %s", err);
    CHECK(!run_all(), "%s", err);
    __atomic_store_n(&broken[1], 1, __ATOMIC_SEQ_CST);
    CHECK(!API(backup_run_now_at(AT(1, 0), err, sizeof err)) && WAIT(!busy() && !DD(1, 0)->last.ok, 5), "%s", err);
    /* what is remembered is saved after the event, and this process ends here: until the file has it (turn comes back with the event) */
    int there = 0;
    for (int i = 0; i < 500 && !(there = strstr(get(in_home(".local/state/lordos/backup-state.json")), "backup.snapshotFailed") != NULL); i++) usleep(10000);
    CHECK(there, "the failure is remembered: %s", get(in_home(".local/state/lordos/backup-state.json")));
}
static void s_again(void) {                 /* the same settings; one disk isn't there */
    set_mode(0, OUT);
    LATER(60);
    char *j = strdup(get(conf("backup-jobs.json"))), *o = strdup(get(conf("backup.json")));
    start();
    CHECK(WAIT(ndests == 2 && dests[0]->disk.known && dests[1]->disk.known == 2, 5), "both");
    CHECK(SAYS(id_of(0, 0), "\"state\":\"nodest\"", 3) && says(id_of(0, 0), "\"count\":1,") && !says(id_of(0, 0), "\"lastOk\":0,") && !says(id_of(0, 0), "\"seen\":0,"), "what is remembered of a disk that isn't there: %.700s", about(id_of(0, 0)));
    CHECK(says(id_of(1, 0), "\"state\":\"failed\"") && says(id_of(1, 0), "backup.snapshotFailed"), "and the failure of the other session: %.700s", about(id_of(1, 0)));
    CHECK(!strcmp(j, saved()) && !strcmp(o, get(conf("backup.json"))), "nothing is written for it");
    CHECK(strstr(status(), "\"settings\":\"ok\"") != NULL, "right");
    free(j);
    free(o);
}
/* the failure of another session, when it ended before copying anything */
static void s_early(void) {
    start();
    CHECK(!set_jobs("[{\"name\":\"\",\"icon\":\"home\",\"sources\":[\"\"],\"exclude\":[\"Docs\"],\"dests\":[{\"path\":\"@0\",\"include\":[\"Docs\"],\"interval\":\"manual\",\"at\":null,\"encrypt\":false}]}]"), "%s", err);
    CHECK(WAIT(!pending() && ndests == 1 && !busy(), 5) && strstr(saved(), id_of(0, 0)), "taken");
    CHECK(!run_all() && !ran_now()[0] && says(id_of(0, 0), "backup.allExcluded"), "nothing is copied: %s", ran_now());
    int there = 0;
    for (int i = 0; i < 500 && !(there = strstr(get(in_home(".local/state/lordos/backup-state.json")), "backup.allExcluded") != NULL); i++) usleep(10000);
    CHECK(there, "it is remembered: %s", get(in_home(".local/state/lordos/backup-state.json")));
}
static void s_early_again(void) {
    LATER(60);                              /* (the other session's clock went on) */
    start();
    CHECK(WAIT(ndests == 1 && dests[0]->disk.known, 5), "it is there");
    CHECK(says(id_of(0, 0), "\"state\":\"failed\"") && says(id_of(0, 0), "backup.allExcluded"), "said after starting again: %.700s", about(id_of(0, 0)));
}
static void s_older(void) {                 /* an older LordOS changed something meanwhile */
    old_file("weekly");
    start();
    CHECK(WAIT(ndests == 2, 5) && IN(DD(0, 0)->cf->interval) == 7 * 86400 && IN(DD(1, 0)->cf->interval) == 0, "its change, and only that");
    CHECK(strstr(saved(), "weekly") && strstr(get(conf("backup.json")), "\"jobs\""), "and it is ours again");
}
static void s_damaged(void) {
    put(conf("backup-jobs.json"), "{\"version\":1,\"rev\":3,\"jobs\":[{\"id\":");
    start();
    CHECK(strstr(status(), "\"settings\":\"damaged\"") && WAIT(ndests == 1 && !strcmp(set.j[0].id, BKJ_FIRST), 5), "the first one, from backup.json");
    CHECK(strstr(saved(), "/d0") && strstr(get(conf("backup-jobs.json.bad")), "\"rev\":3"), "what there was is kept");
    CHECK(!send_text(strdup(now_text())) && strstr(status(), "\"settings\":\"ok\""), "until the person saves: %s", err);
}
/* damaged once more, with Backups off: it is off, with its schedule for when it isn't; and what was kept the other time is still there */
static void s_damaged_off(void) {
    start();
    CHECK(!resend("\"interval\":\"weekly\"", "\"interval\":\"daily\"") && !resend("\"off\":false", "\"off\":true"), "%s", err);
    saved();
}
static void s_damaged_again(void) {
    put(conf("backup-jobs.json"), "{\"version\":1,\"rev\":7,");
    start();
    CHECK(strstr(status(), "\"settings\":\"damaged\"") && strstr(status(), "\"off\":true") && IN(DD(0, 0)->cf->interval) == 86400, "%s", now_text());
    CHECK(strstr(get(conf("backup-jobs.json.bad")), "\"rev\":3") && strstr(get(conf("backup-jobs.json.bad-2")), "\"rev\":7"), "both are kept: %s / %s", get(conf("backup-jobs.json.bad")), get(conf("backup-jobs.json.bad-2")));
    CHECK(!resend("\"off\":true", "\"off\":false") && IN(DD(0, 0)->cf->interval) == 86400, "on again: %s", err);
    saved();
}
static const char NEWER[] = "{\"version\":2,\"rev\":3,\"jobs\":\"in another way\"}";
static void s_newer(void) {
    put(conf("backup-jobs.json"), NEWER);
    char *o = strdup(get(conf("backup.json")));
    start();
    CHECK(strstr(status(), "\"settings\":\"newer\"") && WAIT(ndests == 1 && !busy(), 5), "the first one works");
    CHECK(!run_all(), "%s", err);
    CHECK(send_text(strdup(now_text())) == -1 && lerr_has(err, "backup.saveFailed"), "the jobs can't be changed: %s", err);
    /* Backups off in Settings > Apps can't be saved either: it is paused, and nothing is made nor written */
    CHECK(resend("\"off\":false", "\"off\":true") == -1 && !API(backup_pause_at(NULL, 1, err, sizeof err)), "%s", err);
    forget_ran();
    later(40 * 86400);
    turn(200);
    CHECK(!ran_now()[0] && says(id_of(0, 0), "\"state\":\"paused\""), "paused: %s", ran_now());
    CHECK(!strcmp(NEWER, saved()) && !strcmp(o, get(conf("backup.json"))), "and no file is touched");
    CHECK(!API(backup_pause_at(NULL, 0, err, sizeof err)) && WAIT(!busy() && ran[0], 10), "until it isn't");
    free(o);
    char t[PATH_MAX + 200];
    snprintf(t, sizeof t, "{\"dest\":\"%s/d0\",\"interval\":\"hourly\",\"pauseOnBattery\":false,\"encrypt\":false,\"exclude\":[]}", T);
    CHECK(!API(backup_configure(t, err, sizeof err)), "but the first one, as in a LordOS from before: %s", err);
    CHECK(!strcmp(NEWER, saved()) && strstr(get(conf("backup.json")), "hourly") && !strstr(get(conf("backup.json")), "\"jobs\""), "which is what the newer one takes from it: %s", get(conf("backup.json")));
}
static void s_unread(void) {
    if (!getuid()) return;
    sh("chmod 000 '%s'", conf("backup-jobs.json"));
    start();
    CHECK(strstr(status(), "\"settings\":\"damaged\"") && send_text(strdup(now_text())) == -1, "one that can't be read isn't written over");
    bgsave_flush(NULL);
    sh("chmod 600 '%s'", conf("backup-jobs.json"));
    CHECK(!strcmp(NEWER, saved()) && access(conf("backup-jobs.json.bad"), F_OK) == 0, "it is as it was");
}
/* nor backup.json, by the old form of configure or because the other file is right */
static void s_unread_old(void) {
    if (!getuid()) return;
    char *o = strdup(get(conf("backup.json"))), t[PATH_MAX + 200];
    sh("chmod 000 '%s' '%s'", conf("backup-jobs.json"), conf("backup.json"));
    start();
    snprintf(t, sizeof t, "{\"dest\":\"%s/d1\",\"interval\":\"hourly\",\"pauseOnBattery\":false,\"encrypt\":false,\"exclude\":[]}", T);
    CHECK(API(backup_configure(t, err, sizeof err)) == -1 && lerr_has(err, "backup.saveFailed"), "neither is read: nothing is saved: %s", err);
    turn(100);
    bgsave_flush(NULL);
    sh("chmod 600 '%s' '%s'", conf("backup-jobs.json"), conf("backup.json"));
    CHECK(!strcmp(o, get(conf("backup.json"))), "it is as it was: %s", get(conf("backup.json")));
    free(o);
}
static void s_unread_one(void) {
    if (!getuid()) return;
    sh("rm -f '%s' '%s'*.bad*", conf("backup-jobs.json"), H);
    old_file("daily");
    char *o = strdup(get(conf("backup.json")));
    start();
    saved();
    old_file("weekly");                     /* an older LordOS changed it, and now it can't be read */
    char *w = strdup(get(conf("backup.json")));
    free(o);
    o = w;
    sh("chmod 000 '%s'", conf("backup.json"));
    snprintf(err, sizeof err, "%s", "");
    put(conf("again"), o);
    free(o);
}
static void s_unread_kept(void) {
    if (!getuid()) return;
    start();
    CHECK(strstr(status(), "\"settings\":\"ok\"") && WAIT(ndests == 1, 5), "the jobs are right");
    saved();
    sh("chmod 600 '%s'", conf("backup.json.bad"));
    CHECK(strstr(get(conf("backup.json")), "\"jobs\"") && !strcmp(get(conf("backup.json.bad")), get(conf("again"))), "and the other is kept: %s", get(conf("backup.json.bad")));
}

/* The power goes at every step of writing the two files, for real: opened, half written, synced, renamed. The next start has the
 * settings of before or the new ones, whole, and both files say the same */
static void cut_change(void) {
    start();
    if (!WAIT(ndests == 1 && !busy(), 5)) _exit(3);
    turn(100);
    bgsave_flush(NULL);
    cut_n = 0;
    __atomic_store_n(&cut_at, at_point, __ATOMIC_SEQ_CST);      /* the step comes in at_point */
    if (resend("\"interval\":\"daily\"", "\"interval\":\"weekly\"")) _exit(4);
    bgsave_flush(NULL);
    turn(50);
    bgsave_flush(NULL);
    _exit(0);
}
static void cut_after(void) {
    start();
    int week = IN(ndests == 1 && set.njobs == 1) && IN(DD(0, 0)->cf->interval) == 7 * 86400;
    char *j = saved(), *o = get(conf("backup.json"));
    const char *want = week ? "weekly" : "daily";
    int r = IN(ndests) != 1 || !strstr(j, want) || !strstr(o, want) || !strstr(o, "\"jobs\"") || strstr(status(), "\"settings\":\"ok\"") == NULL || access(conf("backup-jobs.json.bad"), F_OK) == 0;
    if (r) fprintf(stderr, "after the cut: %s\n%s\n", j, o);
    _exit(r ? 1 : week ? 10 : 11);
}
/* the same while the only source of a job is changed: it is never in the file without one, nor gone from it */
static void cut_sources(void) {
    start();
    if (!WAIT(ndests == 1 && !busy(), 5)) _exit(3);
    if (resend("]}]}", "]}," JOB("Work", "\"Docs\"", DEST("@1", "manual", "false")) "]}") || !WAIT(!pending() && ndests == 2 && !busy(), 5)) _exit(3);
    turn(100);
    bgsave_flush(NULL);
    cut_n = 0;
    __atomic_store_n(&cut_at, at_point, __ATOMIC_SEQ_CST);
    SLOW(1);                                /* (each save on its own) */
    if (resend("\"sources\":[\"Docs\"]", "\"sources\":[\"Pics\"]")) _exit(4);
    bgsave_flush(NULL);
    SLOW(0);
    if (!WAIT(!pending(), 5)) _exit(5);
    turn(50);
    bgsave_flush(NULL);
    _exit(0);
}
static void sources_after(void) {
    start();
    int two = IN(set.njobs == 2 && ndests == 2 && set.j[1].nsrc == 1 && set.j[0].nsrc == 1), new = two && IN(!strcmp(set.j[1].src[0].rel, "Pics")), old = two && IN(!strcmp(set.j[1].src[0].rel, "Docs"));
    int r = (!new && !old) || !strstr(status(), "\"settings\":\"ok\"");
    if (r) fprintf(stderr, "after the cut: %s\n", saved());
    _exit(r ? 1 : new ? 10 : 11);
}
static int child(void (*fn)(void)) {
    int st = 0;
    fflush(NULL);
    pid_t p = fork();
    if (!p) { alarm(60); me = pthread_self(); fsops_init(H, "nobody"); fn(); _exit(9); }
    waitpid(p, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static void c_cut(void) {
    int k = 1, before = 0, after = 0, r = 42;
    for (; k < 60 && r == 42; k++) {
        sh("rm -rf '%s/.config/lordos' '%s/.local'; mkdir -p '%s/.config/lordos'", H, H, H);
        old_file("daily");
        at_point = 1000;
        CHECK(child(cut_after) == 11, "the settings of before");
        at_point = k;
        r = child(cut_change);
        CHECK(r == 42 || r == 0, "step %d: %d", k, r);
        at_point = 0;
        int a = child(cut_after);
        CHECK(a == 10 || a == 11, "cut at step %d: the next start has neither the settings of before nor the new ones, or the files differ (%d)", k, a);
        CHECK(r == 42 || a == 10, "without a cut, the new ones");
        before += a == 11;
        after += a == 10;
        CHECK(child(cut_after) == a, "step %d: and the one after it has the same", k);
    }
    CHECK(before >= 3 && after >= 3 && k < 60, "cut before and after the first file was there: %d, %d", before, after);
    printf("    the power cut at %d steps: %d with the settings of before, %d with the new ones\n", k - 2, before, after);
    before = after = 0;
    for (k = 1, r = 42; k < 90 && r == 42; k++) {
        sh("rm -rf '%s/.config/lordos' '%s/.local'; mkdir -p '%s/.config/lordos'", H, H, H);
        old_file("daily");
        at_point = k;
        r = child(cut_sources);
        CHECK(r == 42 || r == 0, "step %d: %d", k, r);
        at_point = 0;
        int a = child(sources_after);
        CHECK(a == 10 || a == 11, "another source, cut at step %d: the job isn't there with the one of before nor with the new one (%d)", k, a);
        before += a == 11;
        after += a == 10;
    }
    CHECK(before >= 10 && after >= 3 && k < 90, "cut before and after: %d, %d", before, after);
    printf("    and while a source is changed at %d steps: %d with the one of before, %d with the new one\n", k - 2, before, after);
}

static const struct { const char *name; void (*fn)(void); int same; } cases[] = {       /* same: in the home of the one before */
    { "fields", c_fields, 0 }, { "at", c_at, 0 }, { "order", c_order, 0 }, { "one-bad", c_one_bad, 0 }, { "late", c_late, 0 }, { "stop", c_stop, 0 }, { "stop-sealed", c_stop_sealed, 0 }, { "stop-kept", c_stop_kept, 0 }, { "stop-kept-again", c_stop_kept_again, 1 }, { "removed", c_removed, 0 }, { "aside", c_aside, 0 },
    { "encrypted", c_encrypted, 0 }, { "choices", c_choices, 0 }, { "edited", c_edited, 0 }, { "source-link", c_source_link, 0 }, { "source-names", c_source_names, 0 }, { "odd-disk", c_odd_disk, 0 }, { "ask-encrypt", c_ask_encrypt, 0 }, { "ask-left", c_ask_left, 0 },
    { "found", c_found, 0 }, { "found-again", c_found_again, 1 }, { "found-elsewhere", c_found_elsewhere, 0 }, { "found-next", c_found_next, 1 },
    { "planted", c_planted, 0 }, { "planted-again", c_planted_again, 1 }, { "planted-older", c_planted_older, 1 }, { "planted-damaged", c_planted_damaged, 1 }, { "planted-lost", c_planted_lost, 1 }, { "marks", c_marks, 0 }, { "points", c_points, 0 }, { "saving", c_saving, 0 }, { "many", c_many, 0 }, { "cut", c_cut, 0 },
    { "early", s_early, 0 }, { "early-again", s_early_again, 1 }, { "start-first", s_first, 0 }, { "start-again", s_again, 1 }, { "start-older", s_older, 1 }, { "start-damaged", s_damaged, 1 }, { "start-damaged-off", s_damaged_off, 1 }, { "start-damaged-again", s_damaged_again, 1 }, { "start-newer", s_newer, 1 }, { "start-unread", s_unread, 1 }, { "start-unread-old", s_unread_old, 1 }, { "start-unread-one", s_unread_one, 1 }, { "start-unread-kept", s_unread_kept, 1 },
};
#endif

#ifdef __SANITIZE_THREAD__
/* the C library's own lock for the time zone isn't seen; a restore is stopped by a flag that only goes from 0 to 1 (engine.h) */
const char *__tsan_default_suppressions(void);
const char *__tsan_default_suppressions(void) { return "race:bk_id_time\nrace:^rcancel$\n"; }
#endif

int main(int argc, char **argv) {
    const char *base = getenv("TMPDIR"), *s = getenv("LORD_TEST_STRIDE");
    char t[900], real[PATH_MAX];
    if (s && atoi(s) > 0) stride = atoi(s);
#ifdef __SANITIZE_THREAD__
    slower = 6;
#endif
    setenv("LORD_BACKUP_NOPRIO", "1", 1);
    setvbuf(stdout, NULL, _IOLBF, 0);
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        if (argc > 1 && !strstr(cases[i].name, argv[1])) continue;
        if (!cases[i].same) {
            if (T[0]) nftw(T, rm_cb, 16, FTW_DEPTH | FTW_PHYS);
            T[0] = 0;
            snprintf(t, sizeof t, "%s/bksched-XXXXXX", base && base[0] ? base : "/tmp");
            if (!mkdtemp(t) || !realpath(t, real)) { perror(t); return 2; }
            snprintf(T, sizeof T, "%.1000s", real);
            snprintf(H, sizeof H, "%s/home", T);
            setenv("HOME", H, 1);
            sh("mkdir -p '%s/Docs' '%s/Pics'; for i in 0 1 2 3 4 5 6 7 8; do mkdir '%s'/d$i; done; echo work > '%s/Docs/a.txt'; echo photo > '%s/Pics/b.txt'; echo top > '%s/c.txt'", H, H, T, H, H, H);
        }
        int p[2], st = 0, got[2] = { 0, 1 };
        if (pipe(p)) return 2;
        double t0 = now_s();
        fflush(NULL);
        pid_t pid = fork();
        if (!pid) {
            close(p[0]);
            checks = fails = 0;
            alarm((unsigned)(300 * slower));
            me = pthread_self();
            fsops_init(H, "nobody");
            cases[i].fn();
            CHECK(!on_interface, "%d calls to a disk by the interface: %s", on_interface, first_bad);
            CHECK(!with_mu, "%d calls to a disk with mu held: %s", with_mu, first_bad);
            CHECK(worst < 0.3 * slower, "the slowest answer took %.0f ms", worst * 1e3);
            bgsave_flush(NULL);
            int r[2] = { checks, fails };
            if (write(p[1], r, sizeof r) != (ssize_t)sizeof r) _exit(3);
            fflush(NULL);
            _exit(0);
        }
        close(p[1]);
        if (read(p[0], got, sizeof got) != (ssize_t)sizeof got) got[1] = 1;
        close(p[0]);
        waitpid(pid, &st, 0);
        checks += got[0];
        fails += got[1];
        if (st) { fails++; fprintf(stderr, "FAIL %s: ended with %x\n", cases[i].name, st); }
        printf("  %-14s %5d checks, %d failed, %.1f s\n", cases[i].name, got[0], got[1], now_s() - t0);
    }
    if (T[0]) nftw(T, rm_cb, 16, FTW_DEPTH | FTW_PHYS);
    printf(BK_TEST ": %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
