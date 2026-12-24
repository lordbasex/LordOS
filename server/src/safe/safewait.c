/* safewait.c — see safewait.h. lord-server looks and asks; what is frozen, and until when, is root's (disk/safe_room.c), which looks at
 * the disk again itself. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "safewait.h"
#include "safegrow.h"
#include "../admin.h"
#include "../disk/saferoom.h"

#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#define LOW_BYTES (2048.0 * 1024 * 1024)
#define LOW_AGAIN (3072.0 * 1024 * 1024)
#define LOOK_MIN 1000.0                 /* stage 0: 0.1 to 1 s was the same */
#define LOOK_MAX 10000.0
#define LOOK_TAKEN 100.0                /* it is being made longer, which has the same lock for a moment: a fast copy fills what is left in seconds */
#define FASTEST 2e6                     /* bytes a millisecond: faster than the cipher writes */
#define AFTER_SLEEP 6000.0              /* on a clock that stops while it sleeps: longer than logind waits for us */

enum { FREE, ASKED, WAITING };
typedef struct { SafeOpen s; int used, state, req, low; double again; } Wait;
static Wait w[SAFE_OPEN_MAX * 2];
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;       /* w's used, state and s.mount, for safewait_is */
static void (*tell)(const char *what, const SafeOpen *s, double left);
static double look_at, not_before;
static int ending;
static int thaws[SAFE_OPEN_MAX * 4], nthaws;         /* what was asked with no answer to wait for */

static int room_of(const char *file, uint64_t *left, uint64_t *limit) {
    char mem[4096];
    struct statvfs v;
    int fd = open("/proc/meminfo", O_RDONLY | O_CLOEXEC);
    ssize_t r = fd >= 0 ? read(fd, mem, sizeof mem - 1) : 0;
    if (fd >= 0) close(fd);
    mem[r > 0 ? r : 0] = 0;
    if ((safelist_remote && safelist_remote(file)) || statvfs(file, &v)) return -1;
    *left = (uint64_t)v.f_bavail * v.f_frsize;
    *limit = saferoom_limit(mem);
    return 0;
}
int (*safewait_room)(const char *file, uint64_t *left, uint64_t *limit) = room_of;

static double clock_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }

void safewait_start(void (*fn)(const char *what, const SafeOpen *s, double left)) { tell = fn; look_at = 0; }
void safewait_look(void) { look_at = 0; }

static void state(Wait *x, int st) { pthread_mutex_lock(&mu); x->state = st; pthread_mutex_unlock(&mu); }

static int ask(Wait *x, const char *action) {
    char a[80];
    int n = snprintf(a, sizeof a, "%u.%u.%llu", x->s.id.maj, x->s.id.min, (unsigned long long)x->s.id.ino);
    return admin_send(action, a, (size_t)n);
}

static void thaw(Wait *x) {
    int id = ask(x, "safe-thaw");
    if (id > 0 && nthaws < (int)(sizeof thaws / sizeof *thaws)) thaws[nthaws++] = id;
}

void safewait_tick(double now, int closing) {
    static SafeOpen l[SAFE_OPEN_MAX * 2];
    if (!tell || ending || now < look_at) return;
    int n = safelist(l, SAFE_OPEN_MAX * 2), have = 0;
    double next = LOOK_MAX, soon = 1e300;
    pthread_mutex_lock(&mu);
    for (int k = 0; k < SAFE_OPEN_MAX * 2; k++) {               /* closed meanwhile */
        int i = 0;
        while (w[k].used && i < n && !(l[i].mount[0] && safedm_same(&l[i].id, &w[k].s.id))) i++;
        if (w[k].used && i == n && !w[k].req) w[k].used = w[k].state = 0;
    }
    for (int i = 0; i < n; i++) {
        if (!l[i].mount[0] || !l[i].file[0]) continue;
        int k = 0, to = -1;
        for (; k < SAFE_OPEN_MAX * 2 && !(w[k].used && safedm_same(&w[k].s.id, &l[i].id)); k++) if (!w[k].used && to < 0) to = k;
        if (k == SAFE_OPEN_MAX * 2) { if (to < 0) continue; k = to; memset(&w[k], 0, sizeof w[k]); }
        w[k].used = 1;
        w[k].s = l[i];
    }
    pthread_mutex_unlock(&mu);
    for (int k = 0; k < SAFE_OPEN_MAX * 2; k++) {
        Wait *x = &w[k];
        uint64_t left, limit;
        if (!x->used) continue;
        have++;
        if (safewait_room(x->s.file, &left, &limit)) continue;
        double room = (double)left - (double)limit, d = room / FASTEST;
        if (d < next) next = d;
        if ((double)left >= LOW_AGAIN) x->low = 0;
        /* one that grows on a disk without holes has its space already: it waits only when it needs more, and there isn't */
        int tight = 0;
        if (room < 0 && !(safegrow_solid(&x->s.id, &tight) && !tight)) {
            if (x->state == FREE && now < x->again && x->again < soon) soon = x->again;
            if (x->state != FREE || now < x->again || now < not_before || closing) continue;
            /* nothing of ours writes there from before root is asked */
            state(x, ASKED);
            x->req = ask(x, "safe-freeze");
            if (x->req <= 0) { x->req = 0; x->again = now + 5000; state(x, FREE); }
            x->low = 1;                                         /* what follows says more */
        } else if (room >= 0 && (double)left < LOW_BYTES && !x->low) { x->low = 1; tell("low", &x->s, (double)left); }
    }
    look_at = have ? now + (next < LOOK_MIN ? LOOK_MIN : next) : 1e300;
    if (soon < look_at) look_at = soon;
}

