/* safegrow.c — see safegrow.h. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "safegrow.h"
#include "safewait.h"
#include "../admin.h"
#include "../disk/safemap.h"
#include "../disk/saferoom.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysmacros.h>
#include <sys/vfs.h>
#include <time.h>
#include <unistd.h>

#define MB (1ull << 20)
#define GB (1ull << 30)
#define BUSY_MS 50                      /* between looks while something writes in it, and otherwise */
#define QUIET_MS 250
#define FILES_LOW 4096                  /* thousands of small files fill its list of files before its space */
#define ASK_MS 150000                   /* root waits two minutes at most for a longer file */
#define CUT_FILES 200000                /* the check before a cut reads all of them: with more it isn't cut */
#define FLEX (2 * GB)                   /* ext4 puts the tables of each 2 GB at their beginning: not a new one for a little */

enum { A_NONE, A_WANTED, A_SENT, A_DONE };
typedef struct {
    int used, gone, holding, longer;    /* holding: it is being closed; longer: its file is being made longer now */
    int ask, req, ok;                   /* what root was asked */
    int ready;                          /* looked at once, and with room ahead if there can be */
    int exact, filling;                 /* filling: it was written to, a lot, in the last second or two */
    int kind, full, tight;              /* full: the disk below had no room for more. kind: what a longer file costs there */
    SafeOpen s;
    uint64_t len, avail, want;
    int waiting;                        /* threads in safegrow_room */
    double fs;                          /* of each byte of its data, what is for files */
} Grow;
static Grow g[SAFE_OPEN_MAX * 2];
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static void (*wake)(void);

/* ---- how much ---- */

uint64_t safegrow_target(uint64_t len, uint64_t max, uint64_t used, uint64_t avail, uint64_t files, uint64_t want, uint64_t rate, int kind, int exact) {
    const int holes = kind == SAFE_HOLES;
    /* room ahead: it takes nothing on a disk that keeps holes, and is cut off when it closes; on exFAT it takes the space at once, and stays; on FAT32 every byte of it is written */
    uint64_t ahead = holes ? 2 * GB : kind == SAFE_TAKEN ? GB : 832 * MB, low = holes ? 1536 * MB : kind == SAFE_TAKEN ? 640 * MB : 352 * MB;
    /* and on those only while it is being filled: opened to read one letter, it isn't made half a gigabyte longer, which stays */
    if (!holes && !rate) ahead = 256 * MB, low = 96 * MB;
    if (holes && SAFE_CUT_ON && used / 4 > ahead) ahead = used / 4 < 64 * GB ? used / 4 : 64 * GB, low = ahead / 2;
    /* ext4 can take ten seconds to grow while somebody writes in it at full speed on a slow disk (measured). Not more than that, and not for a moment's writing: it
     * puts new folders anywhere in the space it has, and where the last one is, the cut at closing ends. For a sudden one there is the pause (saferoom_grow_low) */
    if (holes && rate * 12 > ahead) ahead = rate * 12 < 8 * GB ? rate * 12 : 8 * GB, low = ahead * 3 / 4;
    if (exact) ahead = 64 * MB, low = 32 * MB;
    if (len >= max || (avail >= want + low && files >= FILES_LOW)) return len;
    uint64_t to = avail < want + low ? len + (want + ahead - avail) : len;
    if (files < FILES_LOW && to < len + 512 * MB) to = len + 512 * MB;
    to = (to + 16 * MB - 1) / (16 * MB) * (16 * MB);
    uint64_t over = to % FLEX;
    if (holes && !exact && files >= FILES_LOW && over && over <= 512 * MB && to - over > len && to - over - len + avail >= want + low) to -= over;
    return to < max ? to : max;
}

