/* backup_include_test.c — what of the home a backup job copies (src/backup/engine.c, BkRun incl and skips; docs/BACKUP-JOBS.md 16.5),
 * and several backups at once.
 *
 *   - marks: a file, a folder, one inside another, one that is a link; the folders that lead to them, with their permissions and
 *     dates and nothing else in them; random trees and marks against a plain list of what should be there;
 *   - one that isn't there, behind a link, behind a file or on another disk (a tmpfs, in a namespace of the test's own) is told
 *     as missing; when none is there nothing is written, renamed or deleted in the destination;
 *   - other marks than the last time: 0 copied of what is in both; a run that was cut and goes on with other marks;
 *   - exclusions, held paths, skips, machines and open safes under a mark;
 *   - "threads" (alone under ThreadSanitizer, mk/backupinc.mk): two backups of one home to two folders, and bk_prune, at once. */
#pragma GCC diagnostic ignored "-Wformat-truncation"
#include "backup/engine.h"
#include "backup/crypt.h"
#include "backup/vmmeta.h"
#include "errcode.h"

#include <dirent.h>
#include <fcntl.h>
#include <ftw.h>
#include <pthread.h>
#include <sched.h>
#include <sys/file.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)
#define U(x) ((unsigned long long)(x))
#define COUNT(a) ((int)(sizeof(a) / sizeof *(a)))

static char T[1024], H[1100], M[1200];
static time_t clock_ = 1798000000;

static int rm_cb(const char *p, const struct stat *st, int flag, struct FTW *f) {
    (void)st; (void)f;
    return flag == FTW_DP ? rmdir(p) : unlink(p);
}
static void rm_rf(const char *p) { nftw(p, rm_cb, 32, FTW_DEPTH | FTW_PHYS); }

/* a path in the home, in a few buffers that go round */
static const char *in(const char *root, const char *rel) {
    static char b[8][PATH_MAX];
    static int k;
    k = (k + 1) % 8;
    snprintf(b[k], sizeof b[k], "%s/%s", root, rel);
    return b[k];
}
static void must(int bad, const char *what) { if (bad) { perror(what); exit(2); } }
static void mk(const char *rel) {              /* and the folders above it */
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s/%s", H, rel);
    for (char *s = p + strlen(H) + 1; (s = strchr(s, '/')); s++) { *s = 0; mkdir(p, 0755); *s = '/'; }
    must(mkdir(p, 0755) && errno != EEXIST, p);
}
static void put(const char *rel, const char *text) {
    char dir[PATH_MAX];
    snprintf(dir, sizeof dir, "%s", rel);
    char *s = strrchr(dir, '/');
    if (s) { *s = 0; mk(dir); }
    FILE *f = fopen(in(H, rel), "w");
    must(!f || fputs(text, f) < 0 || fclose(f), rel);
}
static void put_mb(const char *rel, int mb, int c) {
    put(rel, "");
    FILE *f = fopen(in(H, rel), "w");
    char *b = malloc(1 << 20);
    must(!f || !b, rel);
    memset(b, c, 1 << 20);
    while (mb--) must(fwrite(b, 1, 1 << 20, f) != 1 << 20, rel);
    free(b);
    must(fclose(f), rel);
}
static void lnk(const char *to, const char *rel) { must(symlink(to, in(H, rel)), rel); }

static void fresh(void) {
    rm_rf(H);
    rm_rf(in(T, "disk"));
    must(mkdir(H, 0700) || mkdir(in(T, "disk"), 0700), H);
    snprintf(M, sizeof M, "%s/disk/" BK_DIRNAME "/pc-ana", T);
}

static int there(const char *p) { struct stat st; return !lstat(p, &st); }
static ino_t ino(const char *p) { struct stat st; return lstat(p, &st) ? 0 : st.st_ino; }
static const char *bk(const BkRun *r, const char *rel) { static char b[4][PATH_MAX]; static int k; k = (k + 1) % 4; snprintf(b[k], sizeof b[k], "%s/%s%s%s", M, r->id, rel[0] ? "/" : "", rel); return b[k]; }
static int text_is(const char *p, const char *want) {
    char b[256];
    FILE *f = fopen(p, "r");
    if (!f) return 0;
    size_t n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    b[n] = 0;
    return !strcmp(b, want);
}

/* everything in a folder, sorted, "/" after a folder and "@" after a link: "a/|a/b.txt|" */
typedef struct { char *v[4096]; int n; } List;
static List *listing;
static size_t list_root;
static int list_cb(const char *p, const struct stat *st, int flag, struct FTW *f) {
    (void)f; (void)flag;
    if (strlen(p) <= list_root || listing->n == COUNT(listing->v)) return 0;
    char b[PATH_MAX];
    snprintf(b, sizeof b, "%s%s", p + list_root + 1, S_ISDIR(st->st_mode) ? "/" : S_ISLNK(st->st_mode) ? "@" : "");
    listing->v[listing->n++] = strdup(b);
    return 0;
}
static int cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
static char *list(const char *root) {
    static List l;
    l.n = 0;
    listing = &l;
    list_root = strlen(root);
    nftw(root, list_cb, 32, FTW_PHYS);
    qsort(l.v, (size_t)l.n, sizeof *l.v, cmp_str);
    char *out = NULL;
    size_t n = 0;
    FILE *f = open_memstream(&out, &n);
    for (int i = 0; i < l.n; i++) { fprintf(f, "%s|", l.v[i]); free(l.v[i]); }
    fclose(f);
    return out;
}
static void tree_is(const BkRun *r, const char *want, const char *what) {
    char *got = list(bk(r, ""));
    CHECK(!strcmp(got, want), "%s:\n   got  %s\n   want %s", what, got, want);
    free(got);
}

