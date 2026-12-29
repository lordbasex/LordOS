/* backup_store_test.c — the new kind of encrypted backup (src/backup/store.c, through engine.c's walk and restore; docs/BACKUP-KEYS.md).
 *
 *   - a home with everything a home can have comes back the same, on "another computer", from days of changes and thinning;
 *   - nothing of it can be read on the disk, and what didn't change isn't written again;
 *   - whoever has the disk and the public key can't put anything in a restore: whole backups of their own, another job's in this one's place, any byte
 *     changed anywhere, links in the place of our folders;
 *   - every thing it does to a disk fails once, or it is the last one it does (a cut), or there is no room: what is listed is always whole;
 *   - two computers in one folder, an index that is lost, an open safe, a run that is stopped.
 * Built with small pieces and segments, so that a home of a few MB has all of them. */
#pragma GCC diagnostic ignored "-Wformat-truncation"
#include "backup/age.h"
#include "backup/crypt.h"
#include "backup/engine.h"
#include "backup/store.h"
#include "fsops.h"

#include <sys/file.h>
#include <errno.h>
#include <fcntl.h>
#include <monocypher.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

#define JOB "pc-ana~1a2b3c4d.v2"
static char T[600], H[700], D[700], M[900], S[700];
static time_t now_ = 1798000000;

__attribute__((format(printf, 1, 2)))
static int sh(const char *fmt, ...) {
    char c[8192], full[12000];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(c, sizeof c, fmt, ap);
    va_end(ap);
    snprintf(full, sizeof full, "cd '%s' && H='%s' && M='%s' && S='%s' && { %s\n}", T, H, M, S, c);
    return system(full);
}
static char *out_of(const char *c) {
    char full[12000];
    size_t cap = 1 << 22;
    snprintf(full, sizeof full, "cd '%s' && H='%s' && M='%s' && { %s\n}", T, H, M, c);
    char *o = calloc(1, cap);
    FILE *f = popen(full, "r");
    if (!f || !o) exit(2);
    size_t n = fread(o, 1, cap - 1, f);
    pclose(f);
    o[n] = 0;
    return o;
}
/* all there is in a folder: names, kinds, modes, sizes, dates of files and links, and what is in them */
static char *tree(const char *dir) {
    char c[2400];
    snprintf(c, sizeof c, "cd '%s' && find . -mindepth 1 \\( -type d -printf 'd %%m %%P\\0' -o -type l -printf 'l %%l %%P\\0' -o -printf 'f %%m %%s %%T@ %%P\\0' \\) | LC_ALL=C sort -z | tr '\\0\\n' '\\n?'; find . -type f -print0 | LC_ALL=C sort -z | xargs -0 -r sha256sum -z | tr '\\0\\n' '\\n?'", dir);
    return out_of(c);
}
static int same(const char *a, const char *b, const char *what) {
    char *x = tree(a), *y = tree(b);
    int r = !strcmp(x, y);
    CHECK(r, "%s: the two trees differ", what);
    for (const char *p = x, *q = y; !r && *p; p++, q++) if (*p != *q) { while (p > x && p[-1] != '\n') p--, q--; fprintf(stderr, "  %.200s\n  %.200s\n", p, q); break; }
    free(x);
    free(y);
    return r;
}

/* ---- the keys ---- */
static uint8_t priv[2][32] = { { 11 }, { 12 } }, seeds[3][32] = { { 21 }, { 22 }, { 23 } }, pubs[3][32];
static BkSealed key(int who, int open) {
    BkSealed k = { .state = S, .job = JOB, .n = 1, .seed = seeds[who], .signers = (const uint8_t (*)[32])pubs, .nsigners = 1, .keys = open ? (const uint8_t (*)[32])priv : NULL, .nkeys = open ? 2 : 0 };
    memset(k.set, 5, 16);
    age_public(priv[0], k.pub);
    return k;
}
static int again_no(BkRun *r) { (void)r; return 1; }
static BkRun R;                         /* the last run */
static int backup_as(const BkSealed *k) {
    memset(&R, 0, sizeof R);
    R.home = H; R.machine = M; R.min_free = 1; R.sealed = k;
    return bk_snapshot(&R, now_ += 60);
}
static int backup(void) { BkSealed k = key(0, 0); int r = backup_as(&k); return r; }
static int good(const char *what) { int r = backup(); CHECK(!r && !R.errors, "%s: %d %s, %llu errors", what, r, R.error, (unsigned long long)R.errors); return !r; }
static int dirfd_(void) { char at[BK_AT]; return bk_open(M, 0, at); }
static int list(BstOne *o, int max, int *others) { BkSealed k = key(0, 0); int d = dirfd_(), n = bst_list(d, &k, o, max, others); close(d); return n; }
/* a backup into an empty folder in the home. 0 */
static BkRestore Q;
static int restore_k(const BkSealed *k, const char *id, const char *rel, const char *to) {
    char err[256] = "";
    int d = dirfd_();
    memset(&Q, 0, sizeof Q);
    BkView *v = bst_view(d, k, id, err, sizeof err);
    close(d);
    if (!v) { snprintf(Q.error, sizeof Q.error, "%s", err); return -9; }
    Q.view = v;
    int r = bk_restore(M, id, rel, to, 0, " (restored)", &Q);
    bst_view_free(v);
    return r;
}
static int restore(const char *id, const char *rel, const char *to) { BkSealed k = key(0, 1); return restore_k(&k, id, rel, to); }
static int back(const char *id, const char *like, const char *what) {
    char to[900];
    snprintf(to, sizeof to, "%s/R", T);
    sh("chmod -R u+rwx R 2>/dev/null; find R -delete 2>/dev/null; mkdir R");
    int r = restore(id, "", to);
    CHECK(!r && !Q.errors, "%s: restoring %s: %d %s, %llu errors", what, id, r, Q.error, (unsigned long long)Q.errors);
    return !r && same(like, to, what);
}
/* on the disk there is what the backups name, and nothing else */
static void tidy(const char *what) {
    char *a = out_of("cat $M/backups/*.use 2>/dev/null | grep -aE '^[0-9a-f]{32} ' | cut -c1-32 | LC_ALL=C sort -u"), *b = out_of("find $M/data -type f -printf '%f\\n' | LC_ALL=C sort");
    CHECK(!strcmp(a, b), "%s: pieces that nobody names, or missing ones", what);
    char *c = out_of("find $M -name '.part*'; find $M/backups -name '*.list' | while read l; do [ -e \"${l%.list}.use\" ] || echo $l; done");
    CHECK(!c[0], "%s: left behind: %s", what, c);
    free(a); free(b); free(c);
    BkSealed k = key(0, 0);
    int d = dirfd_();
    CHECK(!bst_check(d, &k, NULL, NULL, NULL), "%s: the check without keys", what);
    close(d);
}
static int count_use(void) { char *o = out_of("ls $M/backups/*.use 2>/dev/null | wc -l"); int n = atoi(o); free(o); return n; }
static void anew(void) { sh("chmod -R u+rwx . 2>/dev/null; find . -mindepth 1 -delete; mkdir home disk state old"); }
static const char HOME_[] =
    "cd $H; mkdir -p Docs/deep/er 'Año nuevo' empty .config big a a-b; echo SECRETWORD > Docs/a; echo two > Docs/deep/b; echo three > a/x; echo four > a-b/x; echo five > a.txt; : > Docs/zero\n"
    "printf 'x\\ny' > \"$(printf 'odd\\nname\\\\ \\001')\"; echo ñ > 'Año nuevo/ñandú ⛵.txt'; ln -s ../Docs/a a/link; ln -s '/etc/nothing here' .config/bad; ln -s \"$(printf 'tab\\there')\" tabbed\n"
    "head -c 700000 /dev/urandom > big/one; head -c 20000000 /dev/urandom > big/parts; head -c 65536 /dev/urandom > big/chunk; head -c 1100000 /dev/zero > big/zeros\n"
    "truncate -s 30M big/sparse; for i in 0 5 20; do head -c 300000 /dev/urandom | dd of=big/sparse bs=1M seek=$i conv=notrunc status=none; done; truncate -s 3M big/hole\n"
    "for i in $(seq 200); do echo $i$i > Docs/f$i; done; for i in 1 2 3 4 5 6; do head -c 250000 /dev/urandom > Docs/p$i; done; chmod 400 Docs/f7; chmod 755 Docs/f8; touch -d '1969-12-31 12:00:00.5 UTC' Docs/f9; chmod 750 empty";