static int inside_of(const char *mount, uint64_t *used, uint64_t *avail, uint64_t *files) {
    struct statvfs v;
    if (statvfs(mount, &v)) return -1;
    *used = (uint64_t)(v.f_blocks - v.f_bfree) * v.f_frsize;
    *avail = (uint64_t)v.f_bavail * v.f_frsize;
    *files = v.f_favail;
    return 0;
}
static int holes_of(const char *file) { struct statfs s; return !statfs(file, &s) ? safedm_holes((unsigned long)s.f_type) : SAFE_WRITTEN; }
#ifndef SAFE_TEST
static
#endif
int (*safegrow_inside)(const char *mount, uint64_t *used, uint64_t *avail, uint64_t *files) = inside_of;
#ifndef SAFE_TEST
static
#endif
int (*safegrow_holes)(const char *file) = holes_of;

/* ---- the file ---- */

/* the safe's own, by the path the kernel has for it and checked by its number */
int safegrow_open_file(const SafeOpen *s) {
    struct stat st;
    int fd = s->file[0] ? open(s->file, O_RDWR | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC) : -1;
    if (fd < 0) return -1;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != getuid() || major(st.st_dev) != s->id.maj || minor(st.st_dev) != s->id.min || st.st_ino != s->id.ino) { close(fd); return -1; }
    return fd;
}

/* 0, or -errno. On the disk before root is asked: what is inside must never be larger than the file that a power cut leaves. On a disk without holes a little at a
 * time: each piece is written, seconds of it on a slow stick, and one that is to be closed for a sleep can't wait for it */
static void ask(Grow *x);
/* between two pieces: 1 it isn't made longer any more. And if little has been left inside meanwhile, root is asked now, so that who writes waits for the rest */
static int stopped(Grow *x, const SafeOpen *s, int kind) {
    uint64_t used, avail = UINT64_MAX, files;
    if (kind != SAFE_HOLES && safegrow_inside(s->mount, &used, &avail, &files)) avail = UINT64_MAX;
    pthread_mutex_lock(&mu);
    int r = x->holding || x->gone;
    if (!r && kind != SAFE_HOLES && avail < saferoom_grow_low(kind)) ask(x);
    pthread_mutex_unlock(&mu);
    return r;
}
static int lengthen(Grow *x, const SafeOpen *s, uint64_t to, int kind) {
    const uint64_t piece = (kind == SAFE_TAKEN ? 64 : 16) * MB;
    struct stat st;
    int fd = safegrow_open_file(s), e = 0;
    if (fd < 0) return -ESTALE;
    if (fstat(fd, &st)) e = -errno;
    for (uint64_t at = e ? 0 : (uint64_t)st.st_size; !e && at < s->off + to && !stopped(x, s, kind);) {
        at = kind == SAFE_HOLES || s->off + to - at < piece ? s->off + to : at + piece;
        if (ftruncate(fd, (off_t)at) || (kind != SAFE_HOLES && fdatasync(fd))) e = -errno;
    }
    if (!e && fsync(fd)) e = -errno;
    close(fd);
    return e;
}

/* on a disk without holes, how much longer it can be: what is left there but for what the computer still has to write (saferoom.h) */
static uint64_t below_room(const char *file) {
    uint64_t left, limit;
    return safewait_room(file, &left, &limit) || left <= limit ? 0 : left - limit;
}

/* ---- each one's thread ---- */

static Grow *of(const SafeId *id) { for (int i = 0; i < SAFE_OPEN_MAX * 2; i++) if (g[i].used && !g[i].gone && safedm_same(&g[i].s.id, id)) return &g[i]; return NULL; }
static void nap(int ms) {
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_nsec += (long)(ms % 1000) * 1000000;
    t.tv_sec += ms / 1000 + t.tv_nsec / 1000000000;
    t.tv_nsec %= 1000000000;
    pthread_cond_timedwait(&cv, &mu, &t);
}
static double clock_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }

/* with mu: root is asked (once at a time) and answers, or it takes too long. 1 it said how large it is now */
static void ask(Grow *x) { if (x->ask == A_NONE || x->ask == A_DONE) { x->ask = A_WANTED; x->ok = 0; wake(); } }
static int answer(Grow *x) {
    for (double end = clock_ms() + ASK_MS; x->ask != A_DONE && !x->gone && clock_ms() < end;) nap(1000);
    int ok = x->ask == A_DONE && x->ok;
    x->ask = A_NONE;
    return ok;
}

