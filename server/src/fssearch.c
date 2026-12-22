/* fssearch.c — lord.fs.searchAsync / searchNext / searchCancel: Files' search by name, off the interface's thread.
 *
 * lord.fs.search walked the folder on lord-server's one thread (input, layout, painting and JS): searching a big home
 * folder held the whole desktop until the walk ended (up to 100 000 entries, with no time limit). Here the same walk
 * (fsops.c fs_search_open / fs_search_step: the same limits, no hidden names, no links followed, no other filesystem)
 * runs in slices on fsasync.c's workers as FSA_FN jobs: each slice answers after FSS_SLICE_MS or FSS_SLICE_HITS hits,
 * so Files shows the hits as they come, and JS asks for the next slice when it has the last one. Between two slices the
 * walk waits here, its folders still open, on no thread; a search stops after its time (FSS_DEFAULT_MS, at most
 * FSS_MAX_MS) or when JS cancels it (a new text, the search left): a running slice sees that between two entries.
 *
 * Security: nothing new is reachable. The folder is resolved and checked on the worker by fsops_resolve_readable, as
 * lord.fs.search does (fsops_readable: never /proc, /sys, /dev, /run; a share that stopped answering refused), and a
 * cloud or network mount answers no hits, as there. Only names, sizes and dates come back, as lord.fs.search's. At most
 * FSS_MAX searches are held (so they never take all of fsasync.c's workers), and a slice is FSA_FN running this file's
 * own function, never one JS names; JS gives only an id. */
#include "fssearch.h"
#include "fsasync.h"
#include "fsops.h"
#include "errcode.h"
#include "doc/wire.h"

#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct {
    int id, running, cancelled, opened;
    char *path, *needle;
    int limit, depth;
    double ms, started, last;      /* the time allowed; when it started; when JS last asked for a slice */
    FsSearchWalk *w;
} Sess;

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static Sess sess[FSS_MAX];
static int next_id = 1;