static void trip(void) {
    anew();
    sh("%s", HOME_);
    good("first");
    CHECK(R.linked == 0 && R.copied > 210, "first: %llu copied, %llu linked", (unsigned long long)R.copied, (unsigned long long)R.linked);
    char first[BK_ID_LEN];
    snprintf(first, sizeof first, "%s", R.id);
    back(R.id, H, "a home and back");
    char *g = out_of("grep -raoE 'SECRETWORD|ñandú|Docs|sparse' $M | head -3");
    CHECK(!g[0], "readable on the disk: %s", g);
    free(g);
    g = out_of("find $M -printf '%f\\n' | grep -vE '^([0-9a-f]{2}|[0-9a-f]{32}|data|backups|encryption.json|pc-ana~1a2b3c4d.v2|[0-9-]{17}\\.(list|use))$'; stat -c %a $M/backups/*");
    CHECK(!strcmp(g, "600\n600\n"), "names on the disk: %s", g);
    free(g);
    uint64_t was = bst_used(open(M, O_RDONLY));
    g = out_of("find $M -type f -printf '%s\\n' | awk '{s+=$1} END {print s}'");
    CHECK(strtoull(g, NULL, 10) == was, "the space it takes: %llu, %s", (unsigned long long)was, g);
    free(g);

    good("nothing changed");
    CHECK(R.copied == 0 && R.linked > 210, "nothing changed: %llu copied", (unsigned long long)R.copied);
    CHECK(R.copied_bytes == 0, "nothing changed, and %llu were written", (unsigned long long)R.copied_bytes);
    sh("echo more >> $H/Docs/a; touch $H/Docs/p3; touch $H/big/one; unlink $H/Docs/f20");
    good("two changed");
    CHECK(R.copied == 3 && R.copied_bytes < 60000, "two changed: %llu copied, %llu written", (unsigned long long)R.copied, (unsigned long long)R.copied_bytes);
    back(R.id, H, "with two changed");
    tidy("three backups");
    /* one deleted by hand: its pieces go though no other backup does */
    sh("rm -f -- $H/big/chunk");
    good("one more");
    {
        BkSealed k = key(0, 0);
        int d = dirfd_();
        CHECK(!bst_delete(d, &k, R.id) && bst_thin(d, &k, now_, 0, NULL, 0, NULL) == 0, "deleted by hand");
        close(d);
    }
    tidy("one deleted by hand");

    /* one file, one folder; next to what is there; what is there already */
    sh("cp -a $H old/h");
    char to[900], *x;
    snprintf(to, sizeof to, "%s/R", T);
    sh("chmod -R u+rwx R; find R -delete; mkdir R");
    CHECK(!restore(first, "Docs/a", to) && Q.files == 1, "one file: %s", Q.error);
    CHECK(!restore(first, "a", to) && Q.files == 2, "one folder: %s %llu", Q.error, (unsigned long long)Q.files);
    x = out_of("cat R/Docs/a R/a/x; readlink R/a/link; find R | wc -l");
    CHECK(!strcmp(x, "SECRETWORD\nthree\n../Docs/a\n6\n"), "one file and one folder: %s", x);
    free(x);
    CHECK(!restore(first, "a", to) && Q.skipped == 1 && !Q.errors, "the same again");
    sh("echo mine > R/Docs/a");
    CHECK(!restore(first, "Docs/a", to) && Q.kept_both == 1, "next to it");
    CHECK(restore(first, "Docs/none", to) || Q.errors, "one that isn't there");
    CHECK(restore(first, "../x", to) == -1, "a path that leaves");
    CHECK(restore(first, "a/link/x", to) || Q.errors, "through a link of the backup");
    BkSealed shut = key(0, 0);
    CHECK(restore_k(&shut, first, "", to) == -9 && strstr(Q.error, "backup.locked"), "without the key: %s", Q.error);
}