static void *follow(void *arg) {
    Grow *x = arg;
    uint64_t io = 0, was = 0;
    double again = 0, written = 0, at = 0;
    uint64_t before = 0, rate = 0, last = 0, most = UINT64_MAX - MB;
    double filled = -1e9;                                      /* when it last had something more in it */
    pthread_mutex_lock(&mu);
    while (!x->gone) {
        const SafeOpen s = x->s;
        const uint64_t len = x->len, want = x->want;
        const int stop = x->holding || clock_ms() < again;
        uint64_t used = 0, avail = 0, files = 0;
        pthread_mutex_unlock(&mu);
        int known = !stop && !safegrow_inside(s.mount, &used, &avail, &files);
        if (!safelist_io(&s, &io) && io != was) { was = io; written = clock_ms(); }
        if (known) {
            /* second by second; what it has kept up in the last two whole ones */
            const double t = clock_ms(), ms = t - at;
            if (used > most + MB) filled = t;
            most = used;
            if (!at) at = t, before = used;
            else if (ms >= 1000) {
                uint64_t r = used > before ? (uint64_t)((double)(used - before) * 1000 / ms) : 0;
                rate = r < last ? r : last;
                last = r; at = t; before = used;
            }
        }
        uint64_t to = known ? safegrow_target(len, s.max, used, avail, files, want, rate ? rate : clock_ms() - filled < 3000, x->kind, x->exact) : len, room = 0;
        if (to > len && x->kind != SAFE_HOLES && (room = below_room(s.file)) < to - len) to = len + room / (16 * MB) * (16 * MB);
        pthread_mutex_lock(&mu);
        if (known) {
            x->avail = avail;
            x->filling = last > 20 * MB || rate > 0;
            x->tight = avail < saferoom_grow_low(x->kind) && len < s.max;
            x->full = x->kind != SAFE_HOLES && len < s.max && to == len && room < 16 * MB && avail < want + 96 * MB;
            pthread_cond_broadcast(&cv);
        }
        if (known && to <= len && !x->ready) { x->ready = 1; pthread_cond_broadcast(&cv); }
        if (x->gone || x->holding || to <= len) { if (!x->gone) nap(clock_ms() - written < 2000 ? BUSY_MS : QUIET_MS); continue; }
        /* where it isn't at once, root is asked as soon as little is left (stopped), so that who writes waits; and again when it is done */
        x->longer = 1;
        pthread_mutex_unlock(&mu);
        int e = lengthen(x, &s, to, x->kind);
        pthread_mutex_lock(&mu);
        x->longer = 0;
        pthread_cond_broadcast(&cv);
        if (x->ask != A_NONE) answer(x);
        int ok = 0;
        if (!e && !x->gone && !x->holding) { ask(x); ok = answer(x); }
        if (e) { fprintf(stderr, "safes: one couldn't be made longer: %s\n", strerror(-e)); if (e == -ENOSPC || e == -EFBIG) x->full = 1; }
        if (!ok && !x->gone) again = clock_ms() + (e ? 5000 : 300);
        pthread_cond_broadcast(&cv);
    }
    x->used = 0;
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
    return NULL;
}

/* ---- */

void safegrow_start(void (*fn)(void)) { wake = fn; safegrow_look(); }

void safegrow_hurry(int *hurry) {
    pthread_mutex_lock(&mu);
    *hurry = 1;
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
}

void safegrow_opened(const SafeId *id, const int *hurry) {
    safegrow_look();
    pthread_mutex_lock(&mu);
    Grow *x = of(id);
    for (double end = clock_ms() + 2000; x && x->used && !x->gone && !x->holding && !x->ready && !*hurry && clock_ms() < end;) nap(100);
    pthread_mutex_unlock(&mu);
}

