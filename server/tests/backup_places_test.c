/* backup_places_test.c — folders and files outside the home in a backup (src/backup/engine.c, store.c; docs/BACKUP-JOBS.md 17.2, 17.4, 17.7, 17.10), in the
 * three formats: plain, encrypted with a passphrase, and the new one. Nobody loses a copy, and nothing is told as copied that wasn't:
 *
 *   - two folders with the same names inside, a file, the home's own; what didn't change isn't copied again;
 *   - a disk that isn't there: its last copy goes on, any number of times, with its real date; back again, 0 copied of what is the same;
 *   - a disk that is pulled out at EVERY step of a backup, where listings are empty from then on and say no error; and a listing that is cut by one;
 *   - an empty folder where there was something: asked, never decided, however many runs;
 *   - a destination without links: left out, told, and the last backup that has it outlives any thinning and any lack of room;
 *   - every source away: nothing is written; a destination inside a source; a machine that is running; marks and exclusions;
 *   - restoring: only where the settings say, whatever the disk says;
 *   - whoever has the disk sees nothing of the places in the new format.
 *   ./build/backup-places-test [the name of one] [seed] */
#pragma GCC diagnostic ignored "-Wformat-truncation"
#include "backup/age.h"
#include "backup/crypt.h"
#include "backup/engine.h"
#include "backup/store.h"
#include "backup/vmmeta.h"
#include "errcode.h"
#include "fsops.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <monocypher.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { if (fails++ < 40) { fprintf(stderr, "FAIL %s:%d [%s] ", __FILE__, __LINE__, KIND[kind]); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } } while (0)
#define U(x) ((unsigned long long)(x))
#define COUNT(a) ((int)(sizeof(a) / sizeof *(a)))

enum { PLAIN, PASS, SEALED, KINDS };
static const char *const KIND[] = { "plain", "passphrase", "sealed" };
static int kind;
static char T[600], H[700], P[700], M[900], S[700];     /* all of it, the home, the other disks, a job's folder on the destination, the index */
static time_t now_ = 1798000000;

/* ---- what is wrapped ---- */
static int no_links;                            /* the destination has none: exFAT, FAT */
static const char *cut_name;                    /* the listing of this folder ends after its first name, with an I/O error */
static DIR *cut_dir;
static int cut_left;
static uint64_t room_;                          /* != 0: what the disk says it has free */
int __real_link(const char *a, const char *b);
int __wrap_link(const char *a, const char *b);
int __wrap_link(const char *a, const char *b) { if (no_links) { errno = EPERM; return -1; } return __real_link(a, b); }
int __real_linkat(int d1, const char *a, int d2, const char *b, int f);
int __wrap_linkat(int d1, const char *a, int d2, const char *b, int f);
int __wrap_linkat(int d1, const char *a, int d2, const char *b, int f) { if (no_links) { errno = EPERM; return -1; } return __real_linkat(d1, a, d2, b, f); }
struct dirent *__real_readdir(DIR *d);
struct dirent *__wrap_readdir(DIR *d);
struct dirent *__wrap_readdir(DIR *d) {
    if (cut_name) {
        char p[PATH_MAX], self[40];
        snprintf(self, sizeof self, "/proc/self/fd/%d", dirfd(d));
        ssize_t n = readlink(self, p, sizeof p - 1);
        p[n > 0 ? n : 0] = 0;
        if (!strcmp(p, cut_name)) {
            if (d != cut_dir) { cut_dir = d; cut_left = 3; }
            if (cut_left-- <= 0) { cut_dir = NULL; errno = EIO; return NULL; }
        }
    }
    return __real_readdir(d);
}
int __real_statvfs(const char *p, struct statvfs *v);
int __wrap_statvfs(const char *p, struct statvfs *v);
static int less(int r, struct statvfs *v) { if (!r && room_) v->f_bavail = room_ / v->f_frsize; return r; }
int __wrap_statvfs(const char *p, struct statvfs *v) { return less(__real_statvfs(p, v), v); }
int __real_fstatvfs(int fd, struct statvfs *v);
int __wrap_fstatvfs(int fd, struct statvfs *v);
int __wrap_fstatvfs(int fd, struct statvfs *v) { return less(__real_fstatvfs(fd, v), v); }

/* ---- the shell, for making things and looking at them ---- */
__attribute__((format(printf, 1, 2)))
static int sh(const char *fmt, ...) {
    char c[8192], full[12000];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(c, sizeof c, fmt, ap);
    va_end(ap);
    snprintf(full, sizeof full, "cd '%s' && H='%s' && P='%s' && M='%s' && { %s\n}", T, H, P, M, c);
    int r = system(full);
    return r;
}
static void must(int bad, const char *what) { if (bad) { fprintf(stderr, "%s: %s\n", what, strerror(errno)); exit(2); } }
/* names, kinds, modes, sizes, dates and contents, but for the folder's own. home: without R, where things are restored, and its own .lordos-places */
static char *tree_(const char *dir, int home) {
    char c[4000];
    const char *no = home ? "\\( -path ./R -o -path ./.lordos-places \\) -prune -o" : "";
    size_t cap = 1 << 20;
    char *o = calloc(1, cap);
    snprintf(c, sizeof c, "cd '%s' 2>/dev/null && { find . -mindepth 1 %s \\( -type d -printf 'd %%P\\n' -o -type l -printf 'l %%l %%P\\n' -o -printf 'f %%m %%s %%Ts %%P\\n' \\) | LC_ALL=C sort; find . %s -type f -print0 | LC_ALL=C sort -z | xargs -0 -r cksum; }", dir, no, no);
    FILE *f = popen(c, "r");
    must(!f || !o, "popen");
    o[fread(o, 1, cap - 1, f)] = 0;
    pclose(f);
    return o;
}
static char *tree(const char *dir) { return tree_(dir, 0); }
static int same_(const char *a, const char *b, int home) { char *x = tree_(a, home), *y = tree_(b, home); int r = !strcmp(x, y); free(x); free(y); return r; }
static int same(const char *a, const char *b) { return same_(a, b, 0); }
static int is(const char *path, const char *text) {
    char b[300] = "";
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    b[fread(b, 1, sizeof b - 1, f)] = 0;
    fclose(f);
    return !strcmp(b, text);
}
static int there(const char *p) { struct stat st; return !lstat(p, &st); }
static const char *at(const char *root, const char *rel) { static char b[8][PATH_MAX]; static int k; k = (k + 1) % 8; snprintf(b[k], sizeof b[k], "%s/%s", root, rel); return b[k]; }

/* ---- backups ---- */
static uint8_t priv[1][32] = { { 11 } }, seed[32] = { 21 }, pub[1][32], pass[32] = { 31 };
#define JOB "pc-ana~1a2b3c4d"
static BkSealed key(int open) {
    BkSealed k = { .state = S, .job = JOB ".v2", .n = 1, .seed = seed, .signers = (const uint8_t (*)[32])pub, .nsigners = 1, .keys = open ? (const uint8_t (*)[32])priv : NULL, .nkeys = open };
    memset(k.set, 5, 16);
    age_public(priv[0], k.pub);
    return k;
}
static BkSrc V[8];                      /* the job's sources, and how many */
static int nv, pulled[8];               /* its disk isn't there any more */
static BkRun R;                         /* the last run */
static BkPlace *PL(int i) { return &R.places[i]; }
static const char *const *incl; static int nincl;
static const char *excl[4];
static int (*point)(BkRun *r);
static void (*told)(BkRun *r, const char *rel);
static int src_there(BkRun *r, int i) { (void)r; return !pulled[i]; }
static int hold_(BkRun *r, const char *rel) { (void)r; return strstr(rel, "/held") != NULL; }

