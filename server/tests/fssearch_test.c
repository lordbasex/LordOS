/* fssearch_test.c — lord.fs.searchAsync (fssearch.c): Files' search by name in slices on fsasync.c's workers.
 *
 * The bug: lord.fs.search walked the folder on the interface's thread (up to 100 000 entries, no time limit), so
 * searching a big home folder froze Files and the desktop. The test checks, on a temporary home folder:
 *   - the slices: hits come in several answers (FSS_SLICE_HITS each at most), the last one says done;
 *   - the same answers as lord.fs.search (fs_search): no hidden names, case-insensitive, depth, limit ("limit");
 *   - the walk in steps (fs_search_step) stops at 100 000 entries looked at ("entries");
 *   - the time: a search past its time stops ("time"), moved on by a test clock, not by waiting;
 *   - cancel: between slices it frees the search at once; during a slice (held on its worker by the test hook) the
 *     slice stops and frees it; a cancelled id gets no more slices;
 *   - the checks are lord.fs.search's, on the worker: outside the roots, /proc, a missing folder;
 *   - at most FSS_MAX searches are held: one more is fs.busy, unless one was left idle FSS_IDLE_MS. */
#include "fssearch.h"
#include "fsasync.h"
#include "fsops.h"

#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static char H[256];

static double real_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

/* the test clock: real time plus what the test adds */
static pthread_mutex_t cmu = PTHREAD_MUTEX_INITIALIZER;
static double skew;
static double test_clock(void) { pthread_mutex_lock(&cmu); double s = skew; pthread_mutex_unlock(&cmu); return real_ms() + s; }
static void advance(double ms) { pthread_mutex_lock(&cmu); skew += ms; pthread_mutex_unlock(&cmu); }

/* the hook: a slice whose id is `hold_id` waits on its worker until released */
static pthread_mutex_t gmu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t gcv = PTHREAD_COND_INITIALIZER;
static int hold_id, held;
static void hook(int op, const char *path) {
    if (op != FSA_FN) return;
    pthread_mutex_lock(&gmu);
    if (hold_id && atoi(path) == hold_id) {
        held = 1;
        pthread_cond_broadcast(&gcv);
        while (hold_id) pthread_cond_wait(&gcv, &gmu);
        held = 0;
    }
    pthread_mutex_unlock(&gmu);
}
static void let_go(void) { pthread_mutex_lock(&gmu); hold_id = 0; pthread_cond_broadcast(&gcv); pthread_mutex_unlock(&gmu); }
static int is_held(void) { pthread_mutex_lock(&gmu); int h = held; pthread_mutex_unlock(&gmu); return h; }

#define MAXR 4096
static char *answer[MAXR + 1];
static void reply(void *ud, int req, const char *json) {
    (void)ud;
    if (req > 0 && req <= MAXR) { free(answer[req]); answer[req] = strdup(json); }
}
static const char *wait_for(int req, int ms) {
    double end = real_ms() + ms;
    while (req > 0 && req <= MAXR && !answer[req] && real_ms() < end) {
        struct pollfd p = { fsasync_fd(), POLLIN, 0 };
        if (poll(&p, 1, 20) > 0) fsasync_dispatch(reply, NULL);
    }
    return req > 0 && req <= MAXR ? answer[req] : NULL;
}
static int has(const char *json, const char *s) { return json && strstr(json, s) != NULL; }
static int count_of(const char *json, const char *s) { int n = 0; for (const char *p = json; p && (p = strstr(p, s)); p += strlen(s)) n++; return n; }
static int num_after(const char *json, const char *key) { const char *p = json ? strstr(json, key) : NULL; return p ? atoi(p + strlen(key)) : -1; }

static void mk(const char *rel) { char p[512]; snprintf(p, sizeof p, "%s/%s", H, rel); mkdir(p, 0755); }
static void put(const char *rel) { char p[512]; snprintf(p, sizeof p, "%s/%s", H, rel); FILE *f = fopen(p, "w"); if (f) { fputs("x", f); fclose(f); } }

/* runs a search to its end; returns the hits seen, the slices and the last answer (malloc'd) */
static int run_all(int id, int *slices, char **last) {
    int hits = 0, n = 0;
    *last = NULL;
    for (int k = 0; k < 200; k++) {
        char err[256] = "";
        int req = fssearch_next(id, err, sizeof err);
        if (req < 0) { fprintf(stderr, "next: %s\n", err); break; }
        const char *j = wait_for(req, 10000);
        if (!j) break;
        n++;
        hits += count_of(j, "\"path\":");
        if (has(j, "\"done\":true")) { *last = strdup(j); break; }
    }
    *slices = n;
    return hits;
}

