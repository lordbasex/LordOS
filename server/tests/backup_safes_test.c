/* backup_safes_test.c — Backups with sparse files and safes (src/backup/engine.c, docs/ENCRYPTED-DISKS.md section 9):
 *   holes stay holes, in the copy and on restore, on the same file system and on another, encrypted or not
 *   an open safe is never copied: open before, opened in the middle, opened and closed in the middle; its last copy stays
 *   restoring never replaces an open safe's file
 *   sharing blocks with the previous copy (a pretend FICLONE here; the real one with BACKUP_TEST_DIR on Btrfs or XFS)
 *   killed in the middle of a copy and of a restore, many times; and what a power cut needs: a file that has its size before
 *   its data is on the disk before it gets its final name (every fsync and rename of the engine is watched)
 *
 *   BACKUP_TEST_DIR=folder   where to work, instead of /tmp    BACKUP_TEST_OTHER=folder   the other file system (/dev/shm) */
#pragma GCC diagnostic ignored "-Wformat-truncation"
#include "backup/crypt.h"
#include "backup/engine.h"
#include "fsops.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/fs.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)
#define MB (1024L * 1024)
#define SAFE_SIZE (256 * MB)

static char T[600], O[600], H[700], M[700], B[700];      /* here, the other file system, home, machine folder, restored to */
static time_t clock_ = 1790000000;                       /* each snapshot an hour after the last one */

/* ---- the engine's calls, watched ---- */

static struct { dev_t dev; ino_t ino; } synced[4096];
static int nsynced, watch, unsynced, no_links, fake_clone, clones;
static long fake_free = -1;
static int full_until;                                   /* ENOSPC while there are more snapshots than this */
static char full_machine[700];

static void step(void);
int __real_fsync(int fd);
int __wrap_fsync(int fd);
int __wrap_fsync(int fd) {
    struct stat st;
    step();
    if (watch && nsynced < 4096 && !fstat(fd, &st)) { synced[nsynced].dev = st.st_dev; synced[nsynced++].ino = st.st_ino; }
    return __real_fsync(fd);
}
int __real_rename(const char *a, const char *b);
int __wrap_rename(const char *a, const char *b);
int __wrap_rename(const char *a, const char *b) {
    struct stat st;
    if (watch && !lstat(a, &st) && S_ISREG(st.st_mode)) {
        int fd = open(a, O_RDONLY), hole = lseek(fd, 0, SEEK_HOLE) < st.st_size, hit = 0;
        close(fd);
        for (int i = 0; i < nsynced; i++) hit |= synced[i].dev == st.st_dev && synced[i].ino == st.st_ino;
        if (hole && !hit) unsynced++;
    }
    if (fake_free >= 0 && strstr(b, "/.deleting-")) fake_free += 100 * MB;
    step();
    int r = __real_rename(a, b);
    step();
    return r;
}
int __real_link(const char *a, const char *b);
int __wrap_link(const char *a, const char *b);
int __wrap_link(const char *a, const char *b) { if (no_links) { errno = EPERM; return -1; } return __real_link(a, b); }
int __real_linkat(int a, const char *b, int c, const char *d, int e);
int __wrap_linkat(int a, const char *b, int c, const char *d, int e);
int __wrap_linkat(int a, const char *b, int c, const char *d, int e) { if (no_links) { errno = EPERM; return -1; } return __real_linkat(a, b, c, d, e); }
int __real_statvfs(const char *p, struct statvfs *v);
int __wrap_statvfs(const char *p, struct statvfs *v);
int __wrap_statvfs(const char *p, struct statvfs *v) {
    int r = __real_statvfs(p, v);
    if (fake_free >= 0) { v->f_frsize = 1; v->f_bavail = (fsblkcnt_t)fake_free; }
    return r;
}
/* the process dies at its n-th call that changes something: every moment of a copy or a restore, one by one */
static long die_at;
static void step(void) { if (die_at && !--die_at) { raise(SIGKILL); for (;;) pause(); } }
static int is_full(void) { static char ids[64][BK_ID_LEN]; return full_until && bk_list(full_machine, ids, 64) > full_until; }
ssize_t __real_copy_file_range(int a, off_t *b, int c, off_t *d, size_t n, unsigned f);
ssize_t __wrap_copy_file_range(int a, off_t *b, int c, off_t *d, size_t n, unsigned f);
ssize_t __wrap_copy_file_range(int a, off_t *b, int c, off_t *d, size_t n, unsigned f) {
    if (is_full()) { errno = ENOSPC; return -1; }
    step();
    return __real_copy_file_range(a, b, c, d, n, f);
}
ssize_t __real_pwrite(int fd, const void *p, size_t n, off_t at);
ssize_t __wrap_pwrite(int fd, const void *p, size_t n, off_t at);
ssize_t __wrap_pwrite(int fd, const void *p, size_t n, off_t at) {
    if (is_full()) { errno = ENOSPC; return -1; }
    step();
    return __real_pwrite(fd, p, n, at);
}
int __real_ioctl(int fd, unsigned long what, ...);
int __wrap_ioctl(int fd, unsigned long what, ...);
int __wrap_ioctl(int fd, unsigned long what, ...) {
    va_list ap;
    va_start(ap, what);
    long arg = va_arg(ap, long);
    va_end(ap);
    if (what != FICLONE) return __real_ioctl(fd, what, arg);
    if (!fake_clone) { int r = __real_ioctl(fd, what, arg); clones += !r; return r; }
    static char buf[1 << 20];
    ssize_t k;
    for (off_t at = 0; (k = pread((int)arg, buf, sizeof buf, at)) > 0; at += k) if (__real_pwrite(fd, buf, (size_t)k, at) != k) return -1;
    clones++;
    return 0;
}

