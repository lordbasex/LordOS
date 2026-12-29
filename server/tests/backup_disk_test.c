/* backup_disk_test.c — Backups and a disk that doesn't answer (src/backup/backup.c; docs/MAIN-THREAD.md, "Backups and a
 * slow disk"). The real backup.c, with its threads, its engine and its configuration; every call that reads a disk is
 * watched (--wrap, mk/backupdisk.mk), and the ones about the destination wait until the test lets that "disk" answer.
 *
 * What the desktop's thread (this one) asks while the disk is silent must be answered at once: at the start, while a
 * backup starts and copies, during a restore, and with the disk gone. Two rules are checked on every watched call, which
 * no timing can prove: this thread never makes one, and no thread makes one, or writes the log, with `mu` held.
 *
 * BACKUP_SLOW_S: how long the disk is silent each time (2 s; 20 by hand). DEST_DIR: a real folder instead of the test's
 * own, on a slow device (tests/backup_slowdisk_vm.sh). */
#include <pthread.h>
#include <stdio.h>
static _Thread_local int held;
static int log_held;
#define pthread_mutex_lock(m) ((pthread_mutex_lock)(m), (void)held++)
#define pthread_mutex_unlock(m) (held--, (pthread_mutex_unlock)(m))
#define fprintf(f, ...) (__atomic_add_fetch(&log_held, held, __ATOMIC_RELAXED), (fprintf)(f, __VA_ARGS__))
#ifndef BACKUP_C
#define BACKUP_C "../src/backup/backup.c"
#endif
#include BACKUP_C
#undef fprintf
#undef pthread_mutex_lock
#undef pthread_mutex_unlock
#pragma GCC diagnostic ignored "-Wformat-truncation"
#include <poll.h>
#include "fd_path.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

/* ---- the disk ---- */

static char T[1024], H[1200], D[PATH_MAX], D2[1200];
static pthread_t interface_thread;
static volatile int armed;              /* (the C library's calls are leaf functions: the compiler would move these) */
static int on_interface, with_mu, gone;
static char first_bad[256];
static pthread_mutex_t gmu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t gcv = PTHREAD_COND_INITIALIZER;
static int silent, waiting;
static volatile double in_call;         /* since when the interface's thread is in a call of Backups; 0: it isn't */
static double slow_s = 2;

static int on_disk(const char *p) { size_t n = strlen(D); return p && !strncmp(p, D, n) && (!p[n] || p[n] == '/'); }

/* a call that reads a disk (or /sys, /proc) is about to run. -1: the disk was unplugged */
static int touch(const char *what, const char *path) {
    char real[PATH_MAX];
    path = fd_path(path, real);
    int mine = pthread_equal(pthread_self(), interface_thread);
    if (!armed && mine) return 0;           /* the test's own calls; Backups' threads always go through the disk */
    if (mine) {
        if (!on_interface++ && !first_bad[0]) snprintf(first_bad, sizeof first_bad, "%s %.200s on the interface's thread", what, path ? path : "?");
    }
    if (held) {
        __atomic_add_fetch(&with_mu, 1, __ATOMIC_RELAXED);
        if (!first_bad[0]) snprintf(first_bad, sizeof first_bad, "%s %.200s with mu held", what, path ? path : "?");
    }
    if (!on_disk(path)) return 0;
    pthread_mutex_lock(&gmu);
    waiting++;
    while (silent) {
        /* the interface's thread is held by a call: the disk answers after slow_s, so that the call's time can be told */
        double since = in_call;
        if (since > 0 && now_s() - since > slow_s) { silent = 0; pthread_cond_broadcast(&gcv); break; }
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_nsec += 20000000;
        if (ts.tv_nsec >= 1000000000) { ts.tv_sec++; ts.tv_nsec -= 1000000000; }
        pthread_cond_timedwait(&gcv, &gmu, &ts);
    }
    waiting--;
    int g = gone;
    pthread_mutex_unlock(&gmu);
    if (g) errno = EIO;
    return g ? -1 : 0;
}
static void disk_silent(int on) { pthread_mutex_lock(&gmu); silent = on; pthread_cond_broadcast(&gcv); pthread_mutex_unlock(&gmu); }
static void disk_gone(int on) { pthread_mutex_lock(&gmu); gone = on; pthread_mutex_unlock(&gmu); }
static int disk_waiting(void) { pthread_mutex_lock(&gmu); int n = waiting; pthread_mutex_unlock(&gmu); return n; }