void safegrow_look(void) {
    if (!wake) return;
    SafeOpen *l = malloc(sizeof *l * SAFE_OPEN_MAX * 2);
    int n = l ? safelist(l, SAFE_OPEN_MAX * 2) : 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; l && i < SAFE_OPEN_MAX * 2; i++) {
        int k = 0;
        if (!g[i].used || g[i].gone) continue;
        while (k < n && !(l[k].mount[0] && safedm_same(&l[k].id, &g[i].s.id))) k++;
        if (k == n) g[i].gone = 1; else g[i].s = l[k];          /* (where its file is now) */
    }
    for (int i = 0; i < n; i++) {
        if (!l[i].grows || l[i].readonly || !l[i].mount[0] || !l[i].file[0] || !l[i].max || of(&l[i].id)) continue;
        int k = 0;
        while (k < SAFE_OPEN_MAX * 2 && g[k].used) k++;
        struct stat st;
        if (k == SAFE_OPEN_MAX * 2 || stat(l[i].file, &st) || (uint64_t)st.st_size <= l[i].off) continue;
        g[k] = (Grow){ .used = 1, .s = l[i], .fs = 0.98 };
        g[k].len = ((uint64_t)st.st_size - l[i].off) / SAFE_SECTOR_SIZE * SAFE_SECTOR_SIZE;
        if (g[k].len > l[i].max) g[k].len = l[i].max;
        g[k].kind = safegrow_holes(l[i].file);
        pthread_t t;
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
        pthread_attr_setstacksize(&a, 256 * 1024);
        if (pthread_create(&t, &a, follow, &g[k])) g[k].used = 0;
        pthread_attr_destroy(&a);
    }
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
    free(l);
}

void safegrow_tick(void) {
    pthread_mutex_lock(&mu);
    for (int i = 0; i < SAFE_OPEN_MAX * 2; i++) {
        Grow *x = &g[i];
        char a[80];
        if (!x->used || x->ask != A_WANTED) continue;
        int n = snprintf(a, sizeof a, "%u.%u.%llu", x->s.id.maj, x->s.id.min, (unsigned long long)x->s.id.ino);
        x->req = admin_send("safe-grow", a, (size_t)n);
        x->ask = x->req > 0 ? A_SENT : A_DONE;
    }
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
}

int safegrow_reply(int id, const char *kind, const char *text) {
    int mine = 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; id > 0 && i < SAFE_OPEN_MAX * 2 && !mine; i++) {
        Grow *x = &g[i];
        if (!x->used || x->req != id) continue;
        mine = 1;
        const int ok = !strcmp(kind, "OK");
        if (!ok && strcmp(kind, "ERR")) break;                   /* LOG frozen: who writes waits */
        uint64_t n;
        const char *e = ok ? safedm_num(text, SAFE_GROW_MAX, &n) : NULL;
        x->req = 0;
        x->ask = A_DONE;
        x->ok = e && !*e && n >= x->len && n <= x->s.max;
        if (x->ok) x->len = n;
        else if (strcmp(text, "safe.in-use") && strcmp(text, "safe.missing")) fprintf(stderr, "safes: root didn't make one larger: %s\n", text);
        pthread_cond_broadcast(&cv);
    }
    pthread_mutex_unlock(&mu);
    return mine;
}

/* ---- any thread ---- */

static Grow *with(const char *real) {
    for (int i = 0; real && i < SAFE_OPEN_MAX * 2; i++) {
        size_t l = g[i].used && !g[i].gone ? strlen(g[i].s.mount) : 0;
        if (l && !strncmp(real, g[i].s.mount, l) && (!real[l] || real[l] == '/')) return &g[i];
    }
    return NULL;
}

double safegrow_more(const char *real) {
    pthread_mutex_lock(&mu);
    const Grow *x = with(real);
    double r = x && x->s.max > x->len ? (double)(x->s.max - x->len) * x->fs : 0;
    pthread_mutex_unlock(&mu);
    return r;
}

void safegrow_room(const char *real, uint64_t n) {
    pthread_mutex_lock(&mu);
    Grow *x = with(real);
    const uint64_t most = x ? x->s.max : 0;
    if (x && n > 32 * MB && n < most) {
        if (n > x->want) x->want = n;
        x->waiting++;
        pthread_cond_broadcast(&cv);
        /* until there is room for it, or there can't be: then writing it says so */
        for (double end = clock_ms() + ASK_MS; x->used && !x->gone && !x->holding && !x->full && x->len < most && x->avail < n && clock_ms() < end;) nap(200);
        if (!--x->waiting) x->want = 0;
    }
    pthread_mutex_unlock(&mu);
}

