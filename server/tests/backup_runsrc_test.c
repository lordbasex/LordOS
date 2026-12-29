/* backup_runsrc_test.c — a job's folders of other disks from the settings to a backup and back (src/backup/runsrc.c; docs/BACKUP-JOBS.md 17). The settings are read
 * by jobs.c and the backups made and restored by the engine; the disks are made up: bkp_open is this file's, with a table of which "disk" is where. (place.c, which
 * finds real ones, has its own test, and tests/backup_outside_vm.sh has all of it with real disks.)
 *
 * What it looks for: that a backup without one of its folders is never taken for a whole one, also in another session or on another computer; that an empty
 * folder left where a disk was is never read nor written; that two folders with one name are never made one; that nothing is restored where a disk says;
 * and that no descriptor is left open, or the disk couldn't be ejected. */
#pragma GCC diagnostic ignored "-Wformat-truncation"
#include "backup/runsrc.h"
#include "errcode.h"
#include "fsops.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)
static char T[500], H[600], M[700];
static time_t now_ = 1798000000;

__attribute__((format(printf, 1, 2)))
static int sh(const char *fmt, ...) {
    char c[4096], full[6000];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(c, sizeof c, fmt, ap);
    va_end(ap);
    snprintf(full, sizeof full, "cd '%s' && M='%s' && { %s\n}", T, M, c);
    return system(full);
}
static int is(const char *rel, const char *text) {
    char p[PATH_MAX], b[200] = "";
    snprintf(p, sizeof p, "%s/%s", rel[0] == '/' ? "" : T, rel);
    FILE *f = fopen(p, "r");
    if (!f) return 0;
    b[fread(b, 1, sizeof b - 1, f)] = 0;
    fclose(f);
    return !strcmp(b, text);
}
static int there(const char *rel) { char p[PATH_MAX]; struct stat st; snprintf(p, sizeof p, "%s/%s", T, rel); return !lstat(p, &st); }
/* (but for the ones of the guard of the tests, nodisks.c, which opens its own when it is first asked) */
static int open_fds(void) {
    int n = 0;
    DIR *d = opendir("/proc/self/fd");
    for (struct dirent *e; (e = readdir(d));) { char to[64] = ""; if (readlinkat(dirfd(d), e->d_name, to, sizeof to - 1) > 0 && !strstr(to, "made up")) n++; }
    closedir(d);
    return n;
}

/* ---- the disks: each uuid is in a folder, or isn't there. The path that the settings have says nothing here, on purpose ---- */
typedef struct { const char *uuid, *in; const char *no; int lord; } Disk;       /* no: refused with that; lord: lord.fs may write there */
static Disk disks[4] = { { "aaaa", "a", NULL, 1 }, { "bbbb", "b", NULL, 0 }, { "cccc", "c", NULL, 1 }, { "dddd", "d", NULL, 0 } };
static int opens, pull_at;              /* the disk of `pulled` goes at that call */
static const char *pulled;
int bkp_open(const BkpPlace *p, int dest, BkpOpen *out, char *err, size_t en) {
    memset(out, 0, sizeof *out);
    out->fd = -1;
    if (++opens == pull_at) for (int i = 0; i < 4; i++) if (!strcmp(disks[i].uuid, pulled)) disks[i].in = NULL;
    for (int i = 0; i < 4; i++) {
        char at[PATH_MAX];
        struct stat st;
        if (strcmp(disks[i].uuid, p->uuid) || !disks[i].in) continue;
        if (disks[i].no) { lerr_set(err, en, disks[i].no, "path", p->path, NULL); return BKP_REFUSED; }
        snprintf(at, sizeof at, "%s/%s/%s", T, disks[i].in, p->sub);
        int fd = open(at, O_PATH | O_NOFOLLOW | O_CLOEXEC);
        if (fd < 0 || fstat(fd, &st) || !S_ISDIR(st.st_mode) != !!p->file) { if (fd >= 0) close(fd); break; }
        if (dest && (st.st_mode & 022)) { close(fd); lerr_set(err, en, "backup.destNotYours", NULL); return BKP_REFUSED; }
        out->fd = fd;
        out->dev = st.st_dev;
        return BKP_OK;
    }
    lerr_set(err, en, "backup.placeAway", NULL);
    return BKP_AWAY;
}
int bkp_dest_folder(const BkpOpen *d, const char *name, int make, char *err, size_t en) {
    if (make) { mkdirat(d->fd, BK_DIRNAME, 0700); }
    int top = openat(d->fd, BK_DIRNAME, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC), fd = -1;
    if (top >= 0) { if (make) mkdirat(top, name, 0700); fd = openat(top, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC); close(top); }
    if (fd < 0) lerr_set(err, en, errno == ENOENT ? "backup.destMissing" : "backup.destNotYours", NULL);
    return fd;
}
int __real_fsops_allowed(const char *real);
int __wrap_fsops_allowed(const char *real);
int __wrap_fsops_allowed(const char *real) {
    char at[PATH_MAX];
    for (int i = 0; i < 4; i++) {
        size_t k = disks[i].in ? (size_t)snprintf(at, sizeof at, "%s/%s", T, disks[i].in) : 0;
        if (k && !strncmp(real, at, k) && (!real[k] || real[k] == '/')) return disks[i].lord;
    }
    return __real_fsops_allowed(real);
}