#define WRAP(ret, bad, name, params, args, path) ret __real_##name params; ret __wrap_##name params; \
    ret __wrap_##name params { return touch(#name, path) ? bad : __real_##name args; }
WRAP(int, -1, stat, (const char *p, struct stat *s), (p, s), p)
WRAP(int, -1, lstat, (const char *p, struct stat *s), (p, s), p)
WRAP(int, -1, statvfs, (const char *p, struct statvfs *s), (p, s), p)
WRAP(int, -1, access, (const char *p, int m), (p, m), p)
WRAP(char *, NULL, realpath, (const char *p, char *o), (p, o), p)
WRAP(DIR *, NULL, opendir, (const char *p), (p), p)
WRAP(int, -1, mkdir, (const char *p, mode_t m), (p, m), p)
WRAP(int, -1, rename, (const char *a, const char *b), (a, b), b)
WRAP(int, -1, unlink, (const char *p), (p), p)
WRAP(FILE *, NULL, fopen, (const char *p, const char *m), (p, m), p)
int __real_open(const char *p, int f, ...);
int __wrap_open(const char *p, int f, ...);
int __wrap_open(const char *p, int f, ...) {
    va_list ap;
    va_start(ap, f);
    mode_t m = f & O_CREAT ? (mode_t)va_arg(ap, int) : 0;
    va_end(ap);
    return touch("open", p) ? -1 : __real_open(p, f, m);
}
int __real_openat(int d, const char *p, int f, ...);
int __wrap_openat(int d, const char *p, int f, ...);
int __wrap_openat(int d, const char *p, int f, ...) {
    va_list ap;
    char b[PATH_MAX];
    va_start(ap, f);
    mode_t m = f & O_CREAT ? (mode_t)va_arg(ap, int) : 0;
    va_end(ap);
    return touch("openat", fd_name(d, p, b)) ? -1 : __real_openat(d, p, f, m);
}
int __real_mkdirat(int d, const char *p, mode_t m);
int __wrap_mkdirat(int d, const char *p, mode_t m);
int __wrap_mkdirat(int d, const char *p, mode_t m) { char b[PATH_MAX]; return touch("mkdirat", fd_name(d, p, b)) ? -1 : __real_mkdirat(d, p, m); }
/* the test's disk is an ordinary folder outside the test's home */
int __real_fsops_allowed(const char *p);
int __wrap_fsops_allowed(const char *p);
int __wrap_fsops_allowed(const char *p) { return on_disk(p) || !strncmp(p, D2, strlen(D2)) || __real_fsops_allowed(p); }

/* no virtual machines here (vm/machine.c needs the rest of lord-server) */
size_t vm_backup_hold(const char *rel) { (void)rel; return 0; }
int vm_dir_active(const char *dir, int (*alive)(long pid)) { (void)dir; (void)alive; return 0; }

/* ---- the interface's thread ---- */

static double worst;
static char worst_call[64];
static char *timed(const char *name, char *(*fn)(void)) {
    double t = in_call = now_s();
    char *j = fn();
    in_call = 0;
    t = now_s() - t;
    if (t > worst) { worst = t; snprintf(worst_call, sizeof worst_call, "%s", name); }
    return j;
}
#define TIMED(name, expr) ({ double t_ = in_call = now_s(); __auto_type r_ = (expr); in_call = 0; t_ = now_s() - t_; \
    if (t_ > worst) { worst = t_; snprintf(worst_call, sizeof worst_call, "%s", name); } r_; })

