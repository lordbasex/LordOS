/* safegrow.c — see safegrow.h. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "safegrow.h"
#include "safewait.h"
#include "../admin.h"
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
#define QUIET_MS 50                     /* (the first quarter of a second of a fast copy is three hundred megabytes) */
#define FILES_LOW 4096                  /* thousands of small files fill its list of files before its space */
#define PIECE_FIRST (256ull << 20)
#define FIRST_MS 2500                   /* less than what closing waits for a save (safe.c CLOSE_WAIT_MS) */
#define LOOK_MS 20                      /* and while its file is being made longer */
#define ASK_MS 300000                   /* root waits two minutes at most for a longer file, and before that for what was written to be on a slow stick */

enum { A_NONE, A_WANTED, A_SENT, A_DONE };
typedef struct {
    int used, gone, holding, longer;    /* holding: it is being closed; longer: its file is being made longer now */
    int ask, req, ok;                   /* what root was asked */
    int ready;                          /* looked at once, and with room ahead if there can be */
    int exact;
    int pauses; double paused, longest, flushed, since;     /* how often and how long who writes waited for it, in ms; since: it waits now */
    int unlimited;                                 /* on a stick, and the kernel didn't take the limit on what waits to be written: to be said */
    int grown, broken;                             /* broken: 1 the disk below has errors, or isn't there any more; 2 and it was said */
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

/* the most it keeps free while what is inside is little. Only the measurements change it (tests/safe_e2e.c) */
uint64_t safegrow_floor = 768 * MB, safegrow_little = 64 * MB;     /* little: root is asked before its file is long enough. More, and who writes waits for the rest of every step */
uint64_t safegrow_target(uint64_t len, uint64_t max, uint64_t used, uint64_t avail, uint64_t files, uint64_t want, uint64_t rush, int kind, int exact) {
    /* Room ahead. What is there when it closes stays in its file, so it is what is needed and no more: a little, and while it is being filled what goes in before anybody notices (rush).
     * While it grows who writes waits, so nothing is needed for that. On a disk without holes a little at a time, because each step is written there. Never more than an eighth of what is
     * inside, or safegrow_floor while that is less, or 2 GB */
    const uint64_t most = used / 8 < safegrow_floor ? safegrow_floor : used / 8 < 2 * GB ? used / 8 : 2 * GB;
    uint64_t low = 128 * MB + rush, ahead = 2 * low + 64 * MB;
    if (kind != SAFE_HOLES) low = low < 192 * MB ? 192 * MB : low, ahead = low + 64 * MB;      /* sooner and in smaller steps: who writes catches up with a long one, and waits for the rest of it */
    if (ahead > most) ahead = most, low = most / 4 * 3 < low ? most / 4 * 3 : low;
    if (exact) ahead = kind == SAFE_HOLES ? 64 * MB : 192 * MB, low = kind == SAFE_HOLES ? 32 * MB : 96 * MB;
    if (len >= max || (avail >= want + low && files >= FILES_LOW)) return len;
    uint64_t to = avail < want + low ? len + (want + ahead - avail) : len;
    if (files < FILES_LOW && to < len + 512 * MB) to = len + 512 * MB;
    to = (to + 16 * MB - 1) / (16 * MB) * (16 * MB);
    return to < max ? to : max;
}

static int inside_of(const char *mount, uint64_t *used, uint64_t *avail, uint64_t *files) {
    struct statvfs v;
    if (safelist_room(mount, &v)) return -1;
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
/* did the kernel take root's limit (disk/safe_admin.c less_waiting)? Older than 6.2 it doesn't have it, and then who writes gets ahead of a stick */
static int limited_of(unsigned maj, unsigned min) {
    char p[64], c = 0;
    snprintf(p, sizeof p, "/sys/class/bdi/%u:%u/strict_limit", maj, min);
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd >= 0) { if (read(fd, &c, 1) != 1) c = 0; close(fd); }
    return c == '1';
}
#ifndef SAFE_TEST
static
#endif
int (*safegrow_limited)(unsigned maj, unsigned min) = limited_of;

/* ---- the file ---- */

/* the safe's own, by the path the kernel has for it and checked by its number */
#ifdef SAFE_TEST
int safegrow_slow;                          /* as if it took this long, in ms, to say that what is new is on it */
int safegrow_fails, safegrow_fails_late;     /* as if the disk that holds it had errors: opening its file, or making it longer, ends with this errno */
#endif
int safegrow_open_file(const SafeOpen *s) {
    struct stat st;
#ifdef SAFE_TEST
    if (safegrow_fails) { errno = safegrow_fails; return -1; }
#endif
    int fd = s->file[0] ? open(s->file, O_RDWR | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC) : -1;
    if (fd < 0) return -1;
    errno = ESTALE;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != getuid() || major(st.st_dev) != s->id.maj || minor(st.st_dev) != s->id.min || st.st_ino != s->id.ino) { close(fd); return -1; }
    return fd;
}