/* ---- a job, and its backups ---- */
#define N1 "1000001"
#define N2 "1000002"
#define N3 "1000003"
#define N4 "1000004"
#define S1 "{\"n\":" N1 ",\"path\":\"/media/ana/Data/Code\",\"uuid\":\"aaaa\",\"sub\":\"Code\"}"
#define S2 "{\"n\":" N2 ",\"path\":\"/srv/old/Code\",\"uuid\":\"bbbb\",\"sub\":\"Code\"}"
#define S3 "{\"n\":" N3 ",\"path\":\"/media/ana/Data/plan.ods\",\"uuid\":\"aaaa\",\"sub\":\"plan.ods\",\"file\":true}"
#define S4 "{\"n\":" N4 ",\"path\":\"/srv/other/plan.ods\",\"uuid\":\"bbbb\",\"sub\":\"plan.ods\",\"file\":true}"
static BkjSet set;
static void job(const char *sources, const char *include, const char *exclude) {
    char t[4096], err[160] = "";
    snprintf(t, sizeof t, "{\"version\":1,\"rev\":1,\"pauseOnBattery\":false,\"off\":false,\"jobs\":[{\"id\":\"00000000\",\"name\":\"\",\"icon\":\"\",\"sources\":[%s],\"exclude\":[%s],"
             "\"dests\":[{\"id\":\"11111111\",\"path\":\"/media/ana/Backup\",\"include\":%s,\"interval\":\"hourly\",\"at\":null,\"encrypt\":false}]}]}", sources, exclude, include);
    if (set.j) bkj_free(&set);
    bkj_outside = 1;
    if (bkj_parse(t, strlen(t), 0, &set, err, sizeof err)) { fprintf(stderr, "the job: %s\n%s\n", err, t); exit(2); }
}
static BkuRun *U;
static int src_there(BkRun *r, int i) { (void)r; return bku_there(U, i); }
static BkRun R;
static BkuTold told[BK_PLACES];
static int ntold;
/* as backup.c does. What bku_open said; the engine's answer in *r */
static int back_up(int *r) {
    const char **incl = NULL;
    int n = 0;
    U = bku_take(&set.j[0], &set.j[0].d[0]);
    int here = bku_open(U);
    memset(&R, 0, sizeof R);
    *r = -2;
    ntold = 0;
    if (bku_alone(U) && !here) ntold = bku_away(U, NULL, 0, told);
    else if (!bkj_effective(&set.j[0], &set.j[0].d[0], &incl, &n)) {
        R.home = H; R.machine = M; R.incl = incl; R.nincl = n; R.src_there = src_there; R.min_free = 1;
        for (int i = 0; i < set.j[0].nexcl; i++) R.excl[R.nexcl++] = set.j[0].excl[i];
        bku_give(U, &R);
        *r = bk_snapshot(&R, now_ += 3600);
        ntold = bku_told(U, &R, told);
    }
    free(incl);
    return here;
}
static const BkuTold *of(int n) { static const BkuTold none = { 0 }; for (int i = 0; i < ntold; i++) if (told[i].n == n) return &told[i]; return &none; }
static void done(void) { bku_free(U); U = NULL; }
static void fresh(void) {
    if (sh("find . -mindepth 1 -delete; mkdir -p home/Documents a/Code b/Code c d into disk && chmod 700 a b c d into disk; echo h > home/Documents/h; echo A > a/Code/x; echo a1 > a/Code/only-a; echo B > b/Code/x; echo PA > a/plan.ods; echo PB > b/plan.ods")) exit(2);
    disks[0] = (Disk){ "aaaa", "a", NULL, 1 };
    disks[1] = (Disk){ "bbbb", "b", NULL, 0 };
    disks[2].in = "c"; disks[3].in = "d";
    pull_at = opens = 0;
}