double safewait_timeout(double now) { return !tell || ending || look_at > 1e200 ? -1 : look_at > now ? look_at - now : 0; }

int safewait_reply(int id, const char *kind, const char *text) {
    for (int i = 0; id > 0 && i < nthaws; i++) if (thaws[i] == id) { if (!strcmp(kind, "OK") || !strcmp(kind, "ERR")) thaws[i] = thaws[--nthaws]; return 1; }
    for (int k = 0; id > 0 && k < SAFE_OPEN_MAX * 2; k++) {
        Wait *x = &w[k];
        if (!x->used || x->req != id) continue;
        if (!strcmp(kind, "LOG")) {
            if (!strcmp(text, "frozen") && x->state == ASKED) {
                state(x, WAITING);
                fprintf(stderr, "safes: one waits: its disk is about to fill\n");
                tell("waiting", &x->s, 0);
                if (ending || clock_ms() < not_before) thaw(x);       /* it was on its way when all were let go */
            }
            return 1;
        }
        if (strcmp(kind, "OK") && strcmp(kind, "ERR")) return 1;
        int was = x->state;
        x->req = 0;
        look_at = 0;
        state(x, FREE);
        if (!strcmp(kind, "ERR")) {
            /* its keeper ended without thawing it: killed. Whoever asks thaws it */
            if (was == WAITING) {
                fprintf(stderr, "safes: the one that waited lost who kept it so\n");
                x->req = ask(x, "safe-thaw");
                if (x->req > 0) state(x, ASKED); else x->req = 0;
            }
            else if (strcmp(text, "safe.in-use")) fprintf(stderr, "safes: root didn't stop one with its disk about to fill: %s\n", text);
            x->again = clock_ms() + (strcmp(text, "safe.in-use") ? 5000 : LOOK_TAKEN);
        } else if (was == WAITING) {
            fprintf(stderr, "safes: the one that waited goes on: %s\n", text);
            if (!strcmp(text, "room")) tell("goes", &x->s, 0);
        }
        return 1;
    }
    return 0;
}

void safewait_let_go(int end) {
    if (!tell) return;
    if (end) ending = 1;
    not_before = clock_ms() + AFTER_SLEEP;
    look_at = 0;
    for (int k = 0; k < SAFE_OPEN_MAX * 2; k++) if (w[k].used && w[k].state != FREE) thaw(&w[k]);
}

int safewait_busy(void) { int n = 0; for (int k = 0; k < SAFE_OPEN_MAX * 2; k++) n += w[k].used && w[k].state != FREE; return n; }

int safewait_is(const char *real) {
    int hit = 0;
    pthread_mutex_lock(&mu);
    for (int k = 0; k < SAFE_OPEN_MAX * 2 && !hit; k++) {
        size_t l = w[k].used && w[k].state != FREE ? strlen(w[k].s.mount) : 0;
        hit = l && !strncmp(real, w[k].s.mount, l) && (!real[l] || real[l] == '/');
    }
    pthread_mutex_unlock(&mu);
    return hit;
}
