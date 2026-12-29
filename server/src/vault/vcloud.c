/* vcloud.c — see vcloud.h. */
#include "vcloud.h"
#include "vcloudp.h"
#include "vlist.h"
#include "vplace.h"
#include "../pkg/crypto.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define OBJ_MAX (640LL << 20)
#define BESIDE 4

#ifdef VPLACE_TEST
double vcloud_test_pace = 1;
#define PACE(s) ((s) / vcloud_test_pace)
#else
#define PACE(s) (s)
#endif

/* one vault in step. The thread that serves it works on a copy of r, and is the only one that changes it but vcloud_on and lord-vault's answer */
typedef struct {
    int used;
    _Atomic int stop;
    char vault[33];
    VcRec r;
    int open, doubt, here_moved;                          /* its lord-vault has it open; VcHere; it was saved since the last look */
    double due;
    int fails, acc_bad;
    const char *state;                                    /* "ok" "look" "send" "bring" "join" "wait" "open" "need" "away" */
    char why[16];                                         /* of "wait" */
    char force[8]; uint8_t force_sum[32];                 /* what the person said, and of which file: the one that waited when they were told */
    char beside[BESIDE][256]; int nbeside;                /* copies that a service left in the same folder: their names */
    char side[256];                                       /* the one the person said to join */
    int asked, answered;                                  /* lord-vault has something to join (asked_sum), and has said what it did with that very file */
    uint8_t asked_sum[32];
    char result[12], late[12]; uint8_t late_sum[32];      /* late: said without being asked, after the person gave the other password */
    int theirs;
} Vc;
static Vc vcs[VLIST_MAX];
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER, dmu = PTHREAD_MUTEX_INITIALIZER;      /* dmu: the records, on the disk; before mu */
static pthread_cond_t cv;
static char g_home[PATH_MAX];
static void (*changed_fn)(void);

static double mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static void told(void) { if (changed_fn) changed_fn(); }
static Vc *of(const char *vault) { for (int i = 0; i < VLIST_MAX; i++) if (vcs[i].used && !vcs[i].stop && !strcmp(vcs[i].vault, vault)) return &vcs[i]; return NULL; }

/* ---- on the disk ---- */

