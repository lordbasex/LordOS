/* backup_stop_test.c — Stop in the middle of a backup, and going on from there (backup/engine.c, docs/SYSTEM.md "Backups"):
 *   1. a home that changes between one stop and the next, stopped at any step any number of times, ends as that home is, and there is never more
 *      than one interrupted folder;
 *   2. what somebody left in an interrupted folder (links to elsewhere, files that are one with another backup's) is never written through;
 *   3. nothing that was left there is deleted before the copy, and a stop is answered within a few calls in every phase.
 *   4. the same with folders outside the home (engine.h BkSrc), each of which comes, goes away and is taken out of the job between one stop and the next.
 *   ./build/backup-stop-test [rounds] [seed] */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "../src/backup/engine.h"
#define BK_GATE_ONLY
#include "../src/backup/bkgate.h"

static long checks, fails;
#define CHECK(c, ...) do { checks++; if (!(c)) { if (fails++ < 25) { printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } } while (0)
static char T[512], H[600], M[600];
static unsigned long long rs = 1;
static unsigned rnd(unsigned n) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (unsigned)(rs % n); }
static int sh(const char *fmt, ...) {
    char c[8 * PATH_MAX];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(c, sizeof c, fmt, ap);
    va_end(ap);
    return system(c);
}
/* what the engine asks: how many times, and where it is told to stop */
static long asked, stop_at, copying, steps, steps_after, unlinks_before_copy;
static int stop_phase = -1, now_phase, told;
static int check_cb(BkRun *r) {
    now_phase = r->phase;
    asked++;
    if (r->phase == BKP_COPY) copying++;
    /* below 0: so many times after it began to copy */
    if ((stop_at > 0 && asked >= stop_at) || (stop_at < 0 && copying >= -stop_at) || (stop_phase >= 0 && r->phase == stop_phase && (r->phase != BKP_COPY || r->files > 40))) told = 1;
    return told;
}
void (*bk_gate_step)(const char *what);
static void step(const char *what) {
    if (!strcmp(what, "check")) return;
    steps++;
    if (told) steps_after++;
    if (!strcmp(what, "unlink") && now_phase < BKP_COPY) unlinks_before_copy++;
}
static const char *EXCL[2];
/* two folders outside the home: the first may be away, the second out of the job */
static char O[2][600];
static BkSrc V[2];
static int nv;
static int run(BkRun *r, time_t t) {
    *r = (BkRun){ .home = H, .machine = M, .checkpoint = check_cb, .min_free = 1, .nexcl = 0, .srcs = V, .nsrcs = nv };
    for (int i = 0; i < 2; i++) if (EXCL[i]) r->excl[r->nexcl++] = EXCL[i];
    asked = copying = steps = steps_after = unlinks_before_copy = 0;
    told = 0;
    return bk_snapshot(r, t);
}
static int left(const char *what) {
    DIR *d = opendir(M);
    int n = 0;
    for (struct dirent *e; d && (e = readdir(d));) n += !strncmp(e->d_name, what, strlen(what));
    if (d) closedir(d);
    return n;
}

/* names, kinds, modes, times, contents: all that a backup keeps */
static int same_tree(const char *a, const char *b, const char *not1, const char *not2) {
    return sh("cd '%s' && find . -mindepth 1 \\( -path './%s' -o -path './%s' \\) -prune -o \\( -type l -printf '%%P l %%l\\n' -o -type d -printf '%%P d\\n' -o -type f -printf '%%P f %%m %%s %%T@ ' -exec cksum -a sysv {} \\; \\) | sed 's|cksum.*||' | sort > '%s/a.txt'; "
              "cd '%s' && find . -mindepth 1 -path ./.lordos-places -prune -o \\( -type l -printf '%%P l %%l\\n' -o -type d -printf '%%P d\\n' -o -type f -printf '%%P f %%m %%s %%T@ ' -exec cksum -a sysv {} \\; \\) | sed 's|cksum.*||' | sort > '%s/b.txt'; cmp -s '%s/a.txt' '%s/b.txt'",
              a, not1 ? not1 : "-", not2 ? not2 : "-", T, b, T, T, T) == 0;
}

