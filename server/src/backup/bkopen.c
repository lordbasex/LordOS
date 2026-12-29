/* bkopen.c — the key sets of encrypted backups in lord-server (see bkopen.h). */
#include "bkopen.h"
#include "age.h"
#include "crypt.h"
#include "../sec/json.h"
#include "../vault/fidodev.h"
#include "../vault/vclient.h"

#include <monocypher.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define KEYS_MAX   256                  /* vault/bkset.h BKS_PAIRS */
#define ASK_MS     240000               /* the person looks for the key, and touches it three times */
#define INSERT_S   60.0
#define LOOK_NS    400000000L
#define TEXT_MAX   1100                 /* bytes of something that is typed */

/* locked memory, out of a dump and of the swap where the system lets it. The size goes in front */
static void *locked(size_t n) {
    size_t all = (n + 64 + 4095) & ~(size_t)4095;
    uint8_t *p = mmap(NULL, all, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) return NULL;
    if (mlock(p, all)) { /* the limit was reached: as with safes' and Machines' */ }
    madvise(p, all, MADV_DONTDUMP);
    memcpy(p, &all, sizeof all);
    return p + 64;
}
static void unlocked(void *v) {
    if (!v) return;
    uint8_t *p = (uint8_t *)v - 64;
    size_t all;
    memcpy(&all, p, sizeof all);
    explicit_bzero(p, all);
    munmap(p, all);
}

typedef struct { volatile int stop; int refs, looks, n; unsigned untold; double until; uint8_t k[KEYS_MAX][32]; } Keys;
typedef struct { int used, mine; char hex[33]; BkfMine m; Keys *keys; } Set;          /* neither mine nor open: one that waits (Op.wait) */
typedef struct { BkoUse u; Keys *keys; int look; uint8_t seed[32], signers[BKF_SIGNERS][32]; } Use;

/* what was typed, in locked memory */
typedef struct { char proof_password[TEXT_MAX], proof_pin[TEXT_MAX], proof_recovery[TEXT_MAX], password[TEXT_MAX], pin[TEXT_MAX]; char req[BKF_MAX * 2 + TEXT_MAX * 14 + BKF_SIGNERS * (BKF_NAME * 6 + 100)]; } Typed;
typedef struct Op {
    int id, what, with_key, terminal, lost, replaced;
    unsigned locks;
    char change[12], mode[12], proof[12], set[33], folder[4096], key_name[BKF_NAME], way[33], out[BKF_WAYS * 33 + 1], seen[65];
    Typed *t;
    /* with mu */
    int cancelled, saving, want, finding, used_n;
    char used[4][sizeof ((FidoDev *)0)->path], last[sizeof ((FidoDev *)0)->path], ours[8][sizeof ((FidoDev *)0)->path];
    int ours_n;                         /* the ones the set has: the new one is another */
    const char *st;
    char code[48];
    int left;
    char at[33];                        /* the way that code is about */
    char where[4096], there[BKF_WAYS * 40 + 100];           /* CHANGE, "changed": the folder of a disk with what another computer changed, and what it says it opens with */
    char recovery[48], done_set[33];
    int ready;                          /* m is what is to be saved, once the recovery key is noted */
    int opened;                         /* its keys were kept: there is nothing left to stop */
    Keys *wait;                         /* TERMINAL: what would open done_set. It opens nothing until bko_accept */
    BkfMine m;
} Op;

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv;
static Set sets[BKO_SETS];
static Op *op;                          /* the one there is, or the last one */
static int op_no, running, top = -1, timing;
static char where[4096];                /* the last Op.where: its folder may be opened (bko_where) */
static int (*places)(char (*out)[4096], int max);    /* the backups' folders of the disks that are in (bko_places) */
static unsigned from_terminal;          /* how many times something was opened from one (bko_accept) */
static unsigned locks;                  /* how many times everything was locked: what was asked before the last one opens nothing */
static char computer[BKF_NAME];
static void (*news)(void);

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_BOOTTIME, &t); return (double)t.tv_sec + t.tv_nsec / 1e9; }
static void tell(void) { if (news) news(); }

/* ---- the sets (with mu held) ---- */

static Set *set_of(const char *hex) { for (int i = 0; hex && hex[0] && i < BKO_SETS; i++) if (sets[i].used && !strcmp(sets[i].hex, hex)) return &sets[i]; return NULL; }
static Set *set_new(const char *hex) {
    for (int i = 0; i < BKO_SETS; i++) if (!sets[i].used) { memset(&sets[i], 0, sizeof sets[i]); sets[i].used = 1; snprintf(sets[i].hex, 33, "%s", hex); return &sets[i]; }
    return NULL;
}
static void own_pub(const uint8_t seed[32], uint8_t pub[32]) {
    uint8_t sk[64], s[32];
    memcpy(s, seed, 32);
    crypto_eddsa_key_pair(sk, pub, s);
    explicit_bzero(sk, sizeof sk);
}
static int signs(const BkfMine *m, const uint8_t pub[32]) { for (int i = 0; i < m->nsigners; i++) if (!memcmp(m->signer[i].pub, pub, 32)) return 1; return 0; }
/* this computer isn't among those that may sign: what it makes counts for nobody until it is there again (bko_use, do_open) */
static int outside(const BkfMine *m) { uint8_t p[32]; own_pub(m->seed, p); return !signs(m, p); }
static void keys_let(Keys *k) { if (k && !--k->refs) unlocked(k); }
static void set_close(Set *s) {
    if (!s->keys) return;
    __atomic_store_n(&s->keys->stop, 1, __ATOMIC_SEQ_CST);          /* first: whoever reads with them stops */
    explicit_bzero(s->keys->k, sizeof s->keys->k);
    s->keys->n = 0;
    keys_let(s->keys);
    s->keys = NULL;
    if (!s->mine) { bkf_mine_free(&s->m); s->used = 0; }            /* one of a disk that this computer didn't join: nothing of it stays */
}

/* somebody uses them, and not only for a look */
static int in_use(const Keys *k) { return k->refs - k->looks > 1; }
/* what opens it, while it does: with their time over they open nothing more, though the timer hasn't closed them yet */
static Keys *opens(const Set *s) { return s && s->keys && (s->keys->until > now_s() || (in_use(s->keys) && !s->keys->untold)) ? s->keys : NULL; }

/* closes them when their time is over. It sleeps until then */
static void *timer(void *arg) {
    (void)arg;
    pthread_mutex_lock(&mu);
    for (;;) {
        double first = 0, now = now_s();
        int closed = 0, any = 0;
        for (int i = 0; i < BKO_SETS; i++) {
            Keys *k = sets[i].used ? sets[i].keys : NULL;
            if (!k) continue;
            any = 1;
            if (in_use(k) && !k->untold) continue;                  /* its end says it (bko_done). A look is stopped, and isn't waited for */
            if (k->until <= now && k->untold) fprintf(stderr, "backup: opened from a terminal, and nobody could be told: closed\n");
            if (k->until <= now) { set_close(&sets[i]); closed = 1; }
            else if (!first || k->until < first) first = k->until;
        }
        if (closed) { pthread_mutex_unlock(&mu); tell(); pthread_mutex_lock(&mu); continue; }
        if (!any) break;
        if (!first) { pthread_cond_wait(&cv, &mu); continue; }
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        ts.tv_sec += (time_t)(first - now) + 1;
        pthread_cond_timedwait(&cv, &mu, &ts);
    }
    timing = 0;
    pthread_mutex_unlock(&mu);
    return NULL;
}
static int thread_go(void *(*fn)(void *), void *arg) {
    pthread_t t;
    pthread_attr_t a;
    sigset_t all, was;
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, &was);
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&a, 1 << 19);
    int r = pthread_create(&t, &a, fn, arg);
    pthread_attr_destroy(&a);
    pthread_sigmask(SIG_SETMASK, &was, NULL);
    return r ? -1 : 0;
}