static void which_ones(void) {
    fresh();
    static const struct { const char *src, *incl, *excl; int n, alone, only; } t[] = {
        { "\"\"," S1 "," S2, "null", "", 2, 0, 0 },
        { S1 "," S2, "null", "", 2, 1, 0 },
        { "\"\"," S1 "," S2, "[\"\"]", "", 0, 0, 0 },                                      /* a mark on the home is no place */
        { "\"\"," S1 "," S2, "[\".lordos-places/" N2 "/x\"]", "", 1, 1, 1000002 },
        { "\"Documents\"," S1, "[\"Documents\",\".lordos-places/" N1 "\"]", "", 1, 0, 1000001 },
        { "\"\"," S1 "," S2, "null", "\".lordos-places/" N1 "\"", 1, 0, 1000002 },          /* left out whole: its disk isn't touched */
        { "\"\"," S1 "," S2, "null", "\".lordos-places/" N1 "/x\"", 2, 0, 0 },
        { "\"\"", "null", "", 0, 0, 0 },
        { "", "null", "", 0, 0, 0 },
    };
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) {
        job(t[i].src, t[i].incl, t[i].excl);
        opens = 0;
        BkuRun *u = bku_take(&set.j[0], &set.j[0].d[0]);
        BkRun r = { .home = H };
        CHECK(u && bku_count(u) == t[i].n && bku_alone(u) == t[i].alone, "%zu: %d places, alone %d", i, bku_count(u), bku_alone(u));
        CHECK(!opens, "%zu: no disk is asked while the settings are copied", i);
        CHECK(bku_open(u) == t[i].n && opens == t[i].n, "%zu: each one is opened", i);
        bku_give(u, &r);
        CHECK(r.nsrcs == t[i].n && (!t[i].only || r.srcs[0].n == t[i].only), "%zu: which one", i);
        bku_free(u);
    }
}

