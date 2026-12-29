/* backup_odd_test.c — a destination that isn't as the engine left it (src/backup/engine.c, "our own folders on a destination").
 *
 *   - links: LordOS-Backups, the machine's folder, a backup, an interrupted one. Whoever has the disk can make them, and they can
 *     lead to the home itself: nothing is read, written, listed or deleted where they go;
 *   - the folder is moved and a link put in its place in the middle of a copy: what is copied goes where it began;
 *   - names: a folder 9999-12-31-235959 (or on no day there is) isn't a backup; a backup of a day to come is one, and neither it
 *     nor the ones made after it are lost;
 *   - the disk says at the end that something wasn't written: not a backup, the old ones stay and it isn't linked from;
 *   - two at once on one folder: the second doesn't touch it. What one left when it was killed isn't a lock for ever;
 *   - what is left in the clear before a folder is encrypted. */
#pragma GCC diagnostic ignored "-Wformat-truncation"
#include "backup/engine.h"
#include "backup/crypt.h"
#include "errcode.h"
#include "fsops.h"

#include <dirent.h>
#include <fcntl.h>
#include <ftw.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

static char T[1024], H[1100], D[1100], M[1300];
static time_t clock_ = 1798000000;
static int fail_all, fail_dir;              /* what syncfs and fsync answer */
int __real_syncfs(int fd);
int __wrap_syncfs(int fd);
int __wrap_syncfs(int fd) { if (fail_all) { errno = fail_all; return -1; } return __real_syncfs(fd); }
int __real_fsync(int fd);
int __wrap_fsync(int fd);
int __wrap_fsync(int fd) { if (fail_dir) { errno = fail_dir; return -1; } return __real_fsync(fd); }

static int rm_cb(const char *p, const struct stat *st, int flag, struct FTW *f) { (void)st; (void)flag; (void)f; return remove(p); }
__attribute__((format(printf, 1, 2)))
static int sh(const char *fmt, ...) {
    char c[8192], full[9000];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(c, sizeof c, fmt, ap);
    va_end(ap);
    snprintf(full, sizeof full, "cd '%s' && H='%s' && M='%s' && { %s; }", T, H, M, c);
    return system(full);
}
static void must(int bad, const char *what) { if (bad) { fprintf(stderr, "%s: %s\n", what, strerror(errno)); exit(2); } }

/* a home with a few files and a disk, without anything of ours yet */
static void fresh(void) {
    nftw(T, rm_cb, 32, FTW_DEPTH | FTW_PHYS);
    must(mkdir(T, 0700), T);
    must(sh("mkdir -p '%s/Docs/deep' '%s' other && echo one > \"$H/Docs/a\" && echo two > \"$H/Docs/deep/b\" && echo top > \"$H/c\" && echo hers > other/hers", H, D), "home");
}
static BkRun run_of(void) { return (BkRun){ .home = H, .machine = M, .min_free = 1 }; }
static int go(BkRun *r) { clock_ += 5; return bk_snapshot(r, clock_); }
static int good(void) { BkRun r = run_of(); int x = go(&r); if (x) fprintf(stderr, "  %d %s\n", x, r.error); return !x; }
static int count(void) { char ids[64][BK_ID_LEN]; return bk_list(M, ids, 64); }
/* everything there is under T/dir, its inodes, dates and links */
static char *tree(const char *dir) {
    char c[2400];
    snprintf(c, sizeof c, "cd '%s/%s' && find . -printf '%%p %%i %%n %%s %%T@ %%l\\n' | sort", T, dir);
    char *o = calloc(1, 1 << 18);
    FILE *f = popen(c, "r");
    must(!f || !o, "find");
    size_t n = fread(o, 1, (1 << 18) - 1, f);
    must(pclose(f) || !n, "find");
    return o;
}