static double real_clock(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
#ifdef FSSEARCH_TEST
double (*fssearch_test_clock)(void);
static double now_ms(void) { return fssearch_test_clock ? fssearch_test_clock() : real_clock(); }
#else
static double now_ms(void) { return real_clock(); }
#endif

/* with mu held */
static Sess *find(int id) {
    for (int i = 0; i < FSS_MAX; i++) if (sess[i].id && sess[i].id == id) return &sess[i];
    return NULL;
}
/* with mu held: the slot is free again; the walk is the caller's to close (outside mu: closedir may wait) */
static FsSearchWalk *release(Sess *s) {
    FsSearchWalk *w = s->w;
    free(s->path);
    free(s->needle);
    memset(s, 0, sizeof *s);
    return w;
}

int fssearch_start(const char *path, const char *needle, int limit, int depth, double ms, char *err, size_t errlen) {
    if (!path || !path[0] || strlen(path) >= PATH_MAX || !needle) { lerr_set(err, errlen, "sys.badArgument", NULL); return -1; }
    if (limit < 1) limit = 1;
    if (limit > FSS_LIMIT_MAX) limit = FSS_LIMIT_MAX;
    if (depth < 1) depth = 1;
    if (depth > FS_SEARCH_DEPTH_MAX) depth = FS_SEARCH_DEPTH_MAX;
    if (!(ms > 0)) ms = FSS_DEFAULT_MS;
    if (ms > FSS_MAX_MS) ms = FSS_MAX_MS;
    char *p = strdup(path), *q = strndup(needle, FS_SEARCH_NEEDLE_MAX + 1);   /* longer than a name: matches nothing */
    if (!p || !q) { free(p); free(q); lerr_set(err, errlen, "sys.outOfMemory", NULL); return -1; }
    double now = now_ms();
    FsSearchWalk *drop = NULL;
    pthread_mutex_lock(&mu);
    Sess *s = NULL;
    for (int i = 0; i < FSS_MAX && !s; i++) if (!sess[i].id) s = &sess[i];
    /* none free: the one nobody asked a slice of for longest, if that was FSS_IDLE_MS ago (JS that forgot it: a theme
     * reloaded mid-search); a search still being read is never dropped */
    for (int i = 0; i < FSS_MAX && !s; i++) {
        Sess *o = &sess[i];
        if (!o->running && now - o->last >= FSS_IDLE_MS && (!s || o->last < s->last)) s = o;
    }
    if (!s) {
        pthread_mutex_unlock(&mu);
        free(p);
        free(q);
        lerr_set(err, errlen, "fs.busy", NULL);
        return -1;
    }
    if (s->id) drop = release(s);
    s->id = next_id++;
    if (next_id <= 0) next_id = 1;
    s->path = p;
    s->needle = q;
    s->limit = limit;
    s->depth = depth;
    s->ms = ms;
    s->started = s->last = now;
    int id = s->id;
    pthread_mutex_unlock(&mu);
    fs_search_close(drop);
    return id;
}

static char *job(const char *arg);

int fssearch_next(int id, char *err, size_t errlen) {
    pthread_mutex_lock(&mu);
    Sess *s = find(id);
    if (!s || s->cancelled) { pthread_mutex_unlock(&mu); lerr_set(err, errlen, "sys.badArgument", NULL); return -1; }
    if (s->running) { pthread_mutex_unlock(&mu); lerr_set(err, errlen, "fs.busy", NULL); return -1; }
    s->running = 1;
    s->last = now_ms();
    pthread_mutex_unlock(&mu);
    char a[24];
    snprintf(a, sizeof a, "%d", id);
    int req = fsasync_submit_fn(job, a, err, errlen);
    if (req < 0) {
        FsSearchWalk *drop = NULL;
        pthread_mutex_lock(&mu);
        if ((s = find(id))) {
            if (s->cancelled) drop = release(s);    /* cancelled meanwhile: nobody will ask again */
            else s->running = 0;
        }
        pthread_mutex_unlock(&mu);
        fs_search_close(drop);
    }
    return req;
}

void fssearch_cancel(int id) {
    FsSearchWalk *drop = NULL;
    pthread_mutex_lock(&mu);
    Sess *s = find(id);
    if (s) {
        if (s->running) s->cancelled = 1;           /* the slice running stops between two entries and frees it */
        else drop = release(s);
    }
    pthread_mutex_unlock(&mu);
    fs_search_close(drop);
}

int fssearch_active(void) {
    int n = 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < FSS_MAX; i++) if (sess[i].id) n++;
    pthread_mutex_unlock(&mu);
    return n;
}

/* ---- a slice, on a worker ---- */

typedef struct { JBuf b; int n; } Hits;
static void hit_cb(void *ud, const char *path, int dir, double size, double mtime) {
    Hits *h = ud;
    const char *base = strrchr(path, '/');
    jb_raw(&h->b, h->n++ ? ",{\"path\":" : "{\"path\":");
    jb_str(&h->b, path);
    jb_raw(&h->b, ",\"name\":");
    jb_str(&h->b, base ? base + 1 : path);
    jb_printf(&h->b, ",\"dir\":%s,\"size\":%.0f,\"mtime\":%.3f}", dir ? "true" : "false", size, mtime);
}

static char *answer(Hits *h, int done, const char *stopped, int count, double ms) {
    jb_printf(&h->b, "],\"done\":%s,\"stopped\":", done ? "true" : "false");
    if (stopped) jb_str(&h->b, stopped); else jb_raw(&h->b, "null");
    jb_printf(&h->b, ",\"count\":%d,\"ms\":%.0f}", count, ms < 0 ? 0 : ms);
    if (h->b.oom) { jb_free(&h->b); return NULL; }
    return h->b.p;
}