static BkRun run_of(const char *const *incl, int n) {
    BkRun r = { .home = H, .machine = M, .min_free = 1, .incl = incl, .nincl = n, .vm_meta = bk_vm_meta, .missing = 99 };
    return r;
}
static int go(BkRun *r) { return bk_snapshot(r, clock_ += 3600); }
#define MARKS(...) ((const char *const[]){ __VA_ARGS__ }), COUNT(((const char *const[]){ __VA_ARGS__ }))

/* ---- marks ---- */

static void test_marks(void) {
    fresh();
    put("Documents/Clients/Acme/deal.txt", "deal"); put("Documents/other.txt", "other"); put("Documents/Clients2/no.txt", "no");
    put("Documents/Clients.txt", "no"); put("Pictures/a.jpg", "a"); put("Pictures/b.jpg", "b"); put("budget.ods", "1"); put("budget.ods.bak", "2");
    mk("Music"); lnk("Documents", "short"); lnk("nowhere", "Pictures/broken");
    struct timespec old[2] = { { 1700000000, 0 }, { 1700000000, 0 } };
    must(chmod(in(H, "Documents"), 0750) || utimensat(AT_FDCWD, in(H, "Documents"), old, 0), "Documents");

    BkRun r = run_of(MARKS("Documents/Clients", "budget.ods", "Pictures"));
    CHECK(!go(&r) && !r.missing && !r.errors, "a folder, a file and another folder: %s, %llu missing", r.error, U(r.missing));
    tree_is(&r, "Documents/|Documents/Clients/|Documents/Clients/Acme/|Documents/Clients/Acme/deal.txt|Pictures/|Pictures/a.jpg|Pictures/b.jpg|Pictures/broken@|budget.ods|",
            "only what is marked");
    CHECK(r.files == 5 && r.total_files == 5 && r.copied == 4 && !r.skipped, "counted: %llu of %llu, %llu copied", U(r.files), U(r.total_files), U(r.copied));
    struct stat st;
    CHECK(!stat(bk(&r, "Documents"), &st) && (st.st_mode & 07777) == 0750 && st.st_mtim.tv_sec == 1700000000, "a folder that only leads keeps its permissions and date (%o, %ld)",
          (unsigned)st.st_mode & 07777u, (long)st.st_mtim.tv_sec);

    /* a link: itself, never what is behind it */
    r = run_of(MARKS("short", "short/Clients", "budget.ods/x", "Music"));
    CHECK(!go(&r) && r.missing == 2 && !strcmp(r.missing_names[0], "short/Clients") && !strcmp(r.missing_names[1], "budget.ods/x"),
          "behind a link or a file: %llu missing, %s, %s", U(r.missing), r.missing_names[0], r.missing_names[1]);
    tree_is(&r, "Music/|short@|", "a marked link is a link, an empty folder an empty folder");
    r = run_of(MARKS("short/Clients", "Pictures/a.jpg"));
    CHECK(!go(&r) && r.missing == 1 && r.total_files == 1, "the link itself isn't marked, nor counted: %llu missing, %llu files", U(r.missing), U(r.total_files));
    tree_is(&r, "Pictures/|Pictures/a.jpg|", "a link in the middle isn't copied either");

    /* one inside another, one given twice, and one of them that isn't there */
    r = run_of(MARKS("Documents/Clients", "Documents", "Documents/Clients/gone", "Documents", "gone", "gone", "Documents/zz/y"));
    CHECK(!go(&r) && r.missing == 3, "%llu missing", U(r.missing));
    CHECK(!strcmp(r.missing_names[0], "Documents/Clients/gone") && !strcmp(r.missing_names[1], "gone") && !strcmp(r.missing_names[2], "Documents/zz/y") && !r.missing_names[3][0],
          "each once, in the order given: %s, %s, %s", r.missing_names[0], r.missing_names[1], r.missing_names[2]);
    CHECK(there(bk(&r, "Documents/other.txt")) && there(bk(&r, "Documents/Clients/Acme/deal.txt")) && !there(bk(&r, "Pictures")), "the outer one counts");

    /* a folder that only leads to one that isn't there isn't made */
    r = run_of(MARKS("Documents/gone/x", "budget.ods"));
    CHECK(!go(&r) && r.missing == 1, "%s", r.error);
    tree_is(&r, "budget.ods|", "no empty folder for what is missing");

    /* "": everything; no list, or none in it: everything, as always */
    r = run_of(MARKS("", "Documents/Clients", "gone"));
    CHECK(!go(&r) && r.missing == 1 && r.total_files == 10, "the whole home as a mark: %llu missing, %llu files", U(r.missing), U(r.total_files));
    r = run_of((const char *const[]){ "Music" }, 0);
    CHECK(!go(&r) && !r.missing && r.total_files == 10, "none: %llu files", U(r.total_files));
    r = run_of(NULL, 3);
    CHECK(!go(&r) && !r.missing && r.total_files == 10, "no list: %llu files", U(r.total_files));

    /* not a path of the backup: refused, nothing done */
    static const char *const bad[] = { "/etc", "../x", "Documents/", "a//b", "a/./b", "a\nb", NULL };
    char *before = list(in(T, "disk"));
    for (int i = 0; i < COUNT(bad); i++) {
        r = run_of(MARKS("Music", bad[i]));
        CHECK(go(&r) == -1 && lerr_has(r.error, "backup.badPath") && !r.missing && !r.id[0], "%s: %s", bad[i] ? bad[i] : "NULL", r.error);
    }
    char *after = list(in(T, "disk"));
    CHECK(!strcmp(before, after), "and nothing written");
    free(before); free(after);
}