static int id_ok(const char *v) { return strlen(v) == 32 && strspn(v, "0123456789abcdef") == 32; }
static int folder(const char *vault, char *out, size_t n) {
    static const char *const up[] = { "/.local", "/.local/share", "/.local/share/lordos", "/.local/share/lordos/vault-cloud", NULL };
    if (!g_home[0] || (!id_ok(vault) && strcmp(vault, "new"))) return -1;
    for (int i = 0; up[i]; i++) { if (snprintf(out, n, "%s%s", g_home, up[i]) >= (int)n) return -1; mkdir(out, 0700); }
    if (snprintf(out, n, "%s%s/%s", g_home, up[3], vault) >= (int)n) return -1;
    return mkdir(out, 0700) && errno != EEXIST ? -1 : 0;
}
static int object_ok(const char *o) {
    size_t n = o ? strlen(o) : 0;
    for (size_t i = 0; i < n; i++) if ((unsigned char)o[i] < 0x20 || o[i] == 0x7f) return 0;
    return n > 5 && n < VC_OBJECT && !strcasecmp(o + n - 5, ".kdbx") && o[n - 6] != '/' && co_rel_ok(o);
}
static int state_write(const char *vault, const VcRec *r) {
    char dir[PATH_MAX], t[VC_TEXT];
    int n = vc_text(r, t, sizeof t), bad = 1;
    if (n < 0 || folder(vault, dir, sizeof dir)) return -1;
    int d = open(dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (d < 0) return -1;
    unlinkat(d, "state.new", 0);
    int f = openat(d, "state.new", O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (f >= 0) { bad = write(f, t, (size_t)n) != n || fsync(f); close(f); }
    bad = bad || renameat(d, "state.new", d, "state") || fsync(d);
    close(d);
    return bad ? -1 : 0;
}
static int state_read(const char *vault, VcRec *r) {
    char p[PATH_MAX + 64], t[VC_TEXT];
    snprintf(p, sizeof p, "%s/.local/share/lordos/vault-cloud/%s/state", g_home, vault);
    int f = open(p, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    ssize_t n = f >= 0 ? read(f, t, sizeof t) : -1;
    if (f >= 0) close(f);
    return n <= 0 || vc_parse(r, t, (size_t)n) || !object_ok(r->object) ? -1 : 0;
}

/* ---- the work, in each one's own thread; mu isn't held while something is waited for ---- */

/* what is known now, kept before anything is done with it. -1: it can't be kept, and then nothing is sent */
static int keep(Vc *v, const VcRec *r) {
    pthread_mutex_lock(&dmu);
    int bad = v->stop || state_write(v->vault, r);        /* stopped: its record may be another's by now */
    pthread_mutex_lock(&mu);
    if (!bad) v->r = *r;
    pthread_mutex_unlock(&mu);
    pthread_mutex_unlock(&dmu);
    return bad ? -1 : 0;
}
static void state(Vc *v, const char *s, const char *why) {
    pthread_mutex_lock(&mu);
    int was = v->state != s || strcmp(v->why, why);
    v->state = s;
    snprintf(v->why, sizeof v->why, "%s", why);
    pthread_mutex_unlock(&mu);
    if (was) told();
}
/* lord-vault joins what came, the file with that sum; its answer about that one, or "locked". use: an older version of this vault that the person wants.
 * An answer that comes late, or about another file, is nobody's */
static void ask_vault(Vc *v, const uint8_t sum[32], int use, char result[12]) {
    struct timespec t;
    pthread_mutex_lock(&mu);
    v->asked = 1;
    v->answered = 0;
    memcpy(v->asked_sum, sum, 32);
    pthread_mutex_unlock(&mu);
    int none = vplace_tell(v->vault, use ? "{\"op\":\"place-cloud\",\"use\":true}" : "{\"op\":\"place-cloud\"}");
    clock_gettime(CLOCK_MONOTONIC, &t);
    t.tv_sec += 180;
    pthread_mutex_lock(&mu);
    while (!none && !v->answered && !v->stop) if (pthread_cond_timedwait(&cv, &mu, &t)) break;
    snprintf(result, 12, "%s", none ? "locked" : v->answered ? v->result : "io");
    v->asked = 0;
    if (!strcmp(result, "locked")) v->open = 0;
    pthread_mutex_unlock(&mu);
}
static int same_name(const char *a, const char *stem, size_t n) { return !strncasecmp(a, stem, n) && strlen(a) > 5 && !strcasecmp(a + strlen(a) - 5, ".kdbx"); }
typedef struct { const char *own; size_t stem; char v[BESIDE][256]; int n; } Side;
static void side_one(void *u, const char *name) {
    Side *s = u;
    if (s->n < BESIDE && strlen(name) < 256 && strcmp(name, s->own) && same_name(name, s->own, s->stem)) snprintf(s->v[s->n++], 256, "%s", name);
}
/* the names in that one folder that begin as the vault's file: "Personal (conflicted copy).kdbx" */
static void look_beside(Vc *v, const VcRec *r) {
    char dir[VC_OBJECT], why[16];
    const char *sl = strrchr(r->object, '/');
    Side s = { .own = sl ? sl + 1 : r->object };
    snprintf(dir, sizeof dir, "%.*s", sl ? (int)(sl - r->object) : 0, r->object);
    s.stem = strlen(s.own) > 5 ? strlen(s.own) - 5 : 0;
    if (!s.stem || co_names(r->account, dir, side_one, &s, why)) return;
    pthread_mutex_lock(&mu);
    memcpy(v->beside, s.v, sizeof s.v);
    v->nbeside = s.n;
    pthread_mutex_unlock(&mu);
}
/* the copy the person said: brought and joined as another version of this vault. The object of the vault isn't touched by this, nor the copy */
static const char *join_side(Vc *v, const VcRec *r, const char *name, char why[16]) {
    char rel[VC_OBJECT + 256], res[12];
    const char *sl = strrchr(r->object, '/');
    int n = snprintf(rel, sizeof rel, "%.*s%s", sl ? (int)(sl + 1 - r->object) : 0, r->object, name);
    if (n < 0 || n >= VC_OBJECT || !same_name(name, sl ? sl + 1 : r->object, strlen(sl ? sl + 1 : r->object) - 5)) return "error";
    uint8_t sum[32];
    if (co_bring(r->account, rel, v->vault, CO_IN, OBJ_MAX, why)) return why;
    int f = co_open(v->vault, CO_IN, OBJ_MAX, sum);
    if (f < 0) return "error";
    close(f);
    ask_vault(v, sum, 0, res);
    co_drop(v->vault, CO_IN);
    if (strcmp(res, "joined") && strcmp(res, "weaker")) { snprintf(why, 16, "%s", res); return why; }
    return "";
}

/* one round. Seconds until the next; *why: it couldn't be, and what for */
static double round_(Vc *v, char why[16]) {
    VcRec r;
    CoStat s, s2;
    VcHere h = { 0 };
    char force[8], side[256], res[12], late[12];
    uint8_t sum[32], said[32] = { 0 };
    int use = 0;
    why[0] = 0;
    pthread_mutex_lock(&mu);
    int other = 0;
    for (int i = 0; i < VLIST_MAX; i++) other |= &vcs[i] != v && vcs[i].used && !strcmp(vcs[i].vault, v->vault);
    pthread_mutex_unlock(&mu);
    if (other) return 0.1;                                  /* the one before is still finishing what it was at */
    for (int turn = 0; turn < 10; turn++) {
        pthread_mutex_lock(&mu);
        r = v->r;
        int open = v->open, doubt = v->doubt, stop = v->stop;
        v->here_moved = 0;
        snprintf(force, sizeof force, "%s", v->force);
        snprintf(side, sizeof side, "%s", v->side);
        snprintf(late, sizeof late, "%s", v->late);
        if (memcmp(v->late_sum, r.brought, 32)) late[0] = 0;      /* it was about one that isn't the one that waits */
        if (!strcmp(force, "send") || !strcmp(force, "use")) memcpy(said, v->force_sum, 32);
        v->force[0] = v->side[0] = v->late[0] = 0;
        pthread_mutex_unlock(&mu);
        if (stop) return 0;
        if (late[0] && !vc_done(&r, late)) { if (!r.need[0]) co_drop(v->vault, CO_IN); if (keep(v, &r)) { snprintf(why, 16, "error"); return 0; } }
        if (vplace_with(v->vault) == VPLACE_NONE) { state(v, "away", ""); return 60; }
        if (side[0]) { state(v, "join", ""); join_side(v, &r, side, why); if (why[0]) return 0; continue; }
        if (co_look(r.account, r.object, &s, why)) return 0;
        int ours = 0, fd = vplace_file(v->vault, h.sha, &ours);
        h.have = fd >= 0;
        h.ours = ours;
        h.doubt = doubt;
        if ((!strcmp(force, "send") || !strcmp(force, "use")) && (!r.have_brought || memcmp(said, r.brought, 32))) force[0] = 0;      /* they were told about another one */
        if (force[0] && strcmp(force, "now") && strcmp(force, "use") && !vc_force(&r, force, &s) && keep(v, &r)) { if (fd >= 0) close(fd); snprintf(why, 16, "error"); return 0; }
        if (!strcmp(force, "now") && r.need[0] && strcmp(r.need, "gone")) r.need[0] = 0;      /* looked at again: something here may have changed */
        if (!strcmp(force, "use") && (!strcmp(r.need, "older") || !strcmp(r.need, "format"))) { r.need[0] = 0; use = 1; }
        int next = vc_next(&r, &h, &s, open);
        if (next == VC_BRING) {
            if (fd >= 0) close(fd);
            state(v, "bring", "");
            if (co_bring(r.account, r.object, v->vault, CO_IN, OBJ_MAX, why)) {
                if (strcmp(why, "big")) return 0;
                r.have_brought = 1; memset(r.brought, 0, 32); r.brought_at = s; snprintf(r.need, sizeof r.need, "big");      /* no vault is so: the person sees it */
                why[0] = 0;
                if (keep(v, &r)) { snprintf(why, 16, "error"); return 0; }
                continue;
            }
            int f = co_look(r.account, r.object, &s2, why) ? -2 : co_open(v->vault, CO_IN, OBJ_MAX, sum);
            if (f == -2) return 0;
            if (f >= 0) close(f);
            if (f < 0) { snprintf(why, 16, "error"); return 0; }
            if (!co_same(&s, &s2) && (s.hash[0] || s.when[0])) continue;      /* another one was put there meanwhile */
            pthread_mutex_lock(&mu);
            v->late[0] = 0;                               /* what was said was about the one before */
            pthread_mutex_unlock(&mu);
            if (!vc_came(&r, &h, &s2, sum)) { co_drop(v->vault, CO_IN); pthread_mutex_lock(&mu); v->doubt = 0; pthread_mutex_unlock(&mu); }
            if (keep(v, &r)) { snprintf(why, 16, "error"); return 0; }
            continue;
        }
        if (next == VC_JOIN) {
            if (fd >= 0) close(fd);
            int f = co_open(v->vault, CO_IN, OBJ_MAX, sum);
            if (f >= 0) close(f);
            if (f < 0 || memcmp(sum, r.brought, 32)) { r.have_brought = 0; memset(&r.brought_at, 0, sizeof r.brought_at); if (keep(v, &r)) { snprintf(why, 16, "error"); return 0; } continue; }      /* it isn't here any more: again */
            state(v, "join", "");
            ask_vault(v, r.brought, use && !memcmp(said, r.brought, 32), res);
            if (!strcmp(res, "locked")) continue;
            if (vc_done(&r, res)) { snprintf(why, 16, "later"); return 0; }
            if (strcmp(r.need, "key")) co_drop(v->vault, CO_IN);      /* it is there while it comes; one that waits for the person is brought again */
            if (keep(v, &r)) { snprintf(why, 16, "error"); return 0; }
            continue;
        }
        if (next == VC_SEND) {
            state(v, "send", "");
            int bad = co_put(v->vault, fd, OBJ_MAX, sum);
            close(fd);
            if (bad) { snprintf(why, 16, "error"); return 0; }
            if (memcmp(sum, h.sha, 32)) continue;         /* saved meanwhile */
            if (s.there == 1 && !s.hash[0]) {             /* nothing tells one from another but its bytes */
                int f = co_bring(r.account, r.object, v->vault, CO_BACK, OBJ_MAX, why) ? -1 : co_open(v->vault, CO_BACK, OBJ_MAX, sum);
                if (f >= 0) close(f);
                co_drop(v->vault, CO_BACK);
                if (why[0] || f < 0) { if (!why[0]) snprintf(why, 16, "error"); return 0; }
                if (!r.have_there || memcmp(sum, r.there, 32)) { memset(&r.at, 0, sizeof r.at); r.have_there = 0; memset(r.there, 0, 32); if (keep(v, &r)) { snprintf(why, 16, "error"); return 0; } continue; }
            }
            r.have_sending = 1;
            memcpy(r.sending, h.sha, 32);
            if (keep(v, &r)) { snprintf(why, 16, "error"); return 0; }
            if (co_look(r.account, r.object, &s2, why)) return 0;      /* right before: what is there is what was read, or nothing */
            if (s2.there != s.there || (s.there == 1 && !co_same(&s, &s2))) continue;
            if (v->stop) return 0;
            if (co_send(r.account, v->vault, r.object, why)) return 0;
            co_drop(v->vault, CO_OUT);
            if (co_look(r.account, r.object, &s, why)) return 0;
            int f = s.there != 1 || co_bring(r.account, r.object, v->vault, CO_BACK, OBJ_MAX, why) ? -1 : co_open(v->vault, CO_BACK, OBJ_MAX, sum);
            if (f >= 0) close(f);
            co_drop(v->vault, CO_BACK);
            if (f < 0) { if (!why[0]) snprintf(why, 16, "error"); return 0; }
            if (co_look(r.account, r.object, &s2, why)) return 0;
            if (memcmp(sum, h.sha, 32) || !co_same(&s, &s2)) continue;      /* not ours, or not whole: it is read as anything else that is there */
            vc_sent(&r, &s2, sum);
            if (keep(v, &r)) { snprintf(why, 16, "error"); return 0; }
            continue;
        }
        if (fd >= 0) close(fd);
        if (next == VC_NEED) { if (memcmp(&r, &v->r, sizeof r)) keep(v, &r); state(v, "need", r.need); return PACE(vc_wait(0, open)); }
        if (next == VC_OPEN && open && !r.have_brought) { state(v, "look", ""); return PACE(20); }      /* its lord-vault is about to read it, or to write it */
        if (next == VC_OPEN) { state(v, "open", r.have_brought ? "theirs" : "here"); return PACE(vc_wait(0, 0)); }
        if (next == VC_AWAY) { state(v, "away", ""); return PACE(60); }
        r.checked = (long long)time(NULL);
        keep(v, &r);
        look_beside(v, &r);
        pthread_mutex_lock(&mu);
        v->doubt = 0;
        pthread_mutex_unlock(&mu);
        state(v, "ok", "");
        told();
        return PACE(vc_wait(0, open));
    }
    snprintf(why, 16, "later");                           /* it doesn't settle: somebody writes there all the time */
    return 0;
}

static void *work(void *arg) {
    Vc *v = arg;
    char why[16], acc[16];
    pthread_mutex_lock(&mu);
    while (!v->stop) {
        double now = mono();
        if (now < v->due) {
            double w = v->due - now, most = PACE(15);
            struct timespec t;
            clock_gettime(CLOCK_MONOTONIC, &t);
            if (w > most) w = most;
            t.tv_sec += (time_t)w;
            if ((t.tv_nsec += (long)((w - (double)(time_t)w) * 1e9)) >= 1000000000) { t.tv_nsec -= 1000000000; t.tv_sec++; }
            pthread_cond_timedwait(&cv, &mu, &t);
            if (v->fails && v->acc_bad && !v->stop) {      /* the account, or the network, is back */
                char id[16];
                memcpy(id, v->r.account, sizeof id);
                pthread_mutex_unlock(&mu);
                co_account(id, acc);
                pthread_mutex_lock(&mu);
                if (!acc[0]) { v->acc_bad = 0; v->due = 0; }
            }
            continue;
        }
        v->due = now + 1e9;                               /* what happens meanwhile makes it sooner */
        pthread_mutex_unlock(&mu);
        double next = round_(v, why);
        if (why[0]) { state(v, "wait", why); co_account(v->r.account, acc); } else acc[0] = 0;
        pthread_mutex_lock(&mu);
        v->fails = why[0] ? v->fails + 1 : 0;
        v->acc_bad = acc[0] != 0;
        if (why[0]) next = !strcmp(why, "later") ? PACE(60) : PACE(vc_wait(v->fails, v->open));
        if (mono() + next < v->due) v->due = mono() + next;
    }
    v->used = 0;
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
    return NULL;
}
static int start(Vc *v) {
    pthread_t t;
    v->state = "look";
    if (pthread_create(&t, NULL, work, v)) { v->used = 0; return -1; }
    pthread_detach(t);
    return 0;
}

/* ---- from who keeps the vaults: with that vault held, so nothing is asked of it here ---- */

static int on_open(const char *vault) {
    uint8_t sum[32];
    pthread_mutex_lock(&mu);
    Vc *v = of(vault);
    int is = v && (v->asked || !strcmp(v->r.need, "key"));      /* or the person is giving its password */
    pthread_mutex_unlock(&mu);
    return is ? co_open(vault, CO_IN, OBJ_MAX, sum) : -1;
}
static void on_done(const char *vault, const char *result, const uint8_t sum[32], int theirs) {
    pthread_mutex_lock(&mu);
    Vc *v = of(vault);
    if (v && strlen(result) < sizeof v->result) {
        v->theirs = theirs;
        if (v->asked && (!memcmp(sum, v->asked_sum, 32) || !strcmp(result, "locked") || !strcmp(result, "io"))) { snprintf(v->result, sizeof v->result, "%s", result); v->answered = 1; pthread_cond_broadcast(&cv); }
        else if (!v->asked && !strcmp(v->r.need, "key") && !memcmp(sum, v->r.brought, 32)) { memcpy(v->late_sum, sum, 32); snprintf(v->late, sizeof v->late, "%s", result); v->due = 0; pthread_cond_broadcast(&cv); }
    }
    pthread_mutex_unlock(&mu);
}
static void on_event(const char *vault, int what) {
    pthread_mutex_lock(&mu);
    Vc *v = of(vault);
    if (v) {
        double at = mono() + (what == VPC_SAVED ? PACE(10) : PACE(1));
        if (what == VPC_OPENED && !v->open) v->open = v->doubt = 1;
        if (what == VPC_CLOSED) v->open = 0;
        if ((what == VPC_CLOSED || what == VPC_GONE) && v->asked && !v->answered) {      /* the one that was asked won't answer */
            snprintf(v->result, sizeof v->result, "%s", what == VPC_GONE ? "io" : "locked");
            v->answered = 1;
            pthread_cond_broadcast(&cv);
        }
        if (what == VPC_SAVED) v->here_moved = 1;
        if (what != VPC_CLOSED && what != VPC_GONE && at < v->due) { v->due = at; pthread_cond_broadcast(&cv); }
    }
    pthread_mutex_unlock(&mu);
}

/* ---- for the person ---- */

const char *vcloud_on(unsigned no, const char *account, const char *object) {
    char id[33], why[16];
    VcRec r = { 0 };
    const char *e = vplace_identity(no, id);
    if (e) return e;
    co_account(account, why);
    if (!strcmp(why, "removed")) return "removed";
    if (!object_ok(object)) return "name";
    snprintf(r.account, sizeof r.account, "%s", account);
    snprintf(r.object, sizeof r.object, "%s", object);
    pthread_mutex_lock(&mu);
    for (int i = 0; i < VLIST_MAX; i++) if (vcs[i].used && strcmp(vcs[i].vault, id) && !strcmp(vcs[i].r.account, account) && !strcasecmp(vcs[i].r.object, object)) { pthread_mutex_unlock(&mu); return "taken"; }
    pthread_mutex_unlock(&mu);
    vcloud_off(no);
    pthread_mutex_lock(&dmu);
    int no_disk = state_write(id, &r);
    pthread_mutex_unlock(&dmu);
    if (no_disk) return "io";
    pthread_mutex_lock(&mu);
    Vc *v = NULL;
    for (int i = 0; !v && i < VLIST_MAX; i++) if (!vcs[i].used) v = &vcs[i];
    int bad = !v;
    if (v) {
        memset(v, 0, sizeof *v);
        v->used = v->doubt = v->open = 1;                 /* the person is in it */
        memcpy(v->vault, id, 33);
        v->r = r;
        bad = start(v);
    }
    pthread_mutex_unlock(&mu);
    told();
    return bad ? "io" : NULL;
}
static void forget(const char *id) {
    char dir[PATH_MAX];
    co_drop(id, -1);
    if (folder(id, dir, sizeof dir)) return;
    int d = open(dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (d >= 0) { unlinkat(d, "state", 0); unlinkat(d, "state.new", 0); close(d); }
    rmdir(dir);
}
const char *vcloud_off(unsigned no) {
    char id[33] = "";
    vplace_identity(no, id);
    return vcloud_off_id(id);
}
const char *vcloud_off_id(const char *id) {
    pthread_mutex_lock(&mu);
    Vc *v = id[0] ? of(id) : NULL;
    if (v) { v->stop = 1; pthread_cond_broadcast(&cv); }
    pthread_mutex_unlock(&mu);
    if (!v) return "off";
    pthread_mutex_lock(&dmu);                             /* its thread may be waiting for the network: it writes no more */
    forget(id);
    pthread_mutex_unlock(&dmu);
    told();
    return NULL;
}
const char *vcloud_do(unsigned no, const char *what, const char *name) {
    static const char *const w[] = { "now", "send", "again", "use", "join", NULL };
    char id[33] = "";
    int k = 0;
    while (w[k] && strcmp(w[k], what)) k++;
    if (!w[k]) return "bad";
    vplace_identity(no, id);
    pthread_mutex_lock(&mu);
    Vc *v = id[0] ? of(id) : NULL;
    const char *e = v ? NULL : "off";
    if (v && k == 4) {
        int hit = 0;
        for (int i = 0; i < v->nbeside; i++) hit |= !strcmp(v->beside[i], name ? name : "");
        if (!hit) e = "bad"; else snprintf(v->side, sizeof v->side, "%s", name);
    } else if (v) {
        char h[65];
        hex_encode(v->r.brought, 32, h);
        if ((k == 1 || k == 3) && (!v->r.have_brought || !name || strcmp(h, name))) e = "bad";      /* it is another one by now */
        else { snprintf(v->force, sizeof v->force, "%s", what); memcpy(v->force_sum, v->r.brought, 32); }
    }
    if (!e) { v->due = 0; v->doubt = 1; pthread_cond_broadcast(&cv); }
    pthread_mutex_unlock(&mu);
    return e;
}

static size_t jesc(char *out, size_t n, const char *s) {
    size_t o = 0;
    for (; *s && o + 7 < n; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { out[o++] = '\\'; out[o++] = (char)c; }
        else if (c < 0x20) o += (size_t)snprintf(out + o, n - o, "\\u%04x", c);
        else out[o++] = (char)c;
    }
    out[o] = 0;
    return o;
}
static void on_json(const char *vault, char *out, size_t n) {
    char ob[2 * VC_OBJECT], b[600], h[65];
    size_t o = 0;
    out[0] = 0;
    pthread_mutex_lock(&mu);
    const Vc *v = vault[0] ? of(vault) : NULL;
    if (v) {
        jesc(ob, sizeof ob, v->r.object);
        hex_encode(v->r.brought, 32, h);
        int k = snprintf(out, n, ",\"cloud\":{\"account\":\"%s\",\"object\":\"%s\",\"state\":\"%s\",\"why\":\"%s\",\"which\":\"%s\",\"checked\":%lld,\"theirs\":%s,\"beside\":[",
                         v->r.account, ob, v->state, v->why, v->r.have_brought ? h : "", v->r.checked, v->theirs ? "true" : "false");
        o = k > 0 ? (size_t)k : n;
        for (int i = 0; i < v->nbeside && o + 8 < n; i++) {
            jesc(b, sizeof b, v->beside[i]);
            if (o + strlen(b) + 8 >= n) break;
            o += (size_t)snprintf(out + o, n - o, "%s\"%s\"", i ? "," : "", b);
        }
        if (o + 3 < n) snprintf(out + o, n - o, "]}"); else out[0] = 0;
    }
    pthread_mutex_unlock(&mu);
}
char *vcloud_accounts(void) { return co_accounts_json(); }

typedef struct { char account[16], object[VC_OBJECT], folder[128]; void (*done)(void *, const char *); void *u; } Fetch;
static pthread_mutex_t fmu = PTHREAD_MUTEX_INITIALIZER;
static void *fetch(void *arg) {
    Fetch *f = arg;
    char *j = malloc(8 * PATH_MAX), why[16] = "";
    uint8_t sum[32];
    const char *e = NULL, *sl = strrchr(f->object, '/');
    pthread_mutex_lock(&fmu);
    if (!j) snprintf(why, sizeof why, "error");
    else if (!co_bring(f->account, f->object, "new", CO_IN, OBJ_MAX, why)) {
        int fd = co_open("new", CO_IN, OBJ_MAX, sum);
        unsigned to = fd >= 0 ? vplace_came(fd, f->folder, sl ? sl + 1 : f->object, &e, j, 8 * PATH_MAX) : 0;
        if (fd >= 0) close(fd);
        if (!to) snprintf(why, sizeof why, "%s", e ? e : "error");
    }
    co_drop("new", -1);
    pthread_mutex_unlock(&fmu);
    char b[64];
    snprintf(b, sizeof b, "{\"error\":\"%s\"}", why);
    f->done(f->u, why[0] ? b : j);
    free(j);
    free(f);
    return NULL;
}
void vcloud_fetch(const char *account, const char *object, const char *to, void (*done)(void *u, const char *json), void *u) {
    Fetch *f = object_ok(object) && strlen(to) < sizeof f->folder && strlen(account) < sizeof f->account ? calloc(1, sizeof *f) : NULL;
    pthread_t t;
    if (f) {
        snprintf(f->account, sizeof f->account, "%s", account);
        snprintf(f->object, sizeof f->object, "%s", object);
        snprintf(f->folder, sizeof f->folder, "%s", to);
        f->done = done;
        f->u = u;
    }
    if (f && !pthread_create(&t, NULL, fetch, f)) { pthread_detach(t); return; }
    free(f);
    done(u, "{\"error\":\"name\"}");
}

int vcloud_init(const char *home, void (*changed)(void)) {
    static int once;
    static const VPlaceCloud hooks = { on_open, on_done, on_event, on_json };
    char p[PATH_MAX + 64];
    if (once || !home || !realpath(home, g_home)) return once ? 0 : -1;
    once = 1;
    pthread_condattr_t a;
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_cond_init(&cv, &a);
    changed_fn = changed;
    co_set_folder(folder);
    vplace_set_cloud(&hooks);
    snprintf(p, sizeof p, "%s/.local/share/lordos/vault-cloud", g_home);
    DIR *d = opendir(p);
    int n = 0;
    pthread_mutex_lock(&mu);
    for (struct dirent *e; d && n < VLIST_MAX && (e = readdir(d));) {
        if (!strcmp(e->d_name, "new")) { co_drop("new", -1); continue; }
        if (!id_ok(e->d_name)) continue;
        Vc *v = &vcs[n];
        memset(v, 0, sizeof *v);
        memcpy(v->vault, e->d_name, 33);
        if (state_read(v->vault, &v->r)) { co_drop(e->d_name, -1); continue; }
        co_drop(e->d_name, CO_OUT);                       /* what was on its way when it was cut comes, or goes, again. What came whole waits */
        co_drop(e->d_name, CO_BACK);
        if (!v->r.have_brought) co_drop(e->d_name, CO_IN);
        v->used = 1;
        v->due = mono() + PACE(20);                       /* the desktop first */
        if (!start(v)) n++;
    }
    pthread_mutex_unlock(&mu);
    if (d) closedir(d);
    return 0;
}
#ifdef VPLACE_TEST
int vcloud_test_state(const char *vault) { VcRec r; return state_read(vault, &r); }
int vcloud_test_rest(unsigned no) {
    char id[33] = "";
    vplace_identity(no, id);
    pthread_mutex_lock(&mu);
    Vc *v = of(id);
    int r = !v || (strcmp(v->state, "look") && v->due > mono() + 0.2 && v->due < mono() + 1e8 && !v->here_moved);
    pthread_mutex_unlock(&mu);
    return r;
}
#endif