static int src(int i, int n, const char *path, const char *file) {      /* path in P */
    struct stat st;
    static char full[8][PATH_MAX];
    snprintf(full[i], sizeof full[i], "%s/%s%s%s", P, path, file ? "/" : "", file ? file : "");
    int fd = open(full[i], O_PATH | O_CLOEXEC);
    must(fd < 0 || fstat(fd, &st), full[i]);
    if (V[i].fd > 0) close(V[i].fd);
    V[i] = (BkSrc){ .n = n, .fd = fd, .dev = st.st_dev, .file = file, .name = strrchr(full[i], '/') + 1, .path = full[i] };
    if (nv <= i) nv = i + 1;
    pulled[i] = 0;
    return i;
}
static void away(int i, int is_away) { V[i].carry = is_away; }
static int backup(void) {
    BkSealed k = key(0);
    memset(&R, 0, sizeof R);
    R = (BkRun){ .home = H, .machine = M, .min_free = 1, .srcs = V, .nsrcs = nv, .src_there = src_there, .incl = incl, .nincl = nincl, .checkpoint = point, .progress = told, .vm_meta = bk_vm_meta, .hold = hold_ };
    for (int i = 0; i < 4 && excl[i]; i++) R.excl[R.nexcl++] = excl[i];
    BkSrc given[8];
    memcpy(given, V, sizeof given);
    for (int i = 0; i < nv; i++) if (V[i].carry) V[i].fd = -1;           /* what isn't there isn't given */
    if (kind == SEALED) R.sealed = &k;
    if (kind == PASS) R.key = pass;
    int r = bk_snapshot(&R, now_ += 3600);
    memcpy(V, given, sizeof given);
    return r;
}
/* the other disks, all of them, as they are: they are only read */
static char *others(void) {
    size_t cap = 1 << 20;
    char *o = calloc(1, cap), c[900];
    snprintf(c, sizeof c, "cd '%s' && find . -name LordOS-Backups -prune -o -printf '%%y %%m %%s %%T@ %%C@ %%i %%p\\n' | LC_ALL=C sort", P);
    FILE *f = popen(c, "r");
    must(!f || !o, "popen");
    o[fread(o, 1, cap - 1, f)] = 0;
    pclose(f);
    return o;
}
static int in_it;                       /* the destination is on one of them */
static int good(const char *what) {
    char *was = others();
    int r = backup();
    char *is_now = others();
    if (!in_it) CHECK(!strcmp(was, is_now), "%s: a source was written to", what);
    free(was); free(is_now);
    CHECK(!r && !R.errors, "%s: %d \"%s\", %llu errors", what, r, R.error, U(R.errors));
    return !r;
}
static int count(void) {
    char (*ids)[BK_ID_LEN] = malloc(BK_MAX_SNAPS * sizeof *ids);
    int n;
    if (kind == SEALED) { char a[BK_AT]; int d = bk_open(M, 0, a); n = d < 0 ? 0 : bst_names(d, ids, BK_MAX_SNAPS); if (d >= 0) close(d); if (n < 0) n = 0; }
    else n = bk_list(M, ids, BK_MAX_SNAPS);
    free(ids);
    return n;
}

/* ---- restoring ---- */
static BkRestore Q;
static BkItem items[8];
static BkSealed opened;
static BkView *view(const char *id) {
    char err[256] = "", a[BK_AT];
    opened = key(1);
    int d = bk_open(M, 0, a);
    BkView *v = d < 0 ? NULL : bst_view(d, &opened, id, err, sizeof err);
    if (d >= 0) close(d);
    if (!v) snprintf(Q.error, sizeof Q.error, "%s", err);
    return v;
}
static int restore_to(const char *id, const char *const *rels, int n, const char *base, const BkPlaceTo *to, int nto, int replace) {
    memset(&Q, 0, sizeof Q);
    Q.to = to;
    Q.nto = nto;
    Q.key = kind == PASS ? pass : NULL;
    BkView *v = NULL;
    if (kind == SEALED) { if (!(v = view(id))) return -9; Q.view = v; }
    memset(items, 0, sizeof items);
    int r = n == 1 ? bk_restore(M, id, rels[0], base, replace, " (restored)", &Q) : bk_restore_list(M, id, rels, n, base, replace, " (restored)", &Q, items, NULL, NULL);
    if (v) bst_view_free(v);
    return r;
}
static void clean_r(void) { sh("chmod -R u+rwx home/R 2>/dev/null; find home/R -delete 2>/dev/null; mkdir home/R"); }
/* place n of that backup, into home/R. 1: it is in it */
static int has_place(const char *id, int n) {
    char rel[32];
    clean_r();
    BkPlaceTo to = { .n = n, .base = at(H, "R") };
    bk_place_rel(n, rel);
    const char *rels[] = { rel };
    return !restore_to(id, rels, 1, H, &to, 1, 0) && !Q.errors;
}
static int place_is(const char *id, int n, const char *like) { return has_place(id, n) && same(at(H, "R"), like); }
static int has_file(const char *id, int n, const char *file, const char *text) {
    char rel[32], p[PATH_MAX];
    clean_r();
    BkPlaceTo to = { .n = n, .base = at(H, "R"), .file = file };
    bk_place_rel(n, rel);
    const char *rels[] = { rel };
    snprintf(p, sizeof p, "%s/R/%s", H, file);
    return !restore_to(id, rels, 1, H, &to, 1, 0) && !Q.errors && is(p, text);
}
/* the home in that backup is as it is now */
static int home_is(const char *id) {
    char p[PATH_MAX];
    clean_r();
    const char *rels[] = { "" };
    snprintf(p, sizeof p, "%s/R", H);
    return !restore_to(id, rels, 1, p, NULL, 0, 0) && !Q.errors && same_(p, H, 1) && !there(at(p, ".lordos-places"));
}
/* what a backup says of its places: opened, and (the new format) by the hint in the home */
static BkSaid said[8], hint[8];
static int nhint;
static int says(const char *id) {
    memset(said, 0, sizeof said);
    if (kind != SEALED) return bk_places_said(M, id, kind == PASS ? pass : NULL, NULL, said, 8);
    BkSealed k = key(0);
    memset(hint, 0, sizeof hint);
    nhint = bst_places_hint(&k, id, hint, 8);
    BkView *v = view(id);
    int n = v ? bk_places_said(M, id, NULL, v, said, 8) : -9;
    if (v) bst_view_free(v);
    return n;
}

/* a folder that was set up with that passphrase */
static void pass_on(void) {
    static const uint8_t salt[BKC_SALT] = { 3 };
    uint8_t check[16];
    char a[BK_AT];
    int d = bk_open(M, 1, a);
    bkc_check(pass, check);
    must(d < 0 || bkc_info_write(a, salt, check), M);
    close(d);
}
static void anew(void) {
    sh("chmod -R u+rwx home disk state other keep 2>/dev/null; find home disk state other keep -delete 2>/dev/null; mkdir home disk state other keep home/R; echo h > home/h; echo z > home/zz; mkdir home/.config; echo c > home/.config/c");
    for (int i = 0; i < 8; i++) { if (V[i].fd > 0) close(V[i].fd); V[i] = (BkSrc){ .fd = -1 }; pulled[i] = 0; }
    nv = nincl = 0;
    incl = NULL;
    memset(excl, 0, sizeof excl);
    excl[0] = "R";
    point = NULL;
    no_links = 0;
    room_ = 0;
    snprintf(M, sizeof M, "%s/disk/" BK_DIRNAME "/" JOB "%s", T, kind == SEALED ? ".v2" : "");
    if (kind == PASS) pass_on();
}
#define TWO "mkdir -p other/A/Code/sub other/B/Code/sub other/C; echo one > other/A/Code/x; echo a > other/A/Code/sub/y; echo two2 > other/B/Code/x; echo b > other/B/Code/sub/y; echo plan > other/C/plan.ods; echo not > other/C/other.ods; touch -d '2026-01-02 03:04:05' other/A/Code/x other/B/Code/x other/A/Code/sub/y other/B/Code/sub/y"