/* names for people: at most BK_MISSING, whole characters, nothing that turns the text round */
static void test_names(void) {
    fresh();
    put("here", "x");
    char longer[600];
    memset(longer, 'n', sizeof longer);
    memcpy(longer, "x", 1);
    for (int i = 1; i + 2 < 500; i += 2) memcpy(longer + i, "\xc3\xb1", 2);
    longer[499] = 0;
    const char *m[12] = { "here", longer, "a\xe2\x80\xaetxt", "bad\xff" };
    char n[8][8];
    for (int i = 0; i < 8; i++) { snprintf(n[i], sizeof n[i], "gone%d", i); m[4 + i] = n[i]; }
    BkRun r = run_of(m, 12);
    memset(r.missing_names, 'x', sizeof r.missing_names);
    CHECK(!go(&r) && r.missing == 11, "%s, %llu missing", r.error, U(r.missing));
    size_t k = strnlen(r.missing_names[0], sizeof r.missing_names[0]);
    CHECK(k == 255 && !memcmp(r.missing_names[0], longer, k), "cut between two characters: %zu", k);
    CHECK(!strcmp(r.missing_names[1], "atxt") && !strcmp(r.missing_names[2], "bad?") && !strcmp(r.missing_names[7], "gone4"), "%s, %s, %s",
          r.missing_names[1], r.missing_names[2], r.missing_names[7]);
}

/* without a mark that is there: the destination stays exactly as it was */
static void test_all_missing(void) {
    fresh();
    put("Documents/a", "a"); lnk("Documents", "short");
    const char *const gone[] = { "gone", "Documents/b", "short/a" };
    BkRun r = run_of(gone, 3);
    CHECK(go(&r) == -1 && lerr_has(r.error, "backup.sourceMissing") && r.missing == 3 && !r.id[0], "%s, %llu missing", r.error, U(r.missing));
    CHECK(!there(in(T, "disk/LordOS-Backups")) && !there(M), "not even its folder");

    for (int i = 0; i < 3; i++) { r = run_of(NULL, 0); must(go(&r), r.error); }
    must(mkdir(in(M, ".inprogress-2026-01-01-000000"), 0700) || mkdir(in(M, ".deleting-2026-01-01-000001"), 0700), M);
    char *before = list(in(T, "disk"));
    r = run_of(gone, 3);
    r.min_free = UINT64_MAX;            /* nor are old backups deleted to make room for none */
    CHECK(go(&r) == -1 && lerr_has(r.error, "backup.sourceMissing"), "%s", r.error);
    char *after = list(in(T, "disk"));
    CHECK(!strcmp(before, after), "nothing written, renamed or deleted:\n   %s\n   %s", before, after);
    free(before); free(after);
}

/* gone between the count and the copy (hold is asked for in each) */
static const char *vanish[3];
static int vanish_seen[2];
static int vanish_cb(BkRun *r, const char *rel) {
    (void)r;
    for (int i = 0; i < 2; i++) if (vanish[i] && !strcmp(rel, vanish[i]) && ++vanish_seen[i] == 2) unlink(in(H, rel));
    return 0;
}
static void test_vanish(void) {
    fresh();
    put("one", "1"); put("two", "2"); put("three", "3");
    BkRun r = run_of(MARKS("one", "two", "gone"));
    vanish[0] = "one"; vanish[1] = NULL; memset(vanish_seen, 0, sizeof vanish_seen);
    r.hold = vanish_cb;
    CHECK(!go(&r) && r.missing == 2 && !strcmp(r.missing_names[1], "one"), "told, though the count had seen it: %llu, %s", U(r.missing), r.missing_names[1]);
    tree_is(&r, "two|", "the other one is there");
    char *before = list(in(T, "disk"));
    r = run_of(MARKS("two", "three"));
    vanish[0] = "two"; vanish[1] = "three"; memset(vanish_seen, 0, sizeof vanish_seen);
    r.hold = vanish_cb;
    CHECK(go(&r) == -1 && lerr_has(r.error, "backup.sourceMissing") && r.missing == 2 && !r.id[0], "all of them: %s", r.error);
    char *after = list(in(T, "disk"));
    CHECK(!strcmp(before, after), "and no empty backup:\n   %s\n   %s", before, after);
    free(before); free(after);
}