static char st[262144];
static const char *status(void) {
    char *j = timed("status", backup_status_json);
    snprintf(st, sizeof st, "%s", j ? j : "");
    free(j);
    char *jobs = strstr(st, ",\"rev\":");     /* what is searched here is of the first destination, not the same words further on */
    if (jobs) *jobs = 0;
    return st;
}
static int has(const char *part) { return strstr(status(), part) != NULL; }
static int events, told_there;          /* told_there: an event said that the disk is there, with its room */
static void on_event(const char *j) {
    events++;
    if (strstr(j, "\"destAvailable\":true") && !strstr(j, "\"destTotal\":-1")) told_there = 1;
}
static void turn(int ms) {
    struct pollfd p = { backup_fd(), POLLIN, 0 };
    if (poll(&p, 1, ms) > 0) TIMED("dispatch", (backup_dispatch(on_event), 0));
}
/* turns the loop until the status has `part` (at most s seconds) */
static int until(const char *part, double s) {
    for (double e = now_s() + s; now_s() < e; turn(10)) if (has(part)) return 1;
    return 0;
}
/* asks everything, over and over, for as long as the disk is silent */
static void ask_all(const char *id, const char *when) {
    worst = 0;
    int n = 0;
    for (double e = now_s() + slow_s; now_s() < e; n++) {
        status();
        free(timed("list", backup_list_json));
        free(timed("config", backup_config_json));
        char err[256], p[PATH_MAX];
        if (id) free(TIMED("ls", backup_ls_json(id, n % 2 ? "" : "Documents", err, sizeof err)));
        if (id) (void)TIMED("snapshot_path", backup_snapshot_path(id, p, sizeof p));
        turn(3);
    }
    CHECK(worst < 0.05, "%s: %s took %.1f ms while the disk was silent (%d rounds)", when, worst_call, worst * 1e3, n);
    CHECK(disk_waiting() > 0, "%s: something was waiting for the disk (else this proved nothing)", when);
    printf("  %-34s %5d rounds, the slowest answer %.2f ms (%s)\n", when, n, worst * 1e3, worst_call);
}

static void put(const char *rel, const char *text) {
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s/%s", H, rel);
    FILE *f = fopen(p, "w");
    if (!f) { perror(p); exit(2); }
    fputs(text, f);
    fclose(f);
}
static void last_id(char out[BK_ID_LEN]) {
    char *j = backup_list_json();
    out[0] = 0;
    for (const char *p = j; p && (p = strstr(p, "\"id\":\"")); p += 6) memcpy(out, p + 6, BK_ID_LEN - 1), out[BK_ID_LEN - 1] = 0;
    free(j);
}
static int configure(const char *dest, const char *more, char *err, size_t n) {
    char j[PATH_MAX + 200];
    snprintf(j, sizeof j, "{\"dest\":\"%s\",\"interval\":\"manual\",\"pauseOnBattery\":false,\"exclude\":[]%s}", dest, more);
    return TIMED("configure", backup_configure(j, err, n));
}