/* days of changes: what stays is what there was */
static void days(unsigned seed) {
    anew();
    srand(seed);
    sh("%s", HOME_);
    enum { DAYS = 70 };
    static char ids[DAYS][BK_ID_LEN];
    for (int i = 0; i < DAYS; i++) {
        sh("cd $H; for k in 1 2 3 4 5; do n=$(( (%d * 31 + k * 17) %% 220 )); case $(( (n + k) %% 6 )) in 0) unlink Docs/f$n;; 1) mkdir -p d$n && echo $n%d > d$n/x;; 2) mv Docs/f$n Docs/g$n;; 3) head -c $((n * 900)) /dev/urandom > Docs/f$n;; 4) find d$n -delete;; 5) echo x >> Docs/f$n;; esac; done 2>/dev/null; true", (int)(seed * 7) + i, i);
        if (i % 9 == 4) sh("head -c 500000 /dev/urandom > $H/big/one; dd if=/dev/urandom of=$H/big/parts bs=1M seek=%d count=1 conv=notrunc status=none", i % 19);
        now_ += i % 3 ? 3600 * 5 : 86400 * 2;
        if (!good("a day")) return;
        snprintf(ids[i], BK_ID_LEN, "%s", R.id);
        sh("mkdir old/%s && cp -a $H/. old/%s/", R.id, R.id);
    }
    static BstOne o[DAYS];
    int others, n = list(o, DAYS, &others);
    CHECK(n > 10 && n < DAYS && !others, "days: %d of %d stay, %d others", n, DAYS, others);
    tidy("days");
    for (int i = 0; i < n; i += 3) { char like[900]; snprintf(like, sizeof like, "%s/old/%s", T, o[i].id); if (!back(o[i].id, like, "a day")) break; }
    char *c = out_of("find $M/data -type f -size -60k | wc -l; find $M/data -type f | wc -l; ls state/seg | wc -l; du -s --apparent-size -k $M | cut -f1");
    printf("  days(%u): %d stay; small pieces, pieces, segments, KB: %s", seed, n, c);
    for (char *p = c; (p = strchr(p, '\n')) && p[1]; ) *p = ' ';
    printf("\n");
    free(c);
    /* room: the oldest go */
    BkSealed k = key(0, 0);
    int d = dirfd_(), g = bst_thin(d, &k, now_, UINT64_MAX, NULL, 0, o[2].id);
    CHECK(g == n - 2 && list(o, DAYS, NULL) == 2, "no room at all: %d went", g);
    close(d);
    tidy("the last two");
}

static void forged(void) {
    anew();
    sh("mkdir -p $H/Docs; echo mine > $H/Docs/a; head -c 400000 /dev/urandom > $H/Docs/big; echo b > $H/b");
    good("forged: 1");
    char one[BK_ID_LEN], two[BK_ID_LEN];
    snprintf(one, sizeof one, "%s", R.id);
    sh("echo second > $H/Docs/a");
    good("forged: 2");
    snprintf(two, sizeof two, "%s", R.id);
    BstOne o[8];
    int others;
    char to[900];
    snprintf(to, sizeof to, "%s/R", T);
    /* a whole backup, sealed to the same public key, by whoever has the disk: their own signing key and their own state */
    sh("cp -a home home.mine; cp -a disk disk.mine; cp -a state state.mine; echo planted > $H/Docs/a; mkdir -p $H/.config/autostart; echo evil > $H/.config/autostart/x");
    BkSealed k = key(2, 0), mine = key(0, 1);
    k.signers = (const uint8_t (*)[32])&pubs[2];
    CHECK(!backup_as(&k), "theirs is made: %s", R.error);
    CHECK(list(o, 8, &others) == 2 && others == 1, "theirs isn't listed");
    CHECK(restore_k(&mine, R.id, "", T) == -9 && strstr(Q.error, "backup.noSuchBackup"), "theirs isn't opened: %s", Q.error);
    /* it says that it is of the set's computer */
    sh("cd $M/backups; sed -i \"s/^signer .*/$(grep -a '^signer' %s.use)/\" %s.use", two, R.id);
    CHECK(list(o, 8, &others) == 2 && others == 1, "theirs with our name isn't listed");
    /* ours keeps what theirs names: nothing is deleted because of it, nor for it */
    int d = dirfd_();
    CHECK(bst_thin(d, &mine, now_ + 86400 * 400, 0, NULL, 0, NULL) >= 1, "ours thins");
    close(d);
    CHECK(list(o, 8, &others) == 1 && others == 1, "theirs stays");
    tidy("with theirs");
    sh("find disk home state -delete; mv disk.mine disk; mv home.mine home; mv state.mine state");

    /* their list in the place of ours; a piece of theirs in the place of ours */
    sh("cp -a disk was");
    /* an earlier backup with a later name, and the other job's */
    sh("cp $M/backups/%s.use $M/backups/2090-01-01-000000.use; cp $M/backups/%s.list $M/backups/2090-01-01-000000.list", one, one);
    CHECK(list(o, 8, &others) == 2 && others == 1, "one with another name");
    sh("unlink $M/backups/2090-01-01-000000.use; unlink $M/backups/2090-01-01-000000.list; mv $M disk/LordOS-Backups/other; cp -a disk/LordOS-Backups/other $M");
    CHECK(list(o, 8, &others) == 2, "the same folder is itself");
    BkSealed ot = key(0, 1);
    ot.job = "pc-ana~ffffffff.v2";
    d = dirfd_();
    CHECK(!bst_list(d, &ot, o, 8, &others) && others == 2, "another job's in this one's place");
    memset(ot.set, 6, 16);
    ot.job = JOB;
    CHECK(!bst_list(d, &ot, o, 8, &others) && others == 2, "another set's");
    close(d);

    /* any byte of anything */
    char *files = out_of("cd $M; find backups data -type f | sort"), *save = NULL;
    int tried = 0, opened = 0;
    for (char *f = strtok_r(files, "\n", &save); f; f = strtok_r(NULL, "\n", &save)) {
        char p[1400];
        snprintf(p, sizeof p, "%s/%s", M, f);
        int fd = open(p, O_RDWR);
        struct stat st;
        fstat(fd, &st);
        off_t step = st.st_size < 4000 ? 7 : st.st_size / 60;
        for (off_t at = 0; at < st.st_size; at += step, tried++) {
            uint8_t b, c;
            if (pread(fd, &b, 1, at) != 1) break;
            c = b ^ (uint8_t)(1 << (at % 8));
            if (pwrite(fd, &c, 1, at) != 1) break;
            sh("find R -delete; mkdir R");
            int r = restore(two, "", to);
            char *x = out_of("cat R/Docs/a R/b 2>/dev/null; [ ! -e R/Docs/big ] || cmp R/Docs/big $H/Docs/big; ls -A R/Docs 2>/dev/null");
            int whole = !strcmp(x, "second\nb\na\nbig\n");
            if (r || Q.errors || !whole) { if (strstr(x, "bkpart") || strstr(x, "differ") || (!r && !Q.errors)) CHECK(0, "%s, byte %ld: %d %s %s", f, (long)at, r, Q.error, x); } else opened++;
            free(x);
            if (pwrite(fd, &b, 1, at) != 1) break;
        }
        close(fd);
    }
    CHECK(tried > 300 && opened < tried, "bytes changed: %d, of them of no matter to this backup: %d", tried, opened);
    printf("  %d bytes changed one at a time; %d weren't of this backup\n", tried, opened);
    free(files);
    sh("find R -delete; mkdir R");
    CHECK(!restore(two, "", to) && !Q.errors, "as it was: %s", Q.error);

    /* cut, missing, or links */
    static const char *const bad[] = { "truncate -s 500 $M/backups/%1$s.use", "truncate -s -1 $M/backups/%1$s.list", "unlink $M/backups/%1$s.list", "for f in $M/data/*/*; do truncate -s -1 $f; done", "find $M/data -type f -delete",
        "mv $M/data $M/d2; ln -s d2 $M/data", "mv $M/backups $M/b2; ln -s b2 $M/backups", "mv $M/backups/%1$s.use $M/u; ln -s ../u $M/backups/%1$s.use", "for f in $M/data/*; do mv $f $f.x; ln -s $(basename $f).x $f; done",
        "for f in $M/data/*/*; do mv $f $f.x; ln -s $(basename $f).x $f; done", "for f in $M/data/*/*; do unlink $f; mkfifo $f; done", NULL };
    for (int i = 0; bad[i]; i++) {
        sh("find disk -delete; cp -a was disk; find R -delete; mkdir R");
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
        sh(bad[i], two);
#pragma GCC diagnostic pop
        int r = restore(two, "", to);
        char *x = out_of("find R -type f");
        CHECK((r || Q.errors) && !x[0], "%s: %d, %s", bad[i], r, x);
        free(x);
    }
    /* where a run would write: through a link of theirs, nothing */
    sh("find disk -delete; cp -a was disk; mkdir away; mv $M/data away/; ln -s $PWD/away/data $M/data; echo new > $H/new");
    char *a = out_of("find away | sort");
    CHECK(backup() == -1 && strstr(R.error, "folderIsLink"), "data is a link: %s", R.error);
    char *b = out_of("find away | sort");
    CHECK(!strcmp(a, b), "and nothing was written there");
    free(a);
    free(b);
    /* a .use that isn't one stops the thinning, for it may name anything */
    sh("find disk -delete; cp -a was disk; echo x > $M/backups/2020-01-01-000000.use");
    d = dirfd_();
    CHECK(bst_thin(d, &mine, now_ + 86400 * 400, UINT64_MAX, NULL, 0, NULL) == -1 && list(o, 8, &others) == 2 && others == 1, "one that can't be read: nothing goes");
    CHECK(!bst_delete(d, &mine, "2020-01-01-000000") && bst_thin(d, &mine, now_ + 86400 * 400, 0, NULL, 0, NULL) == 1, "without it, the old one does");
    close(d);
    tidy("after that");
    /* something else's folder */
    sh("find disk -delete; mkdir -p $M; echo '{\"v\":1}' > $M/encryption.json");
    CHECK(backup() == -1 && strstr(R.error, "encUnreadable"), "the earlier kind: %s", R.error);
}