/* what other rules leave out stays out, and isn't "missing": it is there */
static const char *held;
static int hold_cb(BkRun *r, const char *rel) { (void)r; return held && !strcmp(rel, held); }
static void test_rules(void) {
    fresh();
    put("Videos/Large/film", "f"); put("Videos/short", "s"); put("Code/app/cache/x", "x"); put("Code/app/main.c", "m"); put("Code/lib/l.c", "l"); put("Held/in/a", "a");
    mk("Nest/disk"); put("Nest/disk/old", "o"); put("Nest/n", "n"); put("Nest2/disk/p", "p");
    BkRun r = run_of(MARKS("Videos", "Code/app", "Videos/Large", "Videos/Large/film", "Held/in/a", "Held", "gone"));
    r.excl[r.nexcl++] = "Videos/Large"; r.excl[r.nexcl++] = "Code/app/cache";
    held = "Held/in"; r.hold = hold_cb;
    CHECK(!go(&r) && r.missing == 1 && !strcmp(r.missing_names[0], "gone") && r.skipped == 1, "%s, %llu missing, %llu held", r.error, U(r.missing), U(r.skipped));
    tree_is(&r, "Code/|Code/app/|Code/app/main.c|Held/|Videos/|Videos/short|", "exclusions and held paths inside marks");
    r = run_of(MARKS("Videos/short"));
    r.hold = hold_cb;
    CHECK(!go(&r) && !r.skipped, "a held path that isn't of this job isn't counted: %llu", U(r.skipped));

    /* only what is excluded: there is nothing to copy, and an empty backup isn't made */
    r = run_of(MARKS("Videos/Large"));
    r.excl[r.nexcl++] = "Videos/Large";
    CHECK(go(&r) == -1 && lerr_has(r.error, "backup.sourceMissing") && !r.missing, "only an excluded one: %s, %llu missing", r.error, U(r.missing));

    /* skips: by the real folder, also through another name, besides skip_real, with marks and without */
    must(symlink(in(H, "Nest2/disk"), in(T, "alias")), "alias");
    const char *skips[] = { in(T, "alias"), "", in(T, "not there") };
    static char sr[PATH_MAX], alias[PATH_MAX], none[PATH_MAX];
    snprintf(sr, sizeof sr, "%s", in(H, "Nest/disk")); snprintf(alias, sizeof alias, "%s", skips[0]); snprintf(none, sizeof none, "%s", skips[2]);
    skips[0] = alias; skips[2] = none;
    r = run_of(MARKS("Nest", "Nest2", "Nest/disk/old"));
    r.skip_real = sr; r.skips = skips; r.nskips = 3;
    CHECK(!go(&r) && !r.missing, "%s, %llu missing", r.error, U(r.missing));
    tree_is(&r, "Nest/|Nest/n|Nest2/|", "neither folder is entered");
    r = run_of(NULL, 0);
    r.skips = skips; r.nskips = 3;
    CHECK(!go(&r) && there(bk(&r, "Nest/disk/old")) && there(bk(&r, "Nest2")) && !there(bk(&r, "Nest2/disk")), "skips without marks: %s", r.error);
    unlink(alias);
}

/* ---- against the backup before ---- */