/* what everything does with a machine folder that is a link, or is in one */
static void refused(const char *what) {
    char *home = tree("home"), *other = tree("other");
    BkRun r = run_of();
    CHECK(go(&r) == -1 && lerr_has(r.error, "backup.folderIsLink") && !r.id[0], "%s: %s", what, r.error);
    CHECK(!count(), "%s: nothing is listed", what);
    CHECK(!bk_prune(M, clock_ + 400 * 86400, UINT64_MAX), "%s: nor thinned", what);
    CHECK(bk_delete(M, "2026-01-01-000000"), "%s: nor deleted", what);
    BkRestore o = { 0 };
    CHECK(bk_restore(M, "2026-01-01-000000", "", H, 1, " (r)", &o) == -1 && lerr_has(o.error, "backup.noSuchBackup"), "%s: nor restored: %s", what, o.error);
    BkCheck c = { .machine = M };
    bk_check(&c);
    CHECK(!c.files && !c.nbackups, "%s: nor looked at", what);
    CHECK(bk_drop_partial(M) == -1, "%s: nor cleaned", what);
    char *h2 = tree("home"), *o2 = tree("other");
    CHECK(!strcmp(home, h2), "%s: the home is as it was:\n%s---\n%s", what, home, h2);
    CHECK(!strcmp(other, o2), "%s: and the other folder:\n%s---\n%s", what, other, o2);
    free(home); free(other); free(h2); free(o2);
}
static void test_folder_links(void) {
    static const struct { const char *what, *how; } v[] = {
        { "the machine's folder, to the home", "mkdir -p \"$H/Docs/2026-01-01-000000\" disk/LordOS-Backups && ln -s \"$H/Docs\" \"$M\"" },
        { "to another folder", "mkdir -p other/2026-01-01-000000 other/.inprogress-2026-01-01-000001 other/.deleting-x other/.resume-2026-01-01-000002 disk/LordOS-Backups && ln -s ../../other \"$M\"" },
        { "to nothing", "mkdir disk/LordOS-Backups && ln -s ../../gone \"$M\"" },
        { "to itself", "mkdir disk/LordOS-Backups && ln -s host-ana \"$M\"" },
        { "LordOS-Backups", "mkdir -p other/host-ana/2026-01-01-000000 && ln -s ../other disk/LordOS-Backups" },
        { "LordOS-Backups to nothing", "ln -s ../gone disk/LordOS-Backups" },
        { "both", "mkdir -p other/2026-01-01-000000 && ln -s ../other disk/LordOS-Backups && ln -s . other/host-ana" },
    };
    for (size_t i = 0; i < sizeof v / sizeof *v; i++) {
        fresh();
        must(sh("%s", v[i].how), v[i].how);
        refused(v[i].what);
        CHECK(!sh("[ ! -e gone ]"), "%s: nothing is made", v[i].what);
    }
    /* above ours is the person's: a place that is chosen by a link is followed, as always. One that isn't there isn't made */
    fresh();
    must(sh("mv disk real && ln -s real disk"), "link");
    CHECK(good() && good() && count() == 2 && !sh("[ -d real/LordOS-Backups/host-ana ]"), "the place itself may be a link");
    fresh();
    must(rmdir(D), D);
    BkRun r = run_of();
    CHECK(go(&r) == -1 && lerr_has(r.error, "backup.createFailed") && !sh("[ ! -e disk ]"), "a disk that isn't there isn't made: %s", r.error);
}

/* links inside the machine's folder */
static void test_inner_links(void) {
    fresh();
    CHECK(good(), "one");
    must(sh("mkdir other/Docs && cp -p \"$H/Docs/a\" other/Docs/a && ln -s ../../../other \"$M/2026-12-31-000000\" && ln -s \"$H\" \"$M/.inprogress-2026-12-30-000000\"; ln -s \"$H\" \"$M/.resume-2026-12-30-000001\";"
            "ln -s ../../../other \"$M/.deleting-2026-12-30-000002\"; ln -s \"$H\" \"$M/.inprogress-2026-12-30-000003\""), "links");
    char *home = tree("home"), *other = tree("other");
    CHECK(count() == 1, "a link isn't a backup: %d", count());
    BkRestore o = { 0 };
    CHECK(bk_restore(M, "2026-12-31-000000", "Docs", H, 1, " (r)", &o) == -1 && lerr_has(o.error, "backup.noSuchBackup"), "restored: %s", o.error);
    char folder[PATH_MAX] = "";
    const char *one[] = { "Docs" };
    uint8_t zero[BKC_KEY] = { 0 };
    BkRestore q = { .key = zero };
    CHECK(bk_recover(M, "2026-12-31-000000", one, 1, H, &q, folder, sizeof folder) == -1 && lerr_has(q.error, "backup.noSuchBackup") && !folder[0], "recovered: %s", q.error);
    BkRun r = run_of();
    CHECK(!go(&r) && r.linked == 3 && !r.copied, "linked from the last real one: %s, %d linked, %d copied", r.error, (int)r.linked, (int)r.copied);
    char *h2 = tree("home"), *o2 = tree("other");
    CHECK(!strcmp(home, h2), "no file of the home is in the backup (a second name of the same file), nor deleted:\n%s---\n%s", home, h2);
    CHECK(!strcmp(other, o2), "nor of the other folder:\n%s---\n%s", other, o2);
    CHECK(!sh("[ -z \"$(find \"$M\" -maxdepth 1 -name '.*-*')\" ]"), "and those links are gone");
    CHECK(!bk_delete(M, "2026-12-31-000000") && !sh("[ -e other/hers ] && [ ! -L \"$M/2026-12-31-000000\" ]"), "deleted: the link, not where it goes");
    free(home); free(other); free(h2); free(o2);
}