static void away(void) {
    int r, before;
    fresh();
    job("\"Documents\"," S1 "," S2 "," S3, "null", "");
    before = open_fds();
    CHECK(back_up(&r) == 3 && !r && ntold == 3 && bku_whole(told, ntold), "all of them: %d %s", r, R.error);
    done();
    CHECK(!sh("d=\"$M/%s/.lordos-places\"; test $(cat $d/" N1 "/x) = A && test $(cat $d/" N2 "/x) = B && test $(cat $d/" N3 "/plan.ods) = PA", R.id), "two of the same name aren't mixed");
    time_t first = bk_id_time(R.id);
    /* the disk isn't there, and its empty folder is */
    disks[0].in = NULL;
    sh("mkdir -p c/Code; echo other > c/Code/x");
    for (int k = 0; k < 3; k++) {
        CHECK(back_up(&r) == 1 && !r && !bku_whole(told, ntold), "%d: made, and not a whole one", k);
        CHECK(of(1000001)->state == BKS_KEPT && of(1000001)->why == BKY_AWAY && of(1000001)->copied == first && of(1000002)->state == BKS_COPIED, "%d: its last copy goes on, with its date", k);
        CHECK(!sh("test $(cat $M/%s/.lordos-places/" N1 "/x) = A", R.id), "%d: with what it had", k);
        done();
    }
    /* there, and it can't be used: the reason, and never a path in it */
    disks[0] = (Disk){ "aaaa", "a", "backup.sourceNotYours", 1 };
    back_up(&r);
    CHECK(!r && of(1000001)->why == BKU_REFUSED && !strcmp(of(1000001)->error, "backup.sourceNotYours"), "refused: '%s'", of(1000001)->error);
    done();
    disks[0].no = NULL;
    CHECK(back_up(&r) == 3 && !r && bku_whole(told, ntold) && !R.copied, "back again: whole, and %llu copied", (unsigned long long)R.copied);
    done();
    CHECK(open_fds() == before, "nothing is left open: %d, %d", open_fds(), before);
    /* the disk goes in the middle, at every question that is asked of it */
    int mid = 0, copied = 0;
    for (int k = 4; k < 40; k++) {
        disks[0].in = "a";
        sh("echo %d > a/Code/new; touch -d '2026-01-01 00:00:%02d' a/Code/new", k, k);
        opens = 0; pull_at = k; pulled = "aaaa";
        back_up(&r);
        const BkuTold *p = of(1000001);
        if (disks[0].in) { CHECK(!r && bku_whole(told, ntold), "%d: it didn't go", k); done(); pull_at = 0; break; }
        mid++;
        if (!r) CHECK(p->state == BKS_COPIED || (p->state == BKS_KEPT && (p->why == BKY_LOST || p->why == BKY_AWAY)), "pulled at %d: %d %d", k, p->state, p->why);
        if (!r) CHECK(!sh("test \"$(cat $M/%s/.lordos-places/" N1 "/new 2>/dev/null)\" = %d", R.id, k) == (p->state == BKS_COPIED), "pulled at %d: told as copied only when it was, and no mix of two days", k);
        copied += !r && p->state == BKS_COPIED;
        done();
        pull_at = 0;
    }
    CHECK(mid > 1 && copied < mid, "it went in the middle (%d, %d)", mid, copied);
    CHECK(open_fds() == before, "nothing is left open after those either");
}

static void empty(void) {
    int r, ns[BK_PLACES];
    fresh();
    job("\"Documents\"," S1, "null", "");
    back_up(&r); done();
    sh("mkdir a/kept; mv a/Code/* a/kept/");
    for (int k = 0; k < 2; k++) { back_up(&r); CHECK(!r && of(1000001)->state == BKS_KEPT && of(1000001)->why == BKY_EMPTY && !bku_whole(told, ntold), "%d: empty is asked about", k); done(); }
    set.j[0].src[1].empty = 1;
    back_up(&r);
    CHECK(!r && of(1000001)->state == BKS_COPIED && bku_whole(told, ntold) && !bku_filled(U, &R, ns), "the person said that it's right");
    done();
    sh("mv a/kept/* a/Code/");
    back_up(&r);
    CHECK(!r && bku_filled(U, &R, ns) == 1 && ns[0] == 1000001, "it has something again: next time it is asked again");
    done();
}