static void test_changes(void) {
    fresh();
    put("A/1", "one"); put("A/2", "two"); put("B/x/3", "three"); put("B/4", "four"); put("C/5", "five"); put("6", "six");
    BkRun a = run_of(NULL, 0);
    CHECK(!go(&a) && a.copied == 6, "without marks: %llu", U(a.copied));
    static const struct { const char *m[4]; int n; unsigned linked, copied; const char *what; } step[] = {
        { { "A", "B/x" }, 2, 3, 0, "marks where there were none" },
        { { "A/1", "B/x" }, 2, 2, 0, "one narrower" },
        { { "A/1", "B/x", "C" }, 3, 2, 1, "one more: only that one is copied" },
        { { "C", "B" }, 2, 2, 1, "one out, one wider" },
        { { "B", "C" }, 2, 3, 0, "in another order" },
        { { "" }, 1, 3, 3, "the whole home" },
        { { 0 }, 0, 6, 0, "and without marks again" },
    };
    BkRun last = a;
    for (int i = 0; i < COUNT(step); i++) {
        BkRun r = run_of(step[i].m, step[i].n);
        CHECK(!go(&r) && r.linked == step[i].linked && r.copied == step[i].copied && !r.missing, "%s: %llu linked, %llu copied %s", step[i].what, U(r.linked), U(r.copied), r.error);
        static const char *const f[] = { "A/1", "A/2", "B/x/3", "B/4", "C/5", "6" };
        for (int k = 0; k < COUNT(f); k++)
            if (there(bk(&r, f[k])) && there(bk(&last, f[k]))) CHECK(ino(bk(&r, f[k])) == ino(bk(&last, f[k])), "%s: %s is the same file", step[i].what, f[k]);
        last = r;
    }
    /* encrypted: the same */
    fresh();
    put("A/1", "one"); put("B/2", "two");
    uint8_t key[BKC_KEY];
    must(mkdir(in(T, "disk/" BK_DIRNAME), 0700) || mkdir(M, 0700) || bkc_setup(M, "pass phrase", key), "encryption");
    BkRun r = run_of(NULL, 0);
    r.key = key;
    CHECK(!go(&r) && r.copied == 2, "encrypted: %s", r.error);
    BkRun e = run_of(MARKS("B"));
    e.key = key;
    CHECK(!go(&e) && !e.copied && e.linked == 1 && ino(bk(&e, "B/2")) == ino(bk(&r, "B/2")), "encrypted, with a mark: %s", e.error);
    BkRun no = run_of(MARKS("B"));
    CHECK(go(&no) == -1 && lerr_has(no.error, "backup.locked"), "and never in the clear: %s", no.error);
}

/* cut in the middle, and on with other marks */
static uint64_t cut_at;
static int cut_cb(BkRun *r) { return r->copied >= cut_at; }
static void test_resume(void) {
    fresh();
    put("A/1", "one"); put("A/2", "two"); put("B/3", "three"); put("B/4", "four"); put("C/5", "five");
    BkRun r = run_of(MARKS("A", "B"));
    cut_at = 3; r.checkpoint = cut_cb;
    CHECK(go(&r) == 1 && r.copied == 3 && r.total_files == 4, "cut: %llu of %llu", U(r.copied), U(r.total_files));
    char part[PATH_MAX];
    snprintf(part, sizeof part, "%s/.inprogress-%s/B/3", M, r.id);
    ino_t was = ino(part);
    CHECK(was != 0, "what was done is kept");
    /* cut again while counting: what was kept stays */
    volatile int stop = 1;
    BkRun s = run_of(MARKS("B", "C"));
    s.cancel = &stop;
    CHECK(go(&s) == 1 && ino(part) == was, "cut while counting: still there");
    BkRun g = run_of(MARKS("gone"));
    CHECK(go(&g) == -1 && ino(part) == was, "none there: still there");
    BkRun q = run_of(MARKS("B", "C"));
    CHECK(!go(&q) && q.linked == 1 && q.copied == 2 && ino(bk(&q, "B/3")) == was, "goes on with other marks: %llu linked, %llu copied", U(q.linked), U(q.copied));
    tree_is(&q, "B/|B/3|B/4|C/|C/5|", "with these marks only");
    char *l = list(M);
    CHECK(!strstr(l, ".resume") && !strstr(l, ".inprogress"), "nothing left over: %s", l);
    free(l);
}

/* ---- machines, safes, another disk ---- */

