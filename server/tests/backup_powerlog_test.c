/* backup_powerlog_test.c — the power goes at every moment of making, thinning and deleting encrypted backups and of changing their key set, on a real file system.
 * tests/backup_powerlog.sh runs it in a virtual machine of its own, for ext4, Btrfs and exFAT:
 *
 *   make DISK           the backups go to DISK, which is on dm-log-writes: every write, and what was confirmed (a flush) before what, stays in the log. A mark says when
 *                       lord-server would have said that it was done
 *   cuts LOG BASE COW FS SEED     after each flush of that log, the disk as it was then: with nothing of what wasn't confirmed yet, and with some of it at random, in twos.
 *                       Each time: what was said to be done is there and is whole; every backup in the list comes back as the home of then; a key set that is whole is
 *                       there; and the next backup goes on. */
#define main store_main
#include "backup_store_test.c"
#undef main
#include "backup/bkfiles.h"

#include <linux/fs.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/stat.h>

static BkfSet made(uint32_t n) {
    char t[700];
    BkfSet s;
    int k = snprintf(t, sizeof t, "{\"lordosBackupKeys\":1,\"set\":\"000102030405060708090a0b0c0d0e0f\",\"n\":%u,\"public\":\"A%.42s=\",\"argon2id\":{\"kib\":65536,\"passes\":3,\"salt\":\"x\"},"
                     "\"ways\":[{\"kind\":\"both\",\"pin\":true},{\"kind\":\"recovery\"}],\"sealed\":\"1\"}", n, "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA");
    if (bkf_peek(t, (size_t)k, &s)) { puts("no key set"); exit(2); }
    return s;
}
static int ours(void *ud, const uint8_t sha[32]) { (void)ud; (void)sha; return 1; }
static int keys_put(uint32_t n) {
    char at[BK_AT];
    sh("mkdir -p $M");
    int d = bk_open(M, 0, at), others = 0;
    BkfSet s = made(n);
    int r = d < 0 || bkf_put(d, &s, ours, NULL, &others);
    bkf_free(&s);
    close(d);
    return r;
}
static uint32_t keys_top(int *many) {
    int d = open(M, O_RDONLY | O_DIRECTORY);
    BkfSet v[BKF_FILES];
    int n = d < 0 ? 0 : bkf_list(d, v, BKF_FILES);
    uint32_t r = n > 0 ? v[0].n : 0;
    for (int i = 0; i < n; i++) bkf_free(&v[i]);
    close(d);
    *many = n;
    return r;
}
static void mark(const char *what, const char *id) { char c[200]; snprintf(c, sizeof c, "dmsetup message log 0 mark %s:%s", what, id); if (system(c)) { puts("no mark"); exit(2); } }

enum { RUNS = 9 };
static int make_(void) {
    uint32_t n = 1;
    char num[20], before[BK_ID_LEN] = "";
    sh("mkdir -p home state old st; cd $H; mkdir -p Docs/x big; for i in $(seq 60); do echo $i > Docs/f$i; done; head -c 700000 /dev/urandom > big/one; head -c 5000000 /dev/urandom > big/two; ln -s ../Docs a-link");
    for (int i = 0; i < RUNS; i++) {
        if (i == 3 || i == 6) n++;
        if (keys_put(n)) { printf("keys: %s\n", strerror(errno)); return 1; }
        snprintf(num, sizeof num, "%u", n);
        mark("keys", num);
        sh("cd $H; echo %d >> Docs/f%d; rm -f -- Docs/f%d; echo %d > Docs/n%d; head -c %d /dev/urandom > big/one; dd if=/dev/urandom of=big/two bs=1M seek=%d count=1 conv=notrunc status=none", i, i + 1, i + 20, i, i, 600000 + i * 1000, i % 5);
        now_ += i % 3 == 2 ? 86400 * 40 : 86400;
        if (!good("a run")) return 1;
        mark("run", R.id);
        sh("mkdir old/%s && cp -a $H/. old/%s/ && cp -a $S st/%s", R.id, R.id, R.id);
        if (i == 5) {                       /* the one before this one, by hand */
            BkSealed k = key(0, 0);
            int d = dirfd_();
            if (bst_delete(d, &k, before)) puts("not deleted");
            close(d);
            mark("deleted", before);
        }
        snprintf(before, sizeof before, "%s", R.id);
    }
    FILE *f = fopen("now", "w");
    if (f) { fprintf(f, "%lld\n", (long long)now_); fclose(f); }
    return fails != 0;
}