/* ---- what fails ---- */
static int step_at, step_n, step_errno, step_once;
static int step(const char *what) {
    (void)what;
    step_n++;
    return step_at && (step_once ? step_n == step_at : step_n >= step_at) ? step_errno : 0;
}
static void cuts(int each) {               /* one step in so many: by hand, all of them ("cuts 1", some minutes) */
    anew();
    sh("mkdir -p $H/Docs/x $H/big; for i in $(seq 60); do echo $i > $H/Docs/f$i; done; head -c 700000 /dev/urandom > $H/big/one; head -c 9000000 /dev/urandom > $H/big/two; head -c 200000 /dev/urandom > $H/z");
    now_ += 86400 * 40;
    good("before");
    sh("echo 1 >> $H/Docs/f1");
    now_ += 86400;
    good("before 2");
    sh("cp -a $H old/2; echo 2 >> $H/Docs/f2; head -c 800000 /dev/urandom > $H/big/one; head -c 9100000 /dev/urandom > $H/big/two; unlink $H/z; echo new > $H/new; cp -a disk disk.0; cp -a state state.0");
    char second[BK_ID_LEN];
    snprintf(second, sizeof second, "%s", R.id);
    now_ += 86400 * 40;                 /* so that thinning has something to do */
    time_t t = now_;
    bst_step = step;
    step_at = step_n = 0;
    good("counting the steps");
    int steps = step_n, seen = 0, whole = 0, went = 0;
    char state[80] = "";
    CHECK(steps > 60, "steps: %d", steps);
    for (int mode = 0; mode < 4; mode++) for (int i = 1 + mode; i <= steps + 3; i += each) {
        /* 0 the power goes (nothing more is done); 1 the disk fails once; 2 no room from there on; 3 no room, once */
        sh("find disk state -delete; cp -a disk.0 disk; cp -a state.0 state");
        now_ = t;
        step_once = mode & 1;
        step_errno = mode < 2 ? EIO : ENOSPC;
        step_n = 0;
        step_at = i;
        int r = backup();
        char id[BK_ID_LEN];
        snprintf(id, sizeof id, "%s", R.id);
        step_at = 0;
        if (r && sh("[ \"$(find $M/data -type f ! -name '.*' | wc -l)\" = \"$(find disk.0 -path '*/data/*' -type f | wc -l)\" ]")) {
            CHECK(!sh("[ -e state/sweep ]"), "mode %d, step %d: pieces that nobody names, and nothing says so", mode, i);
            if (i % 3 == 0) sh("find state -delete; cp -a state.0 state; : > state/sweep");                   /* the power went here too: only that was confirmed */
        }
        BstOne o[8];
        int others, n = list(o, 8, &others);
        snprintf(state, sizeof state, "mode %d, step %d of %d", mode, i, steps);
        CHECK(n >= 1 && !others, "%s: %d backups, %d others", state, n, others);
        CHECK(r || n < 1 || !strcmp(o[n - 1].id, id), "%s: it said that it was done", state);
        if (r && n > 0 && !strcmp(o[n - 1].id, second)) went++;
        for (int j = 0; j < n; j++) {
            BkSealed k = key(0, 0);
            int d = dirfd_();
            CHECK(!bst_check(d, &k, NULL, NULL, NULL), "%s: %s isn't whole", state, o[j].id);
            close(d);
        }
        /* the last one, whichever it is, is the home of then */
        if (n > 0 && (each > 1 || i % 4 == mode)) { back(o[n - 1].id, !strcmp(o[n - 1].id, second) ? "old/2" : H, state); whole++; }
        int c = backup();
        CHECK(!c && !R.errors, "%s: the next one: %s", state, R.error);
        if (each > 1 || i % 4 == mode) back(R.id, H, state);
        tidy(state);
        seen++;
        if (fails > 20) return;
    }
    bst_step = NULL;
    printf("  %d steps in a backup; %d of them failed one by one, in four ways; %d left the backup before as the last; %d restored\n", steps, seen, went, whole);
}