/* the folder is moved in the middle, and a link to the home put in its place */
static int swapped;
static int swap_it(BkRun *r) {
    if (r->files == 1 && !swapped++) must(sh("mv \"$M\" moved && ln -s \"$H\" \"$M\""), "swap");
    return 0;
}
static void test_swapped(void) {
    fresh();
    CHECK(good(), "one");
    must(sh("echo new > \"$H/Docs/n\""), "new");
    char *home = tree("home");
    BkRun r = run_of();
    r.checkpoint = swap_it;
    int x = go(&r);
    char *h2 = tree("home");
    CHECK(swapped && !x && !strcmp(home, h2), "%d %s: nothing is written in the home:\n%s---\n%s", x, r.error, home, h2);
    CHECK(!sh("[ \"$(ls moved | wc -l)\" = 2 ] && [ -e moved/%s/Docs/n ]", r.id), "it is all where it began");
    free(home); free(h2);
}

/* names that aren't of a backup, and backups of a day to come */
static void test_names(void) {
    static const char *const no[] = { "9999-12-31-235959", "3001-01-01-000000", "2026-02-30-000000", "2026-13-01-000000", "2026-00-10-000000", "2026-01-01-240000", "2026-01-01-006000", "1969-12-31-235959", "0000-00-00-000000" };
    fresh();
    CHECK(good(), "one");
    for (size_t i = 0; i < sizeof no / sizeof *no; i++) {
        CHECK(!bk_id_valid(no[i]), "%s", no[i]);
        must(sh("mkdir -p \"$M/%s/x\" \"$M/.inprogress-%s/x\"", no[i], no[i]), no[i]);
    }
    CHECK(count() == 1, "%d", count());
    double t = (double)clock();
    CHECK(good() && good(), "and more");
    CHECK((clock() - t) / CLOCKS_PER_SEC < 5, "at once");
    CHECK(count() == 3, "%d", count());
    bk_prune(M, clock_ + 100 * 86400, UINT64_MAX);
    for (size_t i = 0; i < sizeof no / sizeof *no; i++) CHECK(!sh("[ -d \"$M/%s/x\" ]", no[i]), "%s isn't ours to delete", no[i]);

    /* made when the clock was a year, or a thousand, ahead */
    static const char *const ahead[] = { "2027-12-31-235959", "2999-12-31-235959", "3000-12-31-235958" };
    for (size_t i = 0; i < sizeof ahead / sizeof *ahead; i++) {
        fresh();
        CHECK(good(), "one");
        must(sh("cp -al \"$M\"/2* \"$M/%s\"", ahead[i]), ahead[i]);
        t = (double)clock();
        BkRun r = run_of();
        CHECK(!go(&r) && strcmp(r.id, ahead[i]) > 0 && bk_id_valid(r.id) && r.linked == 3, "%s: %s %s", ahead[i], r.id, r.error);
        CHECK((clock() - t) / CLOCKS_PER_SEC < 5, "%s: at once", ahead[i]);
        CHECK(count() == 3, "%s: %d", ahead[i], count());
        must(sh("echo %zu > \"$H/later\"", i), "later");
        BkRun r2 = run_of();
        clock_ += 40L * 86400;
        if (i < 2) CHECK(!go(&r2) && strcmp(r2.id, r.id) > 0 && r2.copied == 1, "%s: the next one: %s %s", ahead[i], r2.id, r2.error);
        else {
            /* no name is left after the last second there is: that one is passed over, not waited for */
            CHECK(!go(&r2) && r2.copied == 1 && bk_id_valid(r2.id), "%s: the next one: %s %s", ahead[i], r2.id, r2.error);
        }
        char id[BK_ID_LEN];
        snprintf(id, sizeof id, "%s", r2.id);
        bk_prune(M, clock_, 0);
        CHECK(!sh("[ -e \"$M/%s/later\" ] && [ -d \"$M/%s\" ]", id, ahead[i]), "%s: neither it nor the new one is thinned out", ahead[i]);
        if (i == 2) continue;
        bk_prune(M, clock_, UINT64_MAX);
        CHECK(!sh("[ -e \"$M/%s/later\" ]", id), "%s: without room the last one made is what stays", ahead[i]);
    }
}