static void test_machines(void) {
    fresh();
    put("VMs/R.lordvm/machine.json", "{\"name\":\"R\"}"); put("VMs/R.lordvm/disks/system.qcow2", "sys"); put("VMs/R.lordvm/disks/data.qcow2", "data");
    put("VMs/R.lordvm/disks/tpm/state", "tpm"); put("VMs/R.lordvm/lock", ""); put("VMs/R.lordvm/notes", "n");
    put("VMs/Off.lordvm/machine.json", "{\"name\":\"Off\",\"backup\":false}"); put("VMs/Off.lordvm/disks/d.qcow2", "off"); put("other", "o");
    BkRun a = run_of(NULL, 0);
    CHECK(!go(&a) && !a.vm_busy && a.vm_left_out == 1, "%s", a.error);
    int fd = open(in(H, "VMs/R.lordvm/lock"), O_RDWR | O_CLOEXEC);
    must(fd < 0 || flock(fd, LOCK_EX | LOCK_NB), "lock");
    put("VMs/R.lordvm/disks/system.qcow2", "half written"); put("VMs/R.lordvm/disks/new.qcow2", "new");

    BkRun r = run_of(MARKS("VMs/R.lordvm/disks/system.qcow2", "VMs/R.lordvm/disks/tpm/state", "VMs/R.lordvm/disks/gone.qcow2", "VMs/R.lordvm/lock", "VMs/Off.lordvm/disks", "VMs/R.lordvm/machine.json"));
    CHECK(!go(&r) && r.vm_busy == 1 && !strcmp(r.vm_busy_names[0], "R"), "running: %s, %llu", r.error, U(r.vm_busy));
    CHECK(r.missing == 1 && !strcmp(r.missing_names[0], "VMs/R.lordvm/disks/gone.qcow2"), "a machine's temporary file and one left out aren't missing: %llu, %s", U(r.missing), r.missing_names[0]);
    tree_is(&r, "VMs/|VMs/R.lordvm/|VMs/R.lordvm/disks/|VMs/R.lordvm/disks/system.qcow2|VMs/R.lordvm/disks/tpm/|VMs/R.lordvm/disks/tpm/state|VMs/R.lordvm/machine.json|",
            "a running machine: only the marked disks are carried");
    CHECK(ino(bk(&r, "VMs/R.lordvm/disks/system.qcow2")) == ino(bk(&a, "VMs/R.lordvm/disks/system.qcow2")) && text_is(bk(&r, "VMs/R.lordvm/disks/system.qcow2"), "sys"),
          "from the backup before, never the one in use");
    r = run_of(MARKS("VMs/R.lordvm"));
    CHECK(!go(&r) && !r.missing && r.vm_busy == 1 && text_is(bk(&r, "VMs/R.lordvm/disks/system.qcow2"), "sys") && there(bk(&r, "VMs/R.lordvm/notes")) && !there(bk(&r, "VMs/R.lordvm/lock")),
          "the whole machine, running: %s", r.error);
    CHECK(flock(fd, LOCK_EX | LOCK_NB) == 0, "its lock is still its own");
    close(fd);
    r = run_of(MARKS("VMs/R.lordvm"));
    CHECK(!go(&r) && !r.vm_busy && text_is(bk(&r, "VMs/R.lordvm/disks/system.qcow2"), "half written") && there(bk(&r, "VMs/R.lordvm/disks/new.qcow2")), "stopped: %s", r.error);
    /* one that the person left out is there: it is said as today, not as missing */
    r = run_of(MARKS("VMs/Off.lordvm", "other"));
    CHECK(!go(&r) && !r.missing && r.vm_left_out == 1, "%s, %llu missing, %llu left out", r.error, U(r.missing), U(r.vm_left_out));
    tree_is(&r, "VMs/|other|", "a machine left out");
}

static struct stat opened;
static int in_use(BkRun *r, dev_t dev, ino_t i) { (void)r; return opened.st_ino && dev == opened.st_dev && i == opened.st_ino; }
static void test_safes(void) {
    fresh();
    put_mb("Docs/Papers.safe", 2, 'p'); put_mb("Other/Else.safe", 2, 'e'); put("Docs/n", "n");
    memset(&opened, 0, sizeof opened);
    BkRun a = run_of(NULL, 0);
    a.in_use = in_use;
    CHECK(!go(&a) && !a.safes_open, "closed: %s", a.error);
    put_mb("Docs/Papers.safe", 3, 'q');
    must(stat(in(H, "Docs/Papers.safe"), &opened), "safe");
    BkRun r = run_of(MARKS("Docs/Papers.safe"));
    r.in_use = in_use;
    CHECK(!go(&r) && r.safes_open == 1 && !strcmp(r.safes[0].name, "Papers") && r.safes[0].copied && !r.missing, "open, under a mark: %s, %llu", r.error, U(r.safes_open));
    CHECK(ino(bk(&r, "Docs/Papers.safe")) == ino(bk(&a, "Docs/Papers.safe")), "its last copy is in this one too");
    tree_is(&r, "Docs/|Docs/Papers.safe|", "and only it");
    r = run_of(MARKS("Docs/n", "Other"));
    r.in_use = in_use;
    CHECK(!go(&r) && !r.safes_open, "an open one that isn't of this job isn't told: %llu", U(r.safes_open));
    memset(&opened, 0, sizeof opened);
}

/* another disk mounted in the home: a tmpfs, in a user and mount namespace of a child */
#define NO_NS 77
static int wr(const char *p, const char *text) { int fd = open(p, O_WRONLY | O_CLOEXEC), bad = fd < 0 || write(fd, text, strlen(text)) < 0; if (fd >= 0) close(fd); return bad; }
static int own_ns(void) {
    char u[64], g[64];
    snprintf(u, sizeof u, "%u %u 1", (unsigned)getuid(), (unsigned)getuid());
    snprintf(g, sizeof g, "%u %u 1", (unsigned)getgid(), (unsigned)getgid());
    return unshare(CLONE_NEWUSER | CLONE_NEWNS) || wr("/proc/self/setgroups", "deny") || wr("/proc/self/uid_map", u) || wr("/proc/self/gid_map", g) ||
           mount("none", "/", NULL, MS_REC | MS_PRIVATE, NULL);
}
static void test_other_disk(void) {
    fresh();
    put("Data/under", "the folder's own"); put("Docs/a", "a");
    fflush(NULL);
    pid_t p = fork();
    if (!p) {
        if (own_ns() || mount("bktest", in(H, "Data"), "tmpfs", 0, "size=1m")) _exit(NO_NS);
        fails = checks = 0;
        put("Data/Code/x", "x");
        BkRun r = run_of(MARKS("Data", "Data/Code", "Docs/a"));
        CHECK(!go(&r) && r.missing == 2 && !strcmp(r.missing_names[0], "Data") && !strcmp(r.missing_names[1], "Data/Code"), "another disk: %s, %llu missing", r.error, U(r.missing));
        tree_is(&r, "Docs/|Docs/a|", "nothing of it, nor its folder");
        r = run_of(MARKS("Data/Code/x"));
        CHECK(go(&r) == -1 && lerr_has(r.error, "backup.sourceMissing") && r.missing == 1, "only that: %s", r.error);
        fflush(NULL);
        _exit(fails ? 1 : 0);
    }
    int st = -1;
    must(p < 0 || waitpid(p, &st, 0) < 0, "fork");
    if (WIFEXITED(st) && WEXITSTATUS(st) == NO_NS) { printf("backup-include-test: another disk skipped: needs user and mount namespaces\n"); return; }
    CHECK(WIFEXITED(st) && !WEXITSTATUS(st), "a mark on another disk (above): %d", st);
}