/* a home of random things, few names so that a file becomes a folder, a link or nothing */
static const char *const N[] = { "a", "b", "c.txt", "Docs", "Pics", ".conf", "z z", "é" };
static const char *top = H;
static void some_path(char *p, size_t n, int deep) {
    size_t o = (size_t)snprintf(p, n, "%s", top);
    for (int i = 0, k = 1 + (int)rnd((unsigned)deep); i < k; i++) o += (size_t)snprintf(p + o, n - o, "/%s", N[rnd(8)]);
}
static void change(int many) {
    for (int i = 0; i < many; i++) {
        char p[PATH_MAX], up[PATH_MAX];
        struct stat st;
        some_path(p, sizeof p, 4);
        snprintf(up, sizeof up, "%s", p);
        *strrchr(up, '/') = 0;
        if (lstat(up, &st) || !S_ISDIR(st.st_mode)) continue;
        int have = !lstat(p, &st), what = (int)rnd(10);
        if (have && what < 4) { sh("rm -r -- '%s'", p); have = 0; if (what < 2) continue; }
        if (have) {
            if (S_ISREG(st.st_mode)) { FILE *f = fopen(p, "a"); if (f) { fprintf(f, "more %u", rnd(1000)); fclose(f); } if (!rnd(3)) chmod(p, rnd(2) ? 0600 : 0444); }
            continue;
        }
        if (what < 6) mkdir(p, rnd(4) ? 0755 : 0500);
        else if (what < 7) { if (symlink(rnd(2) ? "a" : "/nowhere", p)) {} }
        else { FILE *f = fopen(p, "w"); if (f) { for (unsigned k = rnd(2000); k--;) fputc('a' + (int)rnd(26), f); fclose(f); } }
        chmod(up, 0755);
    }
}

static void outside(int many, int away, int both) {
    for (int k = 0; k < 2; k++) { top = O[k]; change(many); }
    top = H;
    V[0].carry = away;
    nv = both ? 2 : 1;
}
static void random_homes(int rounds, int places) {
    BkRun *r = malloc(sizeof *r);
    time_t t = 1790000000;
    long last = 0, midway = 0;
    int kept = 0, was = 0, less = 0;
    for (int k = 0; k < 2 && places; k++) {
        struct stat st;
        sh("mkdir -p '%s'", O[k]);
        V[k] = (BkSrc){ .n = k + 1, .fd = open(O[k], O_PATH | O_CLOEXEC), .empty = 1, .name = k ? "Two" : "One", .path = O[k] };
        if (V[k].fd < 0 || fstat(V[k].fd, &st)) { perror(O[k]); exit(1); }
        V[k].dev = st.st_dev;
    }
    nv = 0;
    for (int i = 0; i < rounds; i++) {
        change(60);
        if (places) outside(40, !rnd(3), rnd(4) != 0);
        EXCL[0] = rnd(3) ? NULL : N[rnd(8)];
        EXCL[1] = rnd(4) ? NULL : "Docs/a";
        int stops = (int)rnd(6), rc = 1;
        for (int k = 0; k <= stops; k++) {
            stop_at = k == stops ? 0 : rnd(4) ? -1 - (long)rnd((unsigned)(last > 1 ? last : 100)) : 1 + (long)rnd(300);
            rc = run(r, t += 60);
            CHECK(rc >= 0, "round %d: %s", i, r->error);
            if (rc == 1 && r->copied) midway++;
            CHECK(steps_after <= 12, "round %d: %ld calls after it was told to stop, in phase %d", i, steps_after, now_phase);
            CHECK(left(".inprogress-") + left(".resume-") <= (rc == 1), "round %d: only one folder to go on from", i);
            CHECK(unlinks_before_copy == 0, "round %d: %ld deleted before the copy", i, unlinks_before_copy);
            if (rc == 0) { last = copying; break; }
            change((int)rnd(120));             /* also of what is copied already */
            if (places) outside((int)rnd(60), !rnd(3), rnd(4) != 0);
            if (!rnd(4)) EXCL[0] = N[rnd(8)];
        }
        CHECK(rc == 0, "round %d ended: %s", i, r->error);
        if (rc) continue;
        char at[PATH_MAX + 32];
        snprintf(at, sizeof at, "%s/%s", M, r->id);
        CHECK(r->errors == 0 && same_tree(H, at, EXCL[0], EXCL[1]), "round %d: the backup is the home (seed state kept in %s)", i, T);
        if (places) {
            char in[PATH_MAX + 64], like[700];
            struct stat st;
            snprintf(in, sizeof in, "%s/.lordos-places/1", at);
            snprintf(like, sizeof like, "%s/last", T);
            if (!V[0].carry) {
                CHECK(r->places[0].state == BKS_COPIED && same_tree(O[0], in, NULL, NULL), "round %d: the first place is as it is: %d (%s)", i, r->places[0].state, T);
                sh("chmod -R u+rwx '%s' 2>/dev/null; rm -rf '%s'; cp -a '%s' '%s'", like, like, O[0], like);
                was = 1;
            } else if (was) {
                kept++;
                CHECK(r->places[0].state == BKS_KEPT && same_tree(like, in, NULL, NULL), "round %d: away, it is its last copy: %d (%s)", i, r->places[0].state, T);
            }
            snprintf(in, sizeof in, "%s/.lordos-places/2", at);
            less += nv < 2;
            if (nv < 2) CHECK(lstat(in, &st) && errno == ENOENT, "round %d: taken out of the job, and in the backup", i);
            else CHECK(r->places[1].state == BKS_COPIED && same_tree(O[1], in, NULL, NULL), "round %d: the second place is as it is: %d (%s)", i, r->places[1].state, T);
        }
        CHECK(!left(".deleting-") || now_phase == BKP_CLEAN, "round %d: nothing is left", i);
        if (fails) break;
    }
    printf("  %d homes, %ld stops with something copied\n", rounds, midway);
    if (places) { printf("  with two folders outside: %d times one was away, %d times the other was out of the job\n", kept, less); CHECK(fails || (kept > 2 && less > 2), "both happened"); }
    for (int k = 0; k < 2 && places; k++) close(V[k].fd);
    nv = 0;
    CHECK(fails || midway > rounds / 4, "stopped while it copied");      /* (how many depends on the order in which the file system lists) */
    stop_at = 0;
    EXCL[0] = EXCL[1] = NULL;
    free(r);
}