/* the disk says that something wasn't written */
static void test_not_written(void) {
    static const int errs[] = { EIO, ENOSPC, EDQUOT };
    for (size_t i = 0; i < 3; i++) {
        fresh();
        CHECK(good(), "one");
        must(sh("echo new > \"$H/n\""), "new");
        BkRun r = run_of();
        fail_all = errs[i];
        clock_ += 100L * 86400;
        CHECK(go(&r) == -1 && lerr_has(r.error, "backup.snapshotFailed") && strstr(r.error, i ? i == 1 ? "ENOSPC" : "EDQUOT" : "EIO") && !r.id[0], "said to be made: %s %s", r.id, r.error);
        fail_all = 0;
        CHECK(count() == 1 && !sh("[ -z \"$(find \"$M\" -maxdepth 1 -name '.*-*')\" ]"), "it isn't one, nor is it linked from the next time");
        BkRun r2 = run_of();
        CHECK(!go(&r2) && r2.copied == 1 && r2.linked == 3, "the next one copies it again: %d, %d", (int)r2.copied, (int)r2.linked);
    }
    fresh();
    for (int i = 0; i < 3; i++) CHECK(good(), "%d", i);
    BkRun r = run_of();
    clock_ += 100L * 86400;
    fail_dir = EIO;
    CHECK(go(&r) == -1 && lerr_has(r.error, "backup.snapshotFailed"), "its name: %s", r.error);
    fail_dir = 0;
    CHECK(count() >= 3, "and no old one is thinned out: %d", count());
    /* a file system without it is as it was */
    fail_all = fail_dir = EINVAL;
    CHECK(good(), "one that can't tell");
    fail_all = fail_dir = 0;
    /* a restore says it too */
    char ids[64][BK_ID_LEN];
    int n = bk_list(M, ids, 64);
    must(sh("rm -r \"$H/Docs\""), "rm");
    BkRestore o = { 0 };
    fail_all = EIO;
    bk_restore(M, ids[n - 1], "Docs", H, 0, " (r)", &o);
    CHECK(o.files == 2 && o.errors == 1, "restored without a word: %d files, %d errors", (int)o.files, (int)o.errors);
    fail_all = 0;
}

/* two at once, as two sessions of the same person: the second does nothing, and says why */
static int other_rc = -9;
static int second(BkRun *r) {
    (void)r;
    if (other_rc != -9) return 0;
    char *was = tree("disk");
    pid_t p = fork();
    if (!p) { BkRun q = run_of(); int x = bk_snapshot(&q, clock_ + 50); _exit(x == -1 && lerr_has(q.error, "backup.destBusy") ? 0 : 1); }
    waitpid(p, &other_rc, 0);
    char *now = tree("disk");
    CHECK(!strcmp(was, now), "it touched it:\n%s---\n%s", was, now);
    free(was); free(now);
    return 0;
}
static int die(BkRun *r) { if (r->files) kill(getpid(), SIGKILL); return 0; }
static void test_two(void) {
    fresh();
    CHECK(good(), "one");
    BkRun r = run_of();
    r.checkpoint = second;
    CHECK(!go(&r) && !other_rc && count() == 2, "%s, the other %d", r.error, other_rc);
    /* the caller's own descriptor has it before and after */
    char at[BK_AT], at2[BK_AT];
    int fd = bk_open(M, 0, at), fd2 = bk_open(M, 0, at2);
    CHECK(fd >= 0 && !bk_lock(fd) && fd2 >= 0 && bk_lock(fd2) == -1, "one of two");
    BkRun q = run_of();
    q.machine = at;
    CHECK(!go(&q), "with the lock it was given: %s", q.error);
    close(fd2);
    fd2 = bk_open(M, 0, at2);
    CHECK(bk_lock(fd2) == -1, "and it still has it when it ends");
    close(fd);
    CHECK(!bk_lock(fd2), "gone with its descriptor");
    close(fd2);
    /* one that is killed leaves no lock, and the next one goes on */
    clock_ += 10;
    pid_t p = fork();
    if (!p) { BkRun k = run_of(); k.checkpoint = die; bk_snapshot(&k, clock_); _exit(0); }
    int st = 0;
    waitpid(p, &st, 0);
    CHECK(WIFSIGNALED(st) && good() && count() == 4, "killed: %x, %d", st, count());
}