/* ---- two folders with the same names, and a file ---- */
static void test_two(void) {
    anew();
    sh(TWO "; mkdir -p home/.lordos-places/1; echo mine > home/.lordos-places/1/x; mkdir home/.lost home/.m home/.lordos-places-old home/.lordos-places.bak home/.lordos-place; for d in -old .bak; do echo \"$d\" > home/.lordos-places$d/x; done; echo l > home/.lost/l; echo m > home/.m/m");
    if (kind != PASS) sh("ln -s x other/B/Code/l; ln -s h home/.lost/k");
    src(0, 1, "A/Code", NULL); src(1, 2, "B/Code", NULL); src(2, 10, "C", "plan.ods");
    if (!good("the first")) return;
    for (int i = 0; i < 3; i++) CHECK(PL(i)->state == BKS_COPIED && !PL(i)->why && PL(i)->copied == now_ && !PL(i)->errors, "place %d: state %d, copied %lld", i, PL(i)->state, (long long)PL(i)->copied);
    CHECK(PL(0)->files == 2 && PL(1)->files == (kind == PASS ? 2 : 3) && PL(2)->files == 1 && PL(0)->bytes == 6, "counted: %llu, %llu, %llu; %llu bytes", U(PL(0)->files), U(PL(1)->files), U(PL(2)->files), U(PL(0)->bytes));
    CHECK(R.files == R.total_files && R.bytes == R.total_bytes, "counted as copied: %llu of %llu, %llu of %llu", U(R.files), U(R.total_files), U(R.bytes), U(R.total_bytes));
    CHECK(place_is(R.id, 1, at(P, "A/Code")) && place_is(R.id, 2, at(P, "B/Code")), "each one's own: %s", Q.error);
    CHECK(has_file(R.id, 10, "plan.ods", "plan\n") && !there(at(H, "R/other.ods")), "only the file: %s", Q.error);
    CHECK(home_is(R.id), "the home, without its own .lordos-places");
    if (kind == PLAIN) CHECK(!sh("d=\"$M/%s\"; test \"$(LC_ALL=C ls -A $d/.lordos-places | tr '\\n' ' ')\" = '1 10 2 places.json ' && test $(cat $d/.lordos-places/1/x) = one && test ! -e $d/.lordos-places/10/other.ods && ! grep -q mine -r $d", R.id), "as 17.2 says");
    CHECK(says(R.id) == 3 && said[0].n == 1 && said[0].state == BKS_COPIED && said[0].copied == now_ && !strcmp(said[0].name, "Code") && !strcmp(said[0].path, at(P, "A/Code")) && said[1].n + said[2].n == 12, "what it says of itself: %d, %s", said[0].n, said[0].path);
    char first[BK_ID_LEN];
    snprintf(first, sizeof first, "%s", R.id);
    unsigned long long links = kind == PASS ? 0 : 2;
    good("again");
    CHECK(!R.copied && R.linked == R.files - links, "the same again: %llu copied, %llu linked of %llu", U(R.copied), U(R.linked), U(R.files));
    if (kind == SEALED) { away(0, 1); away(1, 1); good("away once"); away(0, 0); away(1, 0); CHECK(!sh("test $(stat -c %%a state/places) = 600"), "only the person's"); }
    src(3, 3, "C", NULL);
    good("one more");
    CHECK(R.copied == 2 && place_is(R.id, 3, at(P, "C")), "one more place: %llu copied", U(R.copied));
    /* taken out of the job: it isn't in the new ones, and stays in the others */
    BkSrc one = V[0];
    V[0] = V[3];
    V[3] = one;
    nv = 3;
    good("without the first one");
    if (kind == SEALED) CHECK(sh("grep -q A/Code state/places") && !sh("grep -q B/Code state/places"), "and the home doesn't name it any more");
    CHECK(!has_place(R.id, 1) && has_place(R.id, 3) && has_place(first, 1), "taken out of the job: not in the new ones, and in the earlier ones");
}

/* the same number for another folder would keep the first one's files; that is why a number is never used again */
static void test_moved(void) {
    anew();
    sh(TWO "; echo 1ne > other/B/Code/x; touch -d '2026-01-02 03:04:05' other/B/Code/x");         /* same size, date and mode, and not the same */
    src(0, 1, "A/Code", NULL);
    good("A");
    src(0, 2, "B/Code", NULL);
    good("B, with a number of its own");
    CHECK(has_place(R.id, 2) && is(at(H, "R/x"), "1ne\n"), "its own files");
    CHECK(!has_place(R.id, 1), "and not the ones of before");
}

/* ---- a disk that isn't there ---- */
static void test_away(void) {
    anew();
    sh(TWO);
    src(0, 1, "A/Code", NULL); src(1, 2, "B/Code", NULL); src(2, 3, "C", "plan.ods");
    good("all there");
    time_t t1 = now_;
    char last[BK_ID_LEN] = "";
    sh("cp -a other/A keep/A; echo new > home/new; echo changed > other/B/Code/x");
    away(0, 1); away(2, 1);
    for (int i = 0; i < 3; i++) {
        snprintf(last, sizeof last, "%s", R.id);
        good("two away");
        CHECK(PL(0)->state == BKS_KEPT && PL(0)->why == BKY_AWAY && PL(0)->copied == t1 && PL(2)->state == BKS_KEPT && PL(2)->copied == t1, "kept, since %lld: state %d, %lld", (long long)t1, PL(0)->state, (long long)PL(0)->copied);
        CHECK(PL(1)->state == BKS_COPIED && PL(1)->copied == now_, "and the other one copied: %d", PL(1)->state);
        CHECK(R.files == R.total_files && R.bytes == R.total_bytes, "%llu of %llu files", U(R.files), U(R.total_files));
        CHECK(place_is(R.id, 1, at(T, "keep/A/Code")), "run %d: its last copy is in it: %s", i, Q.error);
        CHECK(has_file(R.id, 3, "plan.ods", "plan\n"), "the file's too");
        CHECK(says(R.id) == 3 && said[0].state == BKS_KEPT && said[0].copied == t1 && said[1].state == BKS_COPIED && said[2].state == BKS_KEPT, "the backup itself says from when: %d %lld", said[0].state, (long long)said[0].copied);
        if (kind == SEALED) CHECK(nhint == 3 && !memcmp(hint, said, sizeof said), "and so does the hint in the home: %d", nhint);
        CHECK(R.copied == (i ? 0u : 2u), "%llu copied", U(R.copied));
    }
    CHECK(says(last) == 3 && said[0].copied == t1 && (kind != SEALED || nhint == 3), "an earlier one too");
    away(0, 0); away(2, 0);
    sh("echo later > other/A/Code/sub/y");
    good("back");
    CHECK(PL(0)->state == BKS_COPIED && PL(0)->copied == now_ && R.copied == 1, "back: state %d, %llu copied", PL(0)->state, U(R.copied));
    CHECK(place_is(R.id, 1, at(P, "A/Code")), "as it is now: %s", Q.error);
    /* one that was never copied and isn't there */
    V[3] = (BkSrc){ .n = 7, .fd = -1, .carry = 1, .name = "Never", .path = "/media/ana/Never" };
    nv = 4;
    for (int i = 0; i < 2; i++) {
        good("one that never was");
        CHECK(PL(3)->state == BKS_NONE && !PL(3)->copied && !has_place(R.id, 7), "there is no copy of it, and it says so: %d", PL(3)->state);
    }
    excl[1] = ".lordos-places/2/sub";
    away(1, 1);
    good("excluded meanwhile");
    CHECK(PL(1)->state == BKS_KEPT && has_place(R.id, 2) && !there(at(H, "R/sub")) && there(at(H, "R/x")), "what is excluded now doesn't go on");
    if (kind == SEALED) {
        /* the hint is only a hint: changed, the opened backup says the truth */
        sh("f=state/places; test -f $f && sed -i 's/\"kept\"/\"copy\"/; s/Code/Edoc/' $f");
        CHECK(says(R.id) == 4 && said[1].state == BKS_KEPT && !strcmp(said[1].name, "Code") && (nhint < 1 || strcmp(hint[1].name, "Code")), "opened, the signed one counts: %d", said[1].state);
    }
}

/* every source is away: nothing is written, and the backups there are stay as they are */
static void test_all_away(void) {
    anew();
    sh(TWO);
    src(0, 1, "A/Code", NULL); src(1, 2, "B/Code", NULL);
    static const char *const both[] = { ".lordos-places/1", ".lordos-places/2" };
    incl = both; nincl = 2;
    good("no home in it");
    CHECK(has_place(R.id, 1), "%s", Q.error);
    clean_r();
    CHECK(!restore_to(R.id, (const char *[]){ "" }, 1, at(H, "R"), NULL, 0, 0) && !there(at(H, "R/h")) && Q.nleft == 2, "nothing of the home in it: %d", Q.nleft);
    char *was = tree(at(T, "disk"));
    away(0, 1); away(1, 1);
    int r = backup();
    CHECK(r == -1 && lerr_has(R.error, "backup.placeAway") && !R.id[0] && !R.missing, "%d %s, %llu missing", r, R.error, U(R.missing));
    CHECK(PL(0)->why == BKY_AWAY && PL(0)->state != BKS_COPIED, "told");
    char *is_now = tree(at(T, "disk"));
    CHECK(!strcmp(was, is_now), "nothing written on the destination");
    free(was); free(is_now);
    away(0, 0);
    good("one back");
    CHECK(PL(0)->state == BKS_COPIED && PL(1)->state == BKS_KEPT && has_place(R.id, 2), "%d %d", PL(0)->state, PL(1)->state);
    sh("find disk state -mindepth 1 -delete");
    away(0, 1);
    CHECK(backup() == -1 && lerr_has(R.error, "backup.placeAway") && !there(at(T, "disk/LordOS-Backups")), "the first time ever, not even a folder: %s", R.error);
}