static void alone(void) {
    int r;
    fresh();
    job(S1 "," S3, "null", "");
    back_up(&r); done();
    time_t t = bk_id_time(R.id);
    BkuTold was[BK_PLACES];
    int nwas = ntold;
    memcpy(was, told, sizeof was);
    disks[0].in = NULL;
    CHECK(!back_up(&r) && r == -2 && ntold == 2 && !bku_whole(told, ntold), "none is there: no backup is even begun");
    CHECK(bku_away(U, was, nwas, told) == 2 && of(1000001)->state == BKS_KEPT && of(1000001)->copied == t && of(1000001)->why == BKY_AWAY, "what there is of it is still known");
    done();
    CHECK(!sh("test $(ls $M | wc -l) = 1"), "and nothing is written");
}

static void remembered(void) {
    BkuTold v[4] = { { 1000001, BKS_KEPT, BKY_AWAY, 1700000000, "" }, { 1000002, BKS_COPIED, BKY_NO, 1700000100, "" }, { 1000003, BKS_NONE, BKU_REFUSED, 0, "backup.sourceNotYours" }, { 1000004, BKS_LEFT, BKY_EMPTY, 5, "" } }, w[BK_PLACES];
    char t[BK_PLACES * 160], err[96];
    JDoc d;
    CHECK(bku_text(v, 4, t, sizeof t) > 0 && !json_parse(t, strlen(t), &d, err, sizeof err), "a text that can be read: %s", t);
    CHECK(bku_parse(d.root, 1800000000, w) == 4, "all of them");
    for (int i = 0; i < 4; i++) CHECK(w[i].n == v[i].n && w[i].state == v[i].state && w[i].why == v[i].why && w[i].copied == v[i].copied && !strcmp(w[i].error, v[i].error), "%d as it was", i);
    json_free(&d);
    CHECK(bku_text(v, 4, t, 60) < 0 && !t[0] && bku_text(v, 0, t, 3) == 2 && !strcmp(t, "[]"), "no room, and none");
    static const char bad[] = "[{\"n\":1,\"state\":\"kept\",\"why\":\"away\"},{\"n\":1000001,\"state\":\"kept\",\"why\":\"\"},{\"n\":1000002,\"state\":\"out\",\"why\":\"\"},{\"n\":1000003,\"state\":\"none\",\"why\":\"other\"},"
        "{\"n\":1000004,\"state\":\"kept\",\"why\":\"refused\",\"error\":\"/home/x \\\"\",\"copied\":99999999999},{\"n\":1000004,\"state\":\"copied\",\"why\":\"\"},7,null,{}]";
    CHECK(!json_parse(bad, strlen(bad), &d, err, sizeof err) && bku_parse(d.root, 1800000000, w) == 1 && w[0].n == 1000004 && !strcmp(w[0].error, "sys.unknown") && !w[0].copied, "what isn't as it should be is nothing");
    json_free(&d);
    CHECK(!bku_parse(NULL, 1, w), "nothing is nothing");
    /* in another session, or on another computer, nothing is remembered: the backups say it */
    int r, n;
    static char ids[BK_MAX_SNAPS][BK_ID_LEN];
    fresh();
    job("\"Documents\"," S1, "null", "");
    back_up(&r); done();
    time_t good = bk_id_time(R.id);
    disks[0].in = NULL;
    for (int k = 0; k < 3; k++) { back_up(&r); done(); }
    n = bk_list(M, ids, BK_MAX_SNAPS);
    CHECK(n == 4 && bku_last_whole(M, ids, n, NULL, 0) == good, "the last one that has everything is the first of four, not the newest");
    CHECK(bku_last_whole(M, ids, n, NULL, 1) == -1 && !bku_last_whole(M, ids, 0, NULL, 1), "closed: it isn't known. None: none");
    sh("echo '{}' > $M/%s/.lordos-places/places.json", ids[0]);
    CHECK(!bku_last_whole(M, ids, n, NULL, 0), "one whose places can't be read isn't taken for whole");
    job("\"Documents\"", "null", "");
    back_up(&r); done();
    CHECK(bku_last_whole(M, ids, bk_list(M, ids, BK_MAX_SNAPS), NULL, 0) == bk_id_time(R.id), "one of a job without other disks is");
}