#ifdef BKO_TEST
double bko_told_s = 15;
int bko_idle(void);
int bko_idle(void) { pthread_mutex_lock(&mu); int r = !running; pthread_mutex_unlock(&mu); return r; }
void bko_point(int n);                                              /* the test's: a question's thread waits there while something else happens */
#else
#define bko_point(n) ((void)0)
#endif
/* one of a disk that nothing opens: nothing of it stays */
static void set_drop(Set *s) { if (s && s->used && !s->mine && !s->keys) { bkf_mine_free(&s->m); s->used = 0; } }
/* these are what opens s from now on (k is taken) */
static void set_keep(Set *s, Keys *k) {
    int was = s->mine;
    s->mine = 1;                                                    /* (not to be forgotten by the closing of the ones before) */
    set_close(s);
    s->mine = was;
    k->refs = 1;
    k->until = now_s() + BKO_OPEN_S;
    s->keys = k;
    if (!timing) timing = !thread_go(timer, NULL);
    if (!timing) set_close(s);                                      /* nobody would close them: they aren't kept */
    pthread_cond_broadcast(&cv);
}
/* The only place where what an operation found opens something, or is kept for it (k is taken). Not when it was stopped, or everything was locked, since it
 * was asked. One that was asked for from a terminal waits here for bko_accept, which also counts it: so nothing is open that the person isn't told of */
static void set_open(Set *s, Keys *k, Op *o) {
    if (o->cancelled || o->locks != locks) { unlocked(k); set_drop(s); return; }
#ifndef BKO_MUTANT_KEEP                                             /* (they are kept by who found them, and stopping comes too late) */
    if (o->terminal) { unlocked(o->wait); o->wait = k; snprintf(o->done_set, 33, "%s", s->hex); return; }
#endif
    set_keep(s, k);
    o->opened = 1;
}

void bko_lock(void) {
    pthread_mutex_lock(&mu);
    int any = 0;
    locks++;
    for (int i = 0; i < BKO_SETS; i++) if (sets[i].used && sets[i].keys) { set_close(&sets[i]); any = 1; }
    /* a question goes too, its typed secrets and a recovery key that nobody noted with it: nothing was written */
    int id = op && !op->saving && strcmp(op->st, "done") && strcmp(op->st, "error") ? op->id : 0;
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
    if (id) bko_cancel(id);
    if (any) tell();
}

int bko_is(const char *hex) { pthread_mutex_lock(&mu); Set *s = set_of(hex); int r = s && s->mine; pthread_mutex_unlock(&mu); return r; }
/* the sets of this computer that couldn't be read when they were wanted (not damaged: the disk or the memory failed). They are tried again each time somebody asks */
static char unread[BKO_SETS][33];
static int unread_i(const char *hex) { for (int i = 0; hex && hex[0] && i < BKO_SETS; i++) if (!strcmp(unread[i], hex)) return i; return -1; }
static int set_load(const char *hex);
int bko_unread(const char *hex) {
    pthread_mutex_lock(&mu);
    int is = unread_i(hex) >= 0;
    pthread_mutex_unlock(&mu);
    return is && set_load(hex) == BKF_UNREAD;
}
int bko_outside(const char *hex) { pthread_mutex_lock(&mu); Set *s = set_of(hex); int r = s && s->mine && outside(&s->m); pthread_mutex_unlock(&mu); return r; }
int bko_is_open(const char *hex) { pthread_mutex_lock(&mu); Set *s = set_of(hex); int r = opens(s) != NULL; pthread_mutex_unlock(&mu); return r; }

BkoUse *bko_use(const char *hex, const char *job, const char *state, int open) {
    if (bko_unread(hex)) { errno = EIO; return NULL; }
    Use *u = locked(sizeof *u);
    if (!u) return NULL;
    pthread_mutex_lock(&mu);
    Set *s = set_of(hex);
    int opened = open == BKO_OPENED || open == BKO_TO_LOOK;
    int e = !s || (!opened && !s->mine) ? ENOENT : opened && !opens(s) ? EACCES : open == BKO_TO_MAKE && outside(&s->m) ? EKEYREJECTED : 0;
    if (!e) {
        BkSealed *k = &u->u.k;
        k->job = job;
        k->state = state;
        memcpy(k->set, s->m.s.set, 16);
        memcpy(k->pub, s->m.s.pub, 32);
        k->n = s->m.s.n;
        memcpy(u->seed, s->m.seed, 32);
        k->seed = u->seed;
        for (int i = 0; i < s->m.nsigners; i++) memcpy(u->signers[i], s->m.signer[i].pub, 32);
        k->signers = (const uint8_t (*)[32])u->signers;
        k->nsigners = s->m.nsigners;
        if (opened) {
            u->keys = s->keys;
            u->keys->refs++;
            u->keys->looks += u->look = open == BKO_TO_LOOK;
            k->keys = (const uint8_t (*)[32])u->keys->k;
            k->nkeys = u->keys->n;
            u->u.stop = &u->keys->stop;
        }
    }
    pthread_mutex_unlock(&mu);
    if (e) { unlocked(u); errno = e; return NULL; }
    return &u->u;
}
void bko_done(BkoUse *b) {
    Use *u = (Use *)b;
    if (!u) return;
    pthread_mutex_lock(&mu);
    if (u->keys) {
        if (u->look) u->keys->looks--;
        else if (!u->keys->untold) u->keys->until = now_s() + BKO_OPEN_S;        /* the time is from the last use */
        keys_let(u->keys);
        pthread_cond_broadcast(&cv);
    }
    pthread_mutex_unlock(&mu);
    unlocked(u);
}

/* its own copy: a disk isn't waited for with mu held */
static int mine_copy(const char *hex, BkfMine *m) {
    pthread_mutex_lock(&mu);
    Set *s = set_of(hex);
    int r = s && s->mine ? 0 : -1;
    memset(m, 0, sizeof *m);
    if (!r) {
        *m = s->m;
        m->s.text = strdup(s->m.s.text);
        m->had = malloc(32 * (size_t)(m->nhad + 1));
        if (m->had) memcpy(m->had, s->m.had ? (void *)s->m.had : (void *)m->had, 32 * (size_t)m->nhad);
        if (!m->s.text || !m->had) { bkf_mine_free(m); r = -1; }
    }
    pthread_mutex_unlock(&mu);
    if (r) errno = ENOENT;
    return r;
}
int bko_put(const char *hex, int dir, int *others) {
    BkfMine m;
    if (mine_copy(hex, &m)) return -1;
    int r = bkf_put(dir, &m.s, bkf_had, &m, others), e = errno;
    bkf_mine_free(&m);
    errno = e;
    return r;
}
int bko_look(const char *hex, const BkfSet *v, int n, int *later, int *doubt) {
    int here = 0, old = 0;
    *later = *doubt = -1;
    pthread_mutex_lock(&mu);
    Set *s = set_of(hex);
    int mine = s && s->mine;
    for (int i = 0; mine && i < n; i++) {
        if (memcmp(v[i].set, s->m.s.set, 16)) continue;
        if (!memcmp(v[i].sha, s->m.s.sha, 32)) here++;
        else if (bkf_had(&s->m, v[i].sha)) old = 1;
        else if (bkf_apart(&s->m, v[i].sha)) continue;                /* nothing of it can be taken up: it isn't in the way */
        else if (v[i].n >= s->m.s.n) { if (*later < 0) *later = i; }        /* (the highest is first) */
        else if (s->m.partial && *doubt < 0) *doubt = i;
    }
    pthread_mutex_unlock(&mu);
    return mine && (here != 1 || old);
}
static int pick(const BkfMine *m, const BkfSet *v, int n, int *replaced) {
    *replaced = 0;
    for (int i = 0; i < n; i++) if (!memcmp(v[i].set, v[0].set, 16) && !bkf_had((void *)m, v[i].sha)) return i;
    *replaced = 1;
    return 0;
}
int bko_pick(const char *hex, const BkfSet *v, int n, int *replaced) {
    BkfMine m;
    memset(&m, 0, sizeof m);
    int r = bko_unread(hex) || bkf_mine_rest(top, hex, &m) == BKF_UNREAD ? -1 : pick(&m, v, n, replaced);
    bkf_mine_free(&m);
    return r;
}
int bko_sha(const char *hex, uint8_t sha[32]) {
    pthread_mutex_lock(&mu);
    Set *s = set_of(hex);
    int r = s && s->mine ? 0 : -1;
    if (!r) memcpy(sha, s->m.s.sha, 32);
    pthread_mutex_unlock(&mu);
    return r;
}