/* ---- an empty folder ---- */
static void test_empty(void) {
    anew();
    sh(TWO "; mkdir other/E");
    src(0, 1, "A/Code", NULL); src(1, 2, "E", NULL);
    good("with one that was always empty");
    CHECK(PL(1)->state == BKS_COPIED, "a new empty folder is what it is: %d", PL(1)->state);
    time_t t1 = now_;
    sh("cp -a other/A keep/A; find other/A/Code -mindepth 1 -delete");
    for (int i = 0; i < 4; i++) {
        if (i == 2) sh("mkdir other/A/Code/lost+found");
        good("empty");
        CHECK(PL(0)->state == BKS_KEPT && PL(0)->why == BKY_EMPTY && PL(0)->copied == t1, "run %d: it asks: state %d, why %d", i, PL(0)->state, PL(0)->why);
        CHECK(place_is(R.id, 1, at(T, "keep/A/Code")), "and its last copy is there: %s", Q.error);
        CHECK(PL(1)->state == BKS_COPIED, "the one that was always empty doesn't ask");
    }
    sh("rmdir other/A/Code/lost+found");
    V[0].empty = 1;
    good("it's right");
    CHECK(PL(0)->state == BKS_COPIED && place_is(R.id, 1, at(P, "A/Code")), "copied empty: %d", PL(0)->state);
    V[0].empty = 0;
    good("still empty");
    CHECK(PL(0)->state == BKS_COPIED, "its last copy is empty now, so nothing is asked: %d", PL(0)->state);
    anew();
    sh(TWO);
    src(0, 1, "A/Code", NULL);
    static const char *const one[] = { ".lordos-places/1" };
    incl = one; nincl = 1;
    good("only it");
    sh("find other/A/Code -mindepth 1 -delete");
    int n = count();
    CHECK(backup() == -1 && lerr_has(R.error, "backup.placeAway") && PL(0)->why == BKY_EMPTY && count() == n, "the only source, emptied: no backup without the answer: %s, why %d", R.error, PL(0)->why);
}

/* ---- pulled out in the middle ---- */
static long pull_at, stop_at, asked;
void (*bk_gate_step)(const char *what);
static void step(const char *what) {
    (void)what;
    asked++;
    if (pull_at <= 0 || asked != pull_at) return;
    /* what a disk that went away says afterwards: that there is nothing */
    char a[PATH_MAX], b[PATH_MAX];
    snprintf(a, sizeof a, "%s/A/Code", P);
    snprintf(b, sizeof b, "%s/keep/pulled", T);
    DIR *d = opendir(a);
    must(!d || (mkdir(b, 0700) && errno != EEXIST), a);
    for (struct dirent *e; (e = __real_readdir(d));) {
        char x[PATH_MAX], y[PATH_MAX];
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        snprintf(x, sizeof x, "%s/%s", a, e->d_name);
        snprintf(y, sizeof y, "%s/%s", b, e->d_name);
        must(rename(x, y), x);
    }
    closedir(d);
    pulled[0] = 1;
}
static void push_back(void) { if (pulled[0]) sh("find keep/pulled -mindepth 1 -maxdepth 1 -exec mv {} other/A/Code/ \\; ; rmdir keep/pulled"); pulled[0] = 0; pull_at = 0; }
static int stop_here(BkRun *r) { (void)r; return stop_at > 0 && --stop_at == 0 ? (stop_at = 1) : 0; }       /* and from then on */

static void test_pulled(void) {
    long steps = 0, all = 0;
    int copied = 0, kept = 0, part = 0;
    for (int first = 0; first < 2; first++) {                           /* never copied before; copied before */
        for (long k = 0; k <= (k ? steps : 1); k++) {
            anew();
            sh(TWO "; mkdir other/A/Code/sub/deep other/A/Code/z; for i in 1 2 3 4 5 6; do echo $i > other/A/Code/sub/deep/f$i; echo z$i > other/A/Code/z/g$i; done");
            src(0, 1, "A/Code", NULL); src(1, 2, "B/Code", NULL);
            if (first) {
                good("before");
                sh("cp -a other/A keep/old; echo newer than that > other/A/Code/sub/deep/f3; echo more > other/A/Code/sub/deep/f9; find other/A/Code/z/g1 -delete; echo home > home/h2");
            }
            time_t t1 = now_;
            asked = 0;
            pull_at = k;
            bk_gate_step = step;
            int r = backup();
            bk_gate_step = NULL;
            if (!k) { steps = asked; all += steps; }
            CHECK(!r, "at %ld of %ld: %d %s", k, steps, r, R.error);
            CHECK(!R.errors, "at %ld: %llu errors: a disk that was pulled out isn't one", k, U(R.errors));
            int st = PL(0)->state;
            CHECK(PL(1)->state == BKS_COPIED && place_is(R.id, 2, at(P, "B/Code")), "at %ld: the other place is whole", k);
            CHECK(home_is(R.id), "at %ld: the home is whole", k);
            push_back();
            if (st == BKS_COPIED) {
                copied++;
                CHECK(PL(0)->copied == now_ && place_is(R.id, 1, at(P, "A/Code")), "at %ld of %ld: it says copied, and it is all there (%d before)", k, steps, first);
            } else if (first) {
                kept++;
                CHECK(st == BKS_KEPT && PL(0)->why == BKY_LOST && PL(0)->copied == t1, "at %ld: state %d, why %d", k, st, PL(0)->why);
                CHECK(place_is(R.id, 1, at(T, "keep/old/Code")), "at %ld of %ld: the last copy, whole and nothing else", k, steps);
            } else {
                part += st == BKS_PART;
                CHECK((st == BKS_PART || st == BKS_NONE) && PL(0)->why == BKY_LOST && !PL(0)->copied, "at %ld: state %d", k, st);
                int n = says(R.id);
                CHECK(n == 2 && said[0].n == 1 && said[0].state == st && !said[0].copied, "at %ld: it says what it is: %d, %d", k, n, said[0].state);
            }
            r = backup();
            CHECK(!r && PL(0)->state == BKS_COPIED && place_is(R.id, 1, at(P, "A/Code")), "at %ld: and with the disk back, the next one is whole: %s", k, R.error);
            if (fails) { fprintf(stderr, "stopped at %ld of %ld\n", k, steps); return; }
        }
    }
    printf("  %s: pulled out at each of %ld steps: %d whole, %d with the last copy, %d a part\n", KIND[kind], all, copied, kept, part);
    CHECK(copied > 4 && kept > 4 && part > 2, "all of them happened");
}

/* the only source of a job, pulled out at each step: there is no backup, and what was copied of it is there for the next one */
static void test_only_one(void) {
    static const char *const one[] = { ".lordos-places/1" };
    long steps = 1;
    int none = 0, went_on = 0;
    for (int first = 0; first < 2; first++) for (long k = 0; k <= steps; k++) {
        anew();
        sh(TWO "; for i in 1 2 3 4 5 6 7 8 9 10; do echo $i > other/A/Code/sub/f$i; done");
        src(0, 1, "A/Code", NULL);
        incl = one; nincl = 1;
        if (first) { good("before"); sh("for i in 1 2 3 4 5 6 7 8 9 10; do echo changed $i > other/A/Code/sub/f$i; done"); }
        time_t t1 = now_;
        int n = count();
        asked = 0;
        pull_at = k;
        bk_gate_step = step;
        int r = backup();
        bk_gate_step = NULL;
        if (!k) steps = asked;
        push_back();
        if (r) {
            none++;
            CHECK(r == -1 && lerr_has(R.error, "backup.placeAway") && !R.id[0] && count() == n && !R.missing, "at %ld: %d %s", k, r, R.error);
            CHECK(PL(0)->state == (first ? BKS_KEPT : BKS_NONE) && PL(0)->why == BKY_LOST && PL(0)->copied == (first ? t1 : 0), "at %ld: %d, %d", k, PL(0)->state, PL(0)->why);
        } else CHECK(PL(0)->state == BKS_COPIED && place_is(R.id, 1, at(P, "A/Code")), "at %ld: made, so it is all there", k);
        r = backup();
        CHECK(!r && PL(0)->state == BKS_COPIED && place_is(R.id, 1, at(P, "A/Code")), "at %ld: the next one is whole: %s", k, R.error);
        if (none && R.copied > 0 && R.copied < 10) went_on++;
        if (fails) return;
    }
    CHECK(none > 20 && went_on > 3, "%d without a backup, %d went on from what there was", none, went_on);
}
/* stopped in the middle, and then the disk isn't there: what was half copied doesn't mix with the last copy, nor is it lost when there is none */
static int kind_files(const char *rel) { return sh("find $M/.inprogress-*/%s -type f ! -name '*.bkpart~' 2>/dev/null | grep -q .", rel); }   /* 0: there are; a store has none in sight */
static void test_stopped_then_away(void) {
    int parts = 0, stopped = 0;
    for (int first = 0; first < 2; first++) for (int k = 5; k < 90; k += 2) {
        anew();
        sh(TWO "; for i in 1 2 3 4 5 6 7 8; do echo $i > other/A/Code/sub/f$i; done");
        src(0, 1, "A/Code", NULL);
        if (first) { good("before"); sh("cp -a other/A keep/old; for i in 1 2 3 4 5 6 7 8; do echo changed $i > other/A/Code/sub/f$i; done; find other/A/Code/x -delete; mkdir other/A/Code/x; echo in > other/A/Code/x/in"); }
        time_t t1 = now_;
        stop_at = k;
        point = stop_here;
        int r = backup();
        stop_at = 0;
        point = NULL;
        if (!r) continue;
        stopped++;
        int had = !kind_files(".lordos-places/1");
        away(0, 1);
        good("away after a stop");
        if (first) CHECK(PL(0)->state == BKS_KEPT && PL(0)->copied == t1 && place_is(R.id, 1, at(T, "keep/old/Code")), "stopped at %d: the last copy, whole and unmixed: state %d", k, PL(0)->state);
        else CHECK((PL(0)->state == BKS_PART || PL(0)->state == BKS_NONE) && !PL(0)->copied, "stopped at %d: a part, and told as one: %d", k, PL(0)->state);
        if (!first && had) CHECK(PL(0)->state == BKS_PART && PL(0)->files > 0, "stopped at %d: what it had copied is still there: %d", k, PL(0)->state);
        int part = PL(0)->state == BKS_PART, some = PL(0)->files > 0;
        parts += part;
        good("and once more");
        if (part) CHECK(PL(0)->state == BKS_PART && !PL(0)->copied && has_place(R.id, 1), "still a part: %d", PL(0)->state);
        away(0, 0);
        good("back");
        if (part && some) CHECK(R.copied < 10, "it goes on from the part: %llu copied", U(R.copied));
        CHECK(PL(0)->state == BKS_COPIED && place_is(R.id, 1, at(P, "A/Code")), "whole at last");
    }
    CHECK(stopped > 20 && parts > 1, "%d stopped, %d parts", stopped, parts);
}