/* ---- two computers, a lost index, a stop, a safe ---- */
static volatile int stop_;
static uint64_t stop_after;
static int between(BkRun *r) { return stop_after && r->bytes > stop_after ? (stop_ = 1) : 0; }
static ino_t safe_ino;
static int is_safe(BkRun *r, dev_t dev, ino_t ino) { (void)r; (void)dev; return ino == safe_ino; }
static void others(void) {
    anew();
    sh("%s", HOME_);
    good("first computer");
    BstOne o[8];
    int n, d;
    /* another one of the set goes on with the job; the first doesn't know of it yet */
    char mine[700];
    snprintf(mine, sizeof mine, "%s", S);
    snprintf(S, sizeof S, "%s/state2", T);
    sh("mkdir state2; echo theirs > $H/theirs");
    BkSealed k = key(1, 0);
    k.nsigners = 2;
    CHECK(!backup_as(&k) && R.copied > 200, "the second computer: %s", R.error);
    char theirs[BK_ID_LEN];
    snprintf(theirs, sizeof theirs, "%s", R.id);
    snprintf(S, sizeof S, "%s", mine);
    CHECK(list(o, 8, &n) == 1 && n == 1, "the first doesn't know it");
    sh("echo first >> $H/Docs/a");
    now_ += 86400 * 60;
    good("the first goes on");
    CHECK(R.copied == 2, "with what it knew: %llu", (unsigned long long)R.copied);
    k = key(0, 1);
    k.nsigners = 2;
    sh("mkdir R");
    char to[900];
    snprintf(to, sizeof to, "%s/R", T);
    CHECK(!restore_k(&k, theirs, "", to) && !Q.errors, "the second one's is whole after the first thinned: %s", Q.error);
    tidy("two computers");

    /* the index is gone */
    sh("find state -mindepth 1 -delete");
    memset(&R, 0, sizeof R);
    k = key(0, 0);
    R.home = H; R.machine = M; R.min_free = 1; R.sealed = &k; R.all_again = again_no;
    CHECK(bk_snapshot(&R, now_ += 60) == -1 && strstr(R.error, "openFirst"), "it asks: %s", R.error);
    char err[256] = "";
    k = key(0, 1);
    d = dirfd_();
    CHECK(!bst_reindex(d, &k, err, sizeof err), "from the backup: %s", err);
    close(d);
    sh("echo again >> $H/Docs/a");
    k = key(0, 0);
    CHECK(!backup_as(&k) && R.copied == 1, "and then only what changed: %llu %s", (unsigned long long)R.copied, R.error);
    back(R.id, H, "after the index");
    sh("find state -mindepth 1 -delete");
    CHECK(!backup() && R.copied > 200, "or everything again");
    back(R.id, H, "everything again");
    /* the home is full, or its state isn't there: the backup is made */
    sh("find state -delete");
    good("without a state");
    back(R.id, H, "without a state");
    sh("mkdir state");
    good("with one again");

    /* wrong on the disk: a check sees it, and the next backup puts it right */
    sh("echo last > $H/Docs/a");
    good("before a fault");
    sh("n=$(ls $M/backups/*.use | tail -1); f=$(ls -S $M/data/*/* | while read f; do grep -qa \"^$(basename $f)\" $n && echo $f && break; done); printf X | dd of=$f bs=1 seek=5000 conv=notrunc status=none");
    k = key(0, 0);
    d = dirfd_();
    long w = bst_check(d, &k, NULL, NULL, NULL);
    CHECK(w == 1, "the check: %ld", w);
    close(d);
    good("after the check");
    CHECK(R.copied > 0, "what was wrong is copied again");
    back(R.id, H, "after a fault");

    /* stopped, three times */
    anew();
    sh("%s", HOME_);
    sh("for i in $(seq 30); do head -c 1500000 /dev/urandom > $H/zz$i; done");
    for (int i = 0; i < 3; i++) {
        memset(&R, 0, sizeof R);
        k = key(0, 0);
        R.home = H; R.machine = M; R.min_free = 1; R.sealed = &k; R.checkpoint = between;
        stop_after = 60000000 + (uint64_t)i * 8000000;
        CHECK(bk_snapshot(&R, now_ += 60) == 1, "stopped: %s", R.error);
        CHECK(!i || R.linked > 20 * (unsigned)i, "goes on from what there was: %llu linked", (unsigned long long)R.linked);
        CHECK(list(o, 8, &n) == 0 && !n, "a stopped one isn't one");
    }
    good("to the end");
    CHECK(R.linked > 200 && R.copied < 30, "after three stops: %llu linked, %llu copied", (unsigned long long)R.linked, (unsigned long long)R.copied);
    back(R.id, H, "after three stops");
    d = dirfd_();
    bst_thin(d, &k, now_, 1, NULL, 0, NULL);
    close(d);
    tidy("after three stops");

    /* an open safe: its last copy goes on */
    sh("head -c 3000000 /dev/urandom > $H/Papers.safe");
    good("a safe");
    sh("cp -a $H/Papers.safe old/; head -c 3000001 /dev/urandom > $H/Papers.safe; cp -a $H old/open; cp -a old/Papers.safe old/open/");
    struct stat st;
    char p[900];
    snprintf(p, sizeof p, "%s/Papers.safe", H);
    stat(p, &st);
    safe_ino = st.st_ino;
    memset(&R, 0, sizeof R);
    k = key(0, 0);
    R.home = H; R.machine = M; R.min_free = 1; R.sealed = &k; R.in_use = is_safe;
    time_t when = now_;
    CHECK(!bk_snapshot(&R, now_ += 3600) && R.safes_open == 1 && !strcmp(R.safes[0].name, "Papers") && R.safes[0].copied == when, "an open safe: %s %llu %ld", R.error, (unsigned long long)R.safes_open, (long)(R.safes[0].copied - when));
    snprintf(p, sizeof p, "%s/old/open", T);
    back(R.id, p, "with its last copy");

    /* sources, and one that is a link now */
    static const char *const rels[] = { "Docs", "a", "gone" };
    sh("cd $H; mv a real-a; ln -s real-a a");
    static const char *const before[] = { "Docs", "a-b" };
    memset(&R, 0, sizeof R);
    R.home = H; R.machine = M; R.min_free = 1; R.sealed = &k; R.incl = before; R.nincl = 2;
    CHECK(!bk_snapshot(&R, now_ += 60), "two sources");
    char was[BK_ID_LEN];
    snprintf(was, sizeof was, "%s", R.id);
    sh("cd $H; mv a-b real-ab; ln -s real-ab a-b");
    static const char *const stay[] = { "a-b" };
    R.incl = rels; R.nincl = 3;
    static const char *const now3[] = { "Docs", "a-b", "gone" };
    R.incl = now3;
    R.keep = stay; R.nkeep = 1;
    now_ += 86400 * 90;
    CHECK(!bk_snapshot(&R, now_) && R.missing == 1, "one is a link, one is gone: %s", R.error);
    now_ += 86400 * 90;
    CHECK(!bk_snapshot(&R, now_), "later");
    n = list(o, 8, NULL);
    int there = 0;
    for (int i = 0; i < n; i++) there |= !strcmp(o[i].id, was);
    CHECK(there, "the last backup with the folder stays");
    CHECK(bst_last_as(&k, "a-b") == 2 && bst_last_as(&k, "Docs") == 1 && bst_last_as(&k, "nothing") == 0, "what they were last");
    static const char *const odd[] = { "nobody knows" };
    d = dirfd_();
    CHECK(bst_thin(d, &k, now_ + 86400 * 400, UINT64_MAX, odd, 1, NULL) == 0 && list(o, 8, NULL) == n, "a source nobody knows of: none goes");
    close(d);
}

