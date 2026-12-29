/* fsops_test.c — test of fsops.c on a temporary home folder: roots and protected
 * folders, copy (recursive, links, permissions), move, Trash (put, list, restore,
 * delete, empty), size, search and recents. */
#include "fsops.h"
#include "errcode.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sched.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include "timescale.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static char H[128];

static void put(const char *rel, const char *text) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s", H, rel);
    FILE *f = fopen(p, "w");
    if (f) { fputs(text, f); fclose(f); }
}
static int exists(const char *rel) { char p[512]; struct stat st; snprintf(p, sizeof p, "%s/%s", H, rel); return lstat(p, &st) == 0; }
static void path(char *out, const char *rel) { sprintf(out, "%s/%s", H, rel); }

static void wait_job(int id) {
    for (int k = 0; k < 400; k++) {
        for (int i = 0; i < FSJOB_MAX; i++) {
            const FsJob *j = fsjob_get(i);
            if (j && j->id == id && __atomic_load_n(&j->done, __ATOMIC_ACQUIRE)) {
                if (j->failed) fprintf(stderr, "tarea %d: %s\n", id, j->error);
                CHECK(!j->failed);
                fsjob_forget(id);
                return;
            }
        }
        usleep(5000);
    }
    CHECK(!"the task did not finish");
}

/* #243: a Cloud account may still list a file it has just deleted, so the moved folder's rmdir reads ENOTEMPTY */
extern int (*fsops_test_rmdir)(const char *);
static char busy_dir[512];
static int busy_left, busy_calls;
static int busy_rmdir(const char *p) {
    if (!strcmp(p, busy_dir)) { busy_calls++; if (busy_left != 0) { if (busy_left > 0) busy_left--; errno = ENOTEMPTY; return -1; } }
    return rmdir(p);
}
/* a job's end: 1 = done, 0 = failed (its error in err), -1 = not done within ms */
static int job_end(int id, int ms, char *err, size_t n) {
    for (int k = 0; k < ms / 5; k++) {
        for (int i = 0; i < FSJOB_MAX; i++) {
            const FsJob *j = fsjob_get(i);
            if (j && j->id == id && __atomic_load_n(&j->done, __ATOMIC_ACQUIRE)) {
                int ok = !j->failed;
                snprintf(err, n, "%.*s", (int)n - 1, j->error);
                fsjob_forget(id);
                return ok;
            }
        }
        usleep(5000);
    }
    return -1;
}
static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + t.tv_nsec / 1e9; }
static void test_move_busy_folder(void) {
    /* a cross-disk move (a tmpfs to the test home) whose source folder reads ENOTEMPTY once, then for good */
    char src[512], dst[512], err[256], f[600];
    snprintf(src, sizeof src, "/dev/shm/fsops-busy-%d", (int)getpid());
    struct stat a, b;
    mkdir(src, 0700);
    if (lstat(src, &a) || lstat(H, &b) || a.st_dev == b.st_dev) { printf("fsops-test: busy-folder move skipped: needs /dev/shm on its own file system\n"); rmdir(src); return; }
    snprintf(f, sizeof f, "%s/check.bin", src);
    FILE *o = fopen(f, "w");
    if (o) { fputs("1234", o); fclose(o); }
    snprintf(dst, sizeof dst, "%s/check-scratch", H);
    snprintf(busy_dir, sizeof busy_dir, "%s", src);
    fsops_test_rmdir = busy_rmdir;
    busy_left = 1; busy_calls = 0;
    int id = fsjob_start(src, dst, 1, err, sizeof err);
    CHECK(id > 0);
    int r = job_end(id, 6000, err, sizeof err);
    if (r != 1) fprintf(stderr, "busy move: %d %s\n", r, err);
    CHECK(r == 1);                                   /* tried again: the move ends well (#243) */
    CHECK(busy_calls == 2);
    CHECK(lstat(src, &a) && errno == ENOENT);
    CHECK(exists("check-scratch/check.bin"));
    /* a folder that stays full: the move fails as before, after a bounded wait, and nothing else is touched */
    mkdir(src, 0700);
    o = fopen(f, "w");
    if (o) { fputs("1234", o); fclose(o); }
    snprintf(dst, sizeof dst, "%s/check-scratch2", H);
    busy_left = -1; busy_calls = 0;
    double t0 = now_s();
    id = fsjob_start(src, dst, 1, err, sizeof err);
    CHECK(id > 0);
    r = job_end(id, 9000, err, sizeof err);
    double took = now_s() - t0;
    CHECK(r == 0 && !strncmp(err, "fs.moveRemoveFailed", 19));
    CHECK(took < 5 + 0.5 * test_time_scale());       /* at most ~5 s in all */
    CHECK(busy_calls >= 2 && busy_calls <= 8);
    CHECK(!lstat(src, &a) && S_ISDIR(a.st_mode));    /* the folder itself is left, only rmdir was tried again */
    fsops_test_rmdir = rmdir;
    rmdir(src);
    /* the Trash never waits (it runs on the interface's thread): a refusal there is immediate */
}

static int trash_n;
static char trash_id[1024];
static void count_cb(void *ud, const char *id, const char *name, const char *orig, const char *date, int dir, double size) {
    (void)ud; (void)name; (void)date; (void)dir; (void)size;
    trash_n++;
    snprintf(trash_id, sizeof trash_id, "%s", id);
    CHECK(orig[0] == '/');
}
static void plain_cb(void *ud, const char *id, const char *name, const char *orig, const char *date, int dir, double size) {
    (void)ud; (void)id; (void)name; (void)orig; (void)date; (void)dir; (void)size;
    trash_n++;
}
static int hits;
static void hit_cb(void *ud, const char *p, int dir, double size, double mtime) { (void)ud; (void)p; (void)dir; (void)size; (void)mtime; hits++; }

/* #85: a cloud or network mount inside a listed folder is listed as a folder without a stat of its root (which waits for
 * the server). Needs such a mount on this machine (the first fuse.*, cifs or nfs one whose parent can be read). */
typedef struct { const char *want; int seen, dir; double mtime; } MountSeen;
static void mount_cb(void *ud, const FsEntry *e) { MountSeen *m = ud; if (!strcmp(e->name, m->want)) { m->seen = 1; m->dir = e->dir; m->mtime = e->mtime; } }
static void test_remote_child(void) {
    FILE *f = fopen("/proc/self/mounts", "re");
    char line[4096], dev[1024], mnt[2048], ty[64], found[2048] = "";
    while (f && !found[0] && fgets(line, sizeof line, f))
        if (sscanf(line, "%1023s %2047s %63s", dev, mnt, ty) == 3 && (!strncmp(ty, "fuse.", 5) || !strcmp(ty, "cifs") || !strncmp(ty, "nfs", 3)) &&
            !strchr(mnt, '\\') && strrchr(mnt, '/') != mnt) snprintf(found, sizeof found, "%s", mnt);
    if (f) fclose(f);
    if (!found[0]) { printf("fsops-test: remote mount listing skipped: needs a fuse, cifs or nfs mount\n"); return; }
    char *slash = strrchr(found, '/');
    *slash = 0;
    MountSeen m = { slash + 1, 0, 0, -1 };
    CHECK(fsops_list(found, 100000, mount_cb, &m) >= 0);
    CHECK(m.seen && m.dir && m.mtime == 0);        /* a folder, not stat'ed: no time */
}

/* #208: the mount that holds a path, from a mounts file: the longest mount point wins, "\040" is a space, and only
 * rclone's own FUSE mount is a Cloud folder (Backup refuses it) */
static void test_mount_type(void) {
    char mf[128], ty[64];
    snprintf(mf, sizeof mf, "/tmp/fsops-mounts-%d", (int)getpid());
    FILE *f = fopen(mf, "w");
    if (!f) { CHECK(0); return; }
    fputs("/dev/sda2 / ext4 rw,relatime 0 0\n"
          "Work: /home/ana/Cloud/Work fuse.rclone rw,nosuid,nodev 0 0\n"
          "My\\040Drive: /home/ana/Cloud/My\\040Drive fuse.rclone rw 0 0\n"
          "//nas/share /home/ana/nas cifs rw 0 0\n"
          "/dev/sdb1 /media/ana/USB fuseblk rw 0 0\n"
          "pool /home/ana/pool fuse.mergerfs rw 0 0\n"
          "/dev/sdc1 /home/ana/Cloud/Work/inner ext4 rw 0 0\n", f);
    fclose(f);
    CHECK(!fsops_mount_type_in(mf, "/home/ana/Cloud/Work/Backups", ty, sizeof ty) && !strcmp(ty, "fuse.rclone") && fsops_cloud_type(ty));
    CHECK(!fsops_mount_type_in(mf, "/home/ana/Cloud/Work", ty, sizeof ty) && fsops_cloud_type(ty));
    CHECK(!fsops_mount_type_in(mf, "/home/ana/Cloud/My Drive/x", ty, sizeof ty) && fsops_cloud_type(ty));
    CHECK(!fsops_mount_type_in(mf, "/home/ana/Cloud/Workshop", ty, sizeof ty) && !strcmp(ty, "ext4") && !fsops_cloud_type(ty));
    CHECK(!fsops_mount_type_in(mf, "/home/ana/Cloud/Work/inner/b", ty, sizeof ty) && !strcmp(ty, "ext4"));   /* a disk inside it */
    CHECK(!fsops_mount_type_in(mf, "/home/ana/nas/b", ty, sizeof ty) && !strcmp(ty, "cifs") && !fsops_cloud_type(ty));
    CHECK(!fsops_mount_type_in(mf, "/media/ana/USB", ty, sizeof ty) && !strcmp(ty, "fuseblk") && !fsops_cloud_type(ty));
    CHECK(!fsops_mount_type_in(mf, "/home/ana/pool/a", ty, sizeof ty) && !fsops_cloud_type(ty));            /* a local FUSE pool */
    CHECK(!fsops_mount_type_in(mf, "/home/ana/Documents", ty, sizeof ty) && !strcmp(ty, "ext4"));
    CHECK(!fsops_cloud_type(NULL) && !fsops_cloud_type("") && !fsops_cloud_type("fuse.rclone2"));
    unlink(mf);
    CHECK(fsops_mount_type_in(mf, "/x", ty, sizeof ty) == -1 && !ty[0]);
    CHECK(!fsops_cloud_path("/tmp") && !fsops_cloud_path("/"));                    /* this machine's own tree */
}


/* a file from a Machines guest (6.21): stat shows it, a copy keeps its marks, what comes out of a marked archive is marked,
 * and an unmarked source marks nothing (needs a file system with user xattrs: /tmp's tmpfs has them) */
static void test_marks(void) {
    char d[64], src[96], plain[96], out[96], sub[128], f1[160], f2[160], lnk[160];
    snprintf(d, sizeof d, "/tmp/fsops-marks-%d", (int)getpid());
    mkdir(d, 0700);
    snprintf(src, sizeof src, "%s/a.zip", d);
    snprintf(plain, sizeof plain, "%s/b.zip", d);
    snprintf(out, sizeof out, "%s/out", d);
    snprintf(sub, sizeof sub, "%s/out/sub", d);
    snprintf(f1, sizeof f1, "%s/out/run.sh", d);
    snprintf(f2, sizeof f2, "%s/out/sub/setup.deb", d);
    snprintf(lnk, sizeof lnk, "%s/out/link", d);
    int fd = open(src, O_CREAT | O_WRONLY, 0600); if (fd >= 0) close(fd);
    fd = open(plain, O_CREAT | O_WRONLY, 0600); if (fd >= 0) close(fd);
    if (setxattr(src, "user.lordos.quarantine", "1", 1, 0)) { printf("fsops-test: no user xattrs on /tmp: marks skipped\n"); return; }
    setxattr(src, "user.lordos.from", "Win VM", 6, 0);
    FsStat s;
    CHECK(!fsops_stat(src, 1, &s) && s.quarantine && !strcmp(s.from, "Win VM"));
    CHECK(!fsops_stat(plain, 1, &s) && !s.quarantine && !s.from[0]);
    setxattr(plain, "user.lordos.quarantine", "1", 1, 0);
    setxattr(plain, "user.lordos.from", "a\nb", 3, 0);
    CHECK(!fsops_stat(plain, 1, &s) && s.quarantine && !s.from[0]);          /* not plain text: not shown */
    removexattr(plain, "user.lordos.quarantine"); removexattr(plain, "user.lordos.from");
    mkdir(out, 0755); mkdir(sub, 0755);
    fd = open(f1, O_CREAT | O_WRONLY, 0755); if (fd >= 0) close(fd);
    fd = open(f2, O_CREAT | O_WRONLY, 0644); if (fd >= 0) close(fd);
    CHECK(!symlink("/etc/hostname", lnk));
    int from = open(plain, O_RDONLY), dir = open(out, O_RDONLY | O_DIRECTORY);
    FsMarks m;
    CHECK(!fsops_marks_read(from, &m) && !fsops_marks_set(dir, &m) && getxattr(f1, "user.lordos.quarantine", NULL, 0) < 0);
    close(from); from = open(src, O_RDONLY);
    CHECK(fsops_marks_read(from, &m) == 1 && !fsops_marks_set(dir, &m) && getxattr(out, "user.lordos.quarantine", NULL, 0) == 1);     /* out, sub, run.sh, setup.deb; never the link */
    if (geteuid()) {                                                        /* one that can't be: it says so */
        removexattr(f2, "user.lordos.quarantine"); chmod(f2, 0400);
        CHECK(fsops_marks_set(dir, &m) == -1);
        chmod(f2, 0644);
        CHECK(!fsops_marks_set(dir, &m));
    }
    char big[300]; memset(big, 'x', sizeof big);                            /* a mark with something else in it is still a mark */
    CHECK(!setxattr(src, "user.lordos.quarantine", big, sizeof big, 0) && fsops_marks_read(from, &m) == 1 && m.n[0] == 1);
    close(from); close(dir);
    char v[32];
    ssize_t n = getxattr(f2, "user.lordos.from", v, sizeof v);
    CHECK(n == 6 && !memcmp(v, "Win VM", 6) && getxattr(f1, "user.lordos.quarantine", NULL, 0) == 1 && getxattr(sub, "user.lordos.quarantine", NULL, 0) == 1);
    CHECK(getxattr("/etc/hostname", "user.lordos.quarantine", NULL, 0) < 0);
    /* a copy keeps them */
    int in = open(f2, O_RDONLY), o = open(plain, O_WRONLY);
    CHECK(in >= 0 && o >= 0 && !fsops_copy_marks(in, o) && getxattr(plain, "user.lordos.quarantine", NULL, 0) == 1);
    if (in >= 0) close(in);
    if (o >= 0) close(o);
    char cmd[128];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", d);
    CHECK(system(cmd) == 0);
}
/* ---- the copy engine (2026-12-20): reflink, copy_file_range, read/write, and small files in a pool ---- */
extern int (*fsops_test_clone)(int, int);
extern ssize_t (*fsops_test_cfr)(int, int, size_t);
extern int fsops_test_ways[3];
static int clone_err, cfr_err;
static int hook_clone_fail(int out, int in) { (void)out; (void)in; errno = clone_err; return -1; }
static ssize_t hook_cfr_fail(int in, int out, size_t n) { (void)in; (void)out; (void)n; errno = cfr_err; return -1; }
static int cfr_calls;
static ssize_t hook_cfr_partial(int in, int out, size_t n) {   /* some bytes, then a file system that gives up */
    if (cfr_calls++ == 0) return copy_file_range(in, NULL, out, NULL, n < 100003 ? n : 100003, 0);
    errno = EOPNOTSUPP;
    return -1;
}
static int hook_clone_fake(int out, int in) {                   /* a "reflink": the whole file at once */
    struct stat st;
    if (fstat(in, &st)) return -1;
    for (off_t left = st.st_size; left > 0;) {
        ssize_t r = copy_file_range(in, NULL, out, NULL, (size_t)left, 0);
        if (r <= 0) return -1;
        left -= r;
    }
    return 0;
}
static int cancel_id, cancel_after, hook_count;
static void cancel_now(void) {                                  /* the job may run before fsjob_start returns its id */
    int id;
    while (!(id = __atomic_load_n(&cancel_id, __ATOMIC_ACQUIRE))) usleep(100);
    fsjob_cancel(id);
}
static ssize_t hook_cfr_cancel(int in, int out, size_t n) {    /* the person presses Cancel after the first chunk */
    if (__atomic_fetch_add(&hook_count, 1, __ATOMIC_RELAXED) == cancel_after) cancel_now();
    return copy_file_range(in, NULL, out, NULL, n, 0);
}
static int hook_clone_cancel(int out, int in) {                 /* ... or in the middle of many small files */
    if (__atomic_fetch_add(&hook_count, 1, __ATOMIC_RELAXED) == cancel_after) cancel_now();
    (void)out; (void)in;
    errno = EOPNOTSUPP;
    return -1;
}