static void test_partial(void) {
    fresh();
    CHECK(good(), "one");
    must(sh("mkdir -p \"$M/.inprogress-2026-01-01-000000/a\" \"$M/.resume-2026-01-01-000001/a\" \"$M/.deleting-2026-01-01-000002\"; echo x > \"$M/.inprogress-2026-01-01-000000/a/x\"; chmod 500 \"$M/.inprogress-2026-01-01-000000/a\"; ln -s \"$H\" \"$M/.resume-l\"; echo mine > \"$M/.other\""), "left");
    char *home = tree("home");
    CHECK(!bk_drop_partial(M) && count() == 1 && !sh("[ \"$(ls -A \"$M\" | wc -l)\" = 2 ] && [ -e \"$M/.other\" ]"), "only what interrupted runs left");
    char *h2 = tree("home");
    CHECK(!strcmp(home, h2), "%s---\n%s", home, h2);
    free(home); free(h2);
}

/* the last one that has something as it was stays, whatever else goes */
static void test_keep(void) {
    fresh();
    must(sh("mkdir \"$H/Pics\"; echo p > \"$H/Pics/p\"; ln -s Docs \"$H/l\""), "pics");
    CHECK(good() && good(), "two");
    char ids[64][BK_ID_LEN];
    bk_list(M, ids, 64);
    CHECK(bk_last_as(M, "Pics") == 1 && bk_last_as(M, "Pics/p") == 1 && bk_last_as(M, "l") == 2 && !bk_last_as(M, "l/a") && !bk_last_as(M, "none") && bk_last_as(M, "") == 1, "what they are");
    must(sh("rm -r \"$H/Pics\"; ln -s ../other \"$H/Pics\""), "link");
    for (int i = 0; i < 12; i++) { clock_ += 10 * 86400; CHECK(good(), "%d", i); must(sh("rm -rf \"$M\"/%s", "9*"), ""); }
    /* (go() thins without knowing: what is left of the two is one, the newest of its week) */
    CHECK(!sh("[ -e \"$M/%s/Pics/p\" ]", ids[1]) && bk_last_as(M, "Pics") == 2, "the newest has the link");
    const char *const stay[] = { "Pics", "none" };
    bk_thin(M, clock_, UINT64_MAX, stay, 2, NULL);
    CHECK(count() == 2 && !sh("[ -e \"$M/%s/Pics/p\" ]", ids[1]), "the newest, and the last with the photos: %d", count());
    bk_thin(M, clock_ + 1000L * 86400, UINT64_MAX, stay, 2, NULL);
    CHECK(count() == 2, "always");
    bk_thin(M, clock_, UINT64_MAX, NULL, 0, NULL);
    CHECK(count() == 1, "and without asking for it, as always");
}

int main(void) {
    const char *base = getenv("TMPDIR");
    char t[900];
    snprintf(t, sizeof t, "%s/bkodd-XXXXXX", base && base[0] ? base : "/tmp");
    if (!mkdtemp(t) || !realpath(t, T)) { perror(t); return 2; }
    snprintf(H, sizeof H, "%s/home", T);
    snprintf(D, sizeof D, "%s/disk", T);
    snprintf(M, sizeof M, "%s/LordOS-Backups/host-ana", D);
    setenv("HOME", H, 1);
    fsops_init(H, "nobody");
    test_folder_links();
    test_inner_links();
    test_swapped();
    test_names();
    test_not_written();
    test_two();
    test_partial();
    test_keep();
    nftw(T, rm_cb, 32, FTW_DEPTH | FTW_PHYS);
    printf("backup-odd: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