/* the disk that holds it has errors: the kernel made it read-only, or it isn't there any more (a stick that was pulled out) */
static int disk_errors(int e) { return e == EROFS || e == EIO || e == ENODEV || e == ENXIO; }

/* 0, or -errno. On the disk before root is asked: what is inside must never be larger than the file that a power cut leaves. On a disk without holes a little at a
 * time: each piece is written, seconds of it on a slow stick, and one that is to be closed for a sleep can't wait for it */
/* between two pieces: 1 it isn't made longer any more */
static int stopped(Grow *x) {
    pthread_mutex_lock(&mu);
    int r = x->holding || x->gone;
    pthread_mutex_unlock(&mu);
    return r;
}
static int lengthen(Grow *x, const SafeOpen *s, uint64_t to, int kind) {
    const uint64_t piece = 16 * MB;
    struct stat st;
    int fd = safegrow_open_file(s), e = 0;
    if (fd < 0) return disk_errors(errno) ? -errno : -ESTALE;
    /* root sees by this lock that there is more to come (disk/safe_grow.c g_longer). It goes with the descriptor */
    struct flock l = { .l_type = F_WRLCK, .l_whence = SEEK_SET };
    fcntl(fd, F_OFD_SETLK, &l);
    if (fstat(fd, &st)) e = -errno;
#ifdef SAFE_TEST
    if (safegrow_fails_late) e = -safegrow_fails_late;
#endif
    for (uint64_t at = e ? 0 : (uint64_t)st.st_size; !e && at < s->off + to && !stopped(x);) {
        at = kind == SAFE_HOLES || s->off + to - at < piece ? s->off + to : at + piece;
        if (ftruncate(fd, (off_t)at)) e = -errno;
        /* exFAT and NTFS take the space at once and write nothing: they keep how far the file has been written, and fill what is before with zeros when something is written farther on. The
         * file system inside puts its tables far on as it grows, so that was done there, a minute and a half on a slow stick, and who wrote had the room filled meanwhile. It is done here,
         * where they can wait for it: the last byte of what is new, where nothing of anybody's can be */
        if (!e && kind == SAFE_TAKEN && pwrite(fd, "", 1, (off_t)at - 1) != 1) e = errno ? -errno : -EIO;
        if (!e && kind != SAFE_HOLES && fdatasync(fd)) e = -errno;
    }
#ifdef SAFE_TEST
    if (safegrow_slow) usleep((useconds_t)safegrow_slow * 1000);
#endif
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
/* in a thread of its own: it waits for a disk, and whoever looks at the room inside must not */
typedef struct { Grow *x; const SafeOpen *s; uint64_t to; int kind, e, done; } Longer;
static void *longer(void *arg) {
    Longer *l = arg;
    int e = lengthen(l->x, l->s, l->to, l->kind);
    pthread_mutex_lock(&mu);
    l->e = e; l->done = 1;
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
    return NULL;
}
static int low_below;                                          /* the disk below one that is being filled is about to fill: safewait.c looks at once */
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
    uint64_t before = 0, rate = 0, last = 0, most = UINT64_MAX - 4 * MB, burst = 0;
    double looked = 0, warned = 0;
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
            if (used > most + 4 * MB && looked > 0 && t - looked >= 10) { uint64_t b = (uint64_t)((double)(used - most) * 1000 / (t - looked)); filled = t; if (b < 4 * GB && b > burst) burst = b; }
            most = used; looked = t;
            if (!at) at = t, before = used;
            else if (ms >= 1000) {
                uint64_t r = used > before ? (uint64_t)((double)(used - before) * 1000 / ms) : 0;
                rate = r < last ? r : last;
                last = r; at = t; before = used;
            }
        }
        /* how much goes in before root is asked and has it wait: three tenths of a second. It has only begun: as if it were the first second */
        const double now = clock_ms();
        if (now - filled > 5000) burst = 0;
        const uint64_t speed = rate > burst ? rate : burst, rush = speed && now - filled < 5000 ? speed * 3 / 10 : 0;
        uint64_t to = known ? safegrow_target(len, s.max, used, avail, files, want, rush, x->kind, x->exact) : len, room = 0;
        if (to > len && x->kind != SAFE_HOLES && (room = below_room(s.file)) < to - len) to = len + room / (16 * MB) * (16 * MB);
        /* a file with holes takes nothing by being longer, but what is written in it does. With its disk about to fill who writes has to wait for that (safewait.c), and it isn't made
         * longer meanwhile: both need the same lock */
        if (known && x->kind == SAFE_HOLES && (to > len || now - filled < 5000) && !below_room(s.file)) {
            to = len;
            /* and it is looked at now: once a second is too late for a fast copy, which fills what is left inside in less, and is told that there is no space */
            if (now - warned >= 100) { warned = now; __atomic_store_n(&low_below, 1, __ATOMIC_RELEASE); wake(); }
        }
        pthread_mutex_lock(&mu);
        if (known) {
            x->avail = avail;
            x->tight = avail < saferoom_grow_low() && len < s.max;
            x->full = x->kind != SAFE_HOLES && len < s.max && to == len && room < 16 * MB && avail < want + 96 * MB;
            pthread_cond_broadcast(&cv);
        }
        if (known && to <= len && !x->ready) { x->ready = 1; pthread_cond_broadcast(&cv); }
        if (x->gone || x->holding || to <= len) { if (!x->gone) nap(clock_ms() - written < 2000 ? BUSY_MS : QUIET_MS); continue; }
        /* where it isn't at once, root is asked as soon as little is left (stopped), so that who writes waits; and again when it is done */
        x->longer = 1;
        Longer l = { x, &s, to, x->kind, 0, 0 };
        pthread_t th;
        if (pthread_create(&th, NULL, longer, &l)) l.e = -EAGAIN, l.done = 1;
        else {
            while (!l.done) {
                nap(LOOK_MS);
                if (l.done || x->gone || x->holding || x->ask == A_WANTED || x->ask == A_SENT) continue;
                pthread_mutex_unlock(&mu);
                const int little = !safegrow_inside(s.mount, &used, &avail, &files) && avail < safegrow_little;
                pthread_mutex_lock(&mu);
                if (little && !l.done && !x->gone && !x->holding && x->len < to) ask(x);       /* (else root has taken all of it, and only the disk is awaited) */
            }
            pthread_mutex_unlock(&mu);
            pthread_join(th, NULL);
            pthread_mutex_lock(&mu);
        }
        const int e = l.e;
        x->longer = 0;
        pthread_cond_broadcast(&cv);
        int ok = x->ask != A_NONE && answer(x) && x->len >= to;
        if (!ok && !e && !x->gone && !x->holding) { ask(x); ok = answer(x); }
        if (ok) x->grown++;
        if (e) {
            fprintf(stderr, "safes: one couldn't be made longer: %s\n", strerror(-e));
            if (e == -ENOSPC || e == -EFBIG || disk_errors(-e)) x->full = 1;       /* nobody waits for room that can't be */
            if (disk_errors(-e) && !x->broken) { x->broken = 1; wake(); }
        }
        else if (ok) x->broken = 0;
        if (!ok && !x->gone) again = clock_ms() + (e ? 5000 : 300);
        pthread_cond_broadcast(&cv);
    }
    if (x->grown) fprintf(stderr, "safes: it grew %d times, and who wrote waited %d times for it: %.0f ms, the longest %.0f (writing down what they had written, up to %.0f). %.0f MB free at its end\n", x->grown, x->pauses, x->paused, x->longest, x->flushed, (double)x->avail / (double)MB);
    x->used = 0;
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
    return NULL;
}