/* ---- the log (the kernel's Documentation/admin-guide/device-mapper/log-writes.rst) ---- */
typedef struct { uint64_t sector, n, flags, len, at; char mark[120]; } Entry;
enum { FLUSH = 1, FUA = 2, DISCARD = 4, MARK = 8 };
static Entry *e_;
static int ne;
static uint64_t ss;
static void log_read(int fd) {
    struct { uint64_t magic, version, nr; uint32_t sector; } __attribute__((packed)) s;
    if (pread(fd, &s, sizeof s, 0) != sizeof s || s.magic != 0x6a736677736872ULL) { puts("no log"); exit(2); }
    ss = s.sector;
    e_ = calloc(s.nr + 1, sizeof *e_);
    uint64_t at = ss;
    for (uint64_t i = 0; i < s.nr; i++) {
        Entry *e = &e_[ne++];
        if (pread(fd, e, 32, (off_t)at) != 32) { puts("a short log"); exit(2); }
        if (e->flags & MARK) { if (pread(fd, e->mark, e->len < sizeof e->mark ? e->len : sizeof e->mark - 1, (off_t)at + 32) < 0) exit(2); at += ss; continue; }
        e->at = at + ss;
        at += ss + (e->flags & DISCARD ? 0 : e->n * ss);
    }
}
static void put_(int log, int dev, const Entry *e) {
    static char *b;
    static uint64_t cap;
    if ((e->flags & (DISCARD | MARK)) || !e->n) return;             /* (what was given up may still be there) */
    uint64_t n = e->n * ss;
    if (n > cap && !(b = realloc(b, cap = n))) exit(2);
    if (pread(log, b, n, (off_t)e->at) != (ssize_t)n || pwrite(dev, b, n, (off_t)(e->sector * ss)) != (ssize_t)n) { perror("replay"); exit(2); }
}