/* a listing that ends with an I/O error isn't the whole folder; a file or a folder that can't be read keeps its last copy */
static void test_unreadable(void) {
    anew();
    sh(TWO "; for i in 1 2 3 4 5; do echo $i > other/A/Code/sub/f$i; done; mkdir other/A/Code/priv; echo p > other/A/Code/priv/p");
    src(0, 1, "A/Code", NULL);
    good("before");
    sh("cp -a other/A keep/A");
    char cut[PATH_MAX];
    snprintf(cut, sizeof cut, "%s/A/Code/sub", P);
    cut_name = cut;
    int r = backup();
    cut_name = NULL;
    CHECK(!r && R.errors == 1 && PL(0)->errors == 1, "a listing that was cut is an error: %d, %llu, %llu", r, U(R.errors), U(PL(0)->errors));
    CHECK(place_is(R.id, 1, at(T, "keep/A/Code")), "and nothing went for it: %s", Q.error);
    if (geteuid()) {
        sh("echo changed > other/A/Code/x; chmod 0 other/A/Code/x other/A/Code/priv");
        for (int i = 0; i < 2; i++) {
            r = backup();
            CHECK(!r && PL(0)->errors == 2 && R.errors == 2 && PL(0)->state == BKS_COPIED, "two that can't be read: %llu errors", U(PL(0)->errors));
            CHECK(has_place(R.id, 1) && is(at(H, "R/x"), "one\n") && is(at(H, "R/priv/p"), "p\n"), "run %d: their last copies are in it", i);
        }
        sh("chmod 755 other/A/Code/priv; chmod 644 other/A/Code/x");
    }
    /* the same in the home: an error, and never a shorter folder that says nothing */
    sh("mkdir home/many; for i in 1 2 3 4 5; do echo $i > home/many/$i; done");
    good("the home");
    snprintf(cut, sizeof cut, "%s/many", H);
    cut_name = cut;
    r = backup();
    cut_name = NULL;
    CHECK(!r && R.errors >= 1, "a listing of the home that was cut is an error: %llu", U(R.errors));
}

/* ---- a disk without links ---- */
static void test_no_links(void) {
    anew();
    sh(TWO);
    no_links = 1;
    src(0, 1, "A/Code", NULL);
    good("without links");
    char whole[BK_ID_LEN];
    snprintf(whole, sizeof whole, "%s", R.id);
    time_t t1 = now_;
    away(0, 1);
    for (int i = 0; i < 60; i++) {                      /* half a day from one to the next: thinned many times over */
        now_ += 40000;
        if (!good("away")) return;
        CHECK(PL(0)->state == (kind == SEALED ? BKS_KEPT : BKS_LEFT) && PL(0)->copied == t1, "run %d: state %d since %lld", i, PL(0)->state, (long long)PL(0)->copied);
        if (kind != SEALED && i % 20 == 0) CHECK(!has_place(R.id, 1) && says(R.id) == 1 && said[0].state == BKS_LEFT && said[0].copied == t1, "it isn't in it, and it says so");
    }
    CHECK(count() < 50, "old ones went: %d left", count());
    CHECK(has_place(kind == SEALED ? R.id : whole, 1) && is(at(H, "R/x"), "one\n"), "the last copy is still there: %s", Q.error);
    room_ = 1;                                          /* no room at all: all the others go before it */
    backup();
    room_ = 0;
    if (kind != SEALED) CHECK(has_place(whole, 1) && count() <= 4, "nor for lack of room; the others did: %d", count());
    away(0, 0);
    good("back");
    CHECK(PL(0)->state == BKS_COPIED && has_place(R.id, 1), "%d", PL(0)->state);
}

/* ---- marks ---- */
static void test_marks(void) {
    anew();
    sh(TWO "; mkdir other/A/Code/website; echo w > other/A/Code/website/w; echo i > other/A/Code/website/skip; mkdir other/A/Code/held; echo k > other/A/Code/held/k");
    src(0, 1, "A/Code", NULL); src(1, 2, "B/Code", NULL);
    static const char *const m[] = { "h", ".lordos-places/1/website", ".lordos-places/1/gone" };
    incl = m; nincl = 3;
    excl[1] = ".lordos-places/1/website/skip";
    good("marks in a place");
    CHECK(R.missing == 1 && !strcmp(R.missing_names[0], ".lordos-places/1/gone"), "%llu missing: %s", U(R.missing), R.missing_names[0]);
    CHECK(PL(0)->state == BKS_COPIED && PL(1)->state == BKS_OUT, "%d %d", PL(0)->state, PL(1)->state);
    CHECK(has_place(R.id, 1) && there(at(H, "R/website/w")) && !there(at(H, "R/x")) && !there(at(H, "R/website/skip")) && !has_place(R.id, 2), "only what is marked");
    away(0, 1);
    good("and away");
    CHECK(!R.missing && PL(0)->state == BKS_KEPT && has_place(R.id, 1) && there(at(H, "R/website/w")), "what is away isn't told as missing: %llu; %d %s", U(R.missing), PL(0)->state, Q.error);
    away(0, 0);
    /* the whole home is the home: a place comes only by its own mark, all of it or a part */
    static const char *const whole[] = { "", ".lordos-places/1/website" };
    incl = whole; nincl = 2;
    good("the home, and a part of a place");
    CHECK(home_is(R.id) && !R.missing, "all of the home, %llu missing", U(R.missing));
    CHECK(PL(0)->state == BKS_COPIED && PL(1)->state == BKS_OUT && has_place(R.id, 1) && there(at(H, "R/website/w")) && !there(at(H, "R/x")) && !has_place(R.id, 2), "and only that part: %d %d", PL(0)->state, PL(1)->state);
    away(0, 1);
    good("and it is away");
    CHECK(PL(0)->state == BKS_KEPT && PL(1)->state == BKS_OUT && has_place(R.id, 1) && there(at(H, "R/website/w")) && !there(at(H, "R/x")), "%d %d", PL(0)->state, PL(1)->state);
    away(0, 0);
    nincl = 1;
    good("only the home");
    CHECK(PL(0)->state == BKS_OUT && PL(1)->state == BKS_OUT && !has_place(R.id, 1), "%d %d", PL(0)->state, PL(1)->state);
    incl = NULL; nincl = 0;
    good("all");
    CHECK(R.skipped == 1 && has_place(R.id, 1) && !there(at(H, "R/held")) && there(at(H, "R/x")), "what is held back stays out: %llu", U(R.skipped));
}