/* a backup that is damaged is told, stops the thinning and can be deleted; one that a newer LordOS made stops it too, and is never told as damaged */
static void damaged(void) {
    anew();
    sh("mkdir -p $H/Docs; for i in $(seq 20); do echo $i > $H/Docs/f$i; done");
    char id[4][BK_ID_LEN], bad[4][BK_ID_LEN];
    for (int i = 0; i < 4; i++) { sh("echo %d > $H/Docs/new", i); good("one"); snprintf(id[i], BK_ID_LEN, "%s", R.id); now_ += 86400 * 40; if (i == 1) sh("cp -a $H old/then"); }
    int newer = -1, un = -1, unread = -1, d = dirfd_();
    BkSealed k = key(0, 0);
    /* how many there are, and what is said, after a thinning that would leave one of each month */
#define SAID(want, nw, uns, ...) do { int left_ = bst_thin(d, &k, now_ + 86400 * 400, UINT64_MAX, NULL, 0, NULL); (void)left_; int n_ = bst_damaged(d, &k, bad, 4, &newer, &unread, &un); \
        CHECK(n_ == (want) && newer == (nw) && un == (uns) && !unread, "damaged %d, newer %d, unsigned %d, unread %d", n_, newer, un, unread); CHECK(count_use() == (__VA_ARGS__), "%d are left", count_use()); } while (0)
    CHECK(bst_damaged(d, &k, bad, 4, &newer, &unread, &un) == 0 && !newer && !un && !unread, "none");
    sh("cp -a $M/backups old/b; cp -a $M/data old/data");
    static const struct { const char *how; int bad, newer, un; } C[] = {
        { "truncate -s 9 $U", 1, 0, 1 },                                            /* its head, cut */
        { ": > $U", 1, 0, 1 },
        { "printf X | dd of=$U bs=1 seek=0 conv=notrunc status=none", 1, 0, 1 },
        { "truncate -s -40 $U", 1, 0, 0 },                                          /* its end: the head is right and signed by one of ours */
        { "sed -i '1s/^LordOS backup 2$/LordOS backup 3/' $U", 0, 1, 1 },
        { "printf 'LordOS backup 17\\nwhatever comes then\\n' > $U", 0, 1, 1 },
        { "printf 'LordOS backup 3\\n' > $U", 0, 1, 1 },
        { "printf 'LordOS backup 2\\nand no more\\n' > $U", 1, 0, 1 },
        { "printf 'LordOS backup x\\n' > $U", 1, 0, 1 },
        { "printf 'LordOS backup 3' > $U", 1, 0, 1 },                               /* cut before its version ends */
    };
    for (size_t i = 0; i < sizeof C / sizeof *C; i++) {
        close(d);
        sh("find $M/backups $M/data -delete; cp -a old/b $M/backups; cp -a old/data $M/data; find state -name stuck -delete; U=$M/backups/%s.use; chmod u+w $U; %s", id[1], C[i].how);
        d = dirfd_();
        SAID(C[i].bad, C[i].newer, C[i].un, 4);
        if (C[i].bad) CHECK(!strcmp(bad[0], id[1]), "%zu: which one: %s", i, bad[0]);
        /* what is said of it is what happens: it opens or it doesn't */
        char e_[256];
        const BkSealed o_ = key(0, 1);
        BkView *v = bst_view(d, &o_, id[1], e_, sizeof e_);
        int left = bst_left(d, &k, id[1]);
        CHECK(left == (v || C[i].newer ? BST_UNKNOWN : BST_NONE) && !!v == (C[i].bad && !C[i].un), "%zu: opens %d, said %d: %s", i, !!v, left, v ? "" : e_);
        CHECK(bst_left(d, &o_, id[1]) == (v ? BST_SOME : left), "%zu: open, it is tried: %d", i, bst_left(d, &o_, id[1]));
        bst_view_free(v);
        if (v) {
            char then[900];
            snprintf(then, sizeof then, "%s/old/then", T);
            back(id[1], then, "damaged, and all of it is still restored");
            /* made by one of the set with keys that this one hasn't: it opens there, and it is said so also when these are open */
            uint8_t others_[1][32];
            memset(others_, 9, sizeof others_);
            BkSealed w_ = key(0, 1);
            w_.keys = (const uint8_t (*)[32])others_;
            w_.nkeys = 1;
            CHECK(bst_left(d, &w_, id[1]) == BST_ELSEWHERE, "%zu: with other keys: %d", i, bst_left(d, &w_, id[1]));
            CHECK(bst_delete(d, &w_, id[1]) && bst_delete(d, &k, id[1]) && count_use() == 4, "%zu: nobody deletes it with other keys, nor while they are shut", i);
            sh("cp -a $M/backups old/cut");
            CHECK(!bst_delete(d, &o_, id[1]) && count_use() == 3, "%zu: open, and it was tried: it can go", i);
            sh("chmod -R u+rw $M/backups; cp -a old/cut/. $M/backups/; chmod -R u+rw old/cut; find old/cut -delete; find state -name sweep -delete");
            CHECK(!bst_view(d, &w_, id[1], e_, sizeof e_) && strstr(e_, "keysOther"), "%zu: %s", i, e_);
            CHECK(!bst_view(d, &k, id[1], e_, sizeof e_) && strstr(e_, "backup.locked"), "%zu: shut: %s", i, e_);
            sh("L=$M/backups/%s.list; chmod u+w $L; printf X | dd of=$L bs=1 seek=60 conv=notrunc status=none", id[1]);
            CHECK(bst_left(d, &k, id[1]) == BST_NONE && !bst_view(d, &o_, id[1], e_, sizeof e_), "%zu: nor with its list damaged", i);
        }
        if (fails) { fprintf(stderr, "  case %zu: %s\n", i, C[i].how); break; }
        if (!C[i].bad) { CHECK(bst_delete(d, &k, id[1]) && count_use() == 4, "%zu: one of a newer LordOS isn't deleted, whoever gives its name", i); continue; }
        /* deleted, there is no other one, and room is made again */
        CHECK(!bst_delete(d, &k, id[1]), "%zu: it is deleted", i);
        SAID(0, 0, 0, 1);
        back(id[3], H, "the last one, after it");
    }
    close(d);
    if (fails) return;

    /* made by a computer that this one doesn't know, and by one whose set it is but can't be read now: neither is told to be lost */
    sh("find $M/backups $M/data -delete; cp -a old/b $M/backups; cp -a old/data $M/data; find state -name stuck -delete");
    BkSealed other = key(0, 1);
    other.seed = seeds[2];
    other.signers = (const uint8_t (*)[32])(pubs + 2);
    sh("mkdir -p state2; cp -a $H old/theirs");
    char S2[600], theirs[BK_ID_LEN], then[900];
    snprintf(S2, sizeof S2, "%s/state2", T);
    other.state = S2;
    snprintf(then, sizeof then, "%s/old/theirs", T);
    memset(&R, 0, sizeof R);
    R.home = H; R.machine = M; R.min_free = 1; R.sealed = &other;
    CHECK(!bk_snapshot(&R, now_ += 3600), "another computer's: %s", R.error);
    snprintf(theirs, sizeof theirs, "%s", R.id);
    static const struct { const char *how; int left; } E[] = {
        { "truncate -s -40 $U", BST_ELSEWHERE },
        { "truncate -s -40 $U; truncate -s -9 $L", BST_NONE },                      /* its list isn't what was signed: nobody opens it */
        { "truncate -s -40 $U; rm -f $L", BST_NONE },
        { "truncate -s -40 $U; chmod 0 $L", BST_UNKNOWN },
        { "truncate -s -40 $U; sed -i 's/^files .*/files 1/' $U", BST_NONE },       /* a head that nobody signed */
    };
    sh("cp -a $M/backups old/b2");
    for (size_t i = 0; i < sizeof E / sizeof *E; i++) {
        sh("chmod -R u+rw $M/backups; find $M/backups -delete; cp -a old/b2 $M/backups; U=$M/backups/%s.use; L=$M/backups/%s.list; chmod u+w $U $L; %s", theirs, theirs, E[i].how);
        d = dirfd_();
        bst_thin(d, &k, now_ + 86400 * 400, UINT64_MAX, NULL, 0, NULL);
        int n = bst_damaged(d, &k, bad, 4, &newer, &unread, &un), left = bst_left(d, &k, theirs);
        CHECK(n == 1 && !strcmp(bad[0], theirs) && left == E[i].left, "%s: %d damaged (%s), left %d", E[i].how, n, n ? bad[0] : "", left);
        CHECK(count_use() == 5 && bst_left(d, NULL, theirs) == (E[i].left == BST_NONE ? BST_NONE : BST_UNKNOWN), "nothing goes, and without knowing who may sign it isn't told as lost");
        char e_[256];
        BkView *v = bst_view(d, &other, theirs, e_, sizeof e_);
        CHECK(!v == (E[i].left != BST_ELSEWHERE), "%s: the other computer opens it: %d, %s", E[i].how, !!v, v ? "" : e_);
        bst_view_free(v);
        CHECK(!bst_delete(d, &k, theirs) == (E[i].left == BST_NONE), "%s: deleted only when it is lost for all", E[i].how);
        close(d);
    }
    static const char *const N[] = { "chmod 0 $U", "chmod 0 $L; truncate -s -40 $U", "rm -f $U; mkfifo $U" };
    for (size_t i = 0; i < sizeof N / sizeof *N; i++) {
        sh("chmod -R u+rw $M/backups; find $M/backups -delete; cp -a old/b $M/backups; U=$M/backups/%s.use; L=$M/backups/%s.list; chmod u+w $U $L; %s", id[1], id[1], N[i]);
        d = dirfd_();
        bst_thin(d, &k, now_ + 86400 * 400, UINT64_MAX, NULL, 0, NULL);
        int n = bst_damaged(d, &k, bad, 4, &newer, &unread, &un), mine = i == 1;
        CHECK(n == mine && unread == !mine && un == !mine && !newer && count_use() == 4, "%s: %d damaged, %d can't be read, unsigned %d", N[i], n, unread, un);
        CHECK(bst_left(d, &k, id[1]) == BST_UNKNOWN, "%s: nobody says that it is lost", N[i]);
        CHECK(mine || (bst_delete(d, &k, id[1]) && count_use() == 4), "%s: and it isn't deleted", N[i]);
        close(d);
    }
    /* noted, and whole again: it isn't told any more, without a thinning */
    sh("chmod -R u+rw $M/backups; find $M/backups -delete; cp -a old/b $M/backups; chmod u+w $M/backups/%s.use; truncate -s -40 $M/backups/%s.use", id[1], id[1]);
    d = dirfd_();
    bst_thin(d, &k, now_ + 86400 * 400, UINT64_MAX, NULL, 0, NULL);
    CHECK(bst_damaged(d, &k, bad, 4, &newer, &unread, &un) == 1, "its end is cut");
    sh("cp old/b/%s.use $M/backups/", id[1]);
    CHECK(bst_damaged(d, &k, bad, 4, &newer, &unread, &un) == 0 && !unread, "and whole again");
    close(d);
}