static int homes(void *ud, const char *name) { char p[PATH_MAX]; struct stat st; snprintf(p, sizeof p, "%s/%s", (const char *)ud, name); return !lstat(p, &st); }
static int restore(const char *const *rels, int n, const char *into, const BkSaid *said, int nsaid, BkRestore *o, BkItem *items) {
    char snap[PATH_MAX];
    snprintf(snap, sizeof snap, "%s/%s", M, R.id);
    BkuTo *t = bku_to_take(&set.j[0], rels, n);
    bku_to_open(t, into, said, nsaid, homes, snap);
    memset(o, 0, sizeof *o);
    bku_to_give(t, o);
    int r = bk_restore_list(M, R.id, rels, n, into ? into : H, 0, " (restored)", o, items, NULL, NULL);
    bku_to_free(t);
    return r;
}
static void restoring(void) {
    int r, before;
    char into[600];
    BkRestore o;
    BkItem it[8];
    BkSaid said[8];
    snprintf(into, sizeof into, "%s/into", T);
    fsops_init(H, "ana");
    fresh();
    sh("mkdir home/into home/Code; echo mine > home/Code/x");
    snprintf(into, sizeof into, "%s/into", H);
    before = open_fds();
    job("\"\"," S1 "," S2 "," S3 "," S4, "null", "");
    back_up(&r); done();
    CHECK(!r && ntold == 4, "a backup: %s", R.error);
    /* the disk's own word is changed by whoever has it */
    sh("echo '{\"v\":1,\"places\":[{\"n\":" N1 ",\"name\":\"Code\",\"path\":\"%s/d\"}]}' > $M/%s/.lordos-places/places.json", T, R.id);
    static const char *const one[] = { ".lordos-places/" N1 "/x" }, *const both[] = { ".lordos-places/" N1, ".lordos-places/" N2, ".lordos-places/" N3, ".lordos-places/" N4 }, *const all[] = { "" };
    sh("rm a/Code/x b/Code/x a/plan.ods");
    CHECK(!restore(one, 1, NULL, NULL, 0, &o, it) && !it[0].r && is("a/Code/x", "A\n") && !there("d/x"), "to its own disk, by the settings");
    CHECK(restore(both, 4, NULL, NULL, 0, &o, it) >= 0 && it[1].r == -1 && lerr_has(it[1].error, "backup.placeAway") && !there("b/Code/x"), "on a disk of the system's, never: it asks where");
    CHECK(!it[2].r && is("a/plan.ods", "PA\n") && it[3].r == -1, "a file that isn't there any more, in its folder");
    disks[0].in = NULL;
    sh("mkdir -p media/ana/Data/Code");
    CHECK(restore(one, 1, NULL, NULL, 0, &o, it) >= 0 && it[0].r == -1 && lerr_has(it[0].error, "backup.placeAway"), "its disk isn't there: it asks, and doesn't write in the folder it left");
    CHECK(!sh("test -z \"$(ls media/ana/Data/Code)\""), "that folder is as it was");
    /* where the person says: two called Code, the home's own Code, and two files of one name are five things */
    CHECK(!restore(both, 4, into, NULL, 0, &o, it) && !it[0].r && !it[1].r && !it[2].r && !it[3].r, "somewhere else: %s", o.error);
    CHECK(is("home/into/Code (2)/x", "A\n") && is("home/into/Code (3)/x", "B\n") && !there("home/into/Code"), "each with a name of its own");
    CHECK(is("home/into/plan.ods", "PA\n") && is("home/into/plan.ods (2)/plan.ods", "PB\n"), "and the files");
    CHECK(!there("home/into/.lordos-places"), "none is called what it is in the backup");
    sh("find home/into -mindepth 1 -delete");
    r = restore(all, 1, into, NULL, 0, &o, it);
    CHECK(!r && is("home/into/Code/x", "mine\n") && is("home/into/Code (2)/x", "A\n") && is("home/into/Code (3)/x", "B\n"), "everything, somewhere else: %d %s", r, o.error);
    /* another computer: the settings don't have them, and the names are the disk's word */
    sh("find home/into -mindepth 1 -delete");
    job("\"\"", "null", "");
    memset(said, 0, sizeof said);
    static const char *const evil[] = { "../../evil", ".ssh", "a/b", "" };
    for (int i = 0; i < 4; i++) { said[i].n = 1000001 + i; said[i].state = BKS_COPIED; snprintf(said[i].name, sizeof said[i].name, "%s", evil[i]); snprintf(said[i].path, sizeof said[i].path, "%s/d", T); }
    CHECK(restore(both, 4, NULL, said, 4, &o, it) >= 0 && it[0].r == -1 && it[1].r == -1 && it[2].r == -1 && it[3].r == -1, "without a folder, nowhere");
    CHECK(!restore(both, 4, into, said, 4, &o, it) && is("home/into/" N1 "/x", "A\n") && is("home/into/" N2 "/x", "B\n") && is("home/into/" N3 "/plan.ods", "PA\n"), "names that mean something else aren't taken: %s", o.error);
    CHECK(!there("evil") && !there("home/evil") && !there("home/into/.ssh") && !there("home/into/a") && !sh("test -z \"$(ls d)\""), "nothing anywhere else");
    snprintf(said[0].name, sizeof said[0].name, "Work");
    sh("find home/into -mindepth 1 -delete");
    CHECK(!restore(one, 1, into, said, 1, &o, it) && is("home/into/Work/x", "A\n"), "a good one is");
    sh("find home/into -mindepth 1 -delete");
    CHECK(!restore(one, 1, into, NULL, 0, &o, it) && is("home/into/" N1 "/x", "A\n"), "and one that nobody names goes by its number");
    CHECK(open_fds() == before, "nothing is left open: %d, %d", open_fds(), before);
}