static char run_id[BK_ID_LEN];              /* what was said so far */
static unsigned keys_n;
static void said(const Entry *e) {
    if (!strncmp(e->mark, "run:", 4)) snprintf(run_id, sizeof run_id, "%.*s", BK_ID_LEN - 1, e->mark + 4);
    if (!strncmp(e->mark, "keys:", 5)) keys_n = (unsigned)atoi(e->mark + 5);
}
static long n_cuts, n_back, n_on, n_none, n_sick, n_stuck;
static void repair(const char *fs, const char *what, const BstOne *o, int n) {
    BkSealed k = key(0, 0);
    n_sick++;
    umount(D);
    (void)!system("fsck.exfat -y /dev/mapper/snap >/dev/null 2>&1");
    CHECK(!mount("/dev/mapper/snap", D, fs, 0, NULL), "%s: repaired, and it can't be mounted: %s", what, strerror(errno));
    int d = dirfd_();
    for (int i = 0; i < n; i++) CHECK(d >= 0 && !bst_check(d, &k, NULL, NULL, NULL), "%s: repaired, and %s isn't whole", what, o[i].id);
    if (d >= 0) close(d);
}
static void look(const char *fs, const char *what, int on) {
    char dev[80];
    snprintf(dev, sizeof dev, "/dev/mapper/snap");
    n_cuts++;
    /* exFAT keeps no journal: with some of what wasn't confirmed its own tables may be wrong, whoever wrote. Its own tool says so, before anything is looked at */
    int sick = !strcmp(fs, "exfat") && on && system("fsck.exfat -n /dev/mapper/snap >/dev/null 2>&1") != 0;
    if (mount(dev, D, fs, 0, NULL)) {
        if (!run_id[0] && !keys_n) { n_none++; return; }            /* not even the empty file system was confirmed yet */
        CHECK(0, "%s: it can't be mounted: %s (said: run %s, keys %u)", what, strerror(errno), run_id, keys_n);
        return;
    }
    int many = 0;
    uint32_t top = keys_top(&many);
    CHECK(top >= keys_n, "%s: the key set %u was there, now %u", what, keys_n, top);
    BstOne o[RUNS + 2];
    int others = 0, d = dirfd_(), n = 0;
    BkSealed k = key(0, 0);
    if (d >= 0) n = bst_list(d, &k, o, RUNS + 2, &others);
    CHECK(n >= 0 && !others, "%s: %d backups, and %d that aren't right", what, n, others);
    int there = !run_id[0];
    for (int i = 0; i < n; i++) {
        there |= !strcmp(o[i].id, run_id);
        CHECK(!bst_check(d, &k, NULL, NULL, NULL), "%s: %s isn't whole", what, o[i].id);
    }
    if (d >= 0) close(d);
    CHECK(there, "%s: %s was done, and isn't in the list", what, run_id);
    if (n > 0) {
        char like[900];
        CHECK(many > 0, "%s: backups, and nothing to open them", what);
        snprintf(like, sizeof like, "%s/old/%s", T, o[n - 1].id);
        back(o[n - 1].id, like, what);
        n_back++;
        if (n > 1 && n_cuts % 5 == 0) { snprintf(like, sizeof like, "%s/old/%s", T, o[n_cuts % (n - 1)].id); back(o[n_cuts % (n - 1)].id, like, what); n_back++; }
    } else n_none++;
    if (on && sick) repair(fs, what, o, n);         /* as the person would have to: then it goes on, and what was there still is */
    if (on) {
        /* the computer's own memory of the last one that ended, or none */
        sh("chmod -R u+rwx state 2>/dev/null; find state -delete; if [ -d 'st/%s' ] && [ %d = 0 ]; then cp -a 'st/%s' state; : > state/sweep; else mkdir state; fi", run_id[0] ? run_id : "-", (int)(n_on % 3 == 2), run_id[0] ? run_id : "-");
        /* the kernel may find what its tool didn't, stop writing and say so: the backup fails, and goes on after the same repair */
        if (!strcmp(fs, "exfat") && !sick && (keys_put(3) ? snprintf(R.error, sizeof R.error, "errno=%s", errno == EROFS ? "EROFS" : errno == EIO ? "EIO" : strerror(errno)) : backup())) {
            CHECK(strstr(R.error, "errno=EROFS") || strstr(R.error, "errno=EIO"), "%s: %s", what, R.error);
            repair(fs, what, o, n);
        }
        CHECK(!keys_put(3) && keys_top(&many) == 3 && many == 1, "%s: the key set again: %d", what, many);
        int exfat = !strcmp(fs, "exfat"), bad = exfat && backup();
        if (bad) {
            /* a folder of the disk with old entries after its end: the kernel writes nothing more there ("dentry N should be unused"), and fsck.exfat doesn't mend it. The backup
             * fails and says so, and all that was there can still be read */
            CHECK(strstr(R.error, "errno=EROFS") || strstr(R.error, "errno=EIO"), "%s: after the repair: %s", what, R.error);
            n_stuck++;
            umount(D);
            CHECK(!mount(dev, D, fs, MS_RDONLY, NULL), "%s: only to read: %s", what, strerror(errno));
            d = dirfd_();
            for (int i = 0; i < n; i++) CHECK(d >= 0 && !bst_check(d, &k, NULL, NULL, NULL), "%s: it takes no more, and %s isn't whole", what, o[i].id);
            if (d >= 0) close(d);
            if (n > 0) { char like[900]; snprintf(like, sizeof like, "%s/old/%s", T, o[n - 1].id); back(o[n - 1].id, like, what); }
        } else if (exfat || good(what)) {
            back(R.id, H, what);
            tidy(what);
        }
        n_on++;
    }
    umount(D);
}
/* exFAT, and the person knows nothing: the disk is plugged in again and the next backup starts on it, without a repair. How often it goes on, how often the kernel refuses to write
 * there (the backup fails and says so), and whether another folder of the same disk, which is what the app proposes, takes them then. What was there has to be whole after all of it */