static char *error_answer(const char *line) {
    JBuf b;
    jb_init(&b);
    jb_raw(&b, "{\"error\":");
    jb_str(&b, line);
    jb_raw(&b, ",\"done\":true}");
    if (b.oom) { jb_free(&b); return NULL; }
    return b.p;
}

static int cancelled(int id) {
    pthread_mutex_lock(&mu);
    Sess *s = find(id);
    int c = !s || s->cancelled;
    pthread_mutex_unlock(&mu);
    return c;
}

static void finish(int id) {
    pthread_mutex_lock(&mu);
    Sess *s = find(id);
    FsSearchWalk *w = s ? release(s) : NULL;
    pthread_mutex_unlock(&mu);
    fs_search_close(w);
}

static char *job(const char *arg) {
    int id = atoi(arg);
    pthread_mutex_lock(&mu);
    Sess *s = find(id);
    if (!s || !s->running) { pthread_mutex_unlock(&mu); return error_answer("sys.badArgument"); }
    /* only this worker touches the walk while running is set; the fields below don't change until then */
    int opened = s->opened, limit = s->limit, depth = s->depth;
    double deadline = s->started + s->ms, started = s->started;
    char path[PATH_MAX], needle[FS_SEARCH_NEEDLE_MAX + 2];
    snprintf(path, sizeof path, "%s", s->path);
    snprintf(needle, sizeof needle, "%s", s->needle);
    FsSearchWalk *w = s->w;
    pthread_mutex_unlock(&mu);

    Hits h = { .n = 0 };
    jb_init(&h.b);
    jb_raw(&h.b, "{\"hits\":[");
    if (cancelled(id)) { finish(id); return answer(&h, 1, "cancelled", 0, now_ms() - started); }
    if (!opened) {
        /* the checks lord.fs.search makes, here on the worker (a share that stopped answering waits here, not there) */
        char real[PATH_MAX];
        int down = 0, r = fsops_resolve_readable(path, real, &down);
        if (r) {
            jb_free(&h.b);
            finish(id);
            return error_answer(r == -2 ? "fs.protected" : down ? "share.notResponding" : "fs.outsideHome");
        }
        /* a cloud or network mount is never walked (lord.fs.search: no hits there) */
        w = fsops_remote_path(real) ? NULL : fs_search_open(real, needle, limit, depth);
        pthread_mutex_lock(&mu);
        if ((s = find(id))) { s->w = w; s->opened = 1; }
        pthread_mutex_unlock(&mu);
        if (!w) { finish(id); return answer(&h, 1, NULL, 0, now_ms() - started); }
    }

    double slice_end = now_ms() + FSS_SLICE_MS;
    int got = 0;
    const char *stopped = NULL;
    int done = 0;
    for (;;) {
        int before = h.n;
        int r = fs_search_step(w, 256, FSS_SLICE_HITS - got, hit_cb, &h);
        got += h.n - before;
        if (r != FS_SEARCH_MORE) { done = 1; stopped = r == FS_SEARCH_LIMIT ? "limit" : r == FS_SEARCH_ENTRIES ? "entries" : NULL; break; }
        if (cancelled(id)) { done = 1; stopped = "cancelled"; break; }
        double now = now_ms();
        if (now >= deadline) { done = 1; stopped = "time"; break; }
        if (now >= slice_end || got >= FSS_SLICE_HITS || h.b.oom) break;
    }
    if (h.b.oom) done = 1;                          /* the answer is lost (sys.outOfMemory): nothing more to ask */
    int count = fs_search_hits(w);
    double took = now_ms() - started;
    if (done) finish(id);
    else {
        FsSearchWalk *drop = NULL;
        pthread_mutex_lock(&mu);
        if ((s = find(id))) {
            if (s->cancelled) drop = release(s);    /* cancelled after the last look: nobody will ask again */
            else { s->running = 0; s->last = now_ms(); }
        }
        pthread_mutex_unlock(&mu);
        fs_search_close(drop);
    }
    return answer(&h, done, stopped, count, took);
}