static void dests(void) {
    BkuDest o;
    char gone[600];
    fresh();
    int n = open_fds();
#define DEST(path, make) bku_dest(path, "bbbb", "mine", "pc-ana", make, &o)
    sh("mkdir -m 700 b/mine; mkdir -p srv/copies");
    CHECK(DEST("/srv/copies", 0) && o.top >= 0 && o.fd < 0 && errno == ENOENT && !o.why[0] && !o.refused, "there, with no backup in it yet");
    bku_shut(&o);
    CHECK(!there("b/mine/LordOS-Backups"), "looking makes nothing");
    CHECK(!DEST("/srv/copies", 1) && there("b/mine/LordOS-Backups/pc-ana") && !access(o.at, W_OK) && !access(o.path, W_OK), "made: %s", o.why);
    CHECK(!sh("test \"$(find b -mindepth 1 | LC_ALL=C sort | tr '\\n' ' ')\" = 'b/Code b/Code/x b/mine b/mine/LordOS-Backups b/mine/LordOS-Backups/pc-ana b/plan.ods '"), "and nothing else on that disk");
    bku_shut(&o);
    disks[1].in = NULL;
    snprintf(gone, sizeof gone, "%s/srv/copies", T);        /* the folder that the disk left */
    CHECK(DEST(gone, 1) && o.top < 0 && o.fd < 0 && errno == ENOENT && o.why[0] && !o.refused, "its disk isn't there: nothing is opened");
    bku_shut(&o);
    CHECK(!there("srv/copies/LordOS-Backups"), "nor written in the folder it left");
    disks[1].in = "b";
    sh("chmod 770 b/mine");
    CHECK(DEST("/srv/copies", 1) && o.fd < 0 && o.refused && lerr_has(o.why, "backup.destNotYours"), "others can write there: %s", o.why);
    bku_shut(&o);
    sh("chmod 700 b/mine; mv b/mine/LordOS-Backups d/x; ln -s ../../d/x b/mine/LordOS-Backups");
    CHECK(DEST("/srv/copies", 1) && o.fd < 0 && o.refused, "a link isn't followed");
    bku_shut(&o);
    CHECK(open_fds() == n, "nothing is left open: %d, %d", open_fds(), n);
}