/* the size, the date and the mode of before, and something else in it (docs/BACKUP-KEYS.md, "What counts as unchanged") */
static void dates(void) {
    anew();
    sh("mkdir -p $H/Docs; for i in $(seq 30); do echo old$i > $H/Docs/f$i; done; head -c 9000000 /dev/urandom > $H/big; truncate -s 40M $H/holes; printf X | dd of=$H/holes bs=1 seek=20000000 conv=notrunc status=none");
    good("the first");
    sleep(3);
    good("nothing changed");
    CHECK(!R.copied, "%llu copied", (unsigned long long)R.copied);
    sh("cd $H; for f in Docs/f7 big holes; do touch -r $f ../d; if [ $f = Docs/f7 ]; then echo new7 > $f; else printf Y | dd of=$f bs=1 seek=8000000 conv=notrunc status=none; fi; touch -r ../d $f; done");
    good("changed, with the size and the date of before");
    CHECK(R.copied == 3, "%llu copied", (unsigned long long)R.copied);
    back(R.id, H, "what it is now");
    sleep(3);
    good("nothing changed since");
    CHECK(!R.copied, "%llu copied", (unsigned long long)R.copied);
    /* what moves only the ctime: they are read, and nothing is copied */
    sh("cd $H; ln Docs/f8 other; rm -f other; mv Docs/f9 x; mv x Docs/f9; ln big y; rm -f y; ln holes z; rm -f z");
    good("only its ctime");
    CHECK(!R.copied && R.copied_bytes < 50000, "%llu copied, %llu bytes", (unsigned long long)R.copied, (unsigned long long)R.copied_bytes);      /* (the list, for its folders have other dates) */
    /* a safe that is open and a machine that runs, changed the same way: their last copy goes on, and the doubt goes on with it */
    sh("mkdir -p $H/M.lordvm/disks; cd $H; echo '{}' > M.lordvm/machine.json; : > M.lordvm/lock; echo disk1 > M.lordvm/disks/d; echo same > M.lordvm/disks/same; head -c 3000000 /dev/urandom > S.safe");
    good("a safe and a machine");
    sleep(3);
    good("nothing changed");
    sh("cd $H; touch -r S.safe ../d; printf Y | dd of=S.safe bs=1 seek=2000000 conv=notrunc status=none; touch -r ../d S.safe; touch -r M.lordvm/disks/d ../d; echo disk2 > M.lordvm/disks/d; touch -r ../d M.lordvm/disks/d");
    char p[900];
    struct stat st;
    snprintf(p, sizeof p, "%s/S.safe", H);
    CHECK(!stat(p, &st), "%s", p);
    safe_ino = st.st_ino;
    snprintf(p, sizeof p, "%s/M.lordvm/lock", H);
    int lock = open(p, O_RDWR | O_CLOEXEC);
    CHECK(lock >= 0 && !flock(lock, LOCK_EX | LOCK_NB), "running");
    for (int i = 0; i < 2; i++) {
        BkSealed k = key(0, 0);
        memset(&R, 0, sizeof R);
        R.home = H; R.machine = M; R.min_free = 1; R.sealed = &k; R.in_use = is_safe;
        CHECK(!bk_snapshot(&R, now_ += 3600) && R.safes_open == 1 && R.safes[0].copied && R.vm_busy == 1 && !R.copied, "open and running: %s %llu %llu %llu", R.error,
              (unsigned long long)R.safes_open, (unsigned long long)R.vm_busy, (unsigned long long)R.copied);
        sleep(3);
    }
    close(lock);
    safe_ino = 0;
    good("closed and stopped");
    CHECK(R.copied == 2, "closed and stopped: %llu copied", (unsigned long long)R.copied);
    sh("rm -f $H/M.lordvm/lock");
    back(R.id, H, "what they are now");
    sh("rm -r $H/M.lordvm");           /* (each backup leaves a lock in it, which isn't copied) */
    /* written twice at once: the second time with the date of the first, as within one tick of the clock */
    for (int i = 0; i < 5; i++) {
        sh("echo a%d > $H/twice", i);
        good("written");
        sh("cd $H; touch -r twice ../d; echo b%d > twice; touch -r ../d twice", i);
        good("and again");
        CHECK(R.copied == 1, "turn %d: %llu copied", i, (unsigned long long)R.copied);
        back(R.id, H, "the second one");
    }
}