/* ---- */

static void (*tell)(const char *what, const SafeOpen *s, double left);
void safegrow_start(void (*fn)(void), void (*say)(const char *, const SafeOpen *, double)) { wake = fn; tell = say; safegrow_look(); }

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
    int said = 0;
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
        g[k].unlimited = g[k].kind != SAFE_HOLES && !safegrow_limited(l[i].maj, l[i].min);
        said |= g[k].unlimited;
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
    if (said) wake();
}

void safegrow_tick(void) {
    if (__atomic_exchange_n(&low_below, 0, __ATOMIC_ACQ_REL)) safewait_look();
    static SafeOpen bad[SAFE_OPEN_MAX * 4];
    static const char *what[SAFE_OPEN_MAX * 4];
    int nbad = 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < SAFE_OPEN_MAX * 2; i++) if (g[i].used && !g[i].gone && g[i].broken == 1) { g[i].broken = 2; what[nbad] = "broken"; bad[nbad++] = g[i].s; }
    for (int i = 0; i < SAFE_OPEN_MAX * 2; i++) if (g[i].used && !g[i].gone && g[i].unlimited) { g[i].unlimited = 0; what[nbad] = "nolimit"; bad[nbad++] = g[i].s; }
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
    for (int i = 0; tell && i < nbad; i++) tell(what[i], &bad[i], 0);
}