/* ---- a destination inside a source, and backups of backups ---- */
static void test_inside(void) {
    anew();
    sh(TWO "; mkdir -p other/A/Code/lordos-backups/pc; echo no > other/A/Code/lordos-backups/pc/f; mkdir -p other/A/Code/Disk");
    snprintf(M, sizeof M, "%s/A/Code/Disk/" BK_DIRNAME "/" JOB "%s", P, kind == SEALED ? ".v2" : "");
    if (kind == PASS) pass_on();
    src(0, 1, "A/Code", NULL);
    in_it = 1;                          /* (only its own folder changes there) */
    for (int i = 0; i < 3; i++) good("the destination is inside the source");
    in_it = 0;
    CHECK(has_place(R.id, 1) && there(at(H, "R/x")) && there(at(H, "R/Disk")) && !there(at(H, "R/Disk/LordOS-Backups")) && !there(at(H, "R/lordos-backups")), "no backup of a backup");
    CHECK(R.skipped >= 2, "and it is counted as left out: %llu", U(R.skipped));
}

/* ---- machines ---- */
static int stop_started(BkRun *r);
static const char *starts;
static int started, stays_on;
static void starts_now(BkRun *r, const char *rel) {
    (void)r;
    if (!starts || strcmp(rel, ".lordos-places/1/disks/d")) return;
    started = open(starts, O_RDONLY | O_CREAT | O_CLOEXEC, 0600);
    must(started < 0 || (stays_on && flock(started, LOCK_EX | LOCK_NB)), starts);
    starts = NULL;
}
static int stop_started(BkRun *r) { (void)r; return !starts; }
static void test_machine(void) {
    anew();
    sh("mkdir -p other/M/Work.lordvm/disks other/M/Off.lordvm/disks; echo '{\"name\":\"Work\"}' > other/M/Work.lordvm/machine.json; echo disk1 > other/M/Work.lordvm/disks/d; echo run > other/M/Work.lordvm/run.json; echo '{\"name\":\"Off\",\"backup\":false}' > other/M/Off.lordvm/machine.json");
    src(0, 1, "M/Work.lordvm", NULL); src(1, 2, "M/Off.lordvm", NULL);
    good("a machine that is a place itself");
    CHECK(has_place(R.id, 1) && is(at(H, "R/disks/d"), "disk1\n") && !there(at(H, "R/run.json")) && !there(at(H, "R/lock")), "without its temporary files");
    CHECK(R.vm_left_out == 1 && !(has_place(R.id, 2) && there(at(H, "R/machine.json"))) && PL(1)->state == BKS_OUT, "one with \"backup\": false is left out: %llu, %d", U(R.vm_left_out), PL(1)->state);
    CHECK(!there(at(P, "M/Work.lordvm/lock")), "nothing was made on the other disk, not even its lock");
    /* so nothing keeps it from being started while it is copied: then its earlier copy goes on, and it is said */
    told = starts_now;
    for (stays_on = 0; stays_on < 2; stays_on++) {
        sh("echo more%d > other/M/Work.lordvm/disks/d", stays_on);
        starts = at(P, "M/Work.lordvm/lock");
        backup();
        CHECK(!starts && has_place(R.id, 1), "it was started: %s", R.error);
        if (stays_on) CHECK(R.errors == 1 && PL(0)->errors == 1 && R.vm_started == 1 && !R.vm_busy && !strcmp(R.vm_started_names[0], "Work") && is(at(H, "R/disks/d"), "more0\n"), "started in the middle: %llu errors, %llu, %llu", U(R.errors), U(R.vm_started), U(R.vm_busy));
        else CHECK(!R.errors && !R.vm_started && is(at(H, "R/disks/d"), "more0\n"), "started and turned off again: copied again: %llu errors", U(R.errors));
        close(started);
        sh("rm -f other/M/Work.lordvm/lock");
    }
    told = NULL;
    sh("echo disk1 > other/M/Work.lordvm/disks/d");
    good("off again");
    sh("echo half written > other/M/Work.lordvm/disks/d");
    int l = open(at(P, "M/Work.lordvm/lock"), O_RDONLY | O_CREAT | O_CLOEXEC, 0600);
    must(l < 0 || flock(l, LOCK_EX | LOCK_NB), "lock");
    good("and it is running");
    CHECK(R.vm_busy == 1 && !strcmp(R.vm_busy_names[0], "Work"), "%llu %s", U(R.vm_busy), R.vm_busy_names[0]);
    CHECK(has_place(R.id, 1) && is(at(H, "R/disks/d"), "disk1\n"), "its last disks, not half written ones");
    close(l);
    /* the first time ever: there is no earlier copy, and what was half read isn't one, also when that run is stopped and another goes on from it */
    for (int stop = 0; stop < 2; stop++) {
        anew();
        sh("mkdir -p other/M/Work.lordvm/disks; echo '{\"name\":\"Work\"}' > other/M/Work.lordvm/machine.json; echo disk1 > other/M/Work.lordvm/disks/d; echo e > other/M/Work.lordvm/disks/e");
        src(0, 1, "M/Work.lordvm", NULL);
        starts = at(P, "M/Work.lordvm/lock");
        stays_on = 1;
        told = starts_now;
        point = stop ? stop_started : NULL;
        int r = backup();
        point = NULL;
        CHECK(r == stop && (stop || R.errors == 1), "%d, %llu errors", r, U(R.errors));
        if (stop) { r = backup(); CHECK(!r && R.vm_busy == 1, "it is on: %d %llu", r, U(R.vm_busy)); }
        CHECK(has_place(R.id, 1) && there(at(H, "R/machine.json")) && !there(at(H, "R/disks/d")) && !there(at(H, "R/disks/e")), "no disks of two moments (stop %d)", stop);
        told = NULL;
        close(started);
    }
}

/* ---- what somebody left in an interrupted backup ---- */
static void test_planted(void) {
    if (kind == SEALED) return;                         /* (it has no trees) */
    static const char *const how[] = {
        "ln -s $T/out .inprogress-2027-02-01-000000/.lordos-places",
        "mkdir .inprogress-2027-02-01-000000/.lordos-places; ln -s $T/out .inprogress-2027-02-01-000000/.lordos-places/1",
        "mkdir -p .inprogress-2027-02-01-000000/.lordos-places/1; ln -s $T/out .inprogress-2027-02-01-000000/.lordos-places/1/sub; ln -s $T/out/x .inprogress-2027-02-01-000000/.lordos-places/1/x",
        "mkdir -p .inprogress-2027-02-01-000000/.lordos-places; ln -s $T/out/x .inprogress-2027-02-01-000000/.lordos-places/places.json; ln -s $T/out/x '.inprogress-2027-02-01-000000/.lordos-places/places.json.bkpart~'",
        "mkdir -p .inprogress-2027-02-01-000000/.lordos-places/9/old; echo o > .inprogress-2027-02-01-000000/.lordos-places/9/old/o",
        "echo file > .inprogress-2027-02-01-000000/.lordos-places",
        "mkdir -p .inprogress-2027-02-01-000000/.lordos-places/places.json/x",
    };
    for (int a = 0; a < 2; a++) for (int i = 0; i < COUNT(how); i++) {
        anew();
        sh(TWO "; mkdir -p keep/out/sub; echo keep > keep/out/x; echo keep > keep/out/y; echo keep > keep/out/sub/y; cp -a keep/out keep/was");
        src(0, 1, "A/Code", NULL);
        now_ = 1801000000 + i;
        good("before");
        now_ = 1801500000 + i;
        sh("T='%s/keep'; cd $M && mkdir .inprogress-2027-02-01-000000 && { %s\n}", T, how[i]);
        away(0, a);
        good("over what was planted");
        CHECK(same(at(T, "keep/out"), at(T, "keep/was")), "%d: nothing was written through it", i);
        CHECK(PL(0)->state == (a ? BKS_KEPT : BKS_COPIED) && place_is(R.id, 1, at(P, "A/Code")), "%d: and it is whole: %d %s", i, PL(0)->state, Q.error);
        CHECK(!has_place(R.id, 9) && says(R.id) == 1, "%d: nothing of another place", i);
    }
}