/* ---- files ---- */

static const char *in(const char *dir, const char *rel) { static char p[4][PATH_MAX]; static int i; char *o = p[i++ & 3]; snprintf(o, PATH_MAX, "%s/%s", dir, rel); return o; }
static const char *of(const char *id, const char *rel) { static char p[4][PATH_MAX]; static int i; char *o = p[i++ & 3]; snprintf(o, PATH_MAX, "%s/%s/%s", M, id, rel); return o; }
static struct stat at(const char *p) { struct stat st; if (lstat(p, &st)) memset(&st, 0, sizeof st); return st; }
static long disk_mb(const char *p) { return (long)(at(p).st_blocks * 512 / MB); }

static struct timespec last;             /* when a file was last written to or cut */
static void data(const char *p, off_t where, size_t n, unsigned seed) {
    /* the kernel dates files by its ticks, and in a busy virtual machine one can last more than any fixed wait: two writes in one have the same date */
    struct timespec t;
    while (!clock_gettime(CLOCK_REALTIME_COARSE, &t) && t.tv_sec == last.tv_sec && t.tv_nsec == last.tv_nsec) usleep(500);
    int fd = open(p, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    unsigned char *b = malloc(n);
    unsigned x = seed * 2654435761u + 1;
    for (size_t i = 0; i < n; i++) { x = x * 1103515245u + 12345; b[i] = (unsigned char)(x >> 16) | 1; }
    if (fd < 0 || __real_pwrite(fd, b, n, where) != (ssize_t)n) { perror(p); exit(2); }
    free(b);
    close(fd);
    clock_gettime(CLOCK_REALTIME_COARSE, &last);
}
static void size_to(const char *p, off_t n) { int fd = open(p, O_RDWR | O_CREAT | O_CLOEXEC, 0600); if (fd < 0 || ftruncate(fd, n)) { perror(p); exit(2); } close(fd); clock_gettime(CLOCK_REALTIME_COARSE, &last); }

/* like a safe: its header, and 20 MB of data spread over 256 MB */
static void make_safe(const char *p, unsigned seed) {
    data(p, 0, 65536, seed);
    int fd = open(p, O_RDWR | O_CLOEXEC);
    if (__real_pwrite(fd, "LUKS\xba\xbe", 6, 0) != 6) exit(2);
    close(fd);
    for (int i = 0; i < 20; i++) data(p, 16 * MB + i * 11 * MB, MB, seed + (unsigned)i);
    size_to(p, SAFE_SIZE);
}

static int same(const char *a, const char *b) {
    int x = open(a, O_RDONLY | O_CLOEXEC), y = open(b, O_RDONLY | O_CLOEXEC), ok = x >= 0 && y >= 0;
    static char p[1 << 20], q[1 << 20];
    while (ok) {
        ssize_t n = read(x, p, sizeof p), m = 0, k;
        while (m < n && (k = read(y, q + m, (size_t)(n - m))) > 0) m += k;
        if (n <= 0) { ok = n == 0 && read(y, q, 1) == 0; break; }
        ok = m == n && !memcmp(p, q, (size_t)n);
    }
    if (x >= 0) close(x);
    if (y >= 0) close(y);
    return ok;
}

static void wipe(const char *dir) { char c[PATH_MAX]; snprintf(c, sizeof c, "chmod -R u+w '%s' 2>/dev/null; find '%s' -mindepth 1 -delete", dir, dir); if (system(c)) { /* checked by what follows */ } }
static void fresh(void) {
    wipe(T); wipe(O);
    snprintf(H, sizeof H, "%s/home", T);
    snprintf(B, sizeof B, "%s/back", T);
    mkdir(H, 0700); mkdir(B, 0700); mkdir(in(H, "Docs"), 0700);
    fsops_init(T, "test-user");
}

/* ---- the safes that are open ---- */

static struct { dev_t dev; ino_t ino; } open_[4];
static int nopen, asked, open_after, close_after;        /* open_after: from the n-th question on */
static void set_open(const char *p) { struct stat st = at(p); open_[nopen].dev = st.st_dev; open_[nopen++].ino = st.st_ino; }
static int in_use(BkRun *r, dev_t dev, ino_t ino) {
    (void)r;
    for (int i = 0; i < nopen; i++) if (open_[i].dev == dev && open_[i].ino == ino) { asked++; return asked > open_after && (!close_after || asked <= close_after); }
    return 0;
}
static void none_open(void) { nopen = asked = open_after = close_after = 0; }
static int path_in_use(const char *real) { struct stat st = at(real); for (int i = 0; i < nopen; i++) if (open_[i].dev == st.st_dev && open_[i].ino == st.st_ino) return 1; return 0; }

static BkRun r;
static int (*during)(BkRun *);
static int snap(const uint8_t *key) {
    memset(&r, 0, sizeof r);
    r.home = H; r.machine = M; r.min_free = 1; r.key = key; r.in_use = in_use; r.checkpoint = during;
    int rc = bk_snapshot(&r, clock_ += 3600);
    if (rc < 0) fprintf(stderr, "snapshot: %s\n", r.error);
    return rc;
}
static BkRestore rest(const char *id, const char *rel, int replace, const uint8_t *key) {
    BkRestore o = { .key = key };
    bk_restore(M, id, rel, B, replace, " (restored)", &o);
    return o;
}
static void keep(char id[BK_ID_LEN]) { memcpy(id, r.id, BK_ID_LEN); }

/* ---- holes ---- */

static void test_holes(const char *dest, const char *what) {
    fresh();
    none_open();
    snprintf(M, sizeof M, "%s/dest/" BK_DIRNAME "/m", dest);
    static const char *const f[] = { "start", "middle", "end", "only", "none", "odd", "small", "tiny", "Docs/Papers.safe" };
    size_to(in(H, "start"), 40 * MB); data(in(H, "start"), 39 * MB, MB, 1);
    data(in(H, "middle"), 0, MB, 2); data(in(H, "middle"), 30 * MB, MB, 3);
    data(in(H, "end"), 0, MB, 4); size_to(in(H, "end"), 40 * MB + 5);
    size_to(in(H, "only"), 40 * MB + 123);
    data(in(H, "none"), 0, 9 * MB + 77, 5);
    data(in(H, "odd"), 5 * MB + 13, 3, 6); data(in(H, "odd"), 20 * MB - 1, 2, 7); size_to(in(H, "odd"), 30 * MB + 1);
    data(in(H, "small"), 65536, 10, 8);
    data(in(H, "tiny"), 0, 3, 9);
    make_safe(in(H, "Docs/Papers.safe"), 100);
    uint8_t key[BKC_KEY];
    for (int enc = 0; enc < 2; enc++) {
        if (enc) { snprintf(M, sizeof M, "%s/dest2/" BK_DIRNAME "/m", dest); char c[PATH_MAX]; snprintf(c, sizeof c, "mkdir -p '%s'", M); CHECK(!system(c) && !bkc_setup(M, "a long test passphrase", key), "encryption"); }
        watch = 1; nsynced = unsynced = 0;
        CHECK(!snap(enc ? key : NULL) && !r.errors, "%s: a snapshot (%llu errors)", what, (unsigned long long)r.errors);
        if (!enc) {
            uint64_t real = 0;
            for (size_t i = 0; i < sizeof f / sizeof *f; i++) {
                real += (uint64_t)at(in(H, f[i])).st_blocks * 512;
                CHECK(same(in(H, f[i]), of(r.id, f[i])), "%s: %s: the same bytes", what, f[i]);
                CHECK(at(of(r.id, f[i])).st_blocks <= at(in(H, f[i])).st_blocks + 256, "%s: %s: %lld blocks became %lld", what, f[i], (long long)at(in(H, f[i])).st_blocks, (long long)at(of(r.id, f[i])).st_blocks);
            }
            CHECK(r.copied_bytes <= real + MB, "%s: only what the files hold counts as copied (%llu of %llu)", what, (unsigned long long)r.copied_bytes, (unsigned long long)real);
            CHECK(r.bytes == r.total_bytes, "%s: the progress reaches the end (%llu of %llu)", what, (unsigned long long)r.bytes, (unsigned long long)r.total_bytes);
        }
        CHECK(!unsynced, "%s: %d sparse files got their final name before being on the disk", what, unsynced);
        unsynced = 0;
        BkRestore o = rest(r.id, "", 0, enc ? key : NULL);
        CHECK(o.files == sizeof f / sizeof *f && !o.errors, "%s: restored (%llu, %s)", what, (unsigned long long)o.files, o.error);
        CHECK(!unsynced, "%s: %d restored files got their final name before being on the disk", what, unsynced);
        watch = 0;
        for (size_t i = 0; i < sizeof f / sizeof *f; i++) {
            CHECK(same(in(H, f[i]), in(B, f[i])), "%s: %s restored: the same bytes%s", what, f[i], enc ? " (encrypted)" : "");
            CHECK(at(in(B, f[i])).st_blocks <= at(in(H, f[i])).st_blocks + 512, "%s: %s restored%s: %lld blocks became %lld", what, f[i], enc ? " (encrypted)" : "",
                  (long long)at(in(H, f[i])).st_blocks, (long long)at(in(B, f[i])).st_blocks);
        }
        wipe(B);
    }
}

/* ---- an open safe ---- */

#define SAFE "Docs/Papers.safe"
static int write_now(BkRun *x) {             /* written to in the middle of its copy, as an open one is */
    static uint64_t last;
    if (x->bytes < last) last = 0;
    if (x->bytes > last + 8 * MB) { last = x->bytes; data(in(H, SAFE), 200 * MB, 4096, (unsigned)(last / MB)); }
    return 0;
}

static void test_open(const char *dest, const char *what) {
    char id1[BK_ID_LEN], id2[BK_ID_LEN], id3[BK_ID_LEN];
    fresh();
    none_open();
    snprintf(M, sizeof M, "%s/dest/" BK_DIRNAME "/m", dest);
    make_safe(in(H, SAFE), 1);
    data(in(H, "note"), 0, 100, 1);

    set_open(in(H, SAFE));
    CHECK(!snap(NULL) && !r.errors, "%s: with a safe open", what);
    CHECK(!at(of(r.id, SAFE)).st_ino && at(of(r.id, "note")).st_ino, "%s: it isn't copied, the rest is", what);
    CHECK(r.copied_bytes == 100, "%s: and not a byte of it was read for nothing (%llu)", what, (unsigned long long)r.copied_bytes);
    CHECK(r.safes_open == 1 && !strcmp(r.safes[0].name, "Papers") && !r.safes[0].copied, "%s: and it is said: %s, never", what, r.safes[0].name);

    none_open();
    CHECK(!snap(NULL) && !r.safes_open && same(in(H, SAFE), of(r.id, SAFE)), "%s: closed, it is copied", what);
    keep(id1);
    time_t made = bk_id_time(id1);
    ino_t copy = at(of(id1, SAFE)).st_ino;

    set_open(in(H, SAFE));
    CHECK(!snap(NULL) && !r.safes_open && at(of(r.id, SAFE)).st_ino == copy, "%s: open but the same as its copy: nothing to say", what);
    data(in(H, SAFE), 100 * MB, 4096, 50);
    CHECK(!snap(NULL) && !r.errors && r.safes_open == 1, "%s: open and changed", what);
    keep(id2);
    CHECK(at(of(id2, SAFE)).st_ino == copy, "%s: the copy it had is in this snapshot too", what);
    CHECK(r.safes[0].copied && r.safes[0].copied <= made, "%s: and it says since when (%ld, made %ld)", what, (long)r.safes[0].copied, (long)made);
    CHECK(r.bytes == r.total_bytes, "%s: the progress reaches the end", what);

    /* the older snapshots go: the copy and its date stay */
    time_t since = r.safes[0].copied;
    bk_delete(M, id1);
    CHECK(!snap(NULL) && at(of(r.id, SAFE)).st_ino == copy && r.safes[0].copied <= since + 7200, "%s: the first snapshot deleted, its copy is still here (%ld, %ld)", what, (long)r.safes[0].copied, (long)since);

    /* by its device and inode, not by its path */
    rename(in(H, SAFE), in(H, "Docs/Elsewhere.safe"));
    make_safe(in(H, SAFE), 70);
    CHECK(!snap(NULL) && r.safes_open == 1 && !strcmp(r.safes[0].name, "Elsewhere") && !r.safes[0].copied, "%s: moved while it is open: it is still the open one (%s)", what, r.safes[0].name);
    CHECK(same(in(H, SAFE), of(r.id, SAFE)) && !at(of(r.id, "Docs/Elsewhere.safe")).st_ino, "%s: and the other one at its path is copied", what);
    unlink(in(H, SAFE));
    rename(in(H, "Docs/Elsewhere.safe"), in(H, SAFE));
    none_open();
    CHECK(!snap(NULL) && same(in(H, SAFE), of(r.id, SAFE)), "%s: closed again, copied", what);
    keep(id3);
    copy = at(of(id3, SAFE)).st_ino;

    /* opened in the middle of its copy */
    data(in(H, SAFE), 100 * MB, 4096, 51);
    set_open(in(H, SAFE));
    open_after = 5;
    CHECK(!snap(NULL) && r.safes_open == 1 && at(of(r.id, SAFE)).st_ino == copy, "%s: opened while it is copied: it counts as open (%llu asked %d)", what, (unsigned long long)r.safes_open, asked);
    CHECK(!at(in(M, "x")).st_ino && !at(of(r.id, SAFE ".bkpart~")).st_ino, "%s: nothing half copied is left", what);
    /* opened only at the last question, when all the bytes were copied */
    none_open();
    CHECK(!snap(NULL) && !r.safes_open, "%s: closed", what);
    copy = at(of(r.id, SAFE)).st_ino;
    data(in(H, SAFE), 100 * MB, 4096, 52);
    set_open(in(H, SAFE));
    open_after = 1 << 30;
    CHECK(!snap(NULL) && !r.safes_open, "%s: how many questions a copy has", what);
    int n = asked;
    copy = at(of(r.id, SAFE)).st_ino;
    data(in(H, SAFE), 100 * MB, 4096, 53);
    asked = 0; open_after = n - 1;
    CHECK(!snap(NULL) && r.safes_open == 1 && at(of(r.id, SAFE)).st_ino == copy, "%s: opened at the very end", what);
    /* opened and closed in the middle, every time: written to, and never seen open */
    none_open();
    during = write_now;
    data(in(H, SAFE), 100 * MB, 4096, 54);
    CHECK(!snap(NULL) && r.safes_open == 1 && at(of(r.id, SAFE)).st_ino == copy, "%s: a safe that keeps changing isn't copied half way (%llu)", what, (unsigned long long)r.safes_open);
    during = NULL;
    CHECK(!snap(NULL) && !r.safes_open && same(in(H, SAFE), of(r.id, SAFE)), "%s: when it stops, it is", what);
    /* another file that keeps changing is still copied as it is found, as before */
    unlink(in(H, SAFE));
    data(in(H, SAFE), 0, 65536, 3); size_to(in(H, SAFE), SAFE_SIZE);
    during = write_now;
    CHECK(!snap(NULL) && !r.safes_open && r.copied, "%s: a file that isn't a safe and keeps changing", what);
    during = NULL;
}

static void test_open_more(void) {
    char id[BK_ID_LEN];
    fresh();
    none_open();
    uint8_t key[BKC_KEY];
    snprintf(M, sizeof M, "%s/dest/" BK_DIRNAME "/m", T);
    char c[PATH_MAX];
    snprintf(c, sizeof c, "mkdir -p '%s'", M);
    CHECK(!system(c) && !bkc_setup(M, "a long test passphrase", key), "encryption");
    make_safe(in(H, SAFE), 1);
    CHECK(!snap(key), "encrypted: closed");
    keep(id);
    data(in(H, SAFE), 100 * MB, 4096, 9);
    set_open(in(H, SAFE));
    int kept = snap(key);
    CHECK(!kept && r.safes_open == 1 && at(of(r.id, SAFE)).st_ino == at(of(id, SAFE)).st_ino, "encrypted: an open one keeps its copy (%d %s, %llu open, %llu linked, %llu copied, inodes %lu %lu)", kept, r.error,
          (unsigned long long)r.safes_open, (unsigned long long)r.linked, (unsigned long long)r.copied, (unsigned long)at(of(r.id, SAFE)).st_ino, (unsigned long)at(of(id, SAFE)).st_ino);
    CHECK(rest(r.id, SAFE, 0, key).files == 1 && at(in(B, SAFE)).st_size == SAFE_SIZE, "encrypted: which restores");

    /* a destination without hard links: the copy is copied, holes and date included */
    fresh();
    none_open();
    make_safe(in(H, SAFE), 1);
    no_links = 1;
    CHECK(!snap(NULL), "no hard links: closed");
    keep(id);
    char was[PATH_MAX];
    snprintf(was, sizeof was, "%s/was", T);
    CHECK(!rename(of(id, "Docs/Papers.safe"), was) && !system((snprintf(c, sizeof c, "cp -a --sparse=always '%s' '%s'", was, of(id, SAFE)), c)), "(kept)");
    data(in(H, SAFE), 100 * MB, 4096, 9);
    set_open(in(H, SAFE));
    CHECK(!snap(NULL) && r.safes_open == 1 && same(was, of(r.id, SAFE)) && disk_mb(of(r.id, SAFE)) < 40, "no hard links: its copy is there, with its holes (%ld MB)", disk_mb(of(r.id, SAFE)));
    CHECK(r.safes[0].copied && r.safes[0].copied <= bk_id_time(id), "no hard links: since when (%ld)", (long)r.safes[0].copied);
    CHECK(!snap(NULL) && r.safes[0].copied <= bk_id_time(id), "no hard links: and the next time the same");
    no_links = 0;
}

/* restoring over an open one, and over one opened while it is being restored */
static int opens_during(const char *real) { static int n; return strstr(real, "Late.safe") && ++n > 1; }
static void test_restore_open(void) {
    char id[BK_ID_LEN];
    fresh();
    none_open();
    snprintf(M, sizeof M, "%s/dest/" BK_DIRNAME "/m", T);
    make_safe(in(H, SAFE), 1);
    make_safe(in(H, "Late.safe"), 2);
    CHECK(!snap(NULL), "a snapshot");
    keep(id);
    mkdir(in(B, "Docs"), 0700);
    make_safe(in(B, SAFE), 30);
    make_safe(in(B, "Late.safe"), 31);
    for (int i = 0; i < 2; i++) utimensat(AT_FDCWD, in(B, i ? SAFE : "Late.safe"), (struct timespec[2]){ { 1700000000, 0 }, { 1700000000, 0 } }, 0);
    ino_t was = at(in(B, SAFE)).st_ino, late = at(in(B, "Late.safe")).st_ino;
    set_open(in(B, SAFE));
    fsops_set_in_use(path_in_use);
    BkRestore o = rest(id, SAFE, 1, NULL);
    CHECK(at(in(B, SAFE)).st_ino == was, "an open safe's file isn't replaced");
    CHECK(o.files == 1 && o.kept_both == 1 && !o.replaced && same(in(H, SAFE), in(B, "Docs/Papers (restored).safe")), "the copy is next to it (%llu %llu)", (unsigned long long)o.kept_both, (unsigned long long)o.replaced);
    fsops_set_in_use(opens_during);
    o = rest(id, "Late.safe", 1, NULL);
    CHECK(at(in(B, "Late.safe")).st_ino == late && o.kept_both == 1 && !o.replaced && same(in(H, "Late.safe"), in(B, "Late (restored).safe")), "nor one opened while it was being restored");
    fsops_set_in_use(NULL);
    o = rest(id, SAFE, 1, NULL);
    CHECK(o.replaced == 1 && same(in(H, SAFE), in(B, SAFE)), "closed, it is replaced");
}

/* ---- only what changed, where blocks can be shared ---- */

static void test_share(const char *dest, const char *what, int real) {
    char id[BK_ID_LEN];
    fresh();
    none_open();
    snprintf(M, sizeof M, "%s/dest/" BK_DIRNAME "/m", dest);
    make_safe(in(H, SAFE), 1);
    CHECK(!snap(NULL), "%s: first", what);
    keep(id);
    fake_clone = !real;
    clones = 0;
    data(in(H, SAFE), 17 * MB + 4096, 4096, 90);                    /* in what it had */
    data(in(H, SAFE), 200 * MB, 8192, 91);                           /* in a hole */
    int fd = open(in(H, SAFE), O_RDWR | O_CLOEXEC);
    int punched = !fallocate(fd, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, 27 * MB, MB);
    close(fd);
    watch = 1; nsynced = unsynced = 0;
    CHECK(!snap(NULL) && !r.errors && same(in(H, SAFE), of(r.id, SAFE)), "%s: changed: the same bytes", what);
    CHECK(clones == 1, "%s: from the previous copy (%d)", what, clones);
    CHECK(r.copied_bytes == 12288, "%s: 12 KB changed, %llu bytes stored", what, (unsigned long long)r.copied_bytes);
    CHECK(!punched || disk_mb(of(r.id, SAFE)) <= 20, "%s: what became a hole is one (%ld MB)", what, disk_mb(of(r.id, SAFE)));
    CHECK(!unsynced, "%s: on the disk before its name", what);
    watch = 0;
    CHECK(!same(of(id, SAFE), of(r.id, SAFE)), "%s: and the previous copy is as it was", what);
    /* shorter, longer, not whole blocks */
    size_to(in(H, SAFE), 100 * MB + 77);
    CHECK(!snap(NULL) && same(in(H, SAFE), of(r.id, SAFE)), "%s: shorter", what);
    data(in(H, SAFE), 100 * MB + 70, 5000, 92);
    CHECK(!snap(NULL) && same(in(H, SAFE), of(r.id, SAFE)), "%s: longer", what);
    /* a previous copy gone bad under the same date is put right when the file changes */
    struct stat good = at(of(r.id, SAFE));
    data(of(r.id, SAFE), 16 * MB, 4096, 93);
    utimensat(AT_FDCWD, of(r.id, SAFE), (struct timespec[2]){ good.st_atim, good.st_mtim }, 0);
    data(in(H, SAFE), 0, 100, 94);
    CHECK(!snap(NULL) && same(in(H, SAFE), of(r.id, SAFE)), "%s: a bad previous copy isn't carried", what);
    fake_clone = 0;
}

/* ---- out of space: what a sparse file needs is what it holds ---- */

static void test_full(void) {
    static char ids[64][BK_ID_LEN];
    fresh();
    none_open();
    snprintf(M, sizeof M, "%s/dest/" BK_DIRNAME "/m", T);
    snprintf(full_machine, sizeof full_machine, "%s", M);
    clock_ = time(NULL) - 10 * 3600;                                 /* the last 24 hours: all of them stay */
    for (int i = 0; i < 5; i++) { data(in(H, "n"), 0, 10, (unsigned)i); CHECK(!snap(NULL), "one of five"); }
    make_safe(in(H, SAFE), 1);
    fake_free = 2;
    full_until = 4;                                                  /* one deleted is enough: 100 MB for its 20 */
    CHECK(!snap(NULL) && same(in(H, SAFE), of(r.id, SAFE)), "a sparse file on a full disk (%s)", r.error);
    full_until = 0;
    fake_free = -1;
    int n = bk_list(M, ids, 64);
    CHECK(n == 5, "one old snapshot was deleted for it, not all of them (%d left)", n - 1);
}

/* ---- killed in the middle ---- */

static int complete(const char *id, const char *rel) { return at(of(id, rel)).st_ino && same(in(H, rel), of(id, rel)); }
static void test_killed(const char *dest, const char *what) {
    static char ids[256][BK_ID_LEN];
    static const char *const f[] = { "a-first", SAFE, "b-dense", "z-last" };
    fresh();
    none_open();
    snprintf(M, sizeof M, "%s/dest/" BK_DIRNAME "/m", dest);
    make_safe(in(H, SAFE), 1);
    size_to(in(H, "a-first"), 60 * MB); data(in(H, "a-first"), 59 * MB, MB, 3);
    data(in(H, "b-dense"), 0, 20 * MB, 4);
    data(in(H, "z-last"), 0, 10, 5);
    int stopped = 0, done = 0;
    for (int i = 1, st = 1; i < 400 && st; i++) {
        clock_ += 3600;
        pid_t p = fork();
        if (!p) { memset(&r, 0, sizeof r); r.home = H; r.machine = M; r.min_free = 1; die_at = i; bk_snapshot(&r, clock_); _exit(0); }
        waitpid(p, &st, 0);
        stopped += WIFSIGNALED(st);
        int n = bk_list(M, ids, 256);
        for (int k = done; k < n; k++) for (int j = 0; j < 4; j++) CHECK(complete(ids[k], f[j]), "%s: killed at step %d: %s is in the list and %s isn't complete", what, i, ids[k], f[j]);
        done = n;
        data(in(H, i & 1 ? "a-first" : SAFE), 59 * MB, 4096, (unsigned)i + 200);
        if (i % 3 == 0) data(in(H, "b-dense"), 5 * MB, 4096, (unsigned)i + 300);
    }
    CHECK(stopped > 10, "%s: a copy killed at each of its %d steps", what, stopped);
    CHECK(!snap(NULL) && !r.errors, "%s: the next one ends", what);
    for (int j = 0; j < 4; j++) CHECK(complete(r.id, f[j]), "%s: after the kills: %s", what, f[j]);
    CHECK(disk_mb(of(r.id, SAFE)) < 40, "%s: with its holes (%ld MB)", what, disk_mb(of(r.id, SAFE)));
    DIR *d = opendir(M);
    int junk = 0;
    for (struct dirent *e; d && (e = readdir(d));) junk += e->d_name[0] == '.' && e->d_name[1] && e->d_name[1] != '.';
    if (d) closedir(d);
    CHECK(!junk, "%s: nothing left behind (%d)", what, junk);

    stopped = 0;
    for (int i = 1, st = 1; i < 400 && st; i++) {
        if (i % 3 == 0) wipe(B);                                       /* else it goes on from what the last one left */
        pid_t p = fork();
        if (!p) { die_at = i; rest(r.id, "", 1, NULL); _exit(0); }
        waitpid(p, &st, 0);
        stopped += WIFSIGNALED(st);
        for (int j = 0; j < 4; j++) CHECK(!at(in(B, f[j])).st_ino || same(in(H, f[j]), in(B, f[j])), "%s: a restore killed at step %d: %s has its name and isn't complete", what, i, f[j]);
    }
    CHECK(stopped > 5, "%s: a restore killed at each of its %d steps", what, stopped);
    wipe(B);
    pid_t half = fork();
    if (!half) { die_at = 5; rest(r.id, "", 1, NULL); _exit(0); }
    waitpid(half, NULL, 0);
    BkRestore o = rest(r.id, "", 1, NULL);
    CHECK(!o.errors, "%s: the next restore ends", what);
    for (int j = 0; j < 4; j++) CHECK(same(in(H, f[j]), in(B, f[j])), "%s: restored after the kills: %s", what, f[j]);
    CHECK(!at(in(B, SAFE ".bkpart~")).st_ino, "%s: and nothing half done stays", what);
}

int main(void) {
    const char *here = getenv("BACKUP_TEST_DIR"), *other = getenv("BACKUP_TEST_OTHER");
    char t[600];
    snprintf(t, sizeof t, "%s/lordos-backup-safes-%d", here ? here : "/tmp", (int)getpid());
    if (mkdir(t, 0700) || !realpath(t, T)) { perror(t); return 2; }
    snprintf(O, sizeof O, "%s/lordos-backup-safes-o%d", other ? other : "/dev/shm", (int)getpid());
    int two = !mkdir(O, 0700) && at(O).st_dev != at(T).st_dev;
    /* a file system without holes has nothing to test */
    size_to(in(T, "probe"), 8 * MB);
    if (at(in(T, "probe")).st_blocks * 512 > MB) { printf("backup-safes-test: skipped: %s has no holes\n", T); return 0; }

    test_holes(T, "same disk");
    test_open(T, "same disk");
    test_killed(T, "same disk");
    if (two) { test_holes(O, "another disk"); test_open(O, "another disk"); test_killed(O, "another disk"); test_share(O, "sharing (pretend)", 0); }
    else printf("backup-safes-test: one file system only: the copies to another one are skipped\n");
    if (getenv("BACKUP_TEST_SHARE") && two) test_share(O, "sharing (real)", 1);
    test_open_more();
    test_restore_open();
    test_full();

    wipe(T); wipe(O);
    rmdir(T); rmdir(O);
    printf("backup-safes-test: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