static int look(void *ud, const char *rel, struct stat *st) { char p[PATH_MAX]; snprintf(p, sizeof p, "%s/%s/%s", M, (const char *)ud, rel); return lstat(p, st); }
/* what the window lists of a backup, and what has a running machine */
static void listed(void) {
    int r;
    BkSaid said[8];
    char err[96], as[200], top[32];
    size_t cut;
    JDoc d;
    fresh();
    sh("mkdir -p a/Code/disks");
    job("\"\"," S1 "," S2 "," S3, "null", "");
    disks[1].in = NULL;
    back_up(&r);
    CHECK(!bku_as(U, ".lordos-places/" N1 "/disks", as, sizeof as, top, &cut) && !strcmp(as, "Code/disks") && cut == 4 && !strncmp(top, "/proc/self/fd/", 14), "by its name: %s", as);
    CHECK(bku_as(U, ".lordos-places/" N2 "/disks", as, sizeof as, top, &cut) && bku_as(U, "Code/disks", as, sizeof as, top, &cut) && bku_as(U, ".lordos-places/" N3, as, sizeof as, top, &cut), "one that isn't open, the home's and a file have none");
    done();
    int n = bk_places_said(M, R.id, NULL, NULL, said, 8);
    BkuTo *t = bku_to_take(&set.j[0], (const char *const[]){ "" }, 1);
    bku_to_open(t, NULL, NULL, 0, NULL, NULL);
    for (int k = 0; k < 2; k++) {       /* and when the disk says nothing of them */
        char *l = bku_entries(t, said, k ? 0 : n, look, R.id);
        CHECK(l && l[0] == ',' && (l[0] = '[') && (l = realloc(l, strlen(l) + 2)) && strcat(l, "]") && !json_parse(l, strlen(l), &d, err, sizeof err), "a list: %s", l);
        const JVal *a = d.root->kid, *b = a->next, *c = k ? b : b->next;
        CHECK(!strcmp(json_str(a, "name"), ".lordos-places/" N1) && json_bool(a, "dir", 0) && !strcmp(json_str(json_get(a, "place"), "name"), "Code") && !json_bool(json_get(a, "place"), "away", 1), "%d: a folder", k);
        CHECK(!strcmp(json_str(json_get(a, "place"), "path"), "/media/ana/Data/Code") && !strcmp(json_str(json_get(a, "place"), "state"), k ? "part" : "copied"), "%d: where it was, and how it is", k);
        CHECK(k || (!strcmp(json_str(json_get(b, "place"), "state"), "none") && json_bool(json_get(b, "place"), "away", 0)), "%d: one that isn't there", k);
        CHECK(!json_bool(c, "dir", 1) && json_num(c, "size", 0) == 3, "%d: a file, with its size", k);
        json_free(&d);
        free(l);
    }
    bku_to_free(t);
}

int main(void) {
    snprintf(T, sizeof T, "%s/lordos-runsrc-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    if (!mkdtemp(T)) return 2;
    snprintf(H, sizeof H, "%s/home", T);
    snprintf(M, sizeof M, "%s/disk/LordOS-Backups/pc-ana", T);
    sh("mkdir -p home");
    static const struct { const char *name; void (*f)(void); } all[] = { { "which", which_ones }, { "away", away }, { "empty", empty }, { "alone", alone }, { "remembered", remembered }, { "restoring", restoring }, { "dests", dests }, { "listed", listed } };
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) { int c = checks, f = fails; all[i].f(); printf("%-11s %4d checks, %d failed\n", all[i].name, checks - c, fails - f); }
    if (set.j) bkj_free(&set);
    sh("find . -mindepth 1 -delete");
    rmdir(T);
    printf("backup-runsrc-test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