/* random trees and marks, against the plain rule: a path is there when it is a mark, under one, or a folder that leads to one
 * that is there. The names are the ones that sort badly beside '/' */
static unsigned rnd_ = 7;
static unsigned rnd(unsigned n) { rnd_ = rnd_ * 1103515245u + 12345u; return (rnd_ >> 16) % n; }
static int within(const char *p, const char *root) { size_t k = strlen(root); return !strncmp(p, root, k) && (!p[k] || p[k] == '/'); }
static void test_random(void) {
    static const char *const nm[] = { "a", "a b", "a-", "a.d", "a0", "\xc3\xb1" };
    int differ = 0, none = 0;
    for (int round = 0; round < 300; round++) {
        fresh();
        char files[24][64], marks[8][64];
        int nf = 4 + (int)rnd(20), nm_ = 1 + (int)rnd(8);
        for (int i = 0; i < nf + nm_; i++) {
            char *o = i < nf ? files[i] : marks[i - nf];
            size_t k = 0;
            for (int d = 1 + (int)rnd(4); d; d--) k += (size_t)snprintf(o + k, 64 - k, "%s%s", k ? "/" : "", nm[rnd(COUNT(nm))]);
            if (i >= nf) continue;
            char dir[64];
            snprintf(dir, sizeof dir, "%s", o);
            int bad = there(in(H, o));
            for (char *s = dir; (s = strchr(s, '/')); s++) { struct stat st; *s = 0; if (!lstat(in(H, dir), &st) && !S_ISDIR(st.st_mode)) bad = 1; *s = '/'; }
            if (bad) { i--; nf--; continue; }
            put(o, o);
        }
        const char *m[8];
        unsigned missing = 0;
        for (int i = 0; i < nm_; i++) {
            m[i] = marks[i];
            int twice = 0;
            for (int k = 0; k < i; k++) twice |= !strcmp(marks[i], marks[k]);
            missing += !twice && !there(in(H, marks[i]));
        }
        BkRun r = run_of(m, nm_);
        int rc = go(&r), want = 0;
        for (int i = 0; i < nf; i++) {
            int on = 0;
            for (int k = 0; k < nm_; k++) on |= within(files[i], marks[k]);
            want += on;
            if (!rc && there(bk(&r, files[i])) != on) differ++;
        }
        if (rc != (want ? 0 : -1) || r.missing != missing || (!rc && r.files != (uint64_t)want)) differ++;
        none += !want;
        if (rc) continue;
        char *l = list(bk(&r, ""));             /* and no folder without a reason: each is under a mark or leads to one that is there */
        for (char *save = NULL, *t = strtok_r(l, "|", &save); t; t = strtok_r(NULL, "|", &save)) {
            int why = 0;
            if (t[strlen(t) - 1] == '/') t[strlen(t) - 1] = 0;
            for (int k = 0; k < nm_; k++) why |= there(in(H, marks[k])) && (within(t, marks[k]) || within(marks[k], t));
            if (!why) differ++;
        }
        free(l);
    }
    CHECK(!differ, "300 random trees: %d differences", differ);
    CHECK(none > 5 && none < 200, "some of them without anything to copy: %d", none);
}

/* ---- several at once ---- */

#define ROUNDS 6
typedef struct {
    char machine[1300];
    const char *const *incl;
    int nincl, files, step, nseeds, bad, pruned;
    time_t now;
    char ids[ROUNDS][BK_ID_LEN];
} Job;
static pthread_barrier_t together;
static __thread int yielded;
static int meet(BkRun *r) { (void)r; if (!(++yielded % 2)) sched_yield(); return 0; }