int main(void) {
    const char *b = getenv("TMPDIR"), *s = getenv("BACKUP_SLOW_S"), *dd = getenv("DEST_DIR");
    if (s && atof(s) > 0) slow_s = atof(s);
    alarm((unsigned)(slow_s * 12 + 240));        /* a freeze is a failure, not a test that never ends */
    char tt[900];
    snprintf(tt, sizeof tt, "%s/bkdisk.XXXXXX", b ? b : "/tmp");
    if (!mkdtemp(tt) || !realpath(tt, T)) { perror(tt); return 2; }
    snprintf(H, sizeof H, "%s/home", T);
    if (dd) { if (!realpath(dd, D)) { perror(dd); return 2; } } else snprintf(D, sizeof D, "%s/disk", T);
    snprintf(D2, sizeof D2, "%s/other", T);
    char p[PATH_MAX], err[256] = "", id[BK_ID_LEN];
    if (mkdir(H, 0700) || (!dd && mkdir(D, 0700)) || mkdir(D2, 0700)) { perror("mkdir"); return 2; }
    const char *const dirs[] = { ".config", ".config/lordos", "Documents", "Pictures" };
    for (int i = 0; i < 4; i++) { snprintf(p, sizeof p, "%s/%s", H, dirs[i]); mkdir(p, 0700); }
    put("Documents/a.txt", "one\n");
    put("Pictures/b.txt", "two\n");
    snprintf(p, sizeof p, "{\"dest\":\"%s\",\"interval\":\"manual\",\"pauseOnBattery\":false,\"exclude\":[]}", D);
    put(".config/lordos/backup.json", p);
    fsops_init(H, "nobody");
    interface_thread = pthread_self();
    /* one backup already there, for the start to find */
    if (!dd || getenv("DEST_FIRST")) {
        char m[PATH_MAX + 200], hn[64] = "";
        gethostname(hn, sizeof hn - 1);
        bkcli_host_part(hn, host, sizeof host);
        snprintf(m, sizeof m, "%s/" BK_DIRNAME "/%s-tester", D, host);
        BkRun r = { .home = H, .machine = m };
        char bd[PATH_MAX + 40];
        snprintf(bd, sizeof bd, "%s/" BK_DIRNAME, D);
        mkdir(bd, 0700);
        CHECK(!bk_snapshot(&r, time(NULL) - 7200), "the first backup: %s", r.error);
        if (getenv("DEST_FIRST")) { printf("first backup made\n"); return fails; }
    }

    /* 1. the start of the session: the first status, with the disk silent */
    disk_silent(1);
    CHECK(!backup_start(H, "tester"), "start");
    armed = 1;                                   /* (the settings are read before the desktop is drawn) */
    for (double e = now_s() + 5; !disk_waiting() && now_s() < e;) usleep(1000);
    worst = 0;
    status();
    CHECK(worst < 0.05, "the first status of the session took %.0f ms", worst * 1e3);
    CHECK(strstr(st, "\"checking\":true") && strstr(st, "\"destAvailable\":null"), "it says that the disk is being checked: %.200s", st);
    char *l = backup_list_json();
    CHECK(!l, "the list isn't known yet, and isn't said to be empty (%s)", l ? l : "");
    free(l);
    ask_all(NULL, "at the start");
    disk_silent(0);
    CHECK(until("\"checking\":false", 10), "then the disk answers");
    CHECK(has("\"destAvailable\":true") && !has("\"destTotal\":-1"), "it is there, with its room");
    /* the status is asked, the event comes by its fd: this thread may see the status first, and the event still waits there */
    for (double e = now_s() + 5; !told_there && now_s() < e;) turn(10);
    CHECK(told_there, "and an event says so");
    last_id(id);
    CHECK(id[0], "its backup is listed");
    CHECK(has(id) || !has("\"lastOk\":0,"), "and is the last one");

    /* 2. a backup: silent while it starts, then while it copies */
    disk_silent(1);
    CHECK(!TIMED("run_now", backup_run_now(err, sizeof err)), "Back Up Now: %s", err);
    ask_all(id, "a backup about to start");
    CHECK(has("\"checking\":true"), "the page says that it checks the disk");
    disk_silent(0);
    CHECK(until("\"state\":\"running\"", 10) || has("\"ok\":1,\"id\":\"2"), "it starts");
    disk_silent(1);
    if (has("\"state\":\"running\"")) {
        ask_all(id, "a backup copying");
        TIMED("pause", (backup_pause(1), backup_pause(0), 0));
    }
    disk_silent(0);
    CHECK(until("\"ok\":1,\"id\":\"2", 20), "the backup is done: %.900s", st);
    char id2[BK_ID_LEN];
    last_id(id2);
    CHECK(strcmp(id, id2) > 0 ? 0 : strcmp(id, id2) != 0, "the list has it as soon as the status says so (%s, %s)", id, id2);

    /* 3. a restore, and a folder of the backup */
    CHECK(until("\"checking\":false", 5), "settled");
    snprintf(p, sizeof p, "%s/Documents/a.txt", H);
    armed = 0; unlink(p); armed = 1;
    disk_silent(1);
    CHECK(!TIMED("restore", backup_restore(id2, "Documents/a.txt", 0, " (restored)", NULL, err, sizeof err)), "restore: %s", err);
    ask_all(id2, "a restore");
    CHECK(has("\"state\":\"restoring\""), "restoring");
    disk_silent(0);
    CHECK(until("\"restore\":{\"done\":true,\"ok\":true", 10), "restored: %.900s", st);
    armed = 0; CHECK(!access(p, F_OK), "the file is back"); armed = 1;
    char *ls = NULL;
    for (double e = now_s() + 10; !ls && !err[0] && now_s() < e; turn(10)) ls = backup_ls_json(id2, "Documents", err, sizeof err);
    CHECK(ls && strstr(ls, "a.txt"), "the folder's listing arrives: %s %s", ls ? ls : "-", err);
    free(ls);
    CHECK(!backup_ls_json(id2, "../..", err, sizeof err) && !strncmp(err, "backup.badPath", 14), "a path out of the backup: refused at once");
    err[0] = 0;
    for (double e = now_s() + 10; !err[0] && now_s() < e; turn(10)) free(backup_ls_json(id2, "Nothing", err, sizeof err));
    CHECK(!strncmp(err, "backup.badPath", 14), "a folder that isn't there: %s", err);
    /* only a folder that isn't in the backup is "not there": one that can't be read, or that goes out by a link, isn't */
    {
        char m[PATH_MAX + 200], q[PATH_MAX + 300];
        snprintf(m, sizeof m, "%s/" BK_DIRNAME "/%s-tester/%s", D, host, id2);
        const char *const what[] = { "Documents/a.txt/In", "Shut/In", "Out", "Out/In", "Dangling" };
        armed = 0;
        chmod(m, 0700);
        snprintf(q, sizeof q, "%s/Shut", m); CHECK(!mkdir(q, 0700), "made");
        snprintf(q, sizeof q, "%s/Shut/In", m); CHECK(!mkdir(q, 0700), "made");
        snprintf(q, sizeof q, "%s/Out", m); CHECK(!symlink("/usr", q), "made");
        snprintf(q, sizeof q, "%s/Dangling", m); CHECK(!symlink("/nowhere/at/all", q), "made");
        snprintf(q, sizeof q, "%s/Shut", m); chmod(q, 0);
        armed = 1;
        for (int i = getuid() ? 0 : 2; i < 5; i++) {
            err[0] = 0;
            for (double e = now_s() + 10; !err[0] && now_s() < e; turn(10)) free(backup_ls_json(id2, what[i], err, sizeof err));
            CHECK(!strncmp(err, i ? "backup.readFailed" : "backup.badPath", i ? 17 : 14), "%s: %s", what[i], err);
        }
        armed = 0; chmod(q, 0700); armed = 1;
    }
    /* where a restore may not write: refused when it begins */
    err[0] = 0;
    CHECK(!backup_restore(id2, "Documents", 0, " (r)", "/etc", err, sizeof err), "asked");
    CHECK(until("\"restore\":{\"done\":true,\"ok\":false", 10) && has("backup.destNotAllowed"), "refused: %.900s", st);

    /* 4. the settings with the disk silent; another destination while this one never answers */
    disk_silent(1);
    CHECK(!configure(D, ",\"encrypt\":false", err, sizeof err), "the same destination isn't asked again: %s", err);
    (void)backup_look();
    for (double e = now_s() + 5; !disk_waiting() && now_s() < e;) turn(2);
    CHECK(!configure("/etc", "", err, sizeof err), "a destination that isn't allowed is taken to be checked");
    CHECK(until("\"choice\":{\"pending\":false,\"done\":true,\"ok\":false,\"error\":\"backup.destOutside", 5), "and refused: %.400s", st);
    CHECK(has(D), "the old one stays");
    CHECK(!configure(D2, "", err, sizeof err), "another disk");
    char *cj = backup_config_json();
    CHECK(cj && strstr(cj, D2), "the settings show it at once");
    free(cj);
    CHECK(!backup_run_now(err, sizeof err), "Back Up Now, before it is checked: %s", err);
    /* (status().last still tells of the first disk's until this one ends: lastOk and the list are this disk's) */
    CHECK(until("\"choice\":{\"pending\":false,\"done\":true,\"ok\":true", 10), "taken: %.900s", st);
    for (double e = now_s() + 20; now_s() < e && (has("\"lastOk\":0,") || !has("\"state\":\"idle\"")); turn(10)) { }
    last_id(id2);
    CHECK(has(D2) && !has("\"lastOk\":0,") && id2[0], "backed up there, with the first disk still silent: %.900s", st);
    CHECK(disk_waiting() > 0, "which still holds its look");
    disk_silent(0);
    CHECK(!configure(D, "", err, sizeof err) && until("\"checking\":false", 10) && has(D), "back to the first one");
    CHECK(until("\"destAvailable\":true", 5) && !has("\"lastOk\":0,"), "with its own last backup");
    /* a backup asked for one disk, not begun yet, never runs on the one chosen next */
    disk_silent(1);
    CHECK(!backup_run_now(err, sizeof err), "Back Up Now: %s", err);
    CHECK(!configure(D2, "", err, sizeof err) && until("\"choice\":{\"pending\":false,\"done\":true,\"ok\":true", 10), "and the other disk instead");
    int began = 0;
    for (double e = now_s() + 1.5; now_s() < e; turn(5)) began |= has("\"state\":\"running\"");
    char other[BK_ID_LEN];
    last_id(other);
    CHECK(!began && !strcmp(other, id2), "nothing is copied to it (%s, %s)", id2, other);
    disk_silent(0);
    CHECK(!configure(D, "", err, sizeof err) && until("\"choice\":{\"pending\":false", 10) && until("\"checking\":false", 10) && has(D), "the first one again");

    /* 5. a destination changed in the middle of a backup: the new one isn't said to have it */
    turn(1100);                                  /* (names have one-second resolution) */
    CHECK(!backup_run_now(err, sizeof err), "%s", err);
    CHECK(until("\"state\":\"running\"", 10) || 1, "running");
    disk_silent(1);
    int mid = has("\"state\":\"running\"");
    CHECK(!configure("", "", err, sizeof err), "Stop Using while it runs: %s", err);
    CHECK(has("\"dest\":\"\"") && has("\"destAvailable\":false") && has("\"checking\":false"), "at once");
    disk_silent(0);
    CHECK(until("\"state\":\"idle\"", 10), "the backup stops");
    CHECK(!mid || has("\"lastOk\":0,"), "and no last backup is claimed");
    CHECK(!configure(D, "", err, sizeof err) && until("\"checking\":false", 10), "again");

    /* 6. encryption: a key never outlives its destination */
    CHECK(!configure(D2, "", err, sizeof err) && until("\"checking\":false", 10), "the other disk");
    CHECK(!TIMED("unlock", backup_unlock("correct horse", 0, err, sizeof err)) && until("backup.notEncrypted", 20), "not encrypted: said");

    /* 7. unplugged while it is asked, then plugged in again */
    CHECK(!configure(D, "", err, sizeof err) && until("\"checking\":false", 10), "back");
    last_id(id2);
    disk_silent(1);
    CHECK(!backup_run_now(err, sizeof err), "a backup: %s", err);
    ask_all(id2, "the disk about to be unplugged");
    disk_gone(1);
    disk_silent(0);
    CHECK(until("\"state\":\"nodest\"", 10) && has("\"destAvailable\":false") && has("\"checking\":false"), "unplugged: said: %.300s", st);
    l = backup_list_json();
    CHECK(l && !strcmp(l, "[]"), "no backups to show (%s)", l ? l : "null");
    free(l);
    disk_gone(0);
    turn(100);
    for (double e = now_s() + 15; has("\"destAvailable\":false") && now_s() < e;) turn(100);
    CHECK(has("\"destAvailable\":true") && has("\"state\":\"idle\""), "plugged in again: seen the next time somebody looks: %.300s", st);

    /* the folder a disk leaves behind until it is opened: there, and nobody but root may enter it */
    if (getuid()) {
        CHECK(!chmod(D, 0), "a closed folder");
        for (double e = now_s() + 15; !has("\"destAvailable\":false") && now_s() < e;) turn(100);
        CHECK(has("\"destAvailable\":false") && has("\"destTotal\":-1"), "closed: it says that the disk isn't there: %.300s", st);
        CHECK(!chmod(D, 0755), "opened");
        for (double e = now_s() + 15; !has("\"destAvailable\":true") && now_s() < e;) turn(100);
        CHECK(has("\"destAvailable\":true"), "opened: it is there: %.300s", st);
    } else fprintf(stderr, "backup-disk: a closed folder: skipped: needs a user that isn't root\n");

    /* 8. nothing new: nothing is said again (an answer that asks for a look that makes an answer…) */
    until("\"checking\":false", 5);
    for (int i = 0; i < 20; i++) turn(50);
    int before = events;
    for (int i = 0; i < 20; i++) turn(100);
    CHECK(events - before <= 2, "%d events in two quiet seconds", events - before);

    if (!dd) CHECK(!TIMED("delete", backup_delete(id2, err, sizeof err)), "delete: %s", err);
    for (double e = now_s() + 10; now_s() < e; turn(20)) { last_id(id); if (strcmp(id, id2)) break; }
    CHECK(dd || strcmp(id, id2), "deleted from the list");

    CHECK(!on_interface, "the interface's thread read a disk %d times: %s", on_interface, first_bad);
    CHECK(!with_mu, "a disk was read %d times with mu held: %s", with_mu, first_bad);
    CHECK(!log_held, "the log was written with mu held");
    armed = 0;
    bgsave_flush(NULL);
    snprintf(p, sizeof p, "rm -rf '%s'", T);
    if (system(p)) { /* left behind */ }
    printf("backup-disk: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