static long n_raw, n_raw_no, n_other, n_other_no;
static void whole(const char *what, const char *when, const BstOne *o, int n, const char *made) {
    BkSealed k = key(0, 0);
    if (!n) return;
    int d = dirfd_();
    long bad = d < 0 ? -1 : bst_check(d, &k, NULL, NULL, NULL);
    if (d >= 0) close(d);
    CHECK(!bad, "%s: %s: %ld pieces of what was there are wrong", what, when, bad);
    /* those that the new one thinned out by the calendar, and no other, are gone */
    time_t t_[RUNS + 3];
    int stay[RUNS + 3], m = n;
    for (int i = 0; i < n; i++) t_[i] = bk_id_time(o[i].id);
    if (made) t_[m++] = bk_id_time(made);
    bk_retention(t_, m, now_, 0, stay);
    for (int i = 0; i < n; i++) {
        char like[900], w[400];
        if (made && !stay[i]) continue;
        snprintf(like, sizeof like, "%s/old/%s", T, o[i].id);
        snprintf(w, sizeof w, "%s: %s", what, when);
        back(o[i].id, like, w);
    }
}
static void unrepaired(const char *fs, const char *what) {
    if (mount("/dev/mapper/snap", D, fs, 0, NULL)) return;           /* (look() says when that is wrong) */
    BstOne o[RUNS + 2];
    BkSealed k = key(0, 0);
    int others = 0, d = dirfd_(), n = d < 0 ? 0 : bst_list(d, &k, o, RUNS + 2, &others);
    if (d >= 0) close(d);
    if (n < 0) n = 0;
    n_raw++;
    sh("chmod -R u+rwx state 2>/dev/null; find state -delete; mkdir state");
    R.error[0] = 0;
    int no = keys_put(3) || backup();
    umount(D);
    CHECK(!mount("/dev/mapper/snap", D, fs, 0, NULL), "%s: plugged in again: %s", what, strerror(errno));
    whole(what, no ? "refused without a repair" : "gone on without a repair", o, n, no ? NULL : R.id);
    if (!no) back(R.id, H, what);
    else {
        char m[sizeof M];
        n_raw_no++;
        snprintf(m, sizeof m, "%s", M);
        snprintf(M, sizeof M, "%s/Another/" BK_DIRNAME "/" JOB, D);
        sh("chmod -R u+rwx state 2>/dev/null; find state -delete; mkdir state; mkdir -p disk/Another 2>/dev/null; true");
        if (keys_put(3) || backup()) n_other_no++;
        else { n_other++; back(R.id, H, what); }
        snprintf(M, sizeof M, "%s", m);
        umount(D);
        CHECK(!mount("/dev/mapper/snap", D, fs, 0, NULL), "%s: and again: %s", what, strerror(errno));
        whole(what, "and another folder used", o, n, NULL);
    }
    umount(D);
}
static void on_snap(const char *base, const char *cow, uint64_t sectors, int up) {
    char c[400];
    if (up) snprintf(c, sizeof c, "dd if=/dev/zero of=%s bs=4k count=16 conv=notrunc status=none; echo '0 %llu snapshot %s %s N 8' | dmsetup create snap", cow, (unsigned long long)sectors, base, cow);
    else snprintf(c, sizeof c, "dmsetup remove --retry snap");
    if (system(c)) { printf("dmsetup: %s\n", c); exit(2); }
}
static int cuts_(const char *log, const char *base, const char *cow, const char *fs, unsigned seed) {
    int l = open(log, O_RDONLY | O_CLOEXEC), b = open(base, O_RDWR | O_CLOEXEC);
    uint64_t size = 0;
    FILE *f = fopen("now", "r");
    long long t = 0;
    if (!f || fscanf(f, "%lld", &t) != 1 || l < 0 || b < 0 || ioctl(b, BLKGETSIZE64, &size)) { puts("nothing to look at"); return 2; }
    fclose(f);
    log_read(l);
    srand(seed);
    int from = 0, flushes = 0, ready = 0, exfat = !strcmp(fs, "exfat");
    uint8_t *took = calloc((size_t)ne + 1, 1);
    for (int i = 0; i <= ne; i++) {
        if (i < ne && (e_[i].flags & MARK)) said(&e_[i]);
        if (i < ne && !(e_[i].flags & (FLUSH | FUA))) continue;
        /* [from, i): done and not confirmed. The flush of e_[i] comes before e_[i] itself */
        flushes++;
        if (!ready) { for (int j = from; j < i; j++) { put_(l, b, &e_[j]); ready |= !strcmp(e_[j].mark, "mkfs"); } if (i < ne) put_(l, b, &e_[i]); from = i + 1; continue; }     /* an empty file system isn't ours */
        int some = 0;
        for (int j = from; j < i; j++) some += !(e_[j].flags & (MARK | DISCARD)) && e_[j].n;
        for (int way = 0; way < 3 + exfat; way++) {
            if (way && !some) break;
            char what[200];
            snprintf(what, sizeof what, "%s, flush %d (entry %d of %d), %s of %d", fs, flushes, i, ne, way ? "some" : "none", some);
            on_snap(base, cow, size / 512, 1);
            if (way) {
                int s = open("/dev/mapper/snap", O_RDWR | O_CLOEXEC);
                for (int j = from; j < i; j++) { if (way < 3) took[j] = rand() % 2; if (took[j]) put_(l, s, &e_[j]); }
                fsync(s);
                close(s);
            }
            now_ = t + 86400;
            if (way == 3) unrepaired(fs, what);              /* (the same disk as the one before) */
            else look(fs, what, way == 2 || flushes % 4 == 0);
            on_snap(base, cow, 0, 0);
            if (fails > 30) return 1;
        }
        for (int j = from; j < i; j++) put_(l, b, &e_[j]);
        if (i < ne) put_(l, b, &e_[i]);
        fsync(b);
        from = i + 1;
    }
    printf("backup-powerlog %s: %d writes, %d flushes, %ld cuts (%ld before the first backup), %ld restored, %ld gone on from (%ld after a repair of the file system; %ld take no more); %d checks, %d failed\n", fs, ne, flushes, n_cuts, n_none, n_back, n_on, n_sick, n_stuck, checks, fails);
    if (exfat) printf("backup-powerlog exfat, without a repair: %ld disks, %ld went on, %ld refused; then another folder of the disk took them %ld times and not %ld\n", n_raw, n_raw - n_raw_no, n_raw_no, n_other, n_other_no);
    return fails != 0;
}

int main(int argc, char **argv) {
    snprintf(T, sizeof T, "%s", getenv("T_") ? getenv("T_") : "/w");
    if (chdir(T)) return 2;
    fsops_init(T, "test-user");
    snprintf(H, sizeof H, "%s/home", T);
    snprintf(D, sizeof D, "%s/disk", T);
    snprintf(S, sizeof S, "%s/state", T);
    snprintf(M, sizeof M, "%s/" BK_DIRNAME "/" JOB, D);
    for (int i = 0; i < 3; i++) { uint8_t sk[64], s[32]; memcpy(s, seeds[i], 32); crypto_eddsa_key_pair(sk, pubs[i], s); }
    if (argc == 2 && !strcmp(argv[1], "make")) return make_();
    if (argc == 7 && !strcmp(argv[1], "cuts")) return cuts_(argv[2], argv[3], argv[4], argv[5], (unsigned)atoi(argv[6]));
    return 2;
}