/* old backups of its own, so that what bk_prune keeps is another list for each */
static void seed(Job *j) {
    char p[PATH_MAX];
    for (int i = 1; i <= j->nseeds; i++) {
        char id[BK_ID_LEN];
        bk_id_make(j->now - (time_t)i * j->step, id);
        snprintf(p, sizeof p, "%s/%s", j->machine, id);
        must(mkdir(p, 0700) && errno != EEXIST, p);
    }
}
/* is what is there what bk_retention says, of the seeds and these many more? */
static int pruned_right(const Job *j, int more) {
    enum { MAX = 512 };
    time_t *t = calloc(MAX, sizeof *t);
    int *keep = calloc(MAX, sizeof *keep), n = 0, want = 0, ok = 1;
    char (*ids)[BK_ID_LEN] = calloc(MAX, BK_ID_LEN);
    for (int i = j->nseeds; i >= 1; i--) t[n++] = j->now - (time_t)i * j->step;
    for (int i = 0; i < more; i++) t[n++] = bk_id_time(j->ids[i]);
    time_t now = more ? t[n - 1] : j->now;
    struct tm tm;
    localtime_r(&now, &tm);
    bk_retention(t, n, now, tm.tm_gmtoff, keep);
    int have = bk_list(j->machine, ids, MAX);
    for (int i = 0; i < n; i++) if (keep[i]) { char id[BK_ID_LEN]; bk_id_make(t[i], id); ok &= want < have && !strcmp(ids[want], id); want++; }
    ok &= want == have;
    free(t); free(keep); free(ids);
    return ok;
}
static void *one_job(void *arg) {
    Job *j = arg;
    pthread_barrier_wait(&together);
    for (int i = 0; i < ROUNDS; i++) {
        BkRun r = { .home = H, .machine = j->machine, .min_free = 1, .incl = j->incl, .nincl = j->nincl, .checkpoint = meet, .vm_meta = bk_vm_meta };
        int rc = bk_snapshot(&r, j->now + i);
        if (rc || r.files != (uint64_t)j->files || (i ? r.linked : r.copied) != (uint64_t)j->files || r.errors || r.missing || r.vm_busy) j->bad++;
        memcpy(j->ids[i], r.id, BK_ID_LEN);
    }
    j->pruned = pruned_right(j, ROUNDS);
    for (int i = 0; i < 10; i++) {              /* only the old ones, again and again */
        for (int k = 0; k < ROUNDS; k++) if (!i) bk_delete(j->machine, j->ids[k]);
        seed(j);
        pthread_barrier_wait(&together);
        bk_prune(j->machine, j->now, 0);
        j->pruned += pruned_right(j, 0);
    }
    return NULL;
}
static void test_threads(void) {
    fresh();
    char p[64];
    for (int i = 0; i < 60; i++) { snprintf(p, sizeof p, "A/%d/f%d", i % 7, i); put(p, p); snprintf(p, sizeof p, "B/%d/g%d", i % 5, i); put(p, p); }
    put("VMs/S.lordvm/machine.json", "{\"name\":\"S\"}"); put("VMs/S.lordvm/disks/d.qcow2", "d");       /* read by both: its lock is shared */
    static const char *const ma[] = { "A", "VMs" }, *const mb[] = { "VMs/S.lordvm", "B/1", "B/2", "B/3" };
    static Job j[2];
    j[0] = (Job){ .incl = ma, .nincl = 2, .files = 62, .step = 3600, .nseeds = 72, .now = clock_ };
    j[1] = (Job){ .incl = mb, .nincl = 4, .files = 38, .step = 86400, .nseeds = 90, .now = clock_ };
    for (int i = 0; i < 2; i++) {
        snprintf(j[i].machine, sizeof j[i].machine, "%s/disk%d", T, i);
        must(mkdir(j[i].machine, 0700), j[i].machine);
        seed(&j[i]);
    }
    pthread_barrier_init(&together, NULL, 2);
    pthread_t t[2];
    for (int i = 0; i < 2; i++) must(pthread_create(&t[i], NULL, one_job, &j[i]) != 0, "thread");
    for (int i = 0; i < 2; i++) pthread_join(t[i], NULL);
    pthread_barrier_destroy(&together);
    for (int i = 0; i < 2; i++) {
        CHECK(!j[i].bad, "two at once: %d of the %d backups of %d are wrong", j[i].bad, ROUNDS, i);
        CHECK(j[i].pruned == 11, "two at once: %d deletes the old ones it should (%d of 11)", i, j[i].pruned);
    }
}

int main(int argc, char **argv) {
    int threads = argc > 1 && !strcmp(argv[1], "threads");
    const char *base = getenv("TMPDIR");
    snprintf(T, sizeof T, "%s/bkinc-XXXXXX", base && base[0] ? base : "/tmp");
    must(!mkdtemp(T), T);
    snprintf(H, sizeof H, "%s/home", T);
    /* with no TZ the C library reads its file again and again, behind a lock of its own that ThreadSanitizer doesn't see */
    setenv("TZ", "UTC0", 1);
    tzset();
    alarm(300);                 /* a run that never ends is a failure too */
    if (!threads) {
        test_marks();
        test_names();
        test_all_missing();
        test_vanish();
        test_rules();
        test_changes();
        test_resume();
        test_machines();
        test_safes();
        test_other_disk();
        test_random();
    }
    test_threads();
    rm_rf(T);
    printf("backup-include-test%s: %d checks, %d failed\n", threads ? " (threads)" : "", checks, fails);
    return fails != 0;
}