int safegrow_reply(int id, const char *kind, const char *text) {
    int mine = 0;
    const char *what = NULL;
    SafeOpen about;
    pthread_mutex_lock(&mu);
    for (int i = 0; id > 0 && i < SAFE_OPEN_MAX * 2 && !mine; i++) {
        Grow *x = &g[i];
        if (!x->used || x->req != id) continue;
        mine = 1;
        const int ok = !strcmp(kind, "OK");
        if (!ok && strcmp(kind, "ERR")) {                         /* LOG: frozen, who writes waits; thawed */
            const double t = clock_ms();
            if (!strcmp(text, "freezing")) { x->since = t; x->pauses++; what = "growing"; about = x->s; }
            else if (!strcmp(text, "frozen")) { if (x->since > 0 && t - x->since > x->flushed) x->flushed = t - x->since; }
            else if (!strcmp(text, "thawed") && x->since > 0) { const double ms = t - x->since; x->paused += ms; if (ms > x->longest) x->longest = ms; x->since = 0; what = "grown"; about = x->s; }
            break;
        }
        uint64_t n;
        const char *e = ok ? safedm_num(text, SAFE_GROW_MAX, &n) : NULL;
        x->req = 0;
        if (x->since > 0) { x->since = 0; what = "grown"; about = x->s; }        /* it ended without saying so */
        x->ask = A_DONE;
        x->ok = e && !*e && n >= x->len && n <= x->s.max;
        if (x->ok) x->len = n;
        else if (strcmp(text, "safe.in-use") && strcmp(text, "safe.missing")) fprintf(stderr, "safes: root didn't make one larger: %s\n", text);
        pthread_cond_broadcast(&cv);
    }
    pthread_mutex_unlock(&mu);
    if (what && tell) tell(what, &about, 0);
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

int safegrow_broken(const char *real) {
    pthread_mutex_lock(&mu);
    const Grow *x = with(real);
    int r = x && x->broken;
    pthread_mutex_unlock(&mu);
    return r;
}

int safegrow_waits(const char *real) {
    pthread_mutex_lock(&mu);
    const Grow *x = with(real);
    int r = x && (x->ask == A_WANTED || x->ask == A_SENT);     /* from before root is asked: it freezes on its own time */
    pthread_mutex_unlock(&mu);
    return r;
}

double safegrow_more(const char *real) {
    pthread_mutex_lock(&mu);
    const Grow *x = with(real);
    double r = x && !x->broken && x->s.max > x->len ? (double)(x->s.max - x->len) * x->fs : 0;
    pthread_mutex_unlock(&mu);
    return r;
}

void safegrow_room(const char *real, uint64_t n, int (*stop)(const void *), const void *ud) {
    pthread_mutex_lock(&mu);
    Grow *x = with(real);
    const uint64_t most = x ? x->s.max : 0;
    /* a small one goes in what it always has free. But one that was open and full when this session began has nothing free until it is looked at and grows */
    for (double end = clock_ms() + FIRST_MS; x && n <= 32 * MB && x->used && !x->gone && !x->holding && !x->ready && !x->full && x->avail < n && clock_ms() < end && !(stop && stop(ud));) nap(100);
    /* without holes all of it would be written first, minutes on a stick with nothing to show for it: a piece, and the rest as it is filled */
    if (x && x->kind != SAFE_HOLES && n > PIECE_FIRST) n = PIECE_FIRST;
    if (x && n > 32 * MB && n < most) {
        if (n > x->want) x->want = n;
        x->waiting++;
        pthread_cond_broadcast(&cv);
        /* until there is room for it, or there can't be: then writing it says so */
        for (double end = clock_ms() + ASK_MS; x->used && !x->gone && !x->holding && !x->full && x->len < most && x->avail < n && clock_ms() < end && !(stop && stop(ud));) nap(100);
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