/* ---- the security key ---- */

/* finds the one lord-vault asked for, or waits for it to be plugged in, and hands it over (as safe/safe.c does) */
static void *finder(void *arg) {
    int id = (int)(intptr_t)arg, fd = -1, over = 0;
    char name[64] = "";
    double since = now_s();
    pthread_mutex_lock(&mu);
    while (op && op->id == id && op->want && !op->cancelled) {
        int want = op->want, pick = -1;
        pthread_mutex_unlock(&mu);
        FidoDev d[8];
        int n = fidodev_list(d, 8);
        pthread_mutex_lock(&mu);
        if (!op || op->id != id || op->cancelled) break;
        if (want == 1) op->used_n = 0;
        if (want == 3 && op->last[0]) {                             /* the one that was used to confirm, until it is taken out */
            if (op->ours_n < 8) snprintf(op->ours[op->ours_n++], sizeof op->ours[0], "%s", op->last);
            op->last[0] = 0;
        }
        for (int i = 0; want == 3 && i < op->ours_n; i++) {         /* (one that was taken out leaves its name to the next one) */
            int there = 0;
            for (int q = 0; q < n; q++) there |= !strcmp(d[q].path, op->ours[i]);
            if (!there) { if (i < --op->ours_n) memcpy(op->ours[i], op->ours[op->ours_n], sizeof op->ours[0]); i--; }
        }
        for (int i = 0; i < n && pick < 0; i++) {
            int was = 0;
            for (int k = 0; want == 2 && k < op->used_n; k++) was |= !strcmp(d[i].path, op->used[k]);
            for (int k = 0; want == 3 && k < op->ours_n; k++) was |= !strcmp(d[i].path, op->ours[k]);
            if (!was) pick = i;
        }
        if (pick >= 0) {
            pthread_mutex_unlock(&mu);
            fd = fidodev_open(d[pick].path);
            pthread_mutex_lock(&mu);
            if (!op || op->id != id || op->cancelled) break;
        }
        if (fd >= 0) {
            if (op->used_n < 4) snprintf(op->used[op->used_n++], sizeof op->used[0], "%s", d[pick].path);
            snprintf(op->last, sizeof op->last, "%s", d[pick].path);
            snprintf(name, sizeof name, "%.60s", d[pick].name);
            over = 1;
            break;
        }
        if (want == 2 || now_s() - since > INSERT_S) { over = 1; break; }
        if (strcmp(op->st, "insert")) { op->st = "insert"; pthread_mutex_unlock(&mu); tell(); pthread_mutex_lock(&mu); if (!op || op->id != id) break; }
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        ts.tv_nsec += LOOK_NS;
        if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
        pthread_cond_timedwait(&cv, &mu, &ts);
    }
    if (op && op->id == id) { op->want = 0; op->finding = 0; }
    pthread_mutex_unlock(&mu);
    if (over) {
        char q[6 * sizeof name + 4], j[sizeof q + 64];
        json_quote(q, sizeof q, name);
        snprintf(j, sizeof j, "{\"op\":\"backup-keys-device\",\"rid\":%d,\"name\":%s}", id, q);
        vc_ctl_fds(j, &fd, fd >= 0 ? 1 : 0);
    } else if (fd >= 0) close(fd);
    return NULL;
}

/* lord-vault's line about a security key, on its reader thread */
static void on_vault(const char *json, size_t n) {
    JDoc d;
    if (json_parse(json, n, &d, NULL, 0)) return;
    const char *st = json_str(d.root, "st");
    pthread_mutex_lock(&mu);
    int mine = op && st && op->id == (int)json_num(d.root, "rid", 0) && !op->cancelled, find = 0;
    if (mine && !strcmp(st, "device")) {
        op->want = (int)json_num(d.root, "want", 0);
        find = op->want && !op->finding;
        op->finding |= find;
        if (find && thread_go(finder, (void *)(intptr_t)op->id)) op->finding = op->want = 0;
        mine = 0;
    } else if (mine && !strcmp(st, "touch")) { op->st = "touch"; op->left = (int)json_num(d.root, "left", 0); }
    else if (mine && !strcmp(st, "work")) op->st = "work";
    pthread_mutex_unlock(&mu);
    json_free(&d);
    if (mine) tell();
}

/* ---- a question ---- */

static int gone(Op *o) { pthread_mutex_lock(&mu); int r = o->cancelled; pthread_mutex_unlock(&mu); return r; }

/* BkfWay.ids, as many as `most`, with a comma between them */
static int ids(const char *s, size_t most) {
    size_t n = s ? strlen(s) : 0;
    if (!n || n % 33 != 32 || n / 33 >= most) return 0;
    for (size_t i = 0; i < n; i++) if (i % 33 == 32 ? s[i] != ',' : !strchr("0123456789abcdef", s[i])) return 0;
    return 1;
}