/* ---- restoring ---- */
static void test_restore(void) {
    anew();
    sh(TWO "; mkdir -p home/disk1 home/disk2");
    src(0, 1, "A/Code", NULL); src(1, 2, "B/Code", NULL); src(2, 3, "C", "plan.ods");
    excl[1] = "disk1"; excl[2] = "disk2";
    good("to restore from");
    char h1[PATH_MAX], h2[PATH_MAX], r1[PATH_MAX];
    snprintf(h1, sizeof h1, "%s/disk1", H);
    snprintf(h2, sizeof h2, "%s/disk2", H);
    snprintf(r1, sizeof r1, "%s/R", H);
    if (kind == PLAIN) {
        /* a disk that others had: places.json that points somewhere else, more files beside the one, links */
        sh("mkdir keep/x; d=\"$M/%s/.lordos-places\"; echo '{\"v\":1,\"places\":[{\"n\":1,\"name\":\"../../out\",\"path\":\"%s/keep/x\"}]}' > $d/places.json; echo evil > $d/3/evil; ln -s '%s/keep' $d/4; ln -s '%s/keep' $d/5x; echo k > keep/k", R.id, T, T, T);
    }
    const BkPlaceTo to[] = { { .n = 1, .base = h1 }, { .n = 3, .base = h2, .file = "plan.ods" }, { .n = 4, .base = h2 } };
    CHECK(!restore_to(R.id, (const char *[]){ ".lordos-places/1/sub/y" }, 1, H, to, 3, 0) && is(at(h1, "sub/y"), "a\n") && !there(at(h1, "x")), "one file: %s", Q.error);
    CHECK(!there(at(H, ".lordos-places")), "never as a folder of the home");
    clean_r();
    CHECK(!restore_to(R.id, (const char *[]){ "" }, 1, r1, to, 3, 0), "everything: %s", Q.error);
    CHECK(is(at(r1, "h"), "h\n") && !there(at(r1, ".lordos-places")) && is(at(h1, "x"), "one\n") && is(at(h2, "plan.ods"), "plan\n"), "each in its place");
    CHECK(!there(at(h2, "evil")) && !there(at(h2, "k")) && !sh("test -z \"$(ls keep/x 2>/dev/null)\""), "and nothing that the disk says");
    CHECK(Q.nleft >= 1 && Q.left[0] == 2, "the one with nowhere to go is named: %d, %d", Q.nleft, Q.left[0]);
    CHECK(restore_to(R.id, (const char *[]){ ".lordos-places/2" }, 1, H, to, 3, 0) == -1 && lerr_has(Q.error, "backup.placeAway"), "%s", Q.error);
    CHECK(restore_to(R.id, (const char *[]){ ".lordos-places/2/x" }, 1, H, NULL, 0, 0) == -1 && lerr_has(Q.error, "backup.placeAway"), "%s", Q.error);
    static const char *const bad[] = { ".lordos-places/places.json", ".lordos-places/01", ".lordos-places/0", ".lordos-places/5x", ".lordos-places/-1", ".lordos-places/99999999999", ".lordos-places/3/evil", ".lordos-places/4", ".lordos-places/4/k", ".lordos-places" };
    for (int i = 0; i < COUNT(bad); i++) CHECK(restore_to(R.id, &bad[i], 1, H, to, 3, 0) == -1, "%s: refused (%s)", bad[i], Q.error);
    CHECK(!there(at(h2, "evil")) && !there(at(h2, "k")) && !there(at(H, ".lordos-places")), "and nothing of it written");
    /* to a folder that the person chose: with a name of its own, two of the same name apart */
    clean_r();
    const BkPlaceTo in[] = { { .n = 1, .base = r1, .as = "Code" }, { .n = 2, .base = r1, .as = "Code 2" }, { .n = 3, .base = r1, .as = "plan", .file = "plan.ods" } };
    CHECK(!restore_to(R.id, (const char *[]){ ".lordos-places/1", ".lordos-places/2/sub/y", ".lordos-places/3", "h" }, 4, r1, in, 3, 0), "%s", Q.error);
    CHECK(is(at(r1, "Code/x"), "one\n") && is(at(r1, "Code 2/sub/y"), "b\n") && !there(at(r1, "Code 2/x")) && is(at(r1, "plan.ods"), "plan\n") && is(at(r1, "h"), "h\n"), "in a folder: %s", Q.error);
    for (int i = 0; i < 4; i++) CHECK(items[i].r == 0, "item %d: %d %s", i, items[i].r, items[i].error);
    /* what is there isn't replaced unless it is asked for */
    sh("echo mine > home/disk1/x");
    CHECK(!restore_to(R.id, (const char *[]){ ".lordos-places/1" }, 1, H, to, 3, 0) && is(at(h1, "x"), "mine\n") && is(at(h1, "x (restored)"), "one\n"), "beside it: %s", Q.error);
    CHECK(!restore_to(R.id, (const char *[]){ ".lordos-places/1" }, 1, H, to, 3, 1) && is(at(h1, "x"), "one\n"), "or replaced");
    /* where lord.fs doesn't write, a restore doesn't */
    const BkPlaceTo no[] = { { .n = 1, .base = "/usr" }, { .n = 2, .base = "/nowhere/at/all" }, { .n = 3, .base = h2, .file = "../h" } };
    for (int i = 1; i < 4; i++) { char rel[32]; bk_place_rel(i, rel); const char *rels[] = { rel }; CHECK(restore_to(R.id, rels, 1, H, no, 3, 0) == -1, "%d: %s", i, Q.error); }
}

/* the text of a backup about its places is somebody else's word */
static void test_said(void) {
    static const struct { const char *t; int n; } v[] = {
        { "{\"v\":1,\"places\":[]}", 0 },
        { "{\"v\":1,\"places\":[{\"n\":1,\"name\":\"a\",\"path\":\"/m/a\"},{\"n\":2,\"state\":\"kept\",\"copied\":50,\"name\":\"b\\\"\",\"path\":\"/m/b\"}]}", 2 },
        { "{\"v\":1,\"places\":[{\"n\":1,\"state\":\"kept\",\"copied\":5000,\"name\":\"a\",\"path\":\"/m/a\"}]}", 1 },      /* of the future: not believed */
        { "{\"v\":1,\"places\":[{\"n\":0,\"name\":\"a\",\"path\":\"/m/a\"}]}", 0 },
        { "{\"v\":1,\"places\":[{\"n\":1,\"name\":\"a\\nb\",\"path\":\"/m/a\"}]}", 0 },
        { "{\"v\":1,\"places\":[{\"n\":1,\"state\":\"other\",\"name\":\"a\",\"path\":\"/m/a\"}]}", 0 },
        { "{\"v\":1,\"places\":[{\"n\":1,\"name\":\"a\"", 0 }, { "", 0 }, { "[]", 0 }, { "{\"v\":2,\"places\":[{\"n\":1,\"name\":\"a\",\"path\":\"/m/a\"}]}", 0 },
    };
    if (kind) return;
    for (int i = 0; i < COUNT(v); i++) {
        memset(said, 0, sizeof said);
        int n = bk_places_parse(v[i].t, strlen(v[i].t), 100, said, 8);
        CHECK(n == v[i].n, "%s: %d", v[i].t, n);
        if (i == 1) CHECK(said[0].state == BKS_COPIED && said[0].copied == 100 && said[1].state == BKS_KEPT && said[1].copied == 50 && !strcmp(said[1].name, "b\""), "%d %lld", said[1].state, (long long)said[1].copied);
        if (i == 2) CHECK(!said[0].copied, "a date after its own backup");
    }
}

/* whoever has the disk: no name, no path, not how many, not which one wasn't copied */
static void test_seen(void) {
    anew();
    sh("mkdir -p 'other/Quixote disk/Rocinante'; echo x > 'other/Quixote disk/Rocinante/dulcinea.txt'; echo y > other/sancho.ods");
    src(0, 1, "Quixote disk/Rocinante", NULL); src(1, 2, ".", "sancho.ods");
    good("the first");
    away(0, 1);
    good("away");
    CHECK(PL(0)->state == BKS_KEPT, "%d", PL(0)->state);
    static const char *const secret[] = { "Quixote", "Rocinante", "sancho", "dulcinea", "places", "\"kept\"", "\"copied\"", "lordos-bplaces" };
    for (int i = kind == SEALED ? 0 : COUNT(secret); i < COUNT(secret); i++)
        CHECK(sh("{ find disk; grep -raF -e '%s' disk; } | grep -qF -e '%s'", secret[i], secret[i]), "\"%s\" is on the disk", secret[i]);
    if (kind == PASS) CHECK(sh("grep -rqaF -e Quixote -e '\"kept\"' -e '\"path\"' disk"), "with a passphrase, what is said of the places is encrypted");
    if (kind == SEALED) CHECK(!sh("grep -rqaF Quixote state"), "(the test finds it where it is: in the home)");
}