/* a job's end with its counters: 1 done, 0 failed, -1 not done */
static int job_end_counts(int id, int ms, char *err, size_t n, uint64_t *bytes, uint64_t *total, uint64_t *files) {
    for (int k = 0; k < ms / 5; k++) {
        for (int i = 0; i < FSJOB_MAX; i++) {
            const FsJob *j = fsjob_get(i);
            if (j && j->id == id && __atomic_load_n(&j->done, __ATOMIC_ACQUIRE)) {
                int ok = !j->failed;
                snprintf(err, n, "%.*s", (int)n - 1, j->error);
                *bytes = j->bytes; *total = j->total; *files = j->files;
                fsjob_forget(id);
                return ok;
            }
        }
        usleep(5000);
    }
    return -1;
}
static void fill(const char *p, size_t n, unsigned seed, mode_t mode) {
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) return;
    char buf[4096];
    for (size_t o = 0; o < n;) {
        for (size_t i = 0; i < sizeof buf; i++) buf[i] = (char)((seed = seed * 1103515245u + 12345u) >> 16);
        size_t k = n - o < sizeof buf ? n - o : sizeof buf;
        if (write(fd, buf, k) != (ssize_t)k) break;
        o += k;
    }
    close(fd);
    chmod(p, mode);
}
static int same_file(const char *a, const char *b) {
    struct stat sa, sb;
    if (lstat(a, &sa) || lstat(b, &sb) || sa.st_size != sb.st_size) return 0;
    if ((sa.st_mode & 07777) != (sb.st_mode & 07777) || sa.st_mtim.tv_sec != sb.st_mtim.tv_sec ||
        sa.st_mtim.tv_nsec != sb.st_mtim.tv_nsec) return 0;
    FILE *fa = fopen(a, "rb"), *fb = fopen(b, "rb");
    int ok = fa && fb;
    char x[8192], y[8192];
    while (ok) {
        size_t na = fread(x, 1, sizeof x, fa), nb = fread(y, 1, sizeof y, fb);
        if (na != nb || memcmp(x, y, na)) ok = 0;
        if (!na) break;
    }
    if (fa) fclose(fa);
    if (fb) fclose(fb);
    return ok;
}
static void tree_rm(const char *p) {   /* our own test folders only: chmod back what a test made read-only, then remove */
    struct stat st;
    if (lstat(p, &st)) return;
    if (!S_ISDIR(st.st_mode)) { unlink(p); return; }
    chmod(p, 0700);
    DIR *d = opendir(p);
    struct dirent *e;
    while (d && (e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char c[1024];
        snprintf(c, sizeof c, "%s/%s", p, e->d_name);
        tree_rm(c);
    }
    if (d) closedir(d);
    rmdir(p);
}
/* one file through the engine with the given hooks: the way it took (0 clone, 1 cfr, 2 read/write), -1 failed */
static int copy_one_way(const char *name, size_t size) {
    char s[600], d[600], err[256];
    uint64_t by, to, fi;
    snprintf(s, sizeof s, "%s/%s", H, name);
    snprintf(d, sizeof d, "%s/%s.copy", H, name);
    fill(s, size, (unsigned)size, 0640);
    struct timespec ts[2] = { { 1000000000, 123456789 }, { 1100000000, 987654321 } };
    utimensat(AT_FDCWD, s, ts, 0);
    int marked = !setxattr(s, "user.lordos.quarantine", "1", 1, 0);
    int w0[3]; memcpy(w0, fsops_test_ways, sizeof w0);
    int id = fsjob_start(s, d, 0, err, sizeof err);
    int r = id > 0 ? job_end_counts(id, 20000, err, sizeof err, &by, &to, &fi) : 0;
    int way = -1;
    if (r == 1) {
        for (int k = 0; k < 3; k++) if (fsops_test_ways[k] != w0[k]) way = k;
        CHECK(same_file(s, d));
        CHECK(by == size && to == size && fi == 1);
        if (marked) CHECK(getxattr(d, "user.lordos.quarantine", NULL, 0) == 1);
    } else fprintf(stderr, "copy_one_way %s: %d %s\n", name, r, err);
    unlink(s);
    unlink(d);
    return way;
}

static void test_copy_engine(void) {
    char a[600], b[600], c[700], err[256];
    uint64_t by, to, fi;
    int (*orig_clone)(int, int) = fsops_test_clone;
    ssize_t (*orig_cfr)(int, int, size_t) = fsops_test_cfr;

    /* each fallback: a file system without reflink, copy_file_range refused for each reason, and one giving up midway */
    const int fall[] = { EOPNOTSUPP, EXDEV, EINVAL, ENOTTY, ENOSYS };
    for (size_t k = 0; k < sizeof fall / sizeof *fall; k++) {
        clone_err = fall[k]; cfr_err = fall[k];
        fsops_test_clone = hook_clone_fail;
        fsops_test_cfr = orig_cfr;
        CHECK(copy_one_way("eng-cfr.bin", 3u << 20) == 1);       /* no reflink: the kernel copies */
        fsops_test_cfr = hook_cfr_fail;
        CHECK(copy_one_way("eng-rw.bin", (3u << 20) + 17) == 2); /* neither: read/write, same bytes */
    }
    fsops_test_clone = hook_clone_fail; clone_err = EOPNOTSUPP;
    fsops_test_cfr = hook_cfr_partial; cfr_calls = 0;
    CHECK(copy_one_way("eng-partial.bin", 1u << 20) == 2);       /* read/write goes on from where it stopped */
    CHECK(cfr_calls == 2);
    fsops_test_clone = hook_clone_fake;
    fsops_test_cfr = hook_cfr_fail; cfr_err = EIO;
    CHECK(copy_one_way("eng-clone.bin", 5u << 20) == 0);         /* a reflink: counted as the whole file */
    fsops_test_clone = hook_clone_fail; fsops_test_cfr = orig_cfr;
    CHECK(copy_one_way("eng-empty.bin", 0) == 2);                /* an empty file never asks for a reflink */
    fsops_test_clone = orig_clone;
    CHECK(copy_one_way("eng-real.bin", 2u << 20) >= 0);          /* whatever this file system offers */

    /* many small files in nested folders: the pool; contents, modes, dates, a read-only folder, a link, a big file */
    snprintf(a, sizeof a, "%s/eng-tree", H);
    snprintf(b, sizeof b, "%s/eng-tree-copy", H);
    mkdir(a, 0755);
    unsigned n = 0;
    uint64_t sum = 0;
    for (int i = 0; i < 12; i++) {
        snprintf(c, sizeof c, "%s/d%02d", a, i);
        mkdir(c, 0750);
        for (int k = 0; k < 6; k++) {
            snprintf(c, sizeof c, "%s/d%02d/s%d", a, i, k);
            mkdir(c, 0755);
            for (int f = 0; f < 40; f++) {
                snprintf(c, sizeof c, "%s/d%02d/s%d/f%02d", a, i, k, f);
                size_t sz = (size_t)((n * 7919u) % 20000u);
                fill(c, sz, n, f % 3 ? 0644 : 0600);
                struct timespec ts[2] = { { 1500000000 + n, 0 }, { 1600000000 + n, 1000 * n } };
                utimensat(AT_FDCWD, c, ts, 0);
                n++; sum += sz;
            }
        }
    }
    snprintf(c, sizeof c, "%s/big.bin", a);
    fill(c, (3u << 20) + 5, 99, 0644); n++; sum += (3u << 20) + 5;
    snprintf(c, sizeof c, "%s/link", a);
    symlink("big.bin", c); n++;
    snprintf(c, sizeof c, "%s/ro", a);
    mkdir(c, 0755);
    for (int f = 0; f < 30; f++) {
        char g[800];
        snprintf(g, sizeof g, "%s/ro/r%02d", a, f);
        fill(g, 100 + f, f, 0444); n++; sum += 100 + f;
    }
    chmod(c, 0555);
    struct timespec dts[2] = { { 1400000000, 0 }, { 1450000000, 5000 } };
    utimensat(AT_FDCWD, c, dts, 0);
    snprintf(c, sizeof c, "%s/d03", a);
    utimensat(AT_FDCWD, c, dts, 0);
    int id = fsjob_start(a, b, 0, err, sizeof err);
    CHECK(id > 0);
    int r = job_end_counts(id, 30000, err, sizeof err, &by, &to, &fi);
    if (r != 1) fprintf(stderr, "tree copy: %d %s\n", r, err);
    CHECK(r == 1);
    CHECK(by == sum && to == sum && fi == n);
    int bad = 0;
    for (int i = 0; i < 12; i++) for (int k = 0; k < 6; k++) for (int f = 0; f < 40; f++) {
        char x[800], y[800];
        snprintf(x, sizeof x, "%s/d%02d/s%d/f%02d", a, i, k, f);
        snprintf(y, sizeof y, "%s/d%02d/s%d/f%02d", b, i, k, f);
        if (!same_file(x, y)) bad++;
    }
    CHECK(bad == 0);
    struct stat st;
    snprintf(c, sizeof c, "%s/big.bin", b);
    char big[700];
    snprintf(big, sizeof big, "%s/big.bin", a);
    CHECK(same_file(big, c));
    snprintf(c, sizeof c, "%s/link", b);
    CHECK(!lstat(c, &st) && S_ISLNK(st.st_mode));
    snprintf(c, sizeof c, "%s/ro", b);
    CHECK(!lstat(c, &st) && (st.st_mode & 0777) == 0555 && st.st_mtim.tv_sec == 1450000000 && st.st_mtim.tv_nsec == 5000);
    snprintf(c, sizeof c, "%s/ro/r29", b);
    CHECK(!lstat(c, &st) && st.st_size == 129 && (st.st_mode & 0777) == 0444);
    snprintf(c, sizeof c, "%s/d03", b);
    CHECK(!lstat(c, &st) && (st.st_mode & 0777) == 0750 && st.st_mtim.tv_sec == 1450000000);
    tree_rm(b);

    /* one unreadable file among them: the copy fails, the half-done copy is removed, and the source is untouched */
    snprintf(c, sizeof c, "%s/d07/s3/f11", a);
    chmod(c, 0);
    id = fsjob_start(a, b, 0, err, sizeof err);
    CHECK(id > 0);
    r = job_end_counts(id, 30000, err, sizeof err, &by, &to, &fi);
    CHECK(r == 0 && strstr(err, "EACCES"));
    CHECK(lstat(b, &st) && errno == ENOENT);
    /* the same as a move across disks: nothing of the source is deleted */
    char shm[600];
    snprintf(shm, sizeof shm, "/dev/shm/fsops-eng-%d", (int)getpid());
    struct stat sa, sh;
    mkdir(shm, 0700);
    if (!lstat(shm, &sh) && !lstat(H, &sa) && sa.st_dev != sh.st_dev) {
        char mv[700];
        snprintf(mv, sizeof mv, "%s/moved", shm);
        id = fsjob_start(a, mv, 1, err, sizeof err);
        CHECK(id > 0);
        r = job_end_counts(id, 30000, err, sizeof err, &by, &to, &fi);
        CHECK(r == 0 && strstr(err, "EACCES"));
        CHECK(lstat(mv, &st) && errno == ENOENT);
        snprintf(c, sizeof c, "%s/d11/s5/f39", a);
        CHECK(!lstat(c, &st));
        snprintf(c, sizeof c, "%s/ro/r00", a);
        CHECK(!lstat(c, &st));
    } else printf("fsops-test: copy-engine move skipped: needs /dev/shm on its own file system\n");
    rmdir(shm);
    snprintf(c, sizeof c, "%s/d07/s3/f11", a);
    chmod(c, 0644);

    /* Cancel in the middle of many small files: stops, the copy is removed */
    fsops_test_clone = hook_clone_cancel;
    hook_count = 0; cancel_after = 300;
    __atomic_store_n(&cancel_id, 0, __ATOMIC_RELEASE);
    id = fsjob_start(a, b, 0, err, sizeof err);
    __atomic_store_n(&cancel_id, id, __ATOMIC_RELEASE);
    CHECK(id > 0);
    r = job_end_counts(id, 30000, err, sizeof err, &by, &to, &fi);
    CHECK(r == 0 && strstr(err, "ECANCELED"));
    CHECK(by < sum);
    CHECK(lstat(b, &st) && errno == ENOENT);
    fsops_test_clone = orig_clone;
    tree_rm(a);

    /* Cancel in the middle of one large file (after its first copy_file_range chunk) */
    snprintf(a, sizeof a, "%s/eng-large.bin", H);
    snprintf(b, sizeof b, "%s/eng-large.copy", H);
    fill(a, 40u << 20, 5, 0644);
    fsops_test_clone = hook_clone_fail; clone_err = EOPNOTSUPP;
    fsops_test_cfr = hook_cfr_cancel;
    hook_count = 0; cancel_after = 0;
    __atomic_store_n(&cancel_id, 0, __ATOMIC_RELEASE);
    id = fsjob_start(a, b, 0, err, sizeof err);
    __atomic_store_n(&cancel_id, id, __ATOMIC_RELEASE);
    CHECK(id > 0);
    r = job_end_counts(id, 30000, err, sizeof err, &by, &to, &fi);
    CHECK(r == 0 && strstr(err, "ECANCELED"));
    CHECK(by > 0 && by < (40u << 20));
    CHECK(lstat(b, &st) && errno == ENOENT);
    CHECK(!lstat(a, &st) && st.st_size == (off_t)(40u << 20));
    unlink(a);
    fsops_test_clone = orig_clone;
    fsops_test_cfr = orig_cfr;
}

/* ---- 2026-12-24: files with holes, room, FAT32's limit, a plugged-in disk's pace, what a stopped move leaves ---- */
extern int fsops_test_holes, fsops_test_fat32, fsops_test_slow, fsops_test_cloud;
static int waits_for_any(const char *real) { return real[0] == '/'; }
static double grows_by(const char *real) { (void)real; return 1ll << 30; }
extern int64_t fsops_test_free;
extern void (*fsops_test_begin)(void);
extern ssize_t (*fsops_test_write)(int, const void *, size_t);
typedef struct { off_t at, len; } Piece;
/* a file of `size` with data only at the pieces; the bytes of data the file system keeps for it */
static uint64_t make_sparse(const char *p, off_t size, const Piece *pc, int n) {
    unlink(p);
    int fd = open(p, O_RDWR | O_CREAT | O_EXCL, 0640);
    if (fd < 0) return 0;
    char buf[4096];
    for (int i = 0; i < n; i++) for (off_t o = 0; o < pc[i].len;) {
        for (size_t k = 0; k < sizeof buf; k++) buf[k] = (char)(1 + (o + (off_t)k * 7 + i) % 251);
        size_t w = pc[i].len - o < (off_t)sizeof buf ? (size_t)(pc[i].len - o) : sizeof buf;
        if (pwrite(fd, buf, w, pc[i].at + o) != (ssize_t)w) break;
        o += (off_t)w;
    }
    CHECK(!ftruncate(fd, size));
    uint64_t sum = 0;
    for (off_t at = 0, d; at < size && (d = lseek(fd, at, SEEK_DATA)) >= 0;) { off_t h = lseek(fd, d, SEEK_HOLE); sum += (uint64_t)(h - d); at = h; }
    close(fd);
    return sum;
}
static int full_after, full_calls;
static ssize_t hook_write_full(int fd, const void *b, size_t n) {      /* the disk fills up after full_after writes */
    if (full_calls++ < full_after) return write(fd, b, n);
    errno = ENOSPC;
    return -1;
}
static ssize_t hook_write_cancel(int fd, const void *b, size_t n) {    /* the person presses Cancel after some of it */
    if (full_calls++ == full_after) cancel_now();
    return write(fd, b, n);
}
static ssize_t hook_cfr_hold(int in, int out, size_t n) {              /* a copy that waits until it is let go */
    while (!__atomic_load_n(&cancel_id, __ATOMIC_ACQUIRE)) usleep(500);
    return copy_file_range(in, NULL, out, NULL, n, 0);
}
/* a folder Android's apps save in while it runs (fsops_set_pinned): it stays, what is in it doesn't have to */
static char pin_dir[760];
static int dir_pinned(const char *real) { return !strcmp(real, pin_dir); }
static void t_pinned(void) {
    char f[800], to[800], err[300] = "";
    struct stat st;
    snprintf(pin_dir, sizeof pin_dir, "%s/Pinned", H);
    snprintf(f, sizeof f, "%s/a.txt", pin_dir);
    CHECK(!mkdir(pin_dir, 0700));
    FILE *o = fopen(f, "w");
    if (o) { fputs("a", o); fclose(o); }
    fsops_set_pinned(dir_pinned);
    snprintf(to, sizeof to, "%s/Elsewhere", H);
    CHECK(fsops_rename(pin_dir, to, err, sizeof err) == -1 && strstr(err, "fs.androidUses"));
    CHECK(fsjob_start(pin_dir, to, 1, err, sizeof err) == -1 && strstr(err, "fs.androidUses"));
    CHECK(fstrash_put(pin_dir, err, sizeof err) == -1 && strstr(err, "fs.androidUses") && !lstat(pin_dir, &st));
    CHECK(fsops_drop(pin_dir) == -1 && errno == EBUSY && !lstat(f, &st));
    int id = fsjob_start(pin_dir, to, 0, err, sizeof err);                              /* copied, though */
    CHECK(id > 0 && job_end(id, 6000, err, sizeof err) == 1 && !lstat(to, &st));
    snprintf(to, sizeof to, "%s/b.txt", pin_dir);
    CHECK(!fsops_rename(f, to, err, sizeof err) && !unlink(to));                        /* and its files renamed */
    fsops_set_pinned(NULL);
    snprintf(to, sizeof to, "%s/Elsewhere", H);
    CHECK(!fsops_drop(to) && !fsops_rename(pin_dir, to, err, sizeof err) && !rmdir(to));
}
/* an open safe's file (fsops_set_in_use): neither moved nor copied, a copy of a disk in use may be broken */
static char used_file[760];
static int file_in_use(const char *real) { return !strcmp(real, used_file); }
static void t_in_use(void) {
    char dst[760], err[300] = "";
    struct stat st;
    snprintf(used_file, sizeof used_file, "%s/in-use.safe", H);
    snprintf(dst, sizeof dst, "%s/in-use-copy.safe", H);
    FILE *o = fopen(used_file, "w");
    if (o) { fputs("disk", o); fclose(o); }
    fsops_set_in_use(file_in_use);
    for (int move = 0; move < 2; move++) CHECK(fsjob_start(used_file, dst, move, err, sizeof err) == -1 && strstr(err, "EBUSY") && lstat(dst, &st));
    fsops_set_in_use(NULL);
    int id = fsjob_start(used_file, dst, 0, err, sizeof err);
    CHECK(id > 0 && job_end(id, 6000, err, sizeof err) == 1 && !lstat(dst, &st));        /* closed: copied as any file */
    unlink(used_file); unlink(dst);
}

/* a move's flush: what is there when it is asked for, and how it ends */
extern int (*fsops_test_syncfs)(int);
static char flush_src[700], flush_dst[700];
static int flush_mode, flush_calls, flush_whole, flush_said;            /* mode: 0 as it is, 1 the disk fails, 2 a cancel meanwhile */
static int hook_syncfs(int fd) {
    struct stat a, b;
    flush_calls++;
    flush_whole = !lstat(flush_src, &a) && !lstat(flush_dst, &b) && a.st_size == b.st_size;      /* both whole now */
    for (int i = 0; i < FSJOB_MAX; i++) { const FsJob *j = fsjob_get(i); if (j && !j->done) flush_said = __atomic_load_n(&j->flushing, __ATOMIC_ACQUIRE); }
    if (flush_mode == 1) { errno = EIO; return -1; }
    if (flush_mode == 2) cancel_now();
    return syncfs(fd);
}
static char begin_path[600];
static void hook_begin_taken(void) { mkdir(begin_path, 0755); strcat(begin_path, "/theirs"); fill(begin_path, 10, 1, 0644); }

static void test_copy_sparse(void) {
    char s[600], d[600], err[1200];
    uint64_t by, to, fi;
    struct stat a, b;
    int (*orig_clone)(int, int) = fsops_test_clone;
    ssize_t (*orig_cfr)(int, int, size_t) = fsops_test_cfr;
    snprintf(s, sizeof s, "%s/holes.img", H);
    snprintf(d, sizeof d, "%s/holes.copy", H);
    static const struct { const char *what; off_t size; int n; Piece p[4]; } L[] = {
        { "hole first", 6 << 20, 1, { { 5 << 20, 1 << 20 } } },
        { "hole last", 6 << 20, 1, { { 0, 1 << 20 } } },
        { "nothing but a hole", 6 << 20, 0, { { 0, 0 } } },
        { "holes between", 40 << 20, 4, { { 0, 4096 }, { 3 << 20, 9 << 20 }, { 20 << 20, 1 }, { 30 << 20, 70000 } } },
        { "edges off the blocks", (9 << 20) + 13, 3, { { 1000003, 777 }, { 5000001, 1234567 }, { (9 << 20) + 5, 8 } } },
    };
    fsops_test_clone = hook_clone_fail; clone_err = EOPNOTSUPP;
    for (size_t k = 0; k < sizeof L / sizeof *L; k++) for (int way = 0; way < 3; way++) for (int keep = 0; keep < 2; keep++) {
        uint64_t data = make_sparse(s, L[k].size, L[k].p, L[k].n);
        fsops_test_cfr = way == 0 ? orig_cfr : way == 1 ? hook_cfr_fail : hook_cfr_partial;
        cfr_err = EXDEV; cfr_calls = 0;
        fsops_test_holes = keep;
        int r = job_end_counts(fsjob_start(s, d, 0, err, sizeof err), 20000, err, sizeof err, &by, &to, &fi);
        uint64_t want = keep ? data : (uint64_t)L[k].size;
        int ok = r == 1 && same_file(s, d) && by == want && to == want && !stat(s, &a) && !stat(d, &b);
        /* the holes stayed holes, or everything was written */
        if (ok) ok = keep ? (uint64_t)b.st_blocks * 512 <= data + (64 << 10) : (uint64_t)b.st_blocks * 512 >= (uint64_t)L[k].size;
        if (!ok) fprintf(stderr, "sparse %s way %d keep %d: %d %s bytes %llu total %llu want %llu\n", L[k].what, way, keep, r, err, (unsigned long long)by, (unsigned long long)to, (unsigned long long)want);
        CHECK(ok);
        unlink(d);
    }
    fsops_test_cfr = orig_cfr;

    /* moved to another disk: whole there, then gone here */
    char shm[600], mv[700];
    snprintf(shm, sizeof shm, "/dev/shm/fsops-sp-%d", (int)getpid());
    mkdir(shm, 0700);
    if (!stat(shm, &a) && !stat(H, &b) && a.st_dev != b.st_dev) {
        make_sparse(d, L[4].size, L[4].p, L[4].n);
        make_sparse(s, L[4].size, L[4].p, L[4].n);
        stat(s, &a);
        struct timespec ts[2] = { a.st_atim, a.st_mtim };
        utimensat(AT_FDCWD, d, ts, 0);
        snprintf(mv, sizeof mv, "%s/m.img", shm);
        fsops_test_holes = -1;
        CHECK(job_end_counts(fsjob_start(s, mv, 1, err, sizeof err), 20000, err, sizeof err, &by, &to, &fi) == 1);
        CHECK(same_file(d, mv) && lstat(s, &a) && errno == ENOENT);
        unlink(mv); unlink(d);

        /* a move stopped in the middle, by a cancel and by a full disk: the original whole, nothing left there */
        char keepf[600];
        snprintf(keepf, sizeof keepf, "%s/keep.bin", H);
        for (int full = 0; full < 2; full++) {
            fill(s, 40u << 20, 5, 0644);
            CHECK(!link(s, keepf) && !stat(s, &a));
            full_after = 7; full_calls = 0;
            fsops_test_cfr = hook_cfr_fail;
            fsops_test_write = full ? hook_write_full : hook_write_cancel;
            __atomic_store_n(&cancel_id, 0, __ATOMIC_RELEASE);
            int id = fsjob_start(s, mv, 1, err, sizeof err);
            __atomic_store_n(&cancel_id, id, __ATOMIC_RELEASE);
            int r = job_end_counts(id, 20000, err, sizeof err, &by, &to, &fi);
            CHECK(r == 0 && strstr(err, full ? "ENOSPC" : "ECANCELED"));
            CHECK(by > 0 && by < (40u << 20));
            CHECK(lstat(mv, &b) && errno == ENOENT);
            CHECK(!stat(s, &b) && a.st_ino == b.st_ino && a.st_size == b.st_size && same_file(s, keepf));
            unlink(s); unlink(keepf);
        }
        fsops_test_write = write;
        fsops_test_cfr = orig_cfr;

        /* what is copied is on the disk before the original goes: a disk that fails there, a cancel there, and a good one;
         * a file, then a folder. A copy asks for no flush, nor a move to a share */
        char fold[600], in1[700];
        snprintf(fold, sizeof fold, "%s/flush-dir", H);
        fsops_test_syncfs = hook_syncfs;
        for (int isdir = 0; isdir < 2; isdir++) for (int mode = 1; mode >= 0; mode = mode == 1 ? 2 : mode == 2 ? 0 : -1) {
            const char *from = isdir ? fold : s;
            snprintf(in1, sizeof in1, "%s/in/deep.bin", fold);
            if (isdir) { mkdir(fold, 0755); snprintf(flush_src, sizeof flush_src, "%s/in", fold); mkdir(flush_src, 0755); fill(in1, 3u << 20, 9, 0644); }
            else fill(s, 3u << 20, 9, 0644);
            snprintf(flush_src, sizeof flush_src, "%s", isdir ? in1 : s);
            snprintf(flush_dst, sizeof flush_dst, "%s%s", mv, isdir ? "/in/deep.bin" : "");
            flush_mode = mode; flush_calls = flush_whole = flush_said = 0;
            __atomic_store_n(&cancel_id, 0, __ATOMIC_RELEASE);
            int id = fsjob_start(from, mv, 1, err, sizeof err);
            __atomic_store_n(&cancel_id, id, __ATOMIC_RELEASE);
            int r = job_end_counts(id, 20000, err, sizeof err, &by, &to, &fi);
            CHECK(flush_calls == 1 && flush_whole && flush_said);
            if (mode) {
                CHECK(r == 0 && (mode == 1 ? !strcmp(err, "fs.moveNotWritten errno=EIO") : !!strstr(err, "ECANCELED")));
                CHECK(!lstat(flush_src, &a) && a.st_size == 3 << 20 && lstat(mv, &b) && errno == ENOENT);
            } else CHECK(r == 1 && lstat(from, &a) && errno == ENOENT && !lstat(flush_dst, &b) && b.st_size == 3 << 20);
            tree_rm(mv);
        }
        flush_calls = 0; flush_mode = 1;
        fill(s, 3u << 20, 9, 0644);
        CHECK(job_end_counts(fsjob_start(s, mv, 0, err, sizeof err), 20000, err, sizeof err, &by, &to, &fi) == 1 && flush_calls == 0);
        unlink(mv); unlink(s);
        fsops_test_syncfs = syncfs;
    } else printf("fsops-test: sparse and stopped moves skipped: needs /dev/shm on its own file system\n");
    rmdir(shm);

    /* room: what is written is what counts, and it is said before anything is written */
    char ne[64], fr[64];
    uint64_t data = make_sparse(s, L[1].size, L[1].p, L[1].n);
    fsops_test_free = 2 << 20;
    fsops_test_holes = 0; full_calls = 0; full_after = 1 << 30; fsops_test_write = hook_write_full;
    int w0[3]; memcpy(w0, fsops_test_ways, sizeof w0);
    CHECK(job_end_counts(fsjob_start(s, d, 0, err, sizeof err), 20000, err, sizeof err, &by, &to, &fi) == 0);
    CHECK(!strncmp(err, "fs.noRoom ", 10) && lerr_param(err, "need", ne, sizeof ne) && atoll(ne) == L[1].size && lerr_param(err, "free", fr, sizeof fr) && atoll(fr) == 2 << 20);
    /* in a safe whose disk has errors it isn't for want of space, and that is what is said */
    fsops_set_broken(waits_for_any);
    CHECK(job_end_counts(fsjob_start(s, d, 0, err, sizeof err), 20000, err, sizeof err, &by, &to, &fi) == 0 && !strcmp(err, "fs.safeDiskErrors"));
    fsops_set_broken(NULL);
    CHECK(by == 0 && full_calls == 0 && !memcmp(w0, fsops_test_ways, sizeof w0) && lstat(d, &b) && errno == ENOENT);
    fsops_test_write = write;
    /* and a safe that grows has room for what it can still get longer by, not only for what is free inside now */
    fsops_set_growing(grows_by, NULL);
    CHECK(job_end_counts(fsjob_start(s, d, 0, err, sizeof err), 20000, err, sizeof err, &by, &to, &fi) == 1 && !err[0]);
    unlink(d);
    fsops_set_growing(NULL, NULL);
    fsops_test_holes = 1;
    CHECK(data <= 2 << 20 && job_end_counts(fsjob_start(s, d, 0, err, sizeof err), 20000, err, sizeof err, &by, &to, &fi) == 1);
    unlink(d);
    /* and what another copy to that disk still has to write is taken off it */
    char d2[600];
    snprintf(d2, sizeof d2, "%s/holes.two", H);
    fsops_test_free = (int64_t)data + 4096;
    fsops_test_cfr = hook_cfr_hold;
    __atomic_store_n(&cancel_id, 0, __ATOMIC_RELEASE);
    int one = fsjob_start(s, d, 0, err, sizeof err);
    usleep(300000);
    CHECK(job_end_counts(fsjob_start(s, d2, 0, err, sizeof err), 5000, err, sizeof err, &by, &to, &fi) == 0 && !strncmp(err, "fs.noRoom ", 10));
    __atomic_store_n(&cancel_id, 1, __ATOMIC_RELEASE);
    CHECK(job_end_counts(one, 20000, err, sizeof err, &by, &to, &fi) == 1);
    CHECK(job_end_counts(fsjob_start(s, d2, 0, err, sizeof err), 5000, err, sizeof err, &by, &to, &fi) == 1);
    fsops_test_cfr = orig_cfr;
    fsops_test_free = -1;
    unlink(d); unlink(d2);

    /* FAT32: a file of 4 GiB is refused, by its name, also inside a folder; one byte less is not */
    char dir[600], f[700];
    snprintf(dir, sizeof dir, "%s/fat", H);
    snprintf(f, sizeof f, "%s/Big one.img", dir);
    mkdir(dir, 0755);
    fsops_test_fat32 = 1; fsops_test_holes = 1;
    static const Piece little = { 0, 4096 };
    make_sparse(f, 0x100000000LL, &little, 1);
    if (!stat(f, &a) && a.st_size == 0x100000000LL) {
        char name[300];
        CHECK(job_end_counts(fsjob_start(dir, d, 0, err, sizeof err), 20000, err, sizeof err, &by, &to, &fi) == 0);
        CHECK(!strncmp(err, "fs.fat32TooLarge ", 17) && lerr_param(err, "name", name, sizeof name) && !strcmp(name, "Big one.img"));
        CHECK(lstat(d, &b) && errno == ENOENT && !stat(f, &a));
        CHECK(!truncate(f, 0xFFFFFFFFLL) && job_end_counts(fsjob_start(dir, d, 0, err, sizeof err), 20000, err, sizeof err, &by, &to, &fi) == 1);
        tree_rm(d);
    } else printf("fsops-test: FAT32's limit skipped: needs a file system with files of 4 GB\n");
    fsops_test_fat32 = fsops_test_holes = -1;

    /* to a Cloud account: all of it goes through the cache on the home folder's disk, which must keep some room; and a safe
     * that is mostly empty isn't sent */
    char safe[700], kp[64];
    fsops_test_cloud = 1; fsops_test_holes = 0;
    fsops_test_free = 610 << 20;
    char up[600];
    snprintf(up, sizeof up, "%s/up.img", H);
    make_sparse(up, 600 << 20, &little, 1);
    CHECK(job_end_counts(fsjob_start(up, d, 0, err, sizeof err), 20000, err, sizeof err, &by, &to, &fi) == 0);
    CHECK(!strncmp(err, "fs.noRoomForCloud ", 18) && lerr_param(err, "need", ne, sizeof ne) && atoll(ne) == 600 << 20 && lerr_param(err, "keep", kp, sizeof kp) && atoll(kp) > 10 << 20);
    unlink(up);
    CHECK(by == 0 && lstat(d, &b) && errno == ENOENT);
    CHECK(job_end_counts(fsjob_start(s, d, 0, err, sizeof err), 20000, err, sizeof err, &by, &to, &fi) == 1 && to == (uint64_t)L[1].size);
    unlink(d);
    fsops_test_free = 1ll << 40;
    snprintf(safe, sizeof safe, "%s/Papers.safe", dir);
    tree_rm(f);
    make_sparse(safe, 3ll << 30, &little, 1);
    CHECK(job_end_counts(fsjob_start(dir, d, 0, err, sizeof err), 20000, err, sizeof err, &by, &to, &fi) == 0 && !strncmp(err, "fs.safeTooEmptyForCloud ", 24));
    CHECK(lerr_param(err, "name", kp, sizeof kp) && !strcmp(kp, "Papers.safe") && lstat(d, &b) && errno == ENOENT);
    fsops_test_cloud = 0; fsops_test_holes = 1;
    CHECK(job_end_counts(fsjob_start(dir, d, 0, err, sizeof err), 20000, err, sizeof err, &by, &to, &fi) == 1);      /* anywhere else it is copied */
    tree_rm(d);
    fsops_test_cloud = fsops_test_holes = -1; fsops_test_free = -1;

    /* a name taken between the ask and the first write: the copy fails and what is there stays */
    snprintf(begin_path, sizeof begin_path, "%s", d);
    fsops_test_begin = hook_begin_taken;
    CHECK(job_end_counts(fsjob_start(dir, d, 0, err, sizeof err), 20000, err, sizeof err, &by, &to, &fi) == 0 && strstr(err, "EEXIST"));
    fsops_test_begin = NULL;
    CHECK(!lstat(begin_path, &b) && b.st_size == 10);
    tree_rm(d); tree_rm(dir); unlink(s);

    /* a plugged-in disk's pace: the same bytes, by each way, large and small */
    fsops_test_slow = 1;
    CHECK(copy_one_way("pace-cfr.bin", (30u << 20) + 7) == 1);
    fsops_test_cfr = hook_cfr_fail; cfr_err = EXDEV;
    CHECK(copy_one_way("pace-rw.bin", (30u << 20) + 7) == 2);
    fsops_test_cfr = orig_cfr;
    for (int i = 0; i < 12; i++) CHECK(copy_one_way("pace-small.bin", 1u << 20) == 1);
    fsops_test_slow = -1;
    fsops_test_clone = orig_clone;
}

/* The Passwords vaults' folder reached through links, one that changes, and a disk that isn't there yet. lord.fs works on
 * the real path, which the text of the protected one doesn't match. */
static void *vault_asker(void *stop) {                      /* as fsasync.c's workers do */
    while (!__atomic_load_n((int *)stop, __ATOMIC_ACQUIRE)) { fsops_protected("/usr/share"); fsops_protected_below("/usr"); }
    return NULL;
}
static void vault_links(void) {
    char h2[300], a[600], b[600], keep[512], t2[1024], d2[1024], err[256];
    int down, stop = 0;
#define IN(rel) (snprintf(a, sizeof a, "%s%s", h2, rel), a)
#define PROT(rel) fsops_protected(IN(rel))
#define HOLD(rel) fsops_protected_below(IN(rel))
    snprintf(keep, sizeof keep, "%s", H);
    snprintf(h2, sizeof h2, "%.280s/linked-home", H);
    static const char *const made[] = { "", "/.local", "/one", "/one/share", "/one/share/lordos", "/one/share/lordos/vault", "/two", "/two/share", "/two/share/lordos", "/two/share/lordos/vault", NULL };
    for (int i = 0; made[i]; i++) mkdir(IN(made[i]), 0700);
    snprintf(b, sizeof b, "%s/.local/share", h2);
    CHECK(!symlink(IN("/one/share"), b));
    pthread_t w[3];
    for (int i = 0; i < 3; i++) pthread_create(&w[i], NULL, vault_asker, &stop);
    fsops_init(h2, "x");
    CHECK(fsops_resolve_target(IN("/.local/share/lordos/vault/contrasenas.lvault"), t2, sizeof t2, d2, sizeof d2, &down) == -2);
    /* the words chosen in the Japanese input method; the person's own dictionary next to them is theirs to write */
    CHECK(PROT("/.local/share/lordos/ime/learned") && PROT("/.local/share/lordos/ime/learned.tmp") && !PROT("/.local/share/lordos/ime/SKK-JISYO.L"));
    CHECK(PROT("/one/share/lordos/vault/contrasenas.lvault") && PROT("/one/share/lordos/vault") && !PROT("/one/share/lordos/other") && !PROT("/one/share/lordos"));
    CHECK(HOLD("/one/share/lordos") && HOLD("/one/share") && HOLD("/one") && !HOLD("/one/share/lordos/vault") && !PROT("/two/share/lordos/vault/x"));
    snprintf(b, sizeof b, "%s/one/moved", h2);
    CHECK(fsops_rename(IN("/one/share/lordos"), b, err, sizeof err) == -1 && !strncmp(err, "fs.protected", 12));
    /* lord-vault opens it; then the link is changed while everything runs: where it leads now, and what is open */
    int fd = open(IN("/.local/share/lordos/vault"), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    fsops_vault_open(fd);
    snprintf(b, sizeof b, "%s/.local/share", h2);
    unlink(b);
    CHECK(!symlink(IN("/two/share"), b));
    usleep(80000);
    CHECK(PROT("/two/share/lordos/vault/x") && HOLD("/two/share") && PROT("/one/share/lordos/vault/x") && HOLD("/one/share"));
    /* the open folder moved by another program: known by what it is */
    snprintf(b, sizeof b, "%s/elsewhere", h2);
    CHECK(!rename(IN("/one/share/lordos/vault"), b) && PROT("/elsewhere/contrasenas.lvault") && PROT("/elsewhere"));
    fsops_vault_open(-1);
    close(fd);
    usleep(80000);
    CHECK(!PROT("/elsewhere/contrasenas.lvault"));
    /* a disk that isn't mounted yet: the place the link names is protected before and after it comes */
    snprintf(b, sizeof b, "%s/.local/share", h2);
    unlink(b);
    CHECK(!symlink(IN("/later/disk/share"), b));
    fsops_init(h2, "x");
    CHECK(PROT("/later/disk/share/lordos/vault/x") && HOLD("/later/disk") && !PROT("/later/disk/share/x"));
    static const char *const late[] = { "/later", "/later/disk", "/later/disk/share", "/later/disk/share/lordos", "/later/disk/share/lordos/vault", NULL };
    for (int i = 0; late[i]; i++) mkdir(IN(late[i]), 0700);
    CHECK(PROT("/later/disk/share/lordos/vault/x") && HOLD("/later/disk/share"));
    /* …and reached by another name of that disk (a bind mount can't be made here: a second link) */
    snprintf(b, sizeof b, "%s/again", h2);
    usleep(80000);                                           /* by another name, from the next look on; by its own, at once (above) */
    CHECK(!symlink(IN("/later/disk"), b) && PROT("/again/share/lordos/vault/x") && HOLD("/again/share"));
    /* a link that goes round: nobody can say where it is, so every such name is protected */
    snprintf(b, sizeof b, "%s/.local/share", h2);
    unlink(b);
    CHECK(!symlink(b, b));
    usleep(80000);
    CHECK(PROT("/anywhere/lordos/vault/x") && HOLD("/anywhere/lordos") && !PROT("/anywhere/vault/x"));
    __atomic_store_n(&stop, 1, __ATOMIC_RELEASE);
    for (int i = 0; i < 3; i++) pthread_join(w[i], NULL);
    fsops_init(keep, "nadie");
#undef IN
#undef PROT
#undef HOLD
}

/* the vault in a folder the person chose (FSOPS_PF_VAULT): other names of it, and copying it and what holds it */
static int jobm(const char *a, const char *b, char *err, size_t n, int move) {
    int id = fsjob_start(a, b, move, err, n), r = -1;
    if (id < 0) return -1;
    for (int k = 0; k < 500; k++) for (int i = 0; i < FSJOB_MAX; i++) {
        const FsJob *j = fsjob_get(i);
        if (!j || j->id != id) continue;
        if (!__atomic_load_n(&j->done, __ATOMIC_ACQUIRE)) { usleep(5000); continue; }
        r = j->failed;
        snprintf(err, n, "%.*s", (int)n - 1, j->error);
        fsjob_forget(id);
        return r;
    }
    return r;
}
static int job(const char *a, const char *b, char *err, size_t n) { return jobm(a, b, err, n, 0); }
static void vault_placed(void) {
    extern int fsops_test_fold;
    char a[600], b[600], v[600], t[1024], d[1024], err[256];
    int down;
    static const char *const dirs[] = { "keep", "keep/in", "keep/in/deep", ".local", ".local/share", ".local/share/lordos", ".local/share/lordos/vault", NULL };
    for (int i = 0; dirs[i]; i++) { path(a, dirs[i]); mkdir(a, 0700); }
    put("keep/in/v.kdbx", "vault"); put("keep/in/v.kdbx.lordos-tmp", "vault"); put("keep/in/other.txt", "o"); put("keep/in/deep/x", "x"); put(".local/share/lordos/vault/contrasenas.lvault", "lv");
    path(v, "keep/in/v.kdbx");
    fsops_protect_file(FSOPS_PF_VAULT, v);
    CHECK(fsops_vault(v) && !fsops_allowed(v) && !fsops_readable(v) && fsops_protected(v));
    path(a, "keep/in"); CHECK(fsops_vault_holds(a) && !fsops_vault(a) && fsops_allowed(a) && fsops_protected_resolved(a));
    path(a, "keep"); CHECK(fsops_vault_holds(a)); path(a, "keep/in/deep"); CHECK(!fsops_vault_holds(a) && !fsops_vault(a));
    path(a, "keep/in/other.txt"); CHECK(!fsops_vault(a) && fsops_allowed(a) && !fsops_vault_file_in(a));
    path(a, "keep"); CHECK(fsops_vault_file_in(a) && fsops_vault_file_in(v)); path(a, ".local"); CHECK(!fsops_vault_file_in(a));     /* our own folder is another question */
    path(a, "to-keep"); path(b, "keep/in"); CHECK(!symlink(b, a) && fsops_vault_file_in(a));
    /* another name of the same file */
    path(b, "hard");
    CHECK(!link(v, b) && fsops_vault(b) && !fsops_readable(b));
    /* a disk that doesn't tell upper from lower case: the family's names, whichever way they are written */
    usleep(60000);
    path(a, "keep/in/V.KDBX"); CHECK(!fsops_vault(a));
    fsops_test_fold = 1; usleep(60000);
    CHECK(fsops_vault(a)); path(a, "keep/in/V.kdbx.BAK"); CHECK(fsops_vault(a)); path(a, "keep/in/W.KDBX"); CHECK(!fsops_vault(a)); path(a, "keep/V.KDBX"); CHECK(!fsops_vault(a));
    fsops_test_fold = 0; usleep(60000);
    /* every answer of the resolvers, on buffers full of something else */
#define POISON() (memset(t, 'P', sizeof t), memset(d, 'P', sizeof d), t[sizeof t - 1] = d[sizeof d - 1] = 0)
    POISON(); CHECK(fsops_resolve_target(v, t, sizeof t, d, sizeof d, &down) == -2 && !strcmp(t, v) && d[0] == '/');
    path(a, ".local/share/lordos/vault/contrasenas.lvault");
    POISON(); CHECK(fsops_resolve_target(a, t, sizeof t, d, sizeof d, &down) == -2 && !strcmp(t, a) && strstr(d, "/vault"));
    POISON(); CHECK(fsops_resolve_target("/etc/x", t, sizeof t, d, sizeof d, &down) == -1 && !t[0] && !d[0]);
    POISON(); CHECK(fsops_resolve_target("..", t, sizeof t, d, sizeof d, &down) == -1 && !t[0] && !d[0]);
    POISON(); CHECK(fsops_resolve_stat(a, t, sizeof t, &down) == -2 && !strcmp(t, a));
    POISON(); CHECK(fsops_resolve_stat(v, t, sizeof t, &down) == -2 && !strcmp(t, v));
    FsStat fs;
    CHECK(!fsops_stat(t, 0, &fs) && fs.size == 5);           /* its size and dates are told; never what is in it */
    POISON(); CHECK(fsops_resolve_copy_source(a, t, sizeof t, &down) == -3 && !t[0]);
    POISON(); CHECK(fsops_resolve_copy_source(v, t, sizeof t, &down) == -3 && !t[0]);
    path(a, ".local/share/lordos/vault"); POISON(); CHECK(fsops_resolve_copy_source(a, t, sizeof t, &down) == -3 && !t[0]);
    path(a, "keep/in"); POISON(); CHECK(fsops_resolve_copy_source(a, t, sizeof t, &down) == 0 && !strcmp(t, a));
#undef POISON
    /* copied by a job all the same: the file is refused; its folder and one above go without it, and it is said */
    path(b, "c1"); CHECK(job(v, b, err, sizeof err) == 1 && !exists("c1"));
    path(a, "keep/in"); path(b, "c2");
    CHECK(job(a, b, err, sizeof err) == 1 && !strncmp(err, "fs.protectedLeftOut", 19) && exists("c2/other.txt") && exists("c2/deep/x") && !exists("c2/v.kdbx") && !exists("c2/v.kdbx.lordos-tmp"));
    path(a, "keep"); path(b, "c3");
    CHECK(job(a, b, err, sizeof err) == 1 && !strncmp(err, "fs.protectedLeftOut", 19) && exists("c3/in/other.txt") && !exists("c3/in/v.kdbx"));
    path(a, ".local"); path(b, "c4");
    CHECK(job(a, b, err, sizeof err) == 1 && !strncmp(err, "fs.protectedLeftOut", 19) && exists("c4/share/lordos") && !exists("c4/share/lordos/vault"));
    path(a, "keep/in/deep"); path(b, "c5"); CHECK(job(a, b, err, sizeof err) == 0 && exists("c5/x"));
    /* which browser uses which vault (webpw/wplinks.c) is in a folder of lord-server's alone (VAULTS_DIR): not read, written, put another in its place, nor moved with what holds it */
    {
        char l[600], n[600], b0[600], like[600];
        path(b0, ".local/share/lordos"); path(like, ".local/share/lordos/vaults-of-mine");
        path(a, ".local/share/lordos/vaults"); mkdir(a, 0700);
        put(".local/share/lordos/vaults/links", "l1"); put("other", "l2");
        path(l, ".local/share/lordos/vaults/links"); path(n, "other");
        CHECK(!fsops_readable(l) && !fsops_allowed(l) && fsops_protected(l) && !fsops_readable(".local/share/lordos/vaults/links") && fsops_rename(n, l, err, sizeof err) == -1 && fsops_rename(l, n, err, sizeof err) == -1);
        CHECK(job(n, l, err, sizeof err) != 0);
        CHECK(fsops_resolve_copy_source(l, t, sizeof t, &down) == -3 && fstrash_put(l, err, sizeof err) == -1);
        path(a, ".local/share/lordos"); path(b, "lmoved");
        CHECK(fsops_rename(a, b, err, sizeof err) == -1 && fsjob_start(a, b, 1, err, sizeof err) == -1 && fstrash_put(a, err, sizeof err) == -1);
        path(a, ".local/share/lordos/vaults"); CHECK(fsops_protected(a) && !fsops_readable(a) && fsops_protected_below(b0) && !fsops_vault(like) && fsops_rename(a, b, err, sizeof err) == -1 && fstrash_put(a, err, sizeof err) == -1);
        char was[8] = "";
        int f = open(l, O_RDONLY | O_CLOEXEC);
        CHECK(f >= 0 && read(f, was, 7) == 2 && !strcmp(was, "l1") && !exists("lmoved"));
        if (f >= 0) close(f);
        /* a copy of what holds it goes without it, and it is said */
        path(a, ".local"); path(b, "lcopy");
        CHECK(job(a, b, err, sizeof err) == 1 && !strncmp(err, "fs.protectedLeftOut", 19) && exists("lcopy/share/lordos") && !exists("lcopy/share/lordos/vaults"));
        unlink(l); unlink(n);
        CHECK(!exists(".local/share/lordos/vaults/links"));
    }
    /* the person's folders where a browser finds what it installs or starts: read as any other, never written, nor put there with their parent */
    {
        static const char *const f[] = { ".config/chromium/External Extensions", ".config/chromium/NativeMessagingHosts", ".config/google-chrome/NativeMessagingHosts", ".config/google-chrome-beta/NativeMessagingHosts",
                                         ".config/google-chrome-unstable/NativeMessagingHosts", ".mozilla/native-messaging-hosts", ".mozilla/extensions", ".mozilla/pkcs11-modules",
                                         ".config/BraveSoftware/Brave-Browser/NativeMessagingHosts", ".config/microsoft-edge/NativeMessagingHosts", ".config/vivaldi/NativeMessagingHosts",
                                         ".config/BraveSoftware/Brave-Browser-Beta/NativeMessagingHosts", ".config/BraveSoftware/Brave-Browser-Nightly/NativeMessagingHosts", ".config/BraveSoftware/Brave-Browser-Dev/NativeMessagingHosts", ".config/microsoft-edge-beta/NativeMessagingHosts", ".config/microsoft-edge-dev/NativeMessagingHosts", ".config/microsoft-edge-canary/NativeMessagingHosts", ".config/vivaldi-snapshot/NativeMessagingHosts", ".config/opera/NativeMessagingHosts", ".config/opera-beta/NativeMessagingHosts", ".config/opera-developer/NativeMessagingHosts" };
        char d[600], j[700], own[600], up[600];
        put("own.json", "{}"); path(own, "own.json"); path(up, ".config"); mkdir(up, 0700); path(up, ".config/BraveSoftware"); mkdir(up, 0700);
        for (size_t i = 0; i < sizeof f / sizeof *f; i++) {
            /* not there yet: a folder made by hand with it inside doesn't arrive */
            path(d, f[i]); snprintf(up, sizeof up, "%s", d); *strrchr(up, '/') = 0;
            mkdir(up, 0700); path(b, "made"); mkdir(b, 0700);
            CHECK(fsops_protected(d) && fsops_rename(b, d, err, sizeof err) == -1 && !exists(f[i]));
            rmdir(up); CHECK(access(up, F_OK) == 0 || fsops_rename(b, up, err, sizeof err) == -1);
            rmdir(b); mkdir(up, 0700); mkdir(d, 0700);
            snprintf(j, sizeof j, "%s/x.json", d);
            char at[4096];
            CHECK(fsops_protected(j) && fsops_rename(own, j, err, sizeof err) == -1 && access(j, F_OK));
            CHECK(fsops_resolve_target(j, at, sizeof at, err, sizeof err, NULL) == -2);       /* what lord.fs asks before it writes, copies there, deletes or moves */
            int w = open(j, O_CREAT | O_WRONLY | O_CLOEXEC, 0600);      /* one that a browser's own installer put */
            if (w >= 0) close(w);
            snprintf(t, sizeof t, "%s/copy%d.json", H, (int)i);
            CHECK(fsops_readable(j) && fsops_readable(d) && fsops_allowed(j) && job(j, t, err, sizeof err) == 0 && !access(t, F_OK));
            CHECK(fsops_rename(j, own, err, sizeof err) == -1 && fstrash_put(up, err, sizeof err) == -1 && fsops_rename(d, b, err, sizeof err) == -1 && fsops_rename(up, b, err, sizeof err) == -1 && !access(j, F_OK));
            snprintf(j, sizeof j, "%s/Default", up);                    /* the rest of the browser's folder is as it was */
            CHECK(!fsops_protected(j) && !fsops_protected_below(j));
            /* why its folder stays where it is: a reason of its own, whichever way it was asked for */
            CHECK(fstrash_put(up, err, sizeof err) == -1 && !strcmp(err, "fs.protectedBrowser"));
            CHECK(fsops_rename(up, b, err, sizeof err) == -1 && !strcmp(err, "fs.protectedBrowser"));
            CHECK(fsjob_start(up, b, 1, err, sizeof err) == -1 && !strcmp(err, "fs.protectedBrowser") && !exists("made"));
        }
        /* and in one that isn't named: nothing is written there, whatever the browser is called; the name elsewhere is a name */
        path(up, ".config/otro-navegador"); mkdir(up, 0700); path(d, ".config/otro-navegador/NativeMessagingHosts"); path(b, "made"); mkdir(b, 0700);
        CHECK(fsops_protected(d) && fsops_rename(b, d, err, sizeof err) == -1 && !exists(".config/otro-navegador/NativeMessagingHosts"));
        path(d, ".config/uno/dos/NativeMessagingHosts/x.json"); CHECK(fsops_protected(d));
        path(d, ".config/otro-navegador/NativeMessagingHosts2"); CHECK(!fsops_protected(d));
        path(d, "Work/NativeMessagingHosts"); CHECK(!fsops_protected(d));
        rmdir(b); rmdir(up);
        path(up, ".config/BraveSoftware"); CHECK(fstrash_put(up, err, sizeof err) == -1 && !strcmp(err, "fs.protectedBrowser"));
        path(up, ".config"); CHECK(fstrash_put(up, err, sizeof err) == -1 && !strcmp(err, "fs.protected"));       /* it holds more than a browser's */
        /* and what that message says can be moved: the profile, to the Trash and by its name */
        static const char *const prof[] = { ".mozilla/firefox", ".config/chromium/Default", ".config/google-chrome/Default", ".config/BraveSoftware/Brave-Browser/Default" };
        for (size_t i = 0; i < sizeof prof / sizeof *prof; i++) {
            path(d, prof[i]); mkdir(d, 0700); path(b, "profile-kept");
            CHECK(!fsops_rename(d, b, err, sizeof err) && !fsops_rename(b, d, err, sizeof err) && !fstrash_put(d, err, sizeof err) && !exists(prof[i]));
        }
        unlink(own);
    }
    /* not moved, trashed nor renamed, nor what holds it */
    path(b, "vmoved");
    CHECK(fsjob_start(v, b, 1, err, sizeof err) == -1 || exists("keep/in/v.kdbx"));
    path(a, "keep"); CHECK(fsjob_start(a, b, 1, err, sizeof err) == -1 && fstrash_put(a, err, sizeof err) == -1 && fstrash_put(v, err, sizeof err) == -1 && fsops_rename(a, b, err, sizeof err) == -1 && fsops_rename(v, b, err, sizeof err) == -1 && !strcmp(err, "fs.protected"));
    CHECK(fstrash_put(a, err, sizeof err) == -1 && !strcmp(err, "fs.protected") && fsjob_start(v, b, 1, err, sizeof err) == -1 && !strcmp(err, "fs.protected"));       /* a vault, not a browser's */
    CHECK(exists("keep/in/v.kdbx") && !exists("vmoved"));
    /* what a Flatpak app doesn't see: the folder, so nothing in it can push the vault out of what is closed */
    {
        static char h[FSOPS_VAULTS][4096];
        char d[1024], o[1024], m[64];
        path(d, "own"); mkdir(d, 0700); path(b, "own/p.kdbx");
        for (int i = 0; i < 300; i++) { snprintf(m, sizeof m, i % 2 ? "own/p.kdbx.%d.kdbx" : "own/p.kdbx.lordos-tmp%d", i); put(m, "decoy"); }
        put("own/letter.txt", "l"); put("own/p.kdbx", "vault");
        fsops_protect_file(FSOPS_PF_VAULT, b);
        CHECK(fsops_vault_cover(H, h) == 1 && !strcmp(h[0], d));
        fsops_protect_file(FSOPS_PF_VAULT_OLD, v);           /* and the one from before */
        path(o, "keep/in");
        CHECK(fsops_vault_cover(H, h) == 2 && !strcmp(h[0], d) && !strcmp(h[1], o));
        path(o, "own/old.lvault");
        fsops_protect_file(FSOPS_PF_VAULT_OLD, o);
        CHECK(fsops_vault_cover(H, h) == 1);                 /* both in one folder */
        path(o, "loose.kdbx");
        fsops_protect_file(FSOPS_PF_VAULT_OLD, o);
        CHECK(fsops_vault_cover(H, h) == -1);                /* loose in the home: it can't be closed, so no app is started */
        path(o, "own/home/of/somebody");
        CHECK(fsops_vault_cover(o, h) == -1);                /* nor what holds the home */
        fsops_protect_file(FSOPS_PF_VAULT_OLD, "");
        fsops_protect_file(FSOPS_PF_VAULT, "");
        CHECK(fsops_vault_cover(H, h) == 0);
        /* several vaults: each one's folder, once, and not one that is inside another */
        for (int i = 0; i < 15; i++) { snprintf(m, sizeof m, "own/v%d", i); path(o, m); mkdir(o, 0700); strcat(m, "/x.kdbx"); put(m, "vault"); path(o, m); fsops_protect_vault((unsigned)i + 1, o); }
        fsops_protect_file(FSOPS_PF_VAULT, v);
        CHECK(fsops_vault_cover(H, h) == 16);
        path(o, "own/v14/x.kdbx"); CHECK(fsops_vault(o) && !fsops_readable(o) && fsops_vault_file_in(o)); path(a, "own/hard14"); CHECK(!link(o, a) && fsops_vault(a));
        path(o, "own/v14"); CHECK(fsops_vault_holds(o) && !fsops_vault(o)); path(o, "own/letter.txt"); CHECK(!fsops_vault(o) && fsops_allowed(o));
        fsops_protect_file(FSOPS_PF_VAULT, b);               /* in the folder that holds all of those */
        CHECK(fsops_vault_cover(H, h) == 1 && !strcmp(h[0], d));
        fsops_protect_file(FSOPS_PF_VAULT, ""); fsops_protect_vault(15, b); fsops_protect_file(FSOPS_PF_VAULT_OLD, v);      /* and when it is the last one looked at */
        CHECK(fsops_vault_cover(H, h) == 2);
        fsops_protect_file(FSOPS_PF_VAULT_OLD, "");
        for (int i = 0; i < 15; i++) fsops_protect_vault((unsigned)i + 1, "");
        path(o, "own/v14/x.kdbx"); CHECK(!fsops_vault(o) && fsops_vault_cover(H, h) == 0);
        /* a process that isn't lord-server's reads the list by itself */
        put(".local/share/lordos/vault/vaults", "");
        path(o, ".local/share/lordos/vault/vaults");
        FILE *lf = fopen(o, "w");
        CHECK(lf != NULL);
        if (lf) { fprintf(lf, "lordos-vaults 1\nnext 3\nsave 0\nvault 0\nname A\npath %s\nvault 2\nname B\npath %s/own/v3/x.kdbx\nend\n", v, H); fclose(lf); }
        fsops_init(H, "nadie");
        path(o, "own/v3/x.kdbx"); CHECK(fsops_vault(o) && !fsops_allowed(o)); path(o, "own/v4/x.kdbx"); CHECK(!fsops_vault(o));
        path(o, ".local/share/lordos/vault/vaults"); unlink(o);
        fsops_init(H, "nadie");                              /* the list isn't there any more: that alone takes no protection off */
        path(o, "own/v3/x.kdbx"); CHECK(fsops_vault(o));
        fsops_protect_vaults_only(NULL, 0); CHECK(!fsops_vault(o));
    }
    fsops_protect_file(FSOPS_PF_VAULT, "");
    CHECK(fsops_allowed(v) && !fsops_vault(v));
}

/* The other secrets lord-server keeps out of lord.fs the way the vault is (fsops_secret): Hands' action log at
 * ~/.local/state/lordos/hands, the Japanese input method's learned words, and the X cookie (wl/xauth.h). Reading already
 * refused them; a copy must too, with the vault's semantics -- the one secret entry is left out and the rest of the tree is
 * still copied, a copy whose whole source is a secret is EPERM, and fsops_resolve_copy_source returns -3 for it. */
static uint64_t sc_grew;
static double sc_grows(const char *real) { (void)real; return 1e9; }
static void sc_room(const char *real, uint64_t bytes, int (*stop)(const void *), const void *ud) { (void)real; (void)stop; (void)ud; __atomic_fetch_add(&sc_grew, bytes, __ATOMIC_RELAXED); }
static void secret_copy(void) {
    char a[600], b[600], t[1024], err[256];
    int down;
    static const char *const dirs[] = { ".local", ".local/state", ".local/state/lordos", ".local/state/lordos/hands",
                                         ".local/share", ".local/share/lordos", ".local/share/lordos/ime", NULL };
    for (int i = 0; dirs[i]; i++) { path(a, dirs[i]); mkdir(a, 0700); }
    put(".local/state/ordinary.txt", "o");
    put(".local/state/lordos/hands/actions.log", "secret");
    put(".local/share/lordos/ime/learned", "secret");
    put(".local/share/lordos/ime/learned.tmp", "secret");
    put(".local/share/lordos/ime/SKK-JISYO.L", "dict");         /* a dictionary next to them is ordinary */
    put(".local/share/lordos/ime/learned-notes", "notes");      /* same prefix, not the file itself */
    /* the helper itself, and that reading agrees with it */
    path(a, ".local/state/lordos/hands/actions.log"); CHECK(fsops_secret(a) && !fsops_readable(a));
    path(a, ".local/share/lordos/ime/learned"); CHECK(fsops_secret(a) && !fsops_readable(a));
    path(a, ".local/share/lordos/ime/learned.tmp"); CHECK(fsops_secret(a) && !fsops_readable(a));
    path(a, ".local/state/ordinary.txt"); CHECK(!fsops_secret(a) && fsops_readable(a));
    path(a, ".local/share/lordos/ime/SKK-JISYO.L"); CHECK(!fsops_secret(a) && fsops_readable(a));
    path(a, ".local/share/lordos/ime/learned-notes"); CHECK(!fsops_secret(a) && fsops_readable(a));
    /* a copy of a tree holding a secret: the rest is copied, the secret is left out, and it is said */
    path(a, ".local/state"); path(b, "sc-state");
    CHECK(job(a, b, err, sizeof err) == 1 && !strncmp(err, "fs.protectedLeftOut", 19) && exists("sc-state/ordinary.txt") && !exists("sc-state/lordos/hands"));
    path(a, ".local/share/lordos/ime"); path(b, "sc-ime");
    CHECK(job(a, b, err, sizeof err) == 1 && !strncmp(err, "fs.protectedLeftOut", 19) &&
          exists("sc-ime/SKK-JISYO.L") && exists("sc-ime/learned-notes") && !exists("sc-ime/learned") && !exists("sc-ime/learned.tmp"));
    /* into a safe that grows (safe/safegrow.h): the same is left out, and no room is made for it */
    sc_grew = 0;
    fsops_set_growing(sc_grows, sc_room);
    path(a, ".local/share/lordos/ime"); path(b, "sc-grows");
    CHECK(job(a, b, err, sizeof err) == 1 && !strncmp(err, "fs.protectedLeftOut", 19) &&
          exists("sc-grows/SKK-JISYO.L") && exists("sc-grows/learned-notes") && !exists("sc-grows/learned") && !exists("sc-grows/learned.tmp") && sc_grew == 4 + 5);
    path(a, ".local/share/lordos/ime/learned"); path(b, "sc-grows-one"); CHECK(job(a, b, err, sizeof err) == 1 && !exists("sc-grows-one") && sc_grew == 4 + 5);
    fsops_set_growing(NULL, NULL);
    /* a copy whose whole source is a secret: nothing is made */
    path(a, ".local/state/lordos/hands"); path(b, "sc-hands"); CHECK(job(a, b, err, sizeof err) == 1 && !exists("sc-hands"));
    path(a, ".local/share/lordos/ime/learned"); path(b, "sc-learned"); CHECK(job(a, b, err, sizeof err) == 1 && !exists("sc-learned"));
    /* the resolver refuses a secret source (-3, buffer cleared) and lets its ordinary folder through (0) */
#define POISON() (memset(t, 'P', sizeof t), t[sizeof t - 1] = 0)
    path(a, ".local/state/lordos/hands"); POISON(); CHECK(fsops_resolve_copy_source(a, t, sizeof t, &down) == -3 && !t[0]);
    path(a, ".local/state/lordos/hands/actions.log"); POISON(); CHECK(fsops_resolve_copy_source(a, t, sizeof t, &down) == -3 && !t[0]);
    path(a, ".local/share/lordos/ime/learned"); POISON(); CHECK(fsops_resolve_copy_source(a, t, sizeof t, &down) == -3 && !t[0]);
    path(a, ".local/share/lordos/ime/learned.tmp"); POISON(); CHECK(fsops_resolve_copy_source(a, t, sizeof t, &down) == -3 && !t[0]);
    path(a, ".local/share/lordos/ime"); POISON(); CHECK(fsops_resolve_copy_source(a, t, sizeof t, &down) == 0 && !strcmp(t, a));
    /* the X cookie (wl/xauth.h), even with its runtime folder inside the home: left out of a copy, refused as a source, unread */
    path(a, "rt"); mkdir(a, 0700);
    put("rt/notes.txt", "n");                                   /* ordinary */
    put("rt/lord-xauth.1", "cookie");                           /* the X cookie, of the FSOPS_PF_XAUTH family */
    path(a, "rt/lord-xauth"); fsops_protect_file(FSOPS_PF_XAUTH, a);
    path(a, "rt/lord-xauth.1"); CHECK(fsops_secret(a) && !fsops_readable(a));
    path(a, "rt/notes.txt"); CHECK(!fsops_secret(a) && fsops_readable(a));
    path(a, "rt/lord-xauth.1"); POISON(); CHECK(fsops_resolve_copy_source(a, t, sizeof t, &down) == -3 && !t[0]);
    path(a, "rt"); path(b, "sc-xauth");
    CHECK(job(a, b, err, sizeof err) == 1 && !strncmp(err, "fs.protectedLeftOut", 19) && exists("sc-xauth/notes.txt") && !exists("sc-xauth/lord-xauth.1"));
    fsops_protect_file(FSOPS_PF_XAUTH, "");
    path(a, "rt/lord-xauth.1"); CHECK(fsops_readable(a));       /* cleared: readable again */
#undef POISON
}

/* The quick answer (same mount, no link on the way: the text is enough) against looking at every folder above, over random
 * paths: links, the vault's folder and the file's bound to other places, both moved while open. In a namespace of its own;
 * where one can't be made, without the bound ones. */
static unsigned rnd(void) { static unsigned x = 2463534242u; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
static void vault_quick(void) {
    extern int fsops_test_mode, fsops_test_fold;
    char q[600], a[1024], b[1024], v[1024];
    snprintf(q, sizeof q, "%s/quick", H);
#define Q(s) (snprintf(a, sizeof a, "%s%s", q, s), a)
#define Q2(s) (snprintf(b, sizeof b, "%s%s", q, s), b)
    static const char *const dirs[] = { "", "/.local", "/share", "/share/lordos", "/share/lordos/vault", "/share/lordos/vault/in", "/docs", "/docs/k", "/docs/k/deep", "/other", "/other/lordos", "/other/lordos/vault", "/b1", "/b2", "/b3", NULL };
    for (int i = 0; dirs[i]; i++) mkdir(Q(dirs[i]), 0700);
    static const char *const files[] = { "/share/lordos/vault/x", "/share/lordos/vault/in/x", "/docs/k/v.kdbx", "/docs/k/x", "/docs/k/deep/x", "/other/lordos/vault/x", "/x", NULL };
    for (int i = 0; files[i]; i++) { int f = open(Q(files[i]), O_CREAT | O_WRONLY, 0600); if (f >= 0) close(f); }
    CHECK(!symlink(Q("/share"), Q2("/.local/share")) && !symlink(Q("/docs"), Q2("/ln")) && !symlink(Q("/share/lordos"), Q2("/other/ln")) && !link(Q("/docs/k/v.kdbx"), Q2("/other/hard")));
    uid_t me = getuid();
    gid_t grp = getgid();
    int ns = !unshare(CLONE_NEWUSER | CLONE_NEWNS);
    if (ns) {
        char m[64];
        int f = open("/proc/self/setgroups", O_WRONLY); if (f >= 0) { if (write(f, "deny", 4) != 4) ns = 0; close(f); }
        snprintf(m, sizeof m, "%u %u 1", me, me); f = open("/proc/self/uid_map", O_WRONLY); if (f >= 0) { if (write(f, m, strlen(m)) < 0) ns = 0; close(f); }
        snprintf(m, sizeof m, "%u %u 1", grp, grp); f = open("/proc/self/gid_map", O_WRONLY); if (f >= 0) { if (write(f, m, strlen(m)) < 0) ns = 0; close(f); }
        ns = ns && !mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) && !mount(Q("/share"), Q2("/b1"), NULL, MS_BIND, NULL) && !mount(Q("/docs/k"), Q2("/b2"), NULL, MS_BIND, NULL) && !mount(Q("/share/lordos/vault"), Q2("/b3"), NULL, MS_BIND, NULL);
    }
    if (!ns) fprintf(stderr, "  no namespace of its own here: without the bind mounts\n");
    fsops_init(q, "nadie");
    snprintf(v, sizeof v, "%s/docs/k/v.kdbx", q);
    fsops_protect_file(FSOPS_PF_VAULT, v);
    if (ns) {
        CHECK(fsops_vault(Q("/b1/lordos/vault/x")) && fsops_vault(Q("/b1/lordos/vault/new")) && fsops_vault(Q("/b3/in/x")) && fsops_vault(Q("/b3")) && fsops_vault(Q("/b2/v.kdbx")) && fsops_vault(Q("/b2/v.kdbx.lordos-tmp")));
        CHECK(!fsops_vault(Q("/b1/lordos")) && fsops_vault_holds(Q("/b1/lordos")) && fsops_vault_holds(Q("/b1")) && fsops_vault_holds(Q("/b2")) && fsops_vault_file_in(Q("/b2")) && !fsops_vault(Q("/b2/x")) && !fsops_vault(Q("/b2/deep/x")));
    }
    static const char *const part[] = { "share", "lordos", "vault", "in", "x", "docs", "k", "deep", "v.kdbx", "V.KDBX", "v.kdbx.old", "other", "ln", "hard", "b1", "b2", "b3", ".local", "new", "..", "." };
    int open_fd = -1, yes = 0, differ = 0, n = 0;
    for (int i = 0; i < 60000; i++) {
        if (i % 1000 == 999) {                               /* something moves; what is known is looked at again */
            int k = (int)(rnd() % 5);
            if (k == 0) { if (rename(Q("/share/lordos/vault"), Q2("/other/moved"))) { rename(Q("/other/moved"), Q2("/share/lordos/vault")); } }
            else if (k == 1) { if (rename(Q("/docs/k"), Q2("/docs/k2"))) rename(Q("/docs/k2"), Q2("/docs/k")); }
            else if (k == 2) { fsops_vault_open(-1); if (open_fd >= 0) close(open_fd); open_fd = open(Q("/share/lordos/vault"), O_PATH | O_DIRECTORY | O_CLOEXEC); if (open_fd >= 0) fsops_vault_open(open_fd); }
            else if (k == 3) fsops_test_fold = !fsops_test_fold;
            else { unlink(Q("/.local/share")); CHECK(!symlink(rnd() % 2 ? Q("/share") : Q("/other"), Q2("/.local/share"))); }
            fsops_protect_file(FSOPS_PF_VAULT, v);
        }
        size_t l = (size_t)snprintf(a, sizeof a, "%s", q);
        for (int k = (int)(rnd() % 6) + 1; k > 0; k--) l += (size_t)snprintf(a + l, sizeof a - l, "/%s", rnd() % 8 ? part[rnd() % (sizeof part / sizeof *part)] : "moved");
        fsops_test_mode = 0;
        int quick = fsops_vault(a) | fsops_vault_holds(a) << 1;
        fsops_test_mode = 2;
        fsops_protect_file(FSOPS_PF_VAULT, v);               /* nothing kept from the quick one */
        int walk = fsops_vault(a) | fsops_vault_holds(a) << 1;
        n++;
        yes += walk != 0;
        if (quick != walk) { if (differ++ < 5) fprintf(stderr, "  %s: %d, and %d looking at everything\n", a, quick, walk); }
        if (rnd() % 3 == 0) fsops_protect_file(FSOPS_PF_VAULT, v);
    }
    fsops_test_mode = fsops_test_fold = 0;
    CHECK(!differ && yes > n / 20 && yes < n);
    printf("  the vault, quick against looking at everything: %d paths%s, %d of the vault, %d differ\n", n, ns ? " with bind mounts" : "", yes, differ);

    /* What it costs, against the texts alone (what it was before the vault was known by what it is). It is asked for every
     * file of a copy: at 50 us instead of 1.4 fsasync.c's queue filled up. The best of many rounds, in the same run. */
    static char one[2000][700], across[2000][700];
    mkdir(Q("/many"), 0700);
    for (int i = 0; i < 2000; i++) {
        snprintf(one[i], sizeof one[i], "%s/many/f%d", q, i);
        snprintf(across[i], sizeof across[i], "%s/many/d%d", q, i % 200); mkdir(across[i], 0700);
        snprintf(across[i], sizeof across[i], "%s/many/d%d/f%d", q, i * 7 % 200, i);
        int f = open(one[i], O_CREAT | O_WRONLY, 0600); if (f >= 0) close(f);
    }
    for (int i = 0; i < 2000; i++) { int f = open(across[i], O_CREAT | O_WRONLY, 0600); if (f >= 0) close(f); }
    for (int vault = 0; vault < 3; vault++) {
        char bare[700];
        snprintf(bare, sizeof bare, "%s/many", q);           /* a home without a vault, and one with it */
        fsops_protect_file(FSOPS_PF_VAULT, vault ? v : "");
        fsops_vault_open(-1);
        fsops_init(vault ? q : bare, "nadie");
        if (vault) fsops_protect_file(FSOPS_PF_VAULT, v);
        for (int i = 0; i < 15 && vault == 2; i++) {         /* and with sixteen, each in a folder of its own */
            char w[760];
            snprintf(w, sizeof w, "%s/docs/v%d", q, i); mkdir(w, 0700);
            strcat(w, "/v.kdbx");
            int f = open(w, O_CREAT | O_WRONLY, 0600); if (f >= 0) close(f);
            fsops_protect_vault((unsigned)i + 1, w);
        }
        double best[2][4];
        for (int m = 0; m < 2; m++) for (int k = 0; k < 4; k++) best[m][k] = 1e9;
        for (int r = 0; r < 60; r++) for (int k = 0; k < 4; k++) for (int m = 0; m < 2; m++) {
            struct timespec t0, t1;
            int hits = 0;
            fsops_test_mode = m;
            clock_gettime(CLOCK_MONOTONIC, &t0);
            for (int i = 0; i < 2000; i++) { const char *f = k & 1 ? across[i] : one[i]; hits += k & 2 ? fsops_protected_below(f) : fsops_protected(f); }
            clock_gettime(CLOCK_MONOTONIC, &t1);
            double us = ((double)(t1.tv_sec - t0.tv_sec) * 1e9 + (double)(t1.tv_nsec - t0.tv_nsec)) / 2e6;
            if (us < best[m][k]) best[m][k] = us;
            CHECK(!hits);
        }
        fsops_test_mode = 0;
        printf("  %s: texts %.2f %.2f %.2f %.2f us; whole %.2f %.2f %.2f %.2f us (one folder, across; the same below)\n", vault > 1 ? "with sixteen" : vault ? "with a vault" : "without one", best[1][0], best[1][1], best[1][2], best[1][3], best[0][0], best[0][1], best[0][2], best[0][3]);
        for (int k = 0; k < 4; k++) CHECK(best[0][k] < best[1][k] * (k == 1 ? 6 : 4) + 0.5);
    }
    if (open_fd >= 0) close(open_fd);
#undef Q
#undef Q2
}
/* in a process of its own: before any thread, and the namespace ends with it */
static void vault_quick_child(void) {
    int st = 0;
    fflush(NULL);
    pid_t p = fork();
    if (!p) { checks = fails = 0; vault_quick(); fflush(NULL); _exit(fails ? 1 : 0); }
    CHECK(p > 0 && waitpid(p, &st, 0) == p && WIFEXITED(st) && !WEXITSTATUS(st));
}

static int wait_kind;
static int waits_for(const char *real) { (void)real; return wait_kind; }
static void *worker_target(void *p) { char out[PATH_MAX * 2]; return (void *)(intptr_t)fsops_resolve_target(p, out, sizeof out, NULL, 0, NULL); }


/* A browser's folder prepared elsewhere, with what it would start already inside, doesn't arrive in ~/.config by any way; an ordinary one does */
extern long fsops_test_names;
extern void (*fsops_test_arriving)(int step);
static void mk(const char *rel) {          /* with the folders above it */
    char p[700];
    path(p, rel);
    for (char *s = p + strlen(H) + 1; (s = strchr(s, '/')); s++) { *s = 0; mkdir(p, 0700); *s = '/'; }
    mkdir(p, 0700);
}
static int wipe_cb(const char *p, const struct stat *st, int f, struct FTW *w) { (void)st; (void)f; (void)w; return remove(p); }
static void wipe(const char *rel) { char p[700]; path(p, rel); if (strlen(H) > 5 && exists(rel)) nftw(p, wipe_cb, 32, FTW_DEPTH | FTW_PHYS); }
static int late_step;
static char late_dir[700];
static void late(int step) { if (step == late_step) mkdir(late_dir, 0700); }
static int trash_back(const char *rel, const char *to, char *err, size_t n) {       /* 0: back at to; anything else: why not */
    char a[700], id[1024];
    path(a, to); mk(to); trash_n = 0;
    if (rmdir(a)) return -9;
    char from[700]; path(from, rel);
    if (rename(from, a)) return -9;                      /* it was there, put by the person's own hand, and went to the Trash */
    if (fstrash_put(a, err, n)) { (void)!rename(a, from); return -8; }
    fstrash_list(count_cb, NULL);
    snprintf(id, sizeof id, "%s", trash_id);
    int r = fstrash_restore(id, err, n);
    if (r) fstrash_remove(id, (char[256]){ 0 }, 256);
    return r;
}
/* every way for from to arrive at to; want: 1 it does, 0 it doesn't and why, and from is as it was */
static void ways(int line, const char *from, const char *to, int want, const char *why) {
    char a[700], b[700], err[256];
    for (int way = 0; way < 4; way++) {
        path(a, from); path(b, to); err[0] = 0;
        int ok;
        if (way == 0) ok = !fsops_rename(a, b, err, sizeof err);
        else if (way == 1) { int h = open(H, O_PATH | O_CLOEXEC); ok = !fsops_rename_at(h, from, a, h, to, b, err, sizeof err); close(h); }
        else ok = jobm(a, b, err, sizeof err, way == 2) == 0;
        checks++;
        if (ok != want || exists(to) != want || (!want && strcmp(err, why)) || (!want && !exists(from))) { fails++; fprintf(stderr, "FAIL line %d way %d: %s -> %s: %d \"%s\"\n", line, way, from, to, ok, err); }
        if (exists(to)) { if (way == 3) wipe(to); else (void)!rename(b, a); }
    }
}
#define WAYS(f, t, want, why) ways(__LINE__, f, t, want, why)
static void test_browser_parent(void) {
    static const char BR[] = "fs.protectedBrowser", NO[] = "fs.protected";
    char a[700], b[700], err[256];
    mk(".config/kept"); mk("Down/evil/Default"); mk("Down/evil/NativeMessagingHosts"); put("Down/evil/NativeMessagingHosts/x.json", "{}");
    mk("Down/maker/Evil/NativeMessagingHosts"); mk("Down/low/nativemessagingHOSTS"); mk("Down/file/sub"); put("Down/file/sub/NativeMessagingHosts", "");
    mk("Down/deep/a/b/c/d/NativeMessagingHosts");
    WAYS("Down/evil", ".config/nuevo", 0, BR);
    WAYS("Down/evil", ".config/kept/nuevo", 0, BR);
    WAYS("Down/maker", ".config/Maker", 0, BR);
    WAYS("Down/low", ".config/nuevo", 0, BR);
    WAYS("Down/file", ".config/nuevo", 0, BR);
    WAYS("Down/deep", ".config/nuevo", 0, BR);
    WAYS("Down/evil", "Down/other", 1, NULL);                       /* anywhere else it is a folder like any other */
    /* one that a browser made is copied out, and isn't duplicated nor renamed there: it would be another browser's */
    mk(".config/otro/NativeMessagingHosts");
    WAYS(".config/otro", ".config/otro (copy)", 0, BR);
    path(a, ".config/otro"); path(b, "Down/saved"); CHECK(jobm(a, b, err, sizeof err, 0) == 0 && exists("Down/saved/NativeMessagingHosts")); wipe("Down/saved"); wipe(".config/otro");
    /* from the Trash */
    CHECK(trash_back("Down/evil", ".config/nuevo", err, sizeof err) == -1 && !strcmp(err, BR) && !exists(".config/nuevo"));
    mk("Down/evil/NativeMessagingHosts");
    mk("Down/good/one/two"); put("Down/good/one/f", "f");
    CHECK(trash_back("Down/good", ".config/nuevo", err, sizeof err) == 0 && exists(".config/nuevo/one/f"));
    path(a, ".config/nuevo"); path(b, "Down/good"); CHECK(!fsops_rename(a, b, err, sizeof err));
    /* across disks */
    char shm[128], c[700];
    struct stat s1, s2;
    snprintf(shm, sizeof shm, "/dev/shm/fsops-browser-%d", (int)getpid());
    if (!mkdir(shm, 0700) && !lstat(shm, &s1) && !lstat(H, &s2) && s1.st_dev != s2.st_dev) {
        snprintf(c, sizeof c, "%s/NativeMessagingHosts", shm); mkdir(c, 0700);
        path(b, ".config/nuevo");
        CHECK(jobm(shm, b, err, sizeof err, 1) == 1 && !strcmp(err, BR) && !exists(".config/nuevo") && !access(c, F_OK));
        rmdir(c);
        CHECK(jobm(shm, b, err, sizeof err, 1) == 0 && exists(".config/nuevo") && access(shm, F_OK));
        wipe(".config/nuevo");
    } else printf("fsops-test: a browser's folder from another disk skipped: needs /dev/shm on its own file system\n");
    rmdir(shm);
    /* a link: to one that has it, near or a folder down, absolute or not; and inside an ordinary folder */
    path(a, "Down/link"); path(b, "Down/evil"); CHECK(!symlink(b, a)); WAYS("Down/link", ".config/nuevo", 0, BR); unlink(a);
    path(b, "Down/maker"); CHECK(!symlink(b, a)); WAYS("Down/link", ".config/nuevo", 0, BR); unlink(a);
    CHECK(!symlink("../Down/evil", a)); WAYS("Down/link", ".config/nuevo", 0, BR); unlink(a);       /* nothing where it is now, and that there */
    mk("Down/vendor"); path(a, "Down/vendor/Browser"); path(b, "Down/evil"); CHECK(!symlink(b, a)); WAYS("Down/vendor", ".config/Vendor", 0, BR); unlink(a);
    mk("Down/maker2"); path(a, "Down/maker2/Evil"); CHECK(!symlink(b, a)); path(a, "Down/link"); path(b, "Down/maker2"); CHECK(!symlink(b, a)); WAYS("Down/link", ".config/nuevo", 0, BR); unlink(a);
    /* ordinary ones, links included: nothing is noticed */
    path(a, "Down/good/in"); CHECK(!symlink("one/two", a)); path(a, "Down/good/gone"); CHECK(!symlink("host-1234", a)); path(a, "Down/good/out"); path(b, "Down"); CHECK(!symlink(b, a));
    path(a, "Down/good/sys"); CHECK(!symlink("/usr/share", a)); mk("Down/good/NativeMessagingHosts2");
    WAYS("Down/good", ".config/kept/nuevo", 1, NULL);
    unlink((path(a, "Down/good/out"), a)); mk("Down/quiet/x"); path(b, "Down/quiet"); CHECK(!symlink(b, a));
    WAYS("Down/good", ".config/nuevo", 1, NULL);
    put("Down/f.txt", "f"); WAYS("Down/f.txt", ".config/f.txt", 1, NULL);
    path(a, "Down/link"); CHECK(!symlink(b, a)); WAYS("Down/link", ".config/nuevo", 1, NULL);
    /* and once such a link is there, what it leads to is a browser's folder too: made there, or arriving under it */
    path(b, ".config/nuevo"); CHECK(!fsops_rename(a, b, err, sizeof err));
    path(a, "Down/quiet/NativeMessagingHosts"); CHECK(fsops_protected(a)); path(a, "Down/quiet/Evil/nativemessaginghosts/x.json"); CHECK(fsops_protected(a));
    path(a, "Down/NativeMessagingHosts"); CHECK(!fsops_protected(a)); path(a, "NativeMessagingHosts"); CHECK(!fsops_protected(a)); path(a, ".config/NativeMessagingHosts"); CHECK(!fsops_protected(a)); path(a, "Down/evil/NativeMessagingHosts"); CHECK(!fsops_protected(a));
    WAYS("Down/evil", "Down/quiet/Evil", 0, BR); WAYS("Down/good/one", "Down/quiet/one", 1, NULL);
    path(a, "Down/quiet"); CHECK(fsops_browser_place(a) && !rmdir((path(b, "Down/quiet/x"), b)) && !rmdir(a)); WAYS("Down/evil", "Down/quiet", 0, BR);       /* it led to nothing */
    mk("Up"); path(a, ".config/nuevo"); unlink(a); path(b, "Down/new/Evil"); CHECK(!symlink(b, a)); WAYS("Down/maker", "Down/new", 0, BR);
    unlink(a);
    /* Backups' own links */
    path(b, "Down/evil"); CHECK(!symlink(b, a) && fsops_link_browser(a)); unlink(a); path(b, "Down/good"); CHECK(!symlink(b, a) && !fsops_link_browser(a)); unlink(a);
    path(a, "Down/link"); path(b, "Down/evil"); CHECK(!symlink(b, a) && !fsops_link_browser(a)); unlink(a);
    /* what it leads to is below another folder of that name: the one inside counts all the same, and the one above doesn't */
    mk("Work/NativeMessagingHosts/Evil"); path(a, ".config/nuevo"); path(b, "Work/NativeMessagingHosts/Evil"); CHECK(!symlink(b, a));
    path(c, "Work/NativeMessagingHosts/Evil/NativeMessagingHosts/x.json"); CHECK(fsops_protected(c));
    path(c, "Work/NativeMessagingHosts/Evil/Maker/NativeMessagingHosts"); CHECK(fsops_protected(c));
    path(c, "Work/NativeMessagingHosts/Evil/plain"); CHECK(!fsops_protected(c)); path(c, "Work/NativeMessagingHosts/x.json"); CHECK(!fsops_protected(c));
    WAYS("Down/evil", "Work/NativeMessagingHosts/Evil/Maker", 0, BR); unlink(a); wipe("Work");
    /* out of the home: the system's, where anybody writes, and the person's own that nobody else writes in (another disk) */
    path(a, "Down/link");
    CHECK(!symlink("/usr/share", a)); WAYS("Down/link", ".config/nuevo", 1, NULL); unlink(a);
    CHECK(!symlink("/usr/share/lordos-nothing-here", a)); WAYS("Down/link", ".config/nuevo", 1, NULL); unlink(a);
    snprintf(b, sizeof b, "/tmp/fsops-out-%d", (int)getpid());
    CHECK(!symlink(b, a)); WAYS("Down/link", ".config/nuevo", 0, NO);                    /* nothing there, and anybody can make it */
    CHECK(!mkdir(b, 0700)); WAYS("Down/link", ".config/nuevo", 0, NO); rmdir(b);
    int plain = open(b, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600); CHECK(plain >= 0); WAYS("Down/link", ".config/nuevo", 0, NO); close(plain); unlink(b);
    path(c, ".config/nuevo"); CHECK(!symlink(b, c) && fsops_link_browser(c)); unlink(c);
    CHECK(trash_back("Down/link", ".config/nuevo", err, sizeof err) == -1 && !strcmp(err, NO) && !exists(".config/nuevo")); (void)!symlink(b, a);
    mk("Down/Vendor"); path(c, "Down/Vendor/Brave-Browser"); CHECK(!symlink(b, c)); WAYS("Down/Vendor", ".config/Vendor", 0, NO);
    CHECK(trash_back("Down/Vendor", ".config/Vendor", err, sizeof err) == -1 && !strcmp(err, NO) && !exists(".config/Vendor")); wipe("Down/Vendor");
    /* a Chromium or Electron program's own folder, open and after a crash: renamed, duplicated, moved, and back from the Trash */
    for (int running = 0; running < 2; running++) {
        struct sockaddr_un un = { .sun_family = AF_UNIX };
        mk("Down/Code/Default"); put("Down/Code/Preferences", "{}"); put("Down/Code/Default/Cookies", "c");
        snprintf(b, sizeof b, "/tmp/.org.chromium.t%d", (int)getpid()); snprintf(un.sun_path, sizeof un.sun_path, "/tmp/.org.chromium.t%d/SingletonSocket", (int)getpid());
        path(a, "Down/Code/SingletonSocket"); CHECK(!symlink(un.sun_path, a)); path(a, "Down/Code/SingletonLock"); CHECK(!symlink("host-1234", a)); path(a, "Down/Code/SingletonCookie"); CHECK(!symlink("1234567890", a));
        int s = running ? socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0) : -1;
        if (running) CHECK(!mkdir(b, 0700) && !bind(s, (struct sockaddr *)&un, sizeof un) && !listen(s, 1));
        WAYS("Down/Code", ".config/Code", 1, NULL);
        path(a, "Down/Code"); path(c, ".config/Code"); CHECK(!fsops_rename(a, c, err, sizeof err));
        WAYS(".config/Code", ".config/Code (copy)", 1, NULL);
        CHECK(!rename(c, a) && trash_back("Down/Code", ".config/Code", err, sizeof err) == 0 && exists(".config/Code/Default/Cookies") && exists(".config/Code/SingletonSocket"));
        /* that link by any other name, one that leads to it, and one of that name that leads to something else: looked at as any link */
        WAYS(".config/Code/SingletonSocket", ".config/Code/Profile", 0, NO); WAYS(".config/Code/SingletonSocket", ".config/Code/Brave", 0, NO);
        WAYS(".config/Code/SingletonSocket", ".config/chrome2", 0, NO); WAYS(".config/Code/SingletonSocket", ".config/Code/singletonsocket", 0, NO);
        path(a, ".config/Code/SingletonSocket"); CHECK(!fsops_link_browser(a));
        path(b, "Down/link"); unlink(b); CHECK(!symlink(a, b)); WAYS("Down/link", ".config/Other", 0, NO); unlink(b);
        CHECK(!symlink("Code/SingletonSocket", b)); WAYS("Down/link", ".config/Other", 0, NO); unlink(b);
        mk("Down/as"); path(b, "Down/as/SingletonSocket");
        snprintf(c, sizeof c, "/tmp/fsops-out-%d", (int)getpid()); CHECK(!symlink(c, b)); mk(".config/Code2"); WAYS("Down/as/SingletonSocket", ".config/Code2/SingletonSocket", 0, NO); unlink(b); wipe(".config/Code2");
        snprintf(c, sizeof c, "/tmp/fsops-out-%d/SingletonSocket", (int)getpid()); CHECK(!symlink(c, b)); WAYS("Down/as", ".config/Code2", 1, NULL);
        { char up[64]; snprintf(up, sizeof up, "/tmp/fsops-out-%d", (int)getpid()); CHECK(!mkdir(up, 0700) && !mkdir(c, 0700)); WAYS("Down/as", ".config/Code2", 0, NO); rmdir(c); rmdir(up); }      /* it leads to a folder */
        wipe("Down/as"); wipe(".config/Code2");
        wipe(".config/Code"); wipe("Down/Code");
        if (s >= 0) { close(s); unlink(un.sun_path); *strrchr(un.sun_path, '/') = 0; rmdir(un.sun_path); }
    }
    path(a, "Down/link"); unlink(a);
    const char *own = getenv("XDG_RUNTIME_DIR");
    if (geteuid() && own && !strncmp(own, "/run/user/", 10) && snprintf(b, sizeof b, "%s/fsops-own-%d", own, (int)getpid()) < (int)sizeof b && !mkdir(b, 0700)) {
        snprintf(c, sizeof c, "%.200s/NativeMessagingHosts", b);
        CHECK(!symlink(b, a)); WAYS("Down/link", ".config/nuevo", 1, NULL);
        CHECK(!mkdir(c, 0700)); WAYS("Down/link", ".config/nuevo", 0, BR); rmdir(c);
        CHECK(!chmod(b, 0777)); WAYS("Down/link", ".config/nuevo", 0, NO);
        rmdir(b); WAYS("Down/link", ".config/nuevo", 0, NO); unlink(a);
    } else printf("fsops-test: a link to the person's own folder out of the home skipped: needs XDG_RUNTIME_DIR and not root\n");
    /* ~/.config itself a link elsewhere: it is where it really is */
    path(a, ".config"); path(b, "dots"); CHECK(!rename(a, b) && !symlink(b, a));
    WAYS("Down/evil", "dots/nuevo", 0, BR); WAYS("Down/good/one", "dots/nuevo", 1, NULL);
    path(c, "dots/x/NativeMessagingHosts"); CHECK(fsops_protected(c));
    unlink(a); CHECK(!rename(b, a));
    /* what can't be told isn't let in: too many names, one that isn't readable, one that changes meanwhile (and then it goes back) */
    fsops_test_names = 2; WAYS("Down/good", ".config/nuevo", 0, NO); WAYS("Down/good", "Down/other", 1, NULL); fsops_test_names = 0;
    if (geteuid()) { path(a, "Down/good/one/two"); chmod(a, 0); WAYS("Down/good", ".config/nuevo", 0, NO); chmod(a, 0700); }
    fsops_test_arriving = late;
    for (int m = 0; m < 2; m++) for (late_step = 0; late_step < 2; late_step++) {
        path(late_dir, late_step ? ".config/nuevo/one/NativeMessagingHosts" : "Down/good/one/NativeMessagingHosts");
        path(a, "Down/good"); path(b, ".config/nuevo"); err[0] = 0;
        CHECK(m ? jobm(a, b, err, sizeof err, 1) == 1 : fsops_rename(a, b, err, sizeof err) == -1);
        CHECK(!strcmp(err, BR) && !exists(".config/nuevo") && exists("Down/good/one/NativeMessagingHosts"));
        wipe("Down/good/one/NativeMessagingHosts");
    }
    fsops_test_arriving = NULL;
    /* one that an extraction is writing in waits outside, and so does a link to it */
    path(a, "Down/good/one"); int d = open(a, O_RDONLY | O_DIRECTORY | O_CLOEXEC), n = fsops_fill_begin(d);
    path(a, "Down/good"); path(b, ".config/nuevo");
    CHECK(n >= 0 && fsops_rename(a, b, err, sizeof err) == -1 && strstr(err, "EBUSY") && !exists(".config/nuevo"));
    WAYS("Down/good", "Down/other", 1, NULL);
    path(c, "Down/link"); CHECK(!symlink(a, c) && fsops_rename(c, b, err, sizeof err) == -1 && !exists(".config/nuevo")); unlink(c);
    fsops_fill_end(n); close(d);
    WAYS("Down/good", ".config/nuevo", 1, NULL);
    wipe("Down"); wipe("Up"); wipe(".config/kept");
}

int main(void) {
    test_remote_child();
    test_mount_type();
    test_marks();
    snprintf(H, sizeof H, "/tmp/fsops-test-%d", (int)getpid());
    mkdir(H, 0755);
    vault_quick_child();
    fsops_init(H, "nadie");
    char a[512], b[512], err[256];

    /* roots and protected folders */
    CHECK(fsops_allowed(H));
    CHECK(!fsops_allowed("/etc/passwd"));
    CHECK(!fsops_allowed("/tmp"));
    /* reading only: the whole tree but the pseudo-filesystems (Files → This computer) */
    CHECK(fsops_readable("/"));
    CHECK(fsops_readable("/etc/passwd"));
    CHECK(fsops_readable("/usr/share"));
    CHECK(fsops_readable(H));
    CHECK(fsops_readable("/run/media/nadie/USB"));
    CHECK(fsops_readable("/procs"));
    CHECK(!fsops_readable("/proc"));
    CHECK(!fsops_readable("/proc/self/mem"));
    CHECK(!fsops_readable("/sys/class"));
    CHECK(!fsops_readable("/dev/sda"));
    CHECK(!fsops_readable("/run/user/1000/bus"));
    /* the words chosen in the Japanese input method: never read by lord.fs.read; a dictionary next to them is */
    {
        char l[PATH_MAX + 64];
        path(l, ".local/share/lordos/ime/learned");
        CHECK(!fsops_readable(l));
        path(l, ".local/share/lordos/ime/learned.tmp");
        CHECK(!fsops_readable(l));
        path(l, ".local/share/lordos/ime/SKK-JISYO.L");
        CHECK(fsops_readable(l));
        path(l, ".local/share/lordos/ime/learned-notes");
        CHECK(fsops_readable(l));
    }
    CHECK(!fsops_readable("/run/media/otro/USB"));
    CHECK(!fsops_readable("relative/path"));
    /* the X cookie (wl/xauth.h): never read or written by lord.fs, even with the runtime folder in the home */
    {
        char rt[PATH_MAX + 64], x[PATH_MAX + 96];
        path(rt, "rt/lord-xauth");
        fsops_protect_file(FSOPS_PF_XAUTH, rt);
        snprintf(x, sizeof x, "%s.1", rt);
        CHECK(!fsops_readable(rt));
        CHECK(!fsops_readable(x));
        CHECK(fsops_protected(x));
        snprintf(x, sizeof x, "%s.1.tmp-0a0b0c0d0e0f", rt);
        CHECK(!fsops_readable(x) && fsops_protected(x));
        snprintf(x, sizeof x, "%s-other", rt);
        CHECK(fsops_readable(x) && !fsops_protected(x));
        fsops_protect_file(FSOPS_PF_XAUTH, "");
        CHECK(fsops_readable(rt));
    }
    path(a, ".local/share/applications/x.desktop");
    CHECK(fsops_protected(a));
    /* community themes: the code LordOS built and its install record (ui/themestore.c) */
    path(a, ".local/share/lordos/themes/aurora/theme.js");
    CHECK(fsops_protected(a));
    path(a, ".local/share/lordos/themes");
    CHECK(fsops_protected(a));
    /* web apps: the registry lord-web starts from, and each profile's data (docs/WEBAPPS.md) */
    path(a, ".config/lordos/web/apps/chat.json");
    CHECK(fsops_protected(a));
    path(a, ".local/share/lordos/web/chat/personal/cookies.sqlite");
    CHECK(fsops_protected(a));
    path(a, ".config/lordos/webcam.json");
    CHECK(!fsops_protected(a));
    /* Flatpak: installations, the trusted keys, override files and exports (docs/FLATPAK.md, E6); an app's own data isn't */
    path(a, ".local/share/flatpak/repo/flathub.trustedkeys.gpg");
    CHECK(fsops_protected(a));
    path(a, ".local/share/flatpak/overrides/global");
    CHECK(fsops_protected(a));
    path(a, ".local/share/flatpak-other/x");
    CHECK(!fsops_protected(a));
    path(a, ".var/app/org.gnome.Calculator/config/x");
    CHECK(!fsops_protected(a));
    /* Linux apps' window sessions (xdg-session-management, src/wl/xsstore.h): the file and the one written first */
    path(a, ".config/lordos/wl-sessions/sessions");
    CHECK(fsops_protected(a));
    path(a, ".config/lordos/wl-sessions/sessions.new");
    CHECK(fsops_protected(a));
    path(a, "Documentos/x.txt");
    CHECK(!fsops_protected(a));
    /* Android (X12, AGENTS.md "Android"): the Store's pinned keys and caches are LordOS's; the shared folder ~/Android and
     * the images the person downloaded (checked against the signed list as root, droid/droid_admin.h) are the person's */
    path(a, ".local/share/lordos/android/store/fdroid.key");
    CHECK(fsops_protected(a));
    path(a, ".local/share/lordos/android");
    CHECK(fsops_protected(a));
    /* (2026-12-08) the Store's Android section: its folder, the APKs waiting for the admin helper, the record, the floors */
    path(a, ".local/share/lordos/android/store");
    CHECK(fsops_protected(a));
    path(a, ".local/share/lordos/android/store/apk");
    CHECK(fsops_protected(a));
    path(a, ".local/share/lordos/android/store/apk/org.example.app_42.apk");
    CHECK(fsops_protected(a));
    path(a, ".local/share/lordos/android/store/installed.tsv");
    CHECK(fsops_protected(a));
    path(a, ".local/share/lordos/android/store/floors/fdroid.x");
    CHECK(fsops_protected(a));
    path(a, ".local/share/applications/waydroid.org.fdroid.fdroid.desktop");
    CHECK(fsops_protected(a));
    path(a, "Android/Download/x.pdf");
    CHECK(!fsops_protected(a));
    path(a, ".cache/lordos/android/images/lordos-android-system.img");
    CHECK(!fsops_protected(a));
    path(a, ".local/share/lordos/android-other/x");
    CHECK(!fsops_protected(a));
    path(a, ".config/lordos/global-shortcuts.json");     /* the global shortcuts portal's decisions */
    CHECK(fsops_protected(a));
    path(a, ".config/lordos/global-shortcuts.json.tmp");
    CHECK(fsops_protected(a));
    path(a, ".config/lordos/sentinela/blocked.json");    /* (0.8.9.6) Sentinela's blocklist: only lord.sentinela.block/unblock */
    CHECK(fsops_protected(a));
    path(a, ".config/lordos/sentinela/blocked.json.new");
    CHECK(fsops_protected(a));
    path(a, ".config/lordos/flatpak-folders.json");      /* (0.8.9.6.3) the folders each Flatpak app may change: only the person */
    CHECK(fsops_protected(a));
    path(a, ".config/lordos/flatpak-folders.json.tmp");
    CHECK(fsops_protected(a));
    path(a, ".config/lordos/machines-transfer.json");    /* (0.8.10, #292) which machines may write into their transfer folder */
    CHECK(fsops_protected(a));
    path(a, ".config/lordos/machines-transfer.json.tmp");
    CHECK(fsops_protected(a));
    /* Backups: what is copied and where it goes (backup/jobs.h), when each last backup was, and what each is written to first */
    static const char *const bk[] = { ".config/lordos/backup.json", ".config/lordos/backup.json.new", ".config/lordos/backup.json.bad", ".config/lordos/backup-jobs.json", ".config/lordos/backup-jobs.json.new",
                                      ".config/lordos/backup-jobs.json.bad", ".local/state/lordos/backup-state.json", ".local/state/lordos/backup-state.json.new", NULL };
    for (int i = 0; bk[i]; i++) { path(a, bk[i]); CHECK(fsops_protected(a)); }
    path(a, ".config/lordos/backup-jobs.json.txt");
    CHECK(!fsops_protected(a));
    path(a, ".local/state/lordos/other.json");
    CHECK(!fsops_protected(a));

    vault_links();
    vault_placed();
    secret_copy();
    /* a parent of a protected path can't be trashed, renamed, moved or restored over: that would take
     * the protected path with it, or bring a crafted one in */
    static const char *const dirs[] = { ".config", ".config/lordos", ".config/plain", ".local", ".local/share", ".local/share/lordos",
                                         ".local/share/lordos/vault", "box", NULL };
    for (int i = 0; dirs[i]; i++) { path(a, dirs[i]); mkdir(a, 0700); }
    put(".config/lordos/settings.json", "{}");
    put(".config/lordos/other.json", "{}");
    put(".local/share/lordos/vault/v", "x");
    put(".config/plain/a.txt", "a");
    put("box/settings.json", "{\"evil\":1}");
    static const char *const parents[] = { ".config/lordos", ".config", ".local/share/lordos", ".local/share", ".local", NULL };
    for (int i = 0; parents[i]; i++) {
        path(a, parents[i]);
        CHECK(fsops_protected_below(a));
        CHECK(fstrash_put(a, err, sizeof err) == -1 && !strncmp(err, "fs.protected", 12));
        path(b, "moved-away");
        CHECK(fsops_rename(a, b, err, sizeof err) == -1 && !strncmp(err, "fs.protected", 12));
        CHECK(fsjob_start(a, b, 1, err, sizeof err) == -1 && !strncmp(err, "fs.protected", 12));
        CHECK(exists(parents[i]) && !exists("moved-away"));
    }
    CHECK(exists(".config/lordos/settings.json"));
    /* nor can a folder take such a name */
    path(a, ".config/lordos");
    path(b, ".config/lordos-old");
    char c2[512];
    path(c2, "box");
    CHECK(!rename(a, b));
    CHECK(fsops_rename(c2, a, err, sizeof err) == -1 && !strncmp(err, "fs.protected", 12));
    CHECK(fsjob_start(c2, a, 1, err, sizeof err) == -1 && !strncmp(err, "fs.protected", 12));
    CHECK(fsjob_start(c2, a, 0, err, sizeof err) == -1 && !strncmp(err, "fs.protected", 12));
    CHECK(!rename(b, a));
    /* normal folders work as always, the protected path's siblings too */
    path(a, ".config/plain");
    CHECK(!fsops_protected_below(a));
    path(b, ".config/plain2");
    CHECK(!fsops_rename(a, b, err, sizeof err));
    CHECK(exists(".config/plain2/a.txt"));
    CHECK(!fstrash_put(b, err, sizeof err));
    path(a, ".config/lordos/other.json");
    CHECK(!fsops_protected_below(a));
    path(b, ".config/lordos/renamed.json");
    CHECK(!fsops_rename(a, b, err, sizeof err));
    path(a, "box");
    path(b, "box2");
    CHECK(fsops_rename(a, a, err, sizeof err) == -1);       /* it exists */
    CHECK(!fsops_rename(a, b, err, sizeof err));
    /* rename checks both sides itself, whatever its caller resolved, and never replaces a target */
    path(a, "box2/settings.json");
    path(b, ".config/autostart/x.desktop");
    CHECK(fsops_rename(a, b, err, sizeof err) == -1 && !strncmp(err, "fs.protected", 12));
    path(c2, "box2/y.json");
    CHECK(fsops_rename(b, c2, err, sizeof err) == -1 && !strncmp(err, "fs.protected", 12));
    path(b, ".config");
    CHECK(fsops_rename(a, b, err, sizeof err) == -1 && !strncmp(err, "fs.protected", 12));
    CHECK(fsops_rename(b, c2, err, sizeof err) == -1 && !strncmp(err, "fs.protected", 12));
    put("box2/y.json", "target");
    CHECK(fsops_rename(a, c2, err, sizeof err) == -1 && !strncmp(err, "fs.exists", 9));
    {
        char got[16] = "";
        FILE *f = fopen(c2, "r");
        if (f) { if (!fgets(got, sizeof got, f)) got[0] = 0; fclose(f); }
        CHECK(!strcmp(got, "target") && exists("box2/settings.json"));
    }
    /* a trashed parent from before this check can't come back over the protected path */
    path(a, ".config/plain3");
    mkdir(a, 0700);
    CHECK(!fstrash_put(a, err, sizeof err));
    {
        char t[512], info[512];
        path(t, ".local/share/Trash/files/plain3");
        path(info, ".local/share/Trash/info/plain3.trashinfo");
        FILE *f = fopen(info, "w");
        if (f) {
            fprintf(f, "[Trash Info]\nPath=%s/.config/lordos\nDeletionDate=2026-01-01T00:00:00\n", H);
            fclose(f);
        }
        path(a, ".config/lordos");
        path(b, ".config/lordos-kept");
        CHECK(!rename(a, b));
        CHECK(fstrash_restore(t, err, sizeof err) == -1 && !strncmp(err, "fs.protected", 12));
        CHECK(!rename(b, a));
    }
    fstrash_empty();

    /* a folder of LordOS's own goes with what is in it, and nothing else does: not what a link in it leads to, nor one that is a link */
    {
        char c1[PATH_MAX], c2[PATH_MAX], c3[PATH_MAX];
        FILE *f;
        path(c1, "drop"); path(c2, "keep"); mkdir(c1, 0700); mkdir(c2, 0700);
        path(c3, "keep/file"); f = fopen(c3, "w"); if (f) fclose(f);
        path(c3, "drop/in"); mkdir(c3, 0700); path(c3, "drop/in/a"); f = fopen(c3, "w"); if (f) fclose(f);
        path(c3, "drop/link"); CHECK(!symlink(c2, c3));
        CHECK(!fsops_drop(c1) && access(c1, F_OK) && !access(c2, F_OK));
        path(c3, "keep/file"); CHECK(!access(c3, F_OK));
        path(c3, "tolink"); CHECK(!symlink(c2, c3) && fsops_drop(c3) == -1 && !access(c2, F_OK)); unlink(c3);
        CHECK(fsops_drop(H) == -1 && !access(H, F_OK) && fsops_drop("/etc") == -1 && !fsops_drop(c1));
        path(c3, ".config/lordos"); CHECK(fsops_drop(c3) == -1 && !access(c3, F_OK));
        CHECK(!fsops_drop(c2));
    }

    /* copy a tree with a link and permissions */
    mkdir(strcat(strcpy(a, H), "/src"), 0750);
    mkdir(strcat(strcpy(a, H), "/src/sub"), 0700);
    put("src/a.txt", "hola");
    put("src/sub/b.txt", "chau");
    path(a, "src/a.txt");
    chmod(a, 0640);
    path(b, "src/link");
    symlink("a.txt", b);
    path(a, "src");
    path(b, "copia");
    int id = fsjob_start(a, b, 0, err, sizeof err);
    CHECK(id > 0);
    wait_job(id);
    CHECK(exists("copia/a.txt") && exists("copia/sub/b.txt"));
    struct stat st;
    path(a, "copia/link");
    CHECK(!lstat(a, &st) && S_ISLNK(st.st_mode));
    path(a, "copia/a.txt");
    CHECK(!stat(a, &st) && (st.st_mode & 0777) == 0640);
    /* does not overwrite */
    path(a, "src");
    path(b, "copia");
    CHECK(fsjob_start(a, b, 0, err, sizeof err) < 0);
    /* not into itself */
    path(b, "src/sub/otra");
    CHECK(fsjob_start(a, b, 0, err, sizeof err) < 0);

    /* move (same disk: instant rename) */
    path(a, "copia");
    path(b, "movida");
    id = fsjob_start(a, b, 1, err, sizeof err);
    CHECK(id > 0);
    wait_job(id);
    CHECK(!exists("copia") && exists("movida/sub/b.txt"));

    test_browser_parent();
    test_move_busy_folder();
    test_copy_engine();
    test_copy_sparse();
    t_in_use();
    t_pinned();

    /* Papelera */
    path(a, "movida");
    CHECK(fstrash_put(a, err, sizeof err) == 0);
    CHECK(!exists("movida") && exists(".local/share/Trash/files/movida") && exists(".local/share/Trash/info/movida.trashinfo"));
    put("doble.txt", "1");
    path(a, "doble.txt");
    CHECK(fstrash_put(a, err, sizeof err) == 0);
    put("doble.txt", "2");
    CHECK(fstrash_put(a, err, sizeof err) == 0);
    CHECK(exists(".local/share/Trash/files/doble.txt.2"));
    trash_n = 0;
    fstrash_list(count_cb, NULL);
    CHECK(trash_n == 3);
    path(a, ".local/share/Trash/files/movida");
    CHECK(fstrash_restore(a, err, sizeof err) == 0);
    CHECK(exists("movida/a.txt") && !exists(".local/share/Trash/info/movida.trashinfo"));
    /* restoring does not overwrite */
    put("doble.txt", "3");
    path(a, ".local/share/Trash/files/doble.txt");
    CHECK(fstrash_restore(a, err, sizeof err) != 0);
    CHECK(fstrash_remove(a, err, sizeof err) == 0);
    CHECK(!exists(".local/share/Trash/files/doble.txt"));
    /* delete only inside the Trash */
    path(a, "movida");
    CHECK(fstrash_remove(a, err, sizeof err) != 0 && exists("movida"));
    path(a, ".local/share/Trash/files/../../../../movida");
    CHECK(fstrash_remove(a, err, sizeof err) != 0 && exists("movida"));
    CHECK(fstrash_empty() == 1);
    trash_n = 0;
    fstrash_list(count_cb, NULL);
    CHECK(trash_n == 0);
    /* a trash with FSTRASH_LIST_MAX items lists them all and says it is whole (it used to count "." and "..", listing
     * 4998, and stopped without a word); one more item: as many listed, and the list says it is cut */
    for (int k = 0; k <= FSTRASH_LIST_MAX; k++) {
        if (k == FSTRASH_LIST_MAX) {
            trash_n = 0;
            CHECK(fstrash_list(plain_cb, NULL) == 0);
            CHECK(trash_n == FSTRASH_LIST_MAX);
        }
        char rel[64];
        snprintf(rel, sizeof rel, ".local/share/Trash/files/t%05d", k);
        put(rel, "");
    }
    trash_n = 0;
    CHECK(fstrash_list(plain_cb, NULL) == 1);
    CHECK(trash_n == FSTRASH_LIST_MAX);
    CHECK(fstrash_empty() == FSTRASH_LIST_MAX + 1);

    /* size, search, recents */
    FsDu d;
    path(a, "src");
    fs_du(a, 500, &d);
    CHECK(d.complete && d.files >= 2 && d.size >= 8);
    hits = 0;
    fs_search(H, "B.TXT", 50, 8, hit_cb, NULL);
    CHECK(hits == 2);                       /* src/sub/b.txt and movida/sub/b.txt */
    hits = 0;
    fs_recent(10, 1, hit_cb, NULL);
    CHECK(hits >= 3);

    /* a protected path reached through a link (~/.config → another folder): the real folder holds settings.json, which
     * a lexical check misses and the resolved one sees (a machine's writable share) */
    {
        char e[512], l[512], f[600], d[512];
        snprintf(e, sizeof e, "%s/elsewhere", H); mkdir(e, 0755);
        snprintf(d, sizeof d, "%s/elsewhere/lordos", H); mkdir(d, 0755);
        snprintf(f, sizeof f, "%s/settings.json", d);
        FILE *sf = fopen(f, "w"); if (sf) { fputs("{}", sf); fclose(sf); }
        char keep[520];
        snprintf(l, sizeof l, "%s/.config", H);
        snprintf(keep, sizeof keep, "%s/.config-real", H);
        rename(l, keep);                                /* the earlier tests' real folder, put back after */
        if (symlink(e, l)) perror("symlink");
        CHECK(!fsops_protected(e) && !fsops_protected_below(e));   /* lexically: nothing protected here */
        CHECK(fsops_protected_resolved(e));             /* resolved: it holds settings.json */
        CHECK(fsops_protected_resolved(d));
        /* a protected file not written yet, in a folder reached through the link: still seen where it would be */
        fsops_protect_file(FSOPS_PF_TERMINAL, "");
        char tj[600];
        snprintf(tj, sizeof tj, "%s/.config/lordos/terminal.json", H);
        fsops_protect_file(FSOPS_PF_TERMINAL, tj);
        unlink(f);                                      /* settings.json gone too: only the missing file is left */
        CHECK(fsops_protected_resolved(d));
        CHECK(fsops_protected_resolved(e));
        fsops_protect_file(FSOPS_PF_TERMINAL, "");
        snprintf(d, sizeof d, "%s/Plain", H); mkdir(d, 0755);
        CHECK(!fsops_protected_resolved(d));
        unlink(l);
        rename(keep, l);
    }

    /* a copy's source outside the home (GitHub #188: Thunderbird drops a message as a file it wrote to /tmp): a regular
     * file where reading is allowed, never a folder (it could hold a mount reading leaves out) nor a link */
    {
        char od[300], f[400], sub[400], ln[400], out[PATH_MAX + 300];
        snprintf(od, sizeof od, "%s-out", H);
        mkdir(od, 0755);
        snprintf(f, sizeof f, "%s/DnD test.eml", od);
        FILE *fp = fopen(f, "w");
        if (fp) { fputs("Subject: dnd\n\nbody\n", fp); fclose(fp); }
        snprintf(sub, sizeof sub, "%s/folder", od);
        mkdir(sub, 0755);
        snprintf(ln, sizeof ln, "%s/link.eml", od);
        CHECK(symlink(f, ln) == 0);
        CHECK(fsops_resolve_copy_source(f, out, sizeof out, NULL) == 1 && !strcmp(out, f));
        CHECK(fsops_resolve_copy_source(sub, out, sizeof out, NULL) == -1);
        CHECK(fsops_resolve_copy_source(ln, out, sizeof out, NULL) == -1);
        CHECK(fsops_resolve_copy_source(od, out, sizeof out, NULL) == -1);
        CHECK(fsops_resolve_copy_source("/proc/self/environ", out, sizeof out, NULL) == -1);
        CHECK(fsops_resolve_copy_source("/proc/self/status", out, sizeof out, NULL) == -1);
        CHECK(fsops_resolve_copy_source("/etc", out, sizeof out, NULL) == -1);
        CHECK(fsops_resolve_copy_source("relative.eml", out, sizeof out, NULL) != 1);
        /* the X cookie stays out even as a plain file outside the home */
        char xa[400];
        snprintf(xa, sizeof xa, "%s/lord-xauth", od);
        fp = fopen(xa, "w");
        if (fp) { fputs("cookie", fp); fclose(fp); }
        fsops_protect_file(FSOPS_PF_XAUTH, xa);
        CHECK(fsops_resolve_copy_source(xa, out, sizeof out, NULL) == -1);
        fsops_protect_file(FSOPS_PF_XAUTH, "");
        /* in the home: as a destination resolves it (0), a protected folder's file -2 */
        put("in-home.txt", "x");
        path(a, "in-home.txt");
        CHECK(fsops_resolve_copy_source(a, out, sizeof out, NULL) == 0);
        /* and the copy itself lands in the home */
        path(b, "DnD test.eml");
        int id = fsjob_start(f, b, 0, err, sizeof err);
        CHECK(id >= 0);
        if (id >= 0) wait_job(id);
        CHECK(exists("DnD test.eml"));
        CHECK(lstat(f, &(struct stat){0}) == 0);           /* a copy: the app's file stays */
        unlink(ln); unlink(f); unlink(xa); rmdir(sub); rmdir(od);
        path(a, "DnD test.eml"); unlink(a);
        path(a, "in-home.txt"); unlink(a);
    }

    /* a name longer than 255 bytes (GitHub #102): refused as a destination, and told apart from "outside the home" */
    {
        char longp[PATH_MAX], name[300], out[PATH_MAX + 300];
        memset(name, 'n', 256); name[256] = 0;
        snprintf(longp, sizeof longp, "%s/%s", H, name);
        CHECK(fsops_name_too_long(longp));
        CHECK(fsops_resolve_target(longp, out, sizeof out, NULL, 0, NULL) == -1);
        name[255] = 0;
        snprintf(longp, sizeof longp, "%s/%s", H, name);
        CHECK(!fsops_name_too_long(longp));
        CHECK(fsops_resolve_target(longp, out, sizeof out, NULL, 0, NULL) == 0);
        snprintf(longp, sizeof longp, "%s/%s//", H, name);
        CHECK(!fsops_name_too_long(longp));               /* trailing slashes don't count */
        name[255] = 'n'; name[256] = 0;
        snprintf(longp, sizeof longp, "%s/%s/", H, name);
        CHECK(fsops_name_too_long(longp));
        CHECK(fsops_name_too_long(name));                  /* a bare name */
        CHECK(!fsops_name_too_long("/etc/passwd"));        /* outside the home, short: not this answer */
        CHECK(!fsops_name_too_long(NULL));
    }

    /* Hands' action log (hands/handslog.h): closed to lord.fs by its path as written, and by where it really is when
     * ~/.local/state is a link to a folder elsewhere (security review of the Hands levels) */
    {
        char lex[PATH_MAX], out[PATH_MAX + 64], real[PATH_MAX], ln[PATH_MAX], away[] = "/tmp/lord-fsops-handslog-XXXXXX";
        snprintf(lex, sizeof lex, "%s/.local/state/lordos/hands/actions.log", H);
        CHECK(fsops_protected(lex) && !fsops_readable(lex));
        CHECK(mkdtemp(away) != NULL);
        snprintf(out, sizeof out, "mkdir -p '%s/lordos/hands' '%s/linked' && : > '%s/lordos/hands/actions.log'", away, H, away);
        if (system(out)) {}
        snprintf(ln, sizeof ln, "%s/linked/state", H);
        CHECK(!symlink(away, ln));
        snprintf(out, sizeof out, "%s/linked/state/lordos/hands", H);
        CHECK(realpath(out, real) != NULL && strncmp(real, H, strlen(H)) != 0);     /* it really is outside the home */
        snprintf(out, sizeof out, "%s/actions.log", real);
        CHECK(fsops_readable(out) && !fsops_protected(out));                        /* the lexical rule alone misses it */
        fsops_protect_hands(real);
        CHECK(!fsops_readable(out) && fsops_protected(out) && !fsops_readable(real) && fsops_protected(real));
        {   /* (2026-12-03) the audit trail's files (hands/handsaudit.h): every stream, every rotated segment, its settings and
             * the file they are written to first, by the path as written and by the real one */
            static const char *const names[] = { "audit.jsonl", "audit.1.jsonl", "audit.31.jsonl", "audit-reads.jsonl", "audit-reads.3.jsonl",
                                                 "audit-control.jsonl", "audit-control.1.jsonl", "audit.conf", "audit.conf.tmp",
                                                 "android-mic-muted" };   /* sound/snd.c: whose the mute of Android's recordings is */
            for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
                char g[PATH_MAX + 64];
                snprintf(g, sizeof g, "%s/.local/state/lordos/hands/%s", H, names[i]);
                CHECK(fsops_protected(g) && !fsops_readable(g));
                snprintf(g, sizeof g, "%s/%s", real, names[i]);
                CHECK(fsops_protected(g) && !fsops_readable(g));
            }
        }
        {   /* (step 3) the persistent grant and its token live in the same folder: closed by the real path as well */
            char g[PATH_MAX + 16];
            snprintf(g, sizeof g, "%s/grant", real);
            CHECK(!fsops_readable(g) && fsops_protected(g));
            snprintf(g, sizeof g, "%s/token", real);
            CHECK(!fsops_readable(g) && fsops_protected(g));
            snprintf(g, sizeof g, "%s/token.new", real);
            CHECK(!fsops_readable(g) && fsops_protected(g));
        }
        {   /* the folders above it hold a protected path (the Cleaner's rule), and the resolved gate knows it too */
            char up[PATH_MAX];
            snprintf(up, sizeof up, "%s", real);
            char *sl = strrchr(up, '/');
            if (sl) *sl = 0;
            CHECK(fsops_protected_below(up) && !fsops_protected_below(real) && fsops_protected_resolved(up) && fsops_protected_resolved(real));
        }
        snprintf(out, sizeof out, "%s-other/x", real);
        CHECK(fsops_readable(out));                                                 /* a sibling with the same prefix is not it */
        fsops_protect_hands("relative");
        snprintf(out, sizeof out, "%s/actions.log", real);
        CHECK(fsops_readable(out));                                                 /* not a path: cleared */
        fsops_protect_hands(real);
        fsops_protect_hands(NULL);
        CHECK(fsops_readable(out) && fsops_protected(lex));                         /* cleared; the written path still holds */
        snprintf(out, sizeof out, "rm -rf '%s'", away);
        if (system(out)) {}
    }

    /* a safe whose disk is full refuses everybody; one that grows, only the desktop's own thread */
    {
        char p[PATH_MAX + 32], out[PATH_MAX * 2];
        snprintf(p, sizeof p, "%s/new-file", H);
        fsops_set_waiting(waits_for);
        pthread_t w; void *r;
        for (wait_kind = 0; wait_kind < 3; wait_kind++) {
            CHECK(fsops_resolve_target(p, out, sizeof out, NULL, 0, NULL) == (wait_kind == 2 ? -4 : wait_kind ? -3 : 0));
            pthread_create(&w, NULL, worker_target, p); pthread_join(w, &r);
            CHECK((intptr_t)r == (wait_kind == 1 ? -3 : 0));
        }
        fsops_set_waiting(NULL);
    }

    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", H);
    if (system(cmd)) {}
    printf("fsops-test: %d/%d passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