static void b64_of(const uint8_t p[32], char b[48]) {
    static const char abc[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0, q = 0; i < 33; i += 3) {
        uint32_t v = (uint32_t)p[i] << 16 | (uint32_t)p[i + 1] << 8 | (i < 30 ? p[i + 2] : 0);
        b[q++] = abc[v >> 18]; b[q++] = abc[v >> 12 & 63]; b[q++] = abc[v >> 6 & 63]; b[q++] = i < 30 ? abc[v & 63] : '=';
        b[q] = 0;
    }
}
/* ,"key":"value" into the request, which is in locked memory */
static void add(Typed *t, const char *k, const char *v) {
    size_t o = strlen(t->req);
    if (!v || !v[0] || o + strlen(k) + 8 > sizeof t->req) return;
    o += (size_t)snprintf(t->req + o, sizeof t->req - o, ",\"%s\":", k);
    json_quote(t->req + o, sizeof t->req - o, v);
}
/* by: OPEN, this computer's copy of that set. If it isn't in the file, or another that it knows isn't, they go in: the answer has a "file" then, a new number (renew: always) */
/* An answer, parsed, or the reason. pipe: what opens the backups goes into keys, in locked memory from the beginning */
static const char *ask(Op *o, const char *verb, const char *file, const BkfMine *by, int renew, Keys *keys, JDoc *d) {
    static const char *const codes[] = { "wrong", "other-key", "other-way", "pin", "pin-needed", "pin-unset", "pin-locked", "no-key", "no-touch", "key-unsupported", "key-needed", "password-needed",
                                         "not-set", "newer", "full", "last-way", "no-recovery", "always-pin", "key-out", "changed", "busy", "cancelled" };
    Typed *t = o->t;
    int change = !strcmp(verb, "change"), p[2] = { -1, -1 };
    char *rep = NULL;
    size_t rn = 0;
    memset(d, 0, sizeof *d);
    if (gone(o)) return "cancelled";
    snprintf(t->req, sizeof t->req, "{\"op\":\"backup-keys-%s\",\"rid\":%d", verb, o->id);
    add(t, "file", file);
    if (strcmp(verb, "make")) { add(t, "proof", o->proof); add(t, "proofPassword", t->proof_password); add(t, "proofPin", t->proof_pin); add(t, "proofRecovery", t->proof_recovery); }
    if (!keys) {
        const char *what = o->what == BKO_JOIN ? "signer" : o->change;
        if (change) add(t, "what", what);
        if (strcmp(what, "signer")) { add(t, "mode", o->mode); add(t, "password", t->password); add(t, "pin", t->pin); add(t, "keyName", o->key_name); }
        else if (!strcmp(o->proof, "recovery")) add(t, "password", t->password);          /* what was forgotten: a new one goes with it */
        size_t k = strlen(t->req);
        if (change && o->with_key) snprintf(t->req + k, sizeof t->req - k, ",\"key\":true");
        add(t, "way", o->way);
        add(t, "out", o->out);
        if (!strcmp(verb, "make") || o->what == BKO_JOIN) by = &o->m;
    } else if (by) {
        if (!strcmp(o->proof, "recovery")) add(t, "password", t->password);        /* the recovery key is what was typed, and there is a password in it: a new one goes with it */
        size_t k = strlen(t->req);
        snprintf(t->req + k, sizeof t->req - k, "%s,\"signers\":[", renew ? ",\"renew\":true" : "");
        for (int i = 0; i < by->nsigners; i++) {
            char b[48], q[BKF_NAME * 6 + 8];
            b64_of(by->signer[i].pub, b);
            json_quote(q, sizeof q, by->signer[i].name);
            k = strlen(t->req);
            snprintf(t->req + k, sizeof t->req - k, "%s{\"key\":\"%s\",\"name\":%s,\"added\":%lld}", i ? "," : "", b, q, by->signer[i].added);
        }
        k = strlen(t->req);
        snprintf(t->req + k, sizeof t->req - k, "]");
    }
    if (by) {
        uint8_t pub[32];
        char b[48];
        own_pub(by->seed, pub);
        b64_of(pub, b);
        add(t, "signer", b);
        add(t, "signerName", computer);
    }
    size_t n = strlen(t->req);
    if (n + 2 > sizeof t->req) return "failed";
    memcpy(t->req + n, "}", 2);
    if (keys && pipe2(p, O_CLOEXEC)) { explicit_bzero(t->req, sizeof t->req); return "failed"; }
    int r = vc_request_wait_fds(t->req, n + 1, keys ? &p[1] : NULL, keys != NULL, &rep, &rn, ASK_MS);
    explicit_bzero(t->req, sizeof t->req);
    if (keys) {                         /* (its end is closed by now: the pipe was sent, and lord-vault answers after closing its own) */
        size_t k = 0;
        ssize_t g;
        fcntl(p[0], F_SETFL, O_NONBLOCK);
        while (k < sizeof keys->k && ((g = read(p[0], (uint8_t *)keys->k + k, sizeof keys->k - k)) > 0 || (g < 0 && errno == EINTR))) if (g > 0) k += (size_t)g;
        close(p[0]);
        keys->n = (int)(k / 32);
    }
    const char *why = "failed";
    if (!r && rep && !json_parse(rep, rn, d, NULL, 0)) {
        const char *e = json_str(d->root, "error");
        if (!e) why = !keys || (keys->n > 0 && keys->n == (int)json_num(d->root, "keys", 0)) ? NULL : "failed";
        else for (size_t i = 0; i < sizeof codes / sizeof *codes; i++) if (!strcmp(e, codes[i])) why = codes[i];
        if (e && !strcmp(e, "key-out") && ids(json_str(d->root, "way"), 1)) { pthread_mutex_lock(&mu); snprintf(o->at, sizeof o->at, "%s", json_str(d->root, "way")); pthread_mutex_unlock(&mu); }
    }
    if (rep) { explicit_bzero(rep, rn); free(rep); }
    if (why) { json_free(d); memset(d, 0, sizeof *d); }
    return gone(o) ? (json_free(d), memset(d, 0, sizeof *d), "cancelled") : why;
}