int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    snprintf(T, sizeof T, "%s/lordos-bstore-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    if (!mkdtemp(T)) { perror(T); return 2; }
    fsops_init(T, "test-user");
    snprintf(H, sizeof H, "%s/home", T);
    snprintf(D, sizeof D, "%s/disk", T);
    snprintf(S, sizeof S, "%s/state", T);
    snprintf(M, sizeof M, "%s/" BK_DIRNAME "/" JOB, D);
    for (int i = 0; i < 3; i++) { uint8_t sk[64], s[32]; memcpy(s, seeds[i], 32); crypto_eddsa_key_pair(sk, pubs[i], s); }
    const char *only = argc > 1 ? argv[1] : "";
    if (!*only || !strcmp(only, "trip")) trip();
    if (!*only || !strcmp(only, "forged")) forged();
    if (!*only || !strcmp(only, "others")) others();
    if (!*only || !strcmp(only, "damaged")) damaged();
    if (!*only || !strcmp(only, "dates")) dates();
    if (!*only || !strcmp(only, "days")) for (unsigned s = 1; s <= (argc > 2 ? (unsigned)atoi(argv[2]) : 1u); s++) days(s);
    if (!*only || !strcmp(only, "cuts")) cuts(argc > 2 && *only ? atoi(argv[2]) : 7);
    if (!fails) { sh("chmod -R u+rwx ."); char c[700]; snprintf(c, sizeof c, "find '%s' -delete", T); if (system(c)) {} } else fprintf(stderr, "left in %s\n", T);
    printf("backup-store-test: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