static void planted(void) {
    BkRun *r = malloc(sizeof *r);
    char old[BK_ID_LEN];
    sh("rm -rf '%s' '%s'; mkdir -p '%s/Docs/In' '%s/Out/In'; echo mine > '%s/Docs/a'; echo new > '%s/Docs/In/b'; echo c > '%s/c'; echo keep > '%s/Out/a'; echo keep > '%s/Out/x'; echo keep > '%s/Out/In/y'", H, M, H, T, H, H, H, T, T, T);
    CHECK(run(r, 1800000000) == 0, "%s", r->error);
    snprintf(old, sizeof old, "%s", r->id);
    /* an interrupted folder that leads elsewhere, and with a half copy that is one with a file of the backup before */
    sh("cd '%s' && mkdir .inprogress-2027-02-01-000000 && ln -s '%s/Out' .inprogress-2027-02-01-000000/Docs && ln '%s/c' .inprogress-2027-02-01-000000/c.bkpart~ && ln -s '%s/Out/x' .inprogress-2027-02-01-000000/c", M, T, old, T);
    sh("echo longer than before > '%s/c'", H);
    CHECK(run(r, 1810000000) == 0 && r->errors == 0, "%s", r->error);
    char at[PATH_MAX + 32];
    snprintf(at, sizeof at, "%s/%s", M, r->id);
    CHECK(same_tree(H, at, NULL, NULL), "the backup is the home");
    CHECK(!sh("test \"$(cat '%s/Out/a' '%s/Out/x' '%s/Out/In/y' | tr -d '\\n')\" = keepkeepkeep && test \"$(ls '%s/Out' | wc -l)\" = 3 && test \"$(cat '%s/%s/c')\" = c", T, T, T, T, M, old), "nothing elsewhere changed, nor the backup before");
    /* the interrupted folder itself is a link */
    sh("cd '%s' && ln -s '%s/Out' .inprogress-2028-02-01-000000 && ln -s '%s/Out' .resume-x", M, T, T);
    CHECK(run(r, 1850000000) == 0 && !left(".inprogress-") && !left(".resume-"), "%s", r->error);
    CHECK(!sh("test \"$(ls '%s/Out' | wc -l)\" = 3", T), "a link isn't gone into");
    free(r);
}