static int sync_n;
static void sync_cb(void *ud, const char *path, int dir, double size, double mtime) { (void)ud; (void)path; (void)dir; (void)size; (void)mtime; sync_n++; }

int main(void) {
    snprintf(H, sizeof H, "/tmp/fssearch-test-%d", (int)getpid());
    mkdir(H, 0755);
    char real[256], err[256];
    if (!realpath(H, real)) return 1;
    snprintf(H, sizeof H, "%s", real);
    fsops_init(H, "nobody");
    fsasync_test_hook = hook;
    fssearch_test_clock = test_clock;

    /* 250 matching files, 30 that don't, a hidden match, and a deep one */
    mk("big");
    char rel[128];
    for (int i = 0; i < 250; i++) { snprintf(rel, sizeof rel, "big/Report-%03d.txt", i); put(rel); }
    for (int i = 0; i < 30; i++) { snprintf(rel, sizeof rel, "big/other-%03d.txt", i); put(rel); }
    put("big/.report-hidden.txt");
    mk("d1"); mk("d1/d2"); mk("d1/d2/d3"); put("d1/d2/d3/report-deep.txt");

    /* 1. slices: 251 hits (250 + the deep one) in more than one answer, the same count as lord.fs.search */
    int id = fssearch_start(H, "REPORT", 1000, 10, 0, err, sizeof err);
    CHECK(id > 0);
    int slices = 0;
    char *last = NULL;
    int hits = run_all(id, &slices, &last);
    CHECK(hits == 251);
    CHECK(slices >= 3);                              /* FSS_SLICE_HITS = 100 a slice */
    CHECK(has(last, "\"stopped\":null"));
    CHECK(num_after(last, "\"count\":") == 251);
    CHECK(!has(last, ".report-hidden"));
    sync_n = 0;
    CHECK(fs_search(H, "REPORT", 1000, 10, sync_cb, NULL) == 251 && sync_n == 251);
    free(last);
    CHECK(fssearch_active() == 0);                   /* done: the id is gone */
    CHECK(fssearch_next(id, err, sizeof err) < 0);

    /* 2. depth: d1/d2/d3/report-deep.txt is 3 folders down: depth 2 doesn't reach it */
    id = fssearch_start(H, "report-deep", 1000, 2, 0, err, sizeof err);
    hits = run_all(id, &slices, &last);
    CHECK(hits == 0);
    free(last);
    id = fssearch_start(H, "report-deep", 1000, 3, 0, err, sizeof err);
    hits = run_all(id, &slices, &last);
    CHECK(hits == 1);
    CHECK(has(last, "\"name\":\"report-deep.txt\""));
    free(last);

    /* 3. the limit: 40 of them, then "limit" (more not shown) */
    id = fssearch_start(H, "report", 40, 10, 0, err, sizeof err);
    hits = run_all(id, &slices, &last);
    CHECK(hits == 40);
    CHECK(has(last, "\"stopped\":\"limit\""));
    free(last);

    /* 4. the time: the clock moves past the search's time between two slices → "time" */
    id = fssearch_start(H, "report", 1000, 10, 1000, err, sizeof err);
    int req = fssearch_next(id, err, sizeof err);
    const char *j = wait_for(req, 10000);
    CHECK(has(j, "\"done\":false"));                 /* 100 hits: more to come */
    advance(5000);
    req = fssearch_next(id, err, sizeof err);
    j = wait_for(req, 10000);
    CHECK(has(j, "\"done\":true") && has(j, "\"stopped\":\"time\""));
    CHECK(fssearch_active() == 0);

    /* 5. cancel between slices: freed at once, no more slices */
    id = fssearch_start(H, "report", 1000, 10, 0, err, sizeof err);
    req = fssearch_next(id, err, sizeof err);
    j = wait_for(req, 10000);
    CHECK(has(j, "\"done\":false"));
    CHECK(fssearch_active() == 1);
    fssearch_cancel(id);
    CHECK(fssearch_active() == 0);
    CHECK(fssearch_next(id, err, sizeof err) < 0);

    /* 6. cancel during a slice (held on its worker): the slice answers cancelled and frees the search */
    id = fssearch_start(H, "report", 1000, 10, 0, err, sizeof err);
    pthread_mutex_lock(&gmu); hold_id = id; pthread_mutex_unlock(&gmu);
    req = fssearch_next(id, err, sizeof err);
    for (int k = 0; k < 400 && !is_held(); k++) usleep(5000);
    CHECK(is_held());
    CHECK(fssearch_next(id, err, sizeof err) < 0 && strstr(err, "fs.busy"));   /* one slice at a time */
    fssearch_cancel(id);
    CHECK(fssearch_active() == 1);                   /* still on its worker */
    let_go();
    j = wait_for(req, 10000);
    CHECK(has(j, "\"stopped\":\"cancelled\"") && has(j, "\"done\":true"));
    CHECK(fssearch_active() == 0);

    /* 7. the checks, on the worker: outside the roots, /proc, missing */
    /* (the answers lord.fs.search throws: /proc is refused as fs.protected, a missing folder as fs.outsideHome) */
    const char *bad[] = { "/etc/../proc/self", "/proc", "/nonexistent-fssearch" };
    const char *code[] = { "\"error\":\"fs.protected\"", "\"error\":\"fs.protected\"", "\"error\":\"fs.outsideHome\"" };
    for (int i = 0; i < 3; i++) {
        id = fssearch_start(bad[i], "a", 10, 4, 0, err, sizeof err);
        CHECK(id > 0);
        req = fssearch_next(id, err, sizeof err);
        j = wait_for(req, 10000);
        if (!has(j, code[i])) fprintf(stderr, "%s: %s\n", bad[i], j ? j : "(none)");
        CHECK(has(j, code[i]) && has(j, "\"done\":true") && !has(j, "\"path\""));
    }
    CHECK(fssearch_active() == 0);
    CHECK(fssearch_start("", "a", 10, 4, 0, err, sizeof err) < 0);
    /* an empty text, or one longer than a name: no hits, at once */
    id = fssearch_start(H, "", 10, 4, 0, err, sizeof err);
    hits = run_all(id, &slices, &last);
    CHECK(hits == 0 && has(last, "\"done\":true"));
    free(last);
    char longq[400];
    memset(longq, 'a', sizeof longq - 1);
    longq[sizeof longq - 1] = 0;
    id = fssearch_start(H, longq, 10, 4, 0, err, sizeof err);
    hits = run_all(id, &slices, &last);
    CHECK(hits == 0 && has(last, "\"done\":true"));
    free(last);

    /* 8. at most FSS_MAX held: one more is fs.busy, unless one was idle FSS_IDLE_MS (then it is dropped) */
    int ids[FSS_MAX];
    for (int i = 0; i < FSS_MAX; i++) { ids[i] = fssearch_start(H, "report", 1000, 10, 0, err, sizeof err); CHECK(ids[i] > 0); }
    CHECK(fssearch_start(H, "report", 1000, 10, 0, err, sizeof err) < 0 && strstr(err, "fs.busy"));
    advance(FSS_IDLE_MS + 1);
    id = fssearch_start(H, "report", 1000, 10, 0, err, sizeof err);
    CHECK(id > 0);
    CHECK(fssearch_active() == FSS_MAX);
    int dropped = 0;
    for (int i = 0; i < FSS_MAX; i++) if (fssearch_next(ids[i], err, sizeof err) < 0) dropped++;
    CHECK(dropped == 1);                             /* the oldest idle one; the others got a slice */
    /* drain them */
    for (int k = 0; k < 2000 && fssearch_active(); k++) {
        struct pollfd p = { fsasync_fd(), POLLIN, 0 };
        if (poll(&p, 1, 20) > 0) fsasync_dispatch(reply, NULL);
        for (int i = 0; i < FSS_MAX; i++) fssearch_cancel(ids[i]);
        fssearch_cancel(id);
    }
    CHECK(fssearch_active() == 0);

    /* 9. the walk in steps: 100 000 entries looked at, then "entries" (fsops.c; a small step budget, many steps) */
    mk("many");
    char p[512];
    for (int i = 0; i < 100002; i++) {
        snprintf(p, sizeof p, "%s/many/f%06d", H, i);
        FILE *f = fopen(p, "w");
        if (f) fclose(f);
    }
    snprintf(p, sizeof p, "%s/many", H);
    FsSearchWalk *w = fs_search_open(p, "zzz-none", 10, 4);
    int r, steps = 0;
    while ((r = fs_search_step(w, 1000, 10, sync_cb, NULL)) == FS_SEARCH_MORE) steps++;
    CHECK(r == FS_SEARCH_ENTRIES);
    CHECK(steps >= 100);
    CHECK(fs_search_visited(w) == FS_SEARCH_VISIT_MAX + 1);
    fs_search_close(w);

    char cmd[600];
    snprintf(cmd, sizeof cmd, "find '%s' -delete", H);
    if (system(cmd)) {}
    printf("fssearch-test: %d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