void safegrow_exact(const SafeId *id) {
    pthread_mutex_lock(&mu);
    Grow *x = of(id);
    if (x) x->exact = 1;
    pthread_mutex_unlock(&mu);
}

int safegrow_solid(const SafeId *id, int *tight) {
    pthread_mutex_lock(&mu);
    const Grow *x = of(id);
    int r = x && x->kind != SAFE_HOLES;
    if (tight) *tight = r && x->tight;
    pthread_mutex_unlock(&mu);
    return r;
}

/* ---- closing ---- */

void safegrow_hold(const SafeId *id) {
    pthread_mutex_lock(&mu);
    Grow *x = of(id);
    if (x) {
        x->holding = 1;
        pthread_cond_broadcast(&cv);
        while (x->used && !x->gone && x->longer) nap(200);       /* what is being written can't be stopped, and the file has to stay as it is from here on */
    }
    pthread_mutex_unlock(&mu);
}
void safegrow_go(const SafeId *id) {
    pthread_mutex_lock(&mu);
    Grow *x = of(id);
    if (x) x->holding = 0;
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
}

uint64_t safegrow_cut_at(const SafeOpen *s) {
    struct stat st, f;
    uint64_t used = 0, end = 0, cut = 0;
    pthread_mutex_lock(&mu);
    const Grow *x = of(&s->id);
    const int filling = x && x->filling;                       /* somebody is still at it: writing what is pending would have no end, and it won't close */
    pthread_mutex_unlock(&mu);
    /* not on exFAT or FAT32: without a journal, a file that is being made shorter when the power goes can be lost whole. Make It Smaller is for those */
    if (!SAFE_CUT_ON || filling || safegrow_holes(s->file) != SAFE_HOLES || !s->grows || s->readonly || !s->mount[0] || safewait_is(s->mount)) return 0;
    int top = open(s->mount, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC), fd = safegrow_open_file(s);
    /* what is still in memory has no place yet */
    if (top >= 0 && fd >= 0 && !fstat(top, &st) && major(st.st_dev) == s->maj && minor(st.st_dev) == s->min && !fstat(fd, &f) && (uint64_t)f.st_size > s->off &&
        !syncfs(top) && !safemap_end(top, &used, &end)) {
        /* (a little is left) */
        cut = (end + 4 * MB + SAFE_SECTOR_SIZE - 1) / SAFE_SECTOR_SIZE * SAFE_SECTOR_SIZE;
        uint64_t have = (uint64_t)f.st_size - s->off;
        if (have > s->max) have = s->max;
        /* and resize2fs goes no lower than what is used in all, the tables of the groups that would go too */
        struct statvfs v;
        if (fstatvfs(top, &v) || v.f_files - v.f_ffree > CUT_FILES) cut = have;
        else {
            uint64_t all = have - ((uint64_t)v.f_bfree * v.f_frsize < have ? (uint64_t)v.f_bfree * v.f_frsize : have), least = (all + all / 32 + 32 * MB) / SAFE_SECTOR_SIZE * SAFE_SECTOR_SIZE;
            if (cut < least) cut = least;
        }
        if (cut + SAFE_CUT_LEAST > have) cut = 0;
    }
    if (fd >= 0) close(fd);
    if (top >= 0) close(top);
    return cut;
}

/* it is closed, and root said that its file system ends there and that this is on the disk */
int safegrow_cut(const SafeOpen *s, int fd, uint64_t bytes) {
    struct stat st;
    if (fd < 0 || !bytes || safelist_find(&s->id, NULL) || fstat(fd, &st) || (uint64_t)st.st_size <= s->off + bytes) return -1;
    return ftruncate(fd, (off_t)(s->off + bytes)) || fsync(fd) ? -1 : 0;
}