/* as a LordOS from before leaves them: several folders. And each phase, stopped */
static void phases(void) {
    static const char *const names[] = { "start", "count", "copy", "clean", "save" };
    BkRun *r = malloc(sizeof *r);
    sh("rm -rf '%s' '%s'; mkdir -p '%s'; cd '%s' && for d in 1 2 3 4 5 6 7 8; do mkdir d$d; for f in $(seq 60); do echo $d $f > d$d/f$f; done; done", H, M, H, H);
    CHECK(run(r, 1800000000) == 0, "%s", r->error);
    sh("cd '%s' && cp -al %s .inprogress-2027-01-15-000001 && cp -al %s .inprogress-2027-01-15-000002 && cp -al %s .resume-2027-01-15-000000 && cp -al %s .deleting-2027-01-10-000000 && rm -r .inprogress-2027-01-15-000002/d7", M, r->id, r->id, r->id, r->id);
    for (int p = BKP_COUNT; p <= BKP_SAVE; p++) {
        stop_phase = p;
        int rc = run(r, 1810000000 + p * 100);
        printf("  stopped while it was at \"%s\": %d, %ld calls of %ld after it\n", names[p], rc, steps_after, steps);
        CHECK(rc == (p == BKP_CLEAN ? 0 : 1) && told, "%s: %d %s", names[p], rc, r->error);
        CHECK(steps_after <= 6, "%s: %ld calls after it", names[p], steps_after);
        CHECK(unlinks_before_copy == 0, "%s: %ld deleted before the copy", names[p], unlinks_before_copy);
        CHECK(left(".inprogress-") == (rc == 1) && !left(".resume-"), "%s: one to go on from", names[p]);
        sh("echo '%d' > '%s/d3/new%d'", p, H, p);
    }
    stop_phase = -1;
    CHECK(left(".deleting-") > 0, "what was there waits");
    CHECK(run(r, 1820000000) == 0 && !left("."  "deleting-") && r->copied <= 2, "and then it goes: %d left, %llu copied", left(".deleting-"), (unsigned long long)r->copied);
    /* a stop costs nothing to the next start: with nothing new, going on makes no link again */
    sh("cd '%s' && for f in $(seq 200); do echo $f > d1/more$f; done", H);
    long first = 0;
    for (int i = 0; i < 5; i++) {
        stop_phase = BKP_SAVE;
        CHECK(run(r, 1830000000 + i * 100) == 1, "stopped at the end: %s", r->error);
        if (!i) first = steps;
        printf("  stop %d: %ld changes on the disk, %d folder to go on from, %d to clean\n", i + 1, steps, left(".inprogress-"), left(".deleting-"));
        CHECK(!i || steps * 5 < first, "stop %d: %ld changes, the first %ld", i + 1, steps, first);
        CHECK(left(".inprogress-") == 1 && !left(".deleting-"), "one folder");
    }
    stop_phase = -1;
    CHECK(run(r, 1840000000) == 0, "%s", r->error);
    free(r);
}

int main(int argc, char **argv) {
    int rounds = argc > 1 ? atoi(argv[1]) : 40;
    rs = argc > 2 ? strtoull(argv[2], NULL, 10) | 1 : 20261229;
    snprintf(T, sizeof T, "%s/backup-stop-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    if (!mkdtemp(T)) { perror("mkdtemp"); return 1; }
    snprintf(H, sizeof H, "%s/home", T);
    snprintf(M, sizeof M, "%s/disk/LordOS-Backups/pc-ana", T);
    for (int k = 0; k < 2; k++) snprintf(O[k], sizeof O[k], "%s/other%d", T, k + 1);
    sh("mkdir -p '%s' '%s/disk'", H, T);
    bk_gate_step = step;
    random_homes(rounds, 0);
    if (!fails) random_homes(rounds, 1);
    if (!fails) planted();
    if (!fails) phases();
    if (!fails) sh("chmod -R u+rwx '%s'; rm -rf '%s'", T, T);
    printf("backup-stop-test: %ld checks, %ld failed\n", checks, fails);
    return fails != 0;
}