static int b64_pub(const char *s, uint8_t out[32]) {        /* lord-vault's own, 44 characters */
    static const char abc[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    uint32_t v = 0;
    int o = 0;
    if (!s || strlen(s) != 44) return -1;
    for (int i = 0; i < 43; i++) {
        const char *p = strchr(abc, s[i]);
        if (!p || !*p) return -1;
        v = v << 6 | (uint32_t)(p - abc);
        if (i % 4 == 3) { out[o++] = (uint8_t)(v >> 16); out[o++] = (uint8_t)(v >> 8); out[o++] = (uint8_t)v; v = 0; }
    }
    out[o++] = (uint8_t)(v >> 10);
    out[o] = (uint8_t)(v >> 2);
    return 0;
}
/* what lord-vault said of a set (the names, who may sign), into m. Its file: the answer's, or the one that was opened */
static int learn(const JVal *r, const char *file, BkfMine *m) {
    BkfSet s;
    const char *f = file ? file : json_str(r, "file");
    if (!f || bkf_peek(f, strlen(f), &s)) return -1;
    bkf_free(&m->s);
    m->s = s;
    m->made = (long long)json_num(r, "made", 0);
    m->nsigners = m->nnames = 0;
    const JVal *a = json_get(r, "signers");
    for (a = a && a->type == J_ARR ? a->kid : NULL; a && m->nsigners < BKF_SIGNERS; a = a->next) {
        BkfSigner *g = &m->signer[m->nsigners];
        const char *q = json_str(a, "name");
        if (b64_pub(json_str(a, "key"), g->pub)) return -1;
        snprintf(g->name, sizeof g->name, "%s", q ? q : "");
        g->added = (long long)json_num(a, "added", 0);
        m->nsigners++;
    }
    a = json_get(r, "ways");
    for (a = a && a->type == J_ARR ? a->kid : NULL; a && m->nnames < BKF_WAYS; a = a->next) {
        const char *q = json_str(a, "name");
        snprintf(m->name[m->nnames].name, BKF_NAME, "%s", q ? q : "");
        const JVal *odd = json_get(a, "odd");
        m->name[m->nnames++].added = odd && odd->type == J_BOOL && odd->num ? -1 : (long long)json_num(a, "added", 0);
    }
    m->ngone = 0;
    a = json_get(r, "gone");
    for (a = a && a->type == J_ARR ? a->kid : NULL; a && m->ngone < BKF_WAYS; a = a->next) if (a->type == J_STR) snprintf(m->gone[m->ngone++], BKF_NAME, "%s", a->str);
    return m->nnames == s.nw && m->nsigners ? 0 : -1;
}
static int remember(BkfMine *m, const uint8_t sha[32]) {
    uint8_t (*p)[32] = realloc(m->had, 32 * (size_t)(m->nhad + 1));
    if (!p) return -1;
    m->had = p;
    if (m->nhad >= BKF_HAD) memmove(m->had[0], m->had[1], 32 * (size_t)--m->nhad);
    memcpy(m->had[m->nhad++], sha, 32);
    return 0;
}
/* is that private half among these? */
static int among(const Keys *k, const uint8_t pub[32]) {
    uint8_t p[32];
    int r = 0;
    for (int i = 0; i < k->n && !r; i++) { age_public(k->k[i], p); r = !memcmp(p, pub, 32); }
    return r;
}

/* m is this computer's copy from now on, on its disk and here. keys: what opens it, or NULL to leave what there is as it is */
static const char *save(BkfMine *m, Keys *keys, Op *o) {
    char hex[33];
    bkf_hex(m->s.set, hex);
    int r = top < 0 ? -1 : bkf_mine_save(top, m), e = errno;
    if (r) {
        fprintf(stderr, "backup: the key set wasn't saved: %s\n", top < 0 ? "no folder" : strerror(e));
        unlocked(keys);
        errno = e;
        return r == -2 ? "unsure" : errno == ENOSPC || errno == EDQUOT ? "no-room" : errno == EEXIST ? "changed" : "failed";
    }
    pthread_mutex_lock(&mu);
    Set *s = set_of(hex);
    if (!s) s = set_new(hex);
    if (s) {
        bkf_mine_free(&s->m);
        s->m = *m;
        memset(m, 0, sizeof *m);
        s->mine = 1;
        if (keys) set_open(s, keys, o);
    } else unlocked(keys);
    pthread_mutex_unlock(&mu);
    return s ? NULL : "full";
}

/* the sets that a folder of a disk has, the highest first */
static BkfSet *disk_sets(const char *folder, int *n) {
    BkfSet *v = folder[0] ? calloc(BKF_FILES, sizeof *v) : NULL;
    char at[BK_AT];
    int fd = v ? bk_open(folder, 0, at) : -1;
    *n = fd >= 0 ? bkf_list(fd, v, BKF_FILES) : 0;
    if (fd >= 0) close(fd);
    if (*n < 0) *n = 0;
    return v;
}

/* that file doesn't open with what was typed, or isn't what it says: another one may. (With the key, a PIN or the person's no, it is over: it isn't asked twice) */
static int next_one(const char *no) {
    static const char *const v[] = { "wrong", "other-way", "other-key", "not-ours", "not-set", "newer", "failed", "pin-unset" };
    for (size_t i = 0; i < sizeof v / sizeof *v; i++) if (!strcmp(no, v[i])) return 1;
    return 0;
}

/* a file of this computer's set that it doesn't know, and that isn't from before what it has: another computer changed it */
static int later_one(BkfMine *m, const BkfSet *v) { return !memcmp(v->set, m->s.set, 16) && v->n >= m->s.n && !bkf_had(m, v->sha); }

/* that one doesn't have what opens our backups: something was taken off by both sides, and neither can take up the other's. It isn't in the way of a change any more */
static void went_apart(const char *hex, const uint8_t sha[32]) {
    BkfMine c;
    if (top < 0 || mine_copy(hex, &c)) return;
    if (!bkf_mine_apart(top, &c, sha)) {
        pthread_mutex_lock(&mu);
        Set *s = set_of(hex);
        if (s && s->mine) { s->m.napart = c.napart; memcpy(s->m.apart, c.apart, sizeof c.apart); }
        pthread_mutex_unlock(&mu);
    }
    bkf_mine_free(&c);
}

/* Opens this computer's set, and one of the disk's that another computer changed. A later one that has what opens our backups, which only somebody who could
 * open them can have put there, is this computer's from now on. One that this computer doesn't know at all is only open while it is looked at.
 * Two computers may have changed the set apart, each without what the other did. So this one, and the others it knows, go in what is taken up, in a number above
 * both: otherwise what they made, and what this one makes from now on, would count for nobody. It is the same with its own, if it was left out before */
static const char *do_open(Op *o) {
    BkfMine m = { 0 };
    int n = 0;
    BkfSet *v = disk_sets(o->folder, &n);
    if (!o->set[0]) for (int i = 0; i < n && !o->set[0]; i++) { char hex[33]; bkf_hex(v[i].set, hex); if (bko_is(hex)) snprintf(o->set, sizeof o->set, "%s", hex); }
    int have = o->set[0] && !mine_copy(o->set, &m);
    const char *why = "not-set";
    int theirs = 0;                     /* what was typed opens another computer's, which went apart from ours */
    Keys *all = locked(sizeof *all);
    if (!all) why = "failed";
    JDoc d;
    for (int i = 0; all && i < n; i++) {
        if (have && !later_one(&m, &v[i])) continue;
        Keys *k = locked(sizeof *k);
        /* (from a terminal nothing is written but what is there already: who is in is said in the window) */
        const char *no = k ? ask(o, "open", v[i].text, have && !o->terminal ? &m : NULL, v[i].n <= m.s.n, k, &d) : "failed";
        if (!no && have && !among(k, m.s.pub)) { json_free(&d); no = "not-ours"; went_apart(o->set, v[i].sha); theirs = 1; }
        if (!no) {
            BkfMine t = { 0 };
            uint8_t was[32];
            uint32_t wn = m.s.n;
            char hex[33];
            int lost = 0, made = json_str(d.root, "file") != NULL;
            bkf_hex(v[i].set, hex);
            BkfSigner *knew = have ? malloc(sizeof m.signer) : NULL;
            int nknew = m.nsigners;
            if (knew) memcpy(knew, m.signer, sizeof m.signer);
            if (have) { t = m; memset(&m, 0, sizeof m); memcpy(was, t.s.sha, 32); }
            if ((have && !knew) || learn(d.root, made ? NULL : v[i].text, &t)) no = "failed";
            else if (have) {
                for (int q = 0; q < nknew; q++) lost |= !signs(&t, knew[q].pub);
                if (outside(&t) || t.s.n <= wn || (o->terminal && lost)) no = "in-window";
                else if (remember(&t, was) || (made && remember(&t, v[i].sha))) no = "failed";
                if (!no) no = save(&t, k, o); else unlocked(k);
            } else {
                pthread_mutex_lock(&mu);
                Set *s = set_of(hex);
                if (!s) s = set_new(hex);
                if (s && s->mine) { unlocked(k); no = "failed"; }
                else if (s) { bkf_mine_free(&s->m); s->m = t; memset(&t, 0, sizeof t); snprintf(o->done_set, 33, "%s", hex); set_open(s, k, o); }
                else { unlocked(k); no = "full"; }
                pthread_mutex_unlock(&mu);
            }
            free(knew);
            bkf_mine_free(&t);
            json_free(&d);
            why = no;
            have = 0;
            break;
        }
        unlocked(k);
        why = no;
        if (!next_one(no)) break;                                   /* (the one the person knows may be ours, from before the change) */
    }
    if (have && all && next_one(why)) {
        const char *no = ask(o, "open", m.s.text, o->terminal ? NULL : &m, 0, all, &d);
        bko_point(2);
        if (!no && !among(all, m.s.pub)) { no = "failed"; json_free(&d); }
        if (!no) {
            int made = json_str(d.root, "file") != NULL, stale = made || !m.nnames;       /* a cut left the names unknown */
            uint8_t was[32];
            memcpy(was, m.s.sha, 32);
            if (learn(d.root, made ? NULL : m.s.text, &m) || (made && remember(&m, was))) no = "failed";
            json_free(&d);
            if (!no && stale) { no = save(&m, all, o); all = NULL; }
            else if (!no) {
                pthread_mutex_lock(&mu);
                Set *s = set_of(o->set);
                if (s) { set_open(s, all, o); all = NULL; } else no = "failed";
                pthread_mutex_unlock(&mu);
            }
        }
        why = no;
    }
    unlocked(all);
    for (int i = 0; i < n; i++) bkf_free(&v[i]);
    free(v);
    bkf_mine_free(&m);
    return theirs && next_one(why) ? "not-ours" : why;
}

/* this computer goes on with a disk's set: it may sign, and has its copy */
static const char *do_join(Op *o) {
    int n = 0;
    BkfSet *v = disk_sets(o->folder, &n);
    const char *why = "not-set";
    JDoc d;
    Keys *k = locked(sizeof *k);
    if (n && k) {
        char hex[33];
        bkf_hex(v[0].set, hex);
        /* There may be a folder of this set here that can't be used, whose key files are damaged. It says which ones this computer had: the highest one on the disk may
         * be one that it replaced, with a password or a key that shouldn't open anything any more. The one to go on with is the highest that it never had */
        int was = bko_unread(hex) ? BKF_UNREAD : bko_is(hex) ? 0 : bkf_mine_rest(top, hex, &o->m), old, use = pick(&o->m, v, n, &old);
        why = was == BKF_UNREAD ? "unread" : bko_is(hex) ? "joined" : old && !o->replaced ? "replaced" : NULL;
        if (!why) why = ask(o, "open", v[use].text, NULL, 0, k, &d);
        if (!why) {
            json_free(&d);
            /* it goes on signing with the same key as before, when that is whole; when it isn't, the folder is put aside, and nothing of it is deleted */
            char aside[80];
            snprintf(aside, sizeof aside, "%s.damaged-%lld", hex, (long long)time(NULL));
            o->m.partial |= o->lost;
            if (was && bkc_random(o->m.seed, 32)) why = "failed";
            else if (!(why = ask(o, "change", v[use].text, NULL, 0, NULL, &d))) {
                if (learn(d.root, NULL, &o->m) || !among(k, o->m.s.pub) || remember(&o->m, v[use].sha)) why = "failed";
                json_free(&d);
                if (!why && was == -1 && bkf_mine_aside(top, hex, aside)) why = "failed";
                if (!why) {
                    snprintf(o->done_set, 33, "%s", hex);
                    why = save(&o->m, k, o);
                    k = NULL;
                    if (why && was == -1) bkf_mine_aside(top, aside, hex);        /* (when a new one was begun there, it stays aside) */
                }
            }
        }
    }
    unlocked(k);
    for (int i = 0; i < n; i++) bkf_free(&v[i]);
    free(v);
    return why;
}

/* Does a folder of a disk that is in have this set changed by another computer? The one of the question first, and then every one with backups: it may be a folder
 * that no destination of this computer uses. A disk that is away can't be asked, so two may still go apart, and do_open puts them together */
static int elsewhere(Op *o, BkfSet *found) {
    char (*at)[4096] = calloc(BKO_PLACES + 1, sizeof *at);
    int na = 0, hit = -1;
    if (!at) return 0;
    if (o->folder[0]) memcpy(at[na++], o->folder, sizeof o->folder);
    if (places) na += places(at + na, BKO_PLACES);
    for (int k = 0; k < na && hit < 0 && !gone(o); k++) {
        int n = 0;
        BkfSet *v = disk_sets(at[k], &n);
        for (int i = 0; i < n; i++) if (hit < 0 && later_one(&o->m, &v[i]) && !bkf_apart(&o->m, v[i].sha)) { hit = k; *found = v[i]; } else bkf_free(&v[i]);
        free(v);
    }
    if (hit >= 0) {
        static const char *const kinds[] = { "", "password", "key", "both", "recovery" };
        char t[sizeof o->there], hex[33];
        bkf_hex(found->set, hex);
        size_t k = (size_t)snprintf(t, sizeof t, "{\"id\":\"%s\",\"n\":%u,\"mode\":\"%s\",\"ways\":[", hex, found->n, kinds[found->mode]);
        for (int i = 0; i < found->nw; i++) k += (size_t)snprintf(t + k, sizeof t - k, "%s{\"kind\":\"%s\",\"pin\":%s}", i ? "," : "", kinds[found->w[i].kind], found->w[i].pin ? "true" : "false");
        snprintf(t + k, sizeof t - k, "]}");
        pthread_mutex_lock(&mu);
        memcpy(where, at[hit], sizeof where);
        memcpy(o->where, where, sizeof where);
        memcpy(o->there, t, sizeof t);
        pthread_mutex_unlock(&mu);
    }
    free(at);
    return hit >= 0;
}

/* the same ways, one by one: what was changed is who may sign, or nothing that the person has to look at before going on */
static int same_ways(const BkfSet *a, const BkfSet *b) {
    int r = a->mode == b->mode && a->nw == b->nw;
    for (int i = 0; r && i < a->nw; i++) {
        int n = 0;
        for (int k = 0; k < b->nw; k++) n += a->w[i].kind == b->w[k].kind && a->w[i].pin == b->w[k].pin && !strcmp(a->w[i].id, b->w[k].id);
        r = n > 0;
    }
    return r;
}
/* Before a change: what other computers changed in it, as far as the disks that are in say. When one only joined, that is taken along, with what the person has just
 * proved; anything else is "changed": it is opened first, and looked at. NULL: o->m is what the change is made on. Nothing is saved here */
static const char *take_along(Op *o) {
    BkfSet v;
    for (int i = 0; i < BKF_FILES && elsewhere(o, &v); i++) {
        if (!same_ways(&o->m.s, &v)) { bkf_free(&v); return "changed"; }
        Keys *k = locked(sizeof *k);
        JDoc d;
        uint8_t was[32];
        const char *no = k ? ask(o, "open", v.text, &o->m, v.n <= o->m.s.n, k, &d) : "failed";
        if (!no) {
            int made = json_str(d.root, "file") != NULL;
            memcpy(was, o->m.s.sha, 32);
            if (!among(k, o->m.s.pub)) { no = "not-ours"; went_apart(o->set, v.sha); bkf_mine_apart(-1, &o->m, v.sha); }
            else if (learn(d.root, made ? NULL : v.text, &o->m) || remember(&o->m, was) || (made && remember(&o->m, v.sha))) no = "failed";
            json_free(&d);
        }
        unlocked(k);
        bkf_free(&v);
        if (no && !strcmp(no, "not-ours")) continue;                /* nothing of it can be taken, and it isn't in the way */
        if (no && next_one(no) && strcmp(no, "failed")) {           /* what was typed is right here and not there: it was changed. Or it is wrong in both */
            const char *own = (k = locked(sizeof *k)) ? ask(o, "open", o->m.s.text, NULL, 0, k, &d) : "failed";
            if (!own) { json_free(&d); own = "changed"; }
            unlocked(k);
            return own;
        }
        if (no) return no;
    }
    pthread_mutex_lock(&mu);
    o->where[0] = where[0] = 0;
    pthread_mutex_unlock(&mu);
    return NULL;
}

/* a new set, or the one there is changed: made in memory. NULL: o->m has it, and o->recovery the new key when there is one */
static const char *do_make(Op *o) {
    JDoc d;
    const char *why;
    uint8_t was[32];
    int change = o->what == BKO_CHANGE;
    if (change) {
        if (mine_copy(o->set, &o->m)) return "not-set";
        char now[65];
        bkf_hex(o->m.s.sha, now);
        bkf_hex(o->m.s.sha + 16, now + 32);
        if (o->seen[0] && strcmp(o->seen, now)) return "changed";       /* the person was looking at another one */
        /* another computer changed it, and a disk that is here has that: it is opened first, or there would be two */
        if ((why = take_along(o))) return why;
        memcpy(was, o->m.s.sha, 32);
    } else if (bkc_random(o->m.seed, 32)) return "failed";
    if ((why = ask(o, change ? "change" : "make", change ? o->m.s.text : NULL, NULL, 0, NULL, &d))) return why;
    const char *rec = json_str(d.root, "recovery");
    if (learn(d.root, NULL, &o->m) || (change && remember(&o->m, was)) || (rec && strlen(rec) != 47) || (!change && !rec)) why = "failed";
    if (!why && rec) {
        pthread_mutex_lock(&mu);
        memcpy(o->recovery, rec, 48);
        pthread_mutex_unlock(&mu);
    }
    if (rec) explicit_bzero((char *)(uintptr_t)rec, strlen(rec));
    json_free(&d);
    if (!why) bkf_hex(o->m.s.set, o->done_set);
    return why;
}

static void op_free(Op *o) {
    if (!o) return;
    unlocked(o->t);
    unlocked(o->wait);
    bkf_mine_free(&o->m);
    explicit_bzero(o->recovery, sizeof o->recovery);
    free(o);
}
static void ends(Op *o, const char *why) {        /* (with mu held) */
    if (o->wait) { unlocked(o->wait); o->wait = NULL; set_drop(set_of(o->done_set)); }
    o->st = why ? "error" : "done";
    snprintf(o->code, sizeof o->code, "%s", why ? why : "");
    o->saving = o->ready = 0;
    explicit_bzero(o->recovery, sizeof o->recovery);
    bkf_mine_free(&o->m);
}
static void *op_main(void *arg) {
    Op *o = arg;
    bko_point(1);
    const char *why = o->what == BKO_OPEN ? do_open(o) : o->what == BKO_JOIN ? do_join(o) : do_make(o);
    unlocked(o->t);
    bko_point(3);
    pthread_mutex_lock(&mu);
    o->t = NULL;
    int now = !why && (o->what == BKO_CHANGE) && !o->recovery[0] && !o->cancelled;
    int wait = !why && o->wait && !o->cancelled;
    if (o->cancelled && !o->opened) ends(o, "cancelled");
    else if (wait) o->st = "confirm";
    else if (!why && o->terminal && !o->opened) ends(o, "cancelled");               /* everything was locked meanwhile */
    else if (why || o->what == BKO_OPEN || o->what == BKO_JOIN) ends(o, why);
    else if (now) { o->st = "saving"; o->saving = 1; }
    else { o->st = "recovery"; o->ready = 1; }
    if (!now && !wait) running = 0;
    pthread_mutex_unlock(&mu);
    bko_point(4);
    tell();
    bko_point(5);
    if (now) {
        why = save(&o->m, NULL, NULL);
        pthread_mutex_lock(&mu);
        ends(o, why);
        running = 0;
        pthread_mutex_unlock(&mu);
        tell();
    }
    return NULL;
}
static void *save_main(void *arg) {
    Op *o = arg;
    const char *why = save(&o->m, NULL, NULL);
    pthread_mutex_lock(&mu);
    ends(o, why);
    running = 0;
    pthread_mutex_unlock(&mu);
    tell();
    return NULL;
}

static int put(char *out, const char *in) { size_t n = in ? strlen(in) : 0; if (n >= TEXT_MAX) return -1; memcpy(out, in ? in : "", n + 1); return 0; }
static int word(char *out, const char *in, const char *const *of) { *out = 0; if (!in || !*in) return 0; for (; *of; of++) if (!strcmp(*of, in)) { snprintf(out, 12, "%s", in); return 1; } return -1; }
int bko_ask(const BkoAsk *a) {
    static const char *const modes[] = { "password", "key", "both", NULL }, *const proofs[] = { "password", "key", "both", "recovery", NULL }, *const changes[] = { "add", "remove", "password", "mode", "recovery", NULL };
    Op *o = calloc(1, sizeof *o);
    if (!o || !(o->t = locked(sizeof *o->t))) { free(o); return -1; }
    o->what = a->what;
    o->with_key = a->with_key;
    o->terminal = a->terminal;
    o->lost = a->lost;
    o->replaced = a->replaced;
    int m = word(o->mode, a->mode, modes), p = word(o->proof, a->proof, proofs), c = word(o->change, a->change, changes);
    snprintf(o->set, sizeof o->set, "%s", a->set ? a->set : "");
    snprintf(o->key_name, sizeof o->key_name, "%.*s", BKF_NAME - 1, a->key_name ? a->key_name : "");
    int bad = m < 0 || p < 0 || c < 0 || (a->folder && strlen(a->folder) >= sizeof o->folder) || put(o->t->proof_password, a->proof_password) || put(o->t->proof_pin, a->proof_pin) ||
              put(o->t->proof_recovery, a->proof_recovery) || put(o->t->password, a->password) || put(o->t->pin, a->pin) ||
              (o->what == BKO_MAKE ? !m : !p) || (o->what == BKO_CHANGE && (!c || !o->set[0] || (!strcmp(o->change, "mode") && !m))) || o->what < BKO_MAKE || o->what > BKO_JOIN ||
              (o->what == BKO_JOIN && !a->folder) || (o->what == BKO_OPEN && !o->set[0] && !a->folder) ||
              (o->terminal && (o->what != BKO_OPEN || (strcmp(o->proof, "password") && strcmp(o->proof, "recovery"))));
    int way = a->way && a->way[0], out = a->out && a->out[0], seen = a->seen && a->seen[0];
    if ((way && !ids(a->way, 1)) || (out && !ids(a->out, BKF_WAYS)) || (seen && (strlen(a->seen) != 64 || strspn(a->seen, "0123456789abcdef") != 64)) || way != !strcmp(o->change, "remove") ||
        ((way || out || seen) && o->what != BKO_CHANGE) || ((way || out) && !seen)) bad = 1;
    if (!bad) { snprintf(o->way, sizeof o->way, "%s", way ? a->way : ""); snprintf(o->out, sizeof o->out, "%s", out ? a->out : ""); snprintf(o->seen, sizeof o->seen, "%s", seen ? a->seen : ""); }
    if (!bad && a->folder) snprintf(o->folder, sizeof o->folder, "%s", a->folder);
    o->st = "work";
    /* from here, which is a thread that stays: lord-vault ends with the thread that started it (PR_SET_PDEATHSIG), and it holds the person's passwords too */
    if (!bad && vc_start()) { op_free(o); errno = EIO; return -1; }
    pthread_mutex_lock(&mu);
    /* one that nobody is answering any more gives its place; one that is at work, no */
    int e = bad ? EINVAL : running ? EBUSY : o->what == BKO_CHANGE && !set_of(o->set) ? ENOENT : 0, id = -1;
    if (!e) {
        op_free(op);
        op = o;
        id = o->id = ++op_no;
        o->locks = locks;
        running = 1;
        if (thread_go(op_main, o)) { running = 0; unlocked(o->t); o->t = NULL; ends(o, "failed"); }
    }
    pthread_mutex_unlock(&mu);
    if (e) { op_free(o); errno = e; return -1; }
    return id;
}
int bko_noted(int id) {
    pthread_mutex_lock(&mu);
    int r = op && op->id == id && op->ready && !running ? 0 : -1;
    if (!r) {
        op->ready = 0;
        op->saving = running = 1;
        op->st = "saving";
        explicit_bzero(op->recovery, sizeof op->recovery);
        if (thread_go(save_main, op)) { running = 0; ends(op, "failed"); }
    }
    pthread_mutex_unlock(&mu);
    if (!r) tell();
    return r;
}
int bko_accept(int id) {
    pthread_mutex_lock(&mu);
    Op *o = op && op->id == id && op->wait ? op : NULL;
    Set *s = o ? set_of(o->done_set) : NULL;
    int r = -1;
    if (o) {
        if (s && !o->cancelled && o->locks == locks) {
            set_keep(s, o->wait);
            o->wait = NULL;
            if (s->used && s->keys) {
                r = 0;
                o->opened = 1;
                s->keys->untold = ++from_terminal;                  /* until the window's side says that it told the person: bko_told */
                s->keys->until = now_s() + BKO_TOLD_S;
                pthread_cond_broadcast(&cv);
            }
        }
        ends(o, r ? "cancelled" : NULL);
        running = 0;
    }
    pthread_mutex_unlock(&mu);
    if (o) tell();
    return r;
}
void bko_told(unsigned n) {
    pthread_mutex_lock(&mu);
    for (int i = 0; i < BKO_SETS; i++) {
        Keys *k = sets[i].used ? sets[i].keys : NULL;
        if (!k || !k->untold || k->untold > n || k->until <= now_s()) continue;
        k->untold = 0;
        k->until = now_s() + BKO_OPEN_S;
        pthread_cond_broadcast(&cv);
    }
    pthread_mutex_unlock(&mu);
}
unsigned bko_from_terminal(void) { pthread_mutex_lock(&mu); unsigned n = from_terminal; pthread_mutex_unlock(&mu); return n; }
void bko_cancel(int id) {
    pthread_mutex_lock(&mu);
    int mine = op && op->id == id && !op->saving, waits = mine && op->wait && !strcmp(op->st, "confirm"), going = mine && running && !waits, told = 0;
    if (mine) {
        op->cancelled = 1;
        op->want = 0;
        if (waits) running = 0;
        if (!going && (op->ready || waits)) { ends(op, "cancelled"); told = 1; }
        pthread_cond_broadcast(&cv);
    }
    pthread_mutex_unlock(&mu);
    if (going) {
        char j[80];
        snprintf(j, sizeof j, "{\"op\":\"backup-keys-cancel\",\"rid\":%d}", id);
        vc_ctl_fds(j, NULL, 0);
    }
    if (told) tell();
}
char *bko_op_json(void) {
    const size_t cap = 4096 * 6 + 600;
    char *s = malloc(cap), *q = malloc(cap);
    if (!s || !q) { free(s); free(q); return NULL; }
    pthread_mutex_lock(&mu);
    if (!op) snprintf(s, cap, "null");
    else { json_quote(q, cap, op->where); snprintf(s, cap, "{\"id\":%d,\"st\":\"%s\",\"left\":%d,\"way\":\"%s\",\"code\":\"%s\",\"recovery\":\"%s\",\"set\":\"%s\",\"where\":%s,\"later\":%s}", op->id, op->st, op->left, op->at, op->code, op->ready ? op->recovery : "", op->done_set, q, op->there[0] ? op->there : "null"); }
    pthread_mutex_unlock(&mu);
    free(q);
    return s;
}

char *bko_sets_json(void) {
    static const char *const kinds[] = { "", "password", "key", "both", "recovery" };
    size_t cap = 64 + BKO_SETS * (480 + (size_t)(BKF_WAYS * 2 + BKF_SIGNERS) * (BKF_NAME * 6 + 170)), o = 0;
    char *s = malloc(cap), q[BKF_NAME * 6 + 8];
    if (!s) return NULL;
#define ADD(...) (o += (size_t)snprintf(s + o, cap - o, __VA_ARGS__))
    ADD("[");
    pthread_mutex_lock(&mu);
    double now = now_s();
    for (int i = 0, k = 0; i < BKO_SETS; i++) {
        const Set *t = &sets[i];
        const BkfMine *m = &t->m;
        if (!t->used) continue;
        double left = !opens(t) ? 0 : in_use(t->keys) ? BKO_OPEN_S : t->keys->until - now;
        if (left < 0) left = 0;
        uint8_t pub[32];
        own_pub(m->seed, pub);
        char sha[65];
        bkf_hex(m->s.sha, sha);
        bkf_hex(m->s.sha + 16, sha + 32);
        ADD("%s{\"id\":\"%s\",\"sha\":\"%s\",\"n\":%u,\"mode\":\"%s\",\"made\":%lld,\"mine\":%s,\"outside\":%s,\"open\":%.0f,\"ways\":[", k++ ? "," : "", t->hex, sha, m->s.n, kinds[m->s.mode], m->made, t->mine ? "true" : "false", t->mine && !signs(m, pub) ? "true" : "false", left > 0 ? left : 0);
        for (int w = 0; w < m->s.nw; w++) {
            json_quote(q, sizeof q, w < m->nnames ? m->name[w].name : "");
            ADD("%s{\"kind\":\"%s\",\"id\":\"%s\",\"pin\":%s,\"name\":%s,\"added\":%lld%s}", w ? "," : "", kinds[m->s.w[w].kind], m->s.w[w].id, m->s.w[w].pin ? "true" : "false", q, w < m->nnames && m->name[w].added > 0 ? m->name[w].added : 0, w < m->nnames && m->name[w].added < 0 ? ",\"odd\":true" : "");
        }
        if (m->ngone) ADD("],\"gone\":[");
        for (int w = 0; w < m->ngone; w++) { json_quote(q, sizeof q, m->gone[w]); ADD("%s%s", w ? "," : "", q); }
        ADD("],\"computers\":[");
        for (int w = 0; w < m->nsigners; w++) {
            json_quote(q, sizeof q, m->signer[w].name);
            ADD("%s{\"name\":%s,\"added\":%lld,\"this\":%s}", w ? "," : "", q, m->signer[w].added, t->mine && !memcmp(pub, m->signer[w].pub, 32) ? "true" : "false");
        }
        ADD("]}");
    }
    pthread_mutex_unlock(&mu);
    ADD("]");
#undef ADD
    return s;
}

void bko_places(int (*fn)(char (*out)[4096], int max)) { places = fn; }
int  bko_where(const char *folder) { pthread_mutex_lock(&mu); int r = where[0] && !strcmp(where, folder); pthread_mutex_unlock(&mu); return r; }

/* one of the folder's. What bkf_mine_load says: BKF_UNREAD, it is still not known what it has */
static int set_load(const char *hex) {
    BkfMine m;
    int r = top < 0 ? -1 : bkf_mine_load(top, hex, &m), at;
    if (r == BKF_UNREAD) fprintf(stderr, "backup: how the backups of %s open couldn't be read on this computer: %s\n", hex, strerror(errno));
    if (!r && !m.nsigners) {                /* known.json was damaged or lost: this one may sign, and the others are known when it is opened */
        own_pub(m.seed, m.signer[0].pub);
        m.nsigners = 1;
        fprintf(stderr, "backup: known.json of %s was damaged or wasn't there: which keys were replaced isn't all known any more\n", hex);
    }
    pthread_mutex_lock(&mu);
    at = unread_i(hex);
    if (r != BKF_UNREAD && at >= 0) unread[at][0] = 0;
    for (int i = 0; r == BKF_UNREAD && at < 0 && i < BKO_SETS; i++) if (!unread[i][0]) { snprintf(unread[i], sizeof unread[i], "%s", hex); at = i; }
    if (!r) {
        Set *s = set_of(hex);
        if (s && s->mine) bkf_mine_free(&m);        /* somebody else was first */
        else if (s || (s = set_new(hex))) { bkf_mine_free(&s->m); s->m = m; s->mine = 1; }
        else bkf_mine_free(&m);
    }
    pthread_mutex_unlock(&mu);
    return r;
}

void bko_start(const char *home, const char *name, void (*fn)(void)) {
    static const char *const parts[] = { ".local", "share", "lordos", "backup" };
    pthread_condattr_t a;
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_cond_init(&cv, &a);
    news = fn;
    snprintf(computer, sizeof computer, "%.63s", name);
    int dir = open(home, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    memset(unread, 0, sizeof unread);
    for (size_t i = 0; i < 4 && dir >= 0; i++) {
        mkdirat(dir, parts[i], 0700);
        int in = openat(dir, parts[i], O_RDONLY | O_DIRECTORY | O_CLOEXEC | (i == 3 ? O_NOFOLLOW : 0));
        close(dir);
        dir = in;
    }
    top = dir;
    if (top >= 0) fchmod(top, 0700);
    int fd = top >= 0 ? openat(top, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC) : -1;
    DIR *d = fd >= 0 ? fdopendir(fd) : NULL;
    for (struct dirent *e; d && (e = readdir(d));) {
        uint8_t set[16];
        if (strlen(e->d_name) == 32 && !bkf_unhex(e->d_name, set)) set_load(e->d_name);
    }
    if (d) closedir(d);
    vc_set_backup_hook(on_vault);
}