/* ---- an index that was lost (the new format) ---- */
static void test_lost_index(void) {
    if (kind != SEALED) return;
    anew();
    sh(TWO);
    src(0, 1, "A/Code", NULL);
    good("before");
    char whole[BK_ID_LEN];
    snprintf(whole, sizeof whole, "%s", R.id);
    sh("find state -mindepth 1 -delete");
    away(0, 1);
    for (int i = 0; i < 60; i++) {
        now_ += 40000;
        good("away, and what the last one had isn't known");
        CHECK(PL(0)->state == BKS_LEFT && !PL(0)->copied, "run %d: told as left out: %d", i, PL(0)->state);
    }
    int n = count();
    CHECK(has_place(whole, 1) && n > 60, "none was thinned, so the one that has it is there: %d", n);
    away(0, 0);
    good("back: the way out");
    CHECK(PL(0)->state == BKS_COPIED && has_place(R.id, 1) && count() < n, "copied again, and thinning goes on: %d of %d", count(), n);
}

/* ---- homes and places that change, stopped and pulled out at random ---- */
static unsigned long long rs = 1;
static unsigned rnd(unsigned n) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (unsigned)(rs % n); }
static void change(const char *root, int many) {
    static const char *const N[] = { "a", "b", "c.txt", "Docs", ".conf", "z z", ".lordos-places", "1" };
    for (int i = 0; i < many; i++) {
        char p[PATH_MAX], up[PATH_MAX];
        struct stat st;
        size_t o = (size_t)snprintf(p, sizeof p, "%s", root);
        for (int j = 0, k = 1 + (int)rnd(4); j < k; j++) o += (size_t)snprintf(p + o, sizeof p - o, "/%s", N[rnd(8)]);
        snprintf(up, sizeof up, "%s", p);
        *strrchr(up, '/') = 0;
        if (lstat(up, &st) || !S_ISDIR(st.st_mode)) continue;
        int have = !lstat(p, &st), what = (int)rnd(10);
        if (have && what < 4) { sh("find '%s' -delete", p); if (what < 2) continue; have = 0; }
        if (have) { if (S_ISREG(st.st_mode)) { FILE *f = fopen(p, "a"); if (f) { fprintf(f, "more %u", rnd(1000)); fclose(f); } } continue; }
        if (what < 6) mkdir(p, 0755);
        else if (what < 7 && kind != PASS) { if (symlink("a", p)) {} }
        else { FILE *f = fopen(p, "w"); if (f) { for (unsigned k = rnd(900); k--;) fputc('a' + (int)rnd(26), f); fclose(f); } }
    }
}
static void test_random(void) {
    int stops = 0, pulls = 0, kept = 0, have = 0;       /* have: keep/last is place 1's last copy */
    time_t t = 0;
    anew();
    sh("mkdir -p other/A/Code other/B/Code");
    src(0, 1, "A/Code", NULL); src(1, 2, "B/Code", NULL);
    for (int i = 0; i < 60 && !fails; i++) {
        change(H, 25); change(at(P, "A/Code"), 25); change(at(P, "B/Code"), 10);
        away(0, !rnd(4));
        int r = 1;
        for (int k = (int)rnd(4); r && k >= 0; k--) {
            stop_at = k ? 1 + (long)rnd(260) : 0;
            asked = 0;
            pull_at = !V[0].carry && !rnd(3) ? 1 + (long)rnd(900) : 0;
            point = stop_here;
            bk_gate_step = step;
            r = backup();
            bk_gate_step = NULL;
            pulls += pulled[0];
            push_back();
            CHECK(r >= 0 && !R.errors, "round %d: %d %s, %llu errors", i, r, R.error, U(R.errors));
            if (r) { stops++; change(at(P, "A/Code"), 8); change(H, 8); away(0, !rnd(3)); }
        }
        if (r) continue;
        if (PL(0)->state == BKS_COPIED) {
            CHECK(!V[0].carry && place_is(R.id, 1, at(P, "A/Code")), "round %d: place 1 is as it is (%s)", i, T);
            sh("find keep/last -delete 2>/dev/null; cp -a other/A/Code keep/last");
            have = 1;
            t = now_;
        } else if (have) {
            kept++;
            CHECK(PL(0)->state == BKS_KEPT && PL(0)->copied == t && place_is(R.id, 1, at(T, "keep/last")), "round %d: place 1 is its last copy: state %d (%s)", i, PL(0)->state, T);
        }
        CHECK(PL(1)->state == BKS_COPIED || PL(1)->why == BKY_EMPTY, "round %d: %d", i, PL(1)->state);
        CHECK(home_is(R.id), "round %d: the home is as it is (%s)", i, T);
    }
    printf("  %s: 60 homes with two places, %d stops, %d times pulled out, %d with the last copy\n", KIND[kind], stops, pulls, kept);
    CHECK(fails || (stops > 20 && pulls > 5 && kept > 5), "all of it happened");
}

/* ---- three at once ---- */
static void *one_run(void *a) {
    BkRun *r = a;
    for (int i = 0; i < 6; i++) if (bk_snapshot(r, 1798000000 + i * 90000)) return (void *)1;
    if (!r->sealed) bk_prune(r->machine, 1798000000 + 90 * 86400, 0);
    return NULL;
}
static void threads(void) {
    anew();
    sh(TWO "; for i in $(seq 60); do echo $i > other/A/Code/sub/n$i; done");
    src(0, 1, "A/Code", NULL); src(1, 2, "B/Code", NULL);
    static BkRun r[3];
    static char m[3][900], st[3][700];
    static BkSealed k[3];
    pthread_t t[3];
    BkSrc gone[2] = { V[0], V[1] };
    gone[1].carry = 1; gone[1].fd = -1;
    for (int i = 0; i < 3; i++) {
        snprintf(m[i], sizeof m[i], "%s/disk/d%d/" BK_DIRNAME "/" JOB "%s", T, i, kind == SEALED ? ".v2" : "");
        snprintf(st[i], sizeof st[i], "%s/state/%d", T, i);
        sh("mkdir -p disk/d%d state/%d", i, i);
        k[i] = key(0);
        k[i].state = st[i];
        r[i] = (BkRun){ .home = H, .machine = m[i], .min_free = 1, .srcs = i == 2 ? gone : V, .nsrcs = 2, .sealed = kind == SEALED ? &k[i] : NULL };
        must(pthread_create(&t[i], NULL, one_run, &r[i]) != 0, "thread");
    }
    for (int i = 0; i < 3; i++) { void *e; pthread_join(t[i], &e); CHECK(!e && !r[i].errors && r[i].places[0].state == BKS_COPIED, "%d: %s", i, r[i].error); }
}

extern const char *nodisks_mounts;           /* nodisks.c: the only list of disks that fsops.c finds here has none */
int main(int argc, char **argv) {
    nodisks_mounts = "/dev/null";
    static const struct { const char *name; void (*fn)(void); } all[] = {
        { "two", test_two }, { "moved", test_moved }, { "away", test_away }, { "allaway", test_all_away }, { "empty", test_empty }, { "pulled", test_pulled }, { "only", test_only_one },
        { "stopped", test_stopped_then_away }, { "unreadable", test_unreadable }, { "nolinks", test_no_links }, { "marks", test_marks }, { "inside", test_inside },
        { "machine", test_machine }, { "planted", test_planted }, { "restore", test_restore }, { "said", test_said }, { "seen", test_seen }, { "lostindex", test_lost_index },
        { "random", test_random },
    };
    const char *only = argc > 1 ? argv[1] : "", *kinds = getenv("BK_KINDS");       /* BK_KINDS=1: the first kind only */
    rs = argc > 2 ? strtoull(argv[2], NULL, 10) | 1 : 20261229;
    char t[400];
    snprintf(t, sizeof t, "%s/lordos-bplaces-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    must(!mkdtemp(t) || !realpath(t, T), t);
    fsops_init(T, "test-user");
    snprintf(H, sizeof H, "%s/home", T);
    snprintf(P, sizeof P, "%s/other", T);
    snprintf(S, sizeof S, "%s/state", T);
    uint8_t sk[64], s[32];
    memcpy(s, seed, 32);
    crypto_eddsa_key_pair(sk, pub[0], s);
    if (!strcmp(only, "threads")) {
        setenv("TZ", "UTC0", 1);        /* (backup_include_test.c: the C library's own lock) */
        tzset();
        for (kind = PLAIN; kind < KINDS; kind += SEALED) threads();
    }
    else for (int i = 0; i < COUNT(all); i++) {
        if (*only && strcmp(only, all[i].name)) continue;
        int was = fails, c = checks;
        for (kind = 0; kind < (kinds ? atoi(kinds) : KINDS); kind++) all[i].fn();
        kind = 0;
        printf("%-11s %5d checks, %d failed\n", all[i].name, checks - c, fails - was);
        fflush(stdout);
    }
    kind = 0;
    if (!fails) { sh("chmod -R u+rwx ."); char c[700]; snprintf(c, sizeof c, "find '%s' -delete", T); if (system(c)) {} } else fprintf(stderr, "left in %s\n", T);
    printf("backup-places-test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
