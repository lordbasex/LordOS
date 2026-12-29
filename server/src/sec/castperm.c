/* castperm.c — see castperm.h */
#include "castperm.h"
#include "launchid.h"
#include "perms.h"
#include "../apps.h"
#include "../pkg/status.h"
#include "../admin.h"
#include "../remote/sharegrant.h"

#include <ctype.h>
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

int castperm_name_ok(const char *who) {
    if (!who || (strncmp(who, "desktop:", 8) && strncmp(who, "flatpak:", 8)) || !who[8] || strlen(who) >= 128) return 0;
    for (const char *p = who + 8; *p; p++) if (!isalnum((unsigned char)*p) && !strchr("._-", *p)) return 0;
    return who[8] != '.' && who[8] != '-' && !strstr(who + 8, "..");
}

int castperm_tell(int pid, int pidfd, const char *scope, char *out, size_t n) {
    if (n) out[0] = 0;
    if (scope && !strncmp(scope, "flatpak:", 8)) {
        int w = snprintf(out, n, "%s", scope);
        return w > 0 && (size_t)w < n;
    }
    if (launchid_of(pid, pidfd, out, n)) return 0;
    if (scope && scope[0] && strcmp(scope, out)) { out[0] = 0; return 0; }      /* two answers: none */
    return 1;
}

/* Answers that couldn't be written down (a full disk, a name that isn't kept): they hold until the session ends. */
#define HELD_MAX 64
static struct { char who[128]; int state; } held[HELD_MAX];
static int nheld;

static int held_find(const char *who) {
    for (int i = 0; i < nheld; i++) if (!strcmp(held[i].who, who)) return i;
    return -1;
}

int castperm_get(const char *who) {
    if (!who || !who[0]) return CASTPERM_ASK;
    int h = held_find(who);
    if (h >= 0) return held[h].state;
    if (!castperm_name_ok(who)) return CASTPERM_ASK;
    PermState s = perm_get(who, PERM_SCREEN);
    return s == PERM_ALLOW ? CASTPERM_ALLOW : s == PERM_DENY ? CASTPERM_DENY : CASTPERM_ASK;
}

/* What is installed under that name now: 1 and "deb:<package>" or "flatpak:<installation>/<arch>/<branch>@<origin>" in out,
 * 0 nothing (or nothing that says where it came from), -1 the packages' lists aren't in hand. */
static int installed(const char *who, char *out, size_t n) {
    char file[PATH_MAX], pkg[128], ref[SG_EXE_MAX - 16];
    int w;
    if (!strncmp(who, "flatpak:", 8)) {
        if (apps_flatpak_ref(who + 8, ref, sizeof ref)) return 0;
        w = snprintf(out, n, "flatpak:%s", ref);
    } else {
        if (apps_system_file(who + 8, file, sizeof file)) return 0;
        if (!dpkg_owner_ready(DPKG_INFO)) return -1;
        if (dpkg_owner(DPKG_INFO, file, pkg, sizeof pkg)) return 0;
        w = snprintf(out, n, "deb:%s", pkg);
    }
    return w > 0 && (size_t)w < n;
}

/* What was installed when the person turned it on, from root's file; NULL: it isn't on there. */
static int unread;                              /* the last time, the file was there and couldn't be read */
static const SgStore *whole_store(void) {
    static SgStore s;
    char path[96];
    sg_path(getuid(), path, sizeof path);
    unread = sg_load(path, &s) == -2;
    return &s;
}
static const char *whole_tie(const char *who) {
    const SgStore *s = whole_store();
    for (int i = 0; i < s->n; i++) if (s->e[i].perm == SG_WHOLE && s->e[i].state == SG_ALLOW && !strcmp(s->e[i].id, who)) return s->e[i].exe;
    return NULL;
}
/* Turned off, whatever the file says until root has written it (or this session ends); with no room for one more, all are. */
#define OFF_MAX 64
static char whole_off[OFF_MAX][128];
static int noff, off_all;
static int off_find(const char *who) { for (int i = 0; i < noff; i++) if (!strcmp(whole_off[i], who)) return i; return -1; }
static int is_off(const char *who) { return off_all || off_find(who) >= 0; }
/* What root was asked and hasn't answered yet, in order. */
#define ASKED_MAX 16
static struct { int id, on; char who[128]; } asked[ASKED_MAX];
static int nasked;
static int asked_find(const char *who) { for (int i = 0; i < nasked; i++) if (!strcmp(asked[i].who, who)) return i; return -1; }
static void (*whole_fn)(const char *who, int ok);
void castperm_on_whole(void (*fn)(const char *who, int ok)) { whole_fn = fn; }

static int whole_ask(const char *who, int on, const char *tie) {
    char arg[SG_ID_MAX + SG_EXE_MAX + 32];
    int n = snprintf(arg, sizeof arg, "%s screen-whole %s%s%s", who, on ? "allow" : "ask", tie ? " " : "", tie ? tie : "");
    int id = nasked < ASKED_MAX && n > 0 && (size_t)n < sizeof arg ? admin_send("share-grant", arg, (size_t)n) : -1;
    if (id <= 0) return -1;
    asked[nasked].id = id;
    asked[nasked].on = on;
    snprintf(asked[nasked++].who, sizeof asked[0].who, "%s", who);
    return 0;
}
int castperm_admin_reply(int id, const char *kind) {
    int i = 0;
    while (i < nasked && asked[i].id != id) i++;
    if (id <= 0 || i == nasked) return 0;
    int ok = !strcmp(kind, "OK");
    if (!ok && strcmp(kind, "ERR")) return 1;
    char who[128];
    memcpy(who, asked[i].who, sizeof who);
    memmove(&asked[i], &asked[i + 1], sizeof asked[0] * (size_t)(--nasked - i));
    int o = off_find(who);
    if (ok && asked_find(who) < 0 && o >= 0) memmove(whole_off[o], whole_off[o + 1], sizeof whole_off[0] * (size_t)(--noff - o));      /* the file says it now */
    if (whole_fn) whole_fn(who, ok);
    return 1;
}

/* Turned on while the packages' lists weren't in hand (the session just began, a package changed): castperm_sweep does it once
 * they are, or says it couldn't after WANT_MS. */
#define WANT_MAX 8
#define WANT_MS 15000
static struct { char who[128]; long long until; } want[WANT_MAX];
static int nwant;
static long long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000LL + t.tv_nsec / 1000000; }
static void want_drop(const char *who) {
    for (int i = nwant; i-- > 0;) if (!strcmp(want[i].who, who)) memmove(&want[i], &want[i + 1], sizeof want[0] * (size_t)(--nwant - i));
}
static int whole_wants(void) {
    static long long next;
    if (!nwant) return 0;
    long long now = now_ms(), last = 0;
    for (int i = 0; i < nwant; i++) if (want[i].until > last) last = want[i].until;
    int first = last - now > WANT_MS - 1000;                                  /* a reading takes less; after that dpkg is at work */
    if (!first && now < next) return 2;
    int ready = castperm_ready();
    next = now + 1000;
    for (int i = 0; i < nwant;) {
        if (!ready && now_ms() < want[i].until) { i++; continue; }
        char who[128];
        memcpy(who, want[i].who, sizeof who);
        want_drop(who);
        if ((!ready || castperm_whole_set(who, 1)) && whole_fn) whole_fn(who, 0);
        if (i < nwant && !strcmp(want[nwant - 1].who, who)) break;          /* they changed just now: it waits again */
    }
    return !nwant ? 0 : first ? 1 : 2;
}

int castperm_whole_saved(const char *who) {
    return castperm_get(who) == CASTPERM_ALLOW && castperm_name_ok(who) && held_find(who) < 0 && !is_off(who) && whole_tie(who);
}
int castperm_whole(const char *who) {
    char now[SG_EXE_MAX];
    const char *was = castperm_whole_saved(who) ? whole_tie(who) : NULL;
    return was && installed(who, now, sizeof now) == 1 && !strcmp(now, was);
}
int castperm_whole_set(const char *who, int on) {
    if (!castperm_name_ok(who)) return -1;
    want_drop(who);
    if (!on) {
        if (!whole_tie(who) && !unread && asked_find(who) < 0) return 0;       /* couldn't be read: it may be on there */
        if (off_find(who) < 0) { if (noff < OFF_MAX) snprintf(whole_off[noff++], sizeof whole_off[0], "%s", who); else off_all = 1; }
        return whole_ask(who, 0, NULL);
    }
    if (castperm_get(who) != CASTPERM_ALLOW || held_find(who) >= 0) return -1;
    char now[SG_EXE_MAX];
    int is = installed(who, now, sizeof now);
    if (is < 0 && nwant < WANT_MAX) {
        castperm_ready();
        snprintf(want[nwant].who, sizeof want[0].who, "%s", who);
        want[nwant++].until = now_ms() + WANT_MS;
        return 0;
    }
    if (is != 1) return -1;
    return whole_ask(who, 1, !strncmp(who, "flatpak:", 8) ? now : NULL);        /* a Debian package's, root finds by itself */
}

static int swept_once;
static unsigned swept_at;
int castperm_sweep(void) {
    static long long next;
    int wants = whole_wants();
    unsigned at = apps_changes();
    if (swept_once && at == swept_at) return wants;
    static SgStore all;                      /* asking changes what whole_store holds */
    all = *whole_store();
    int any = unread;
    for (int i = 0; i < all.n; i++) any |= all.e[i].perm == SG_WHOLE;
    if (any && now_ms() < next) return wants ? wants : 2;
    if (unread || (any && !castperm_ready())) {         /* while dpkg works they are stale as soon as they are read: once a second */
        next = now_ms() + 1000;
        return wants ? wants : 2;
    }
    for (int i = 0; any && i < all.n; i++) {
        char now[SG_EXE_MAX];
        if (all.e[i].perm != SG_WHOLE || is_off(all.e[i].id)) continue;
        int r = castperm_name_ok(all.e[i].id) ? installed(all.e[i].id, now, sizeof now) : 0;
        if (r == 0 || (r == 1 && strcmp(now, all.e[i].exe))) {
            fprintf(stderr, "portal: %s isn't the program that could see the whole screen without asking: turned off\n", all.e[i].id);
            castperm_whole_set(all.e[i].id, 0);
        }
    }
    swept_once = 1;
    swept_at = at;
    return wants;
}

int castperm_set(const char *who, int state) {
    if (!who || !who[0] || strlen(who) >= sizeof held[0].who) return -1;
    castperm_whole_set(who, 0);             /* any answer: it goes with the old one (written with what follows, or that says it wasn't) */
    int h = held_find(who);
    int kept = castperm_name_ok(who) &&
               !perm_set(who, PERM_SCREEN, state == CASTPERM_ALLOW ? PERM_ALLOW : state == CASTPERM_DENY ? PERM_DENY : PERM_ASK);
    if (h >= 0) { memmove(&held[h], &held[h + 1], sizeof held[0] * (size_t)(--nheld - h)); }
    if (kept) return 0;
    if (state != CASTPERM_DENY && !castperm_name_ok(who)) return -1;        /* a yes only for a name that says one app: it is asked again */
    if (nheld == HELD_MAX) memmove(&held[0], &held[1], sizeof held[0] * (size_t)--nheld);     /* the oldest */
    snprintf(held[nheld].who, sizeof held[0].who, "%s", who);
    held[nheld++].state = state;
    return -1;
}

/* The entry's Debian package, and whether it brought exe. -1: the lists aren't in hand (castperm_ready), and they are never
 * read here, on the thread that draws. */
static int entry_brought(const char *id, const char *exe) {
    char file[PATH_MAX], pkg[128];
    if (apps_system_file(id, file, sizeof file)) return 0;
    if (!dpkg_owner_ready(DPKG_INFO)) return -1;
    return !dpkg_owner(DPKG_INFO, file, pkg, sizeof pkg) && dpkg_brought(DPKG_INFO, pkg, exe);
}
int launchid_own(const char *app, const char *exe) { return entry_brought(app, exe) > 0; }

/* The packages' lists, read by a thread: with none of them in memory yet that is some tenths of a second of the disk, which
 * the thread that draws must not wait for. */
static atomic_int reading;                  /* 1 a thread is at it, -1 it couldn't be done (no such folder, no memory) */
static void *lists_read(void *u) {
    (void)u;
    syscall(SYS_ioprio_set, 1 /* this thread */, 0, 2 << 13 | 7 /* after everybody else, but it does get there */);
    atomic_store(&reading, dpkg_owner_warm(DPKG_INFO) ? -1 : 0);
    return NULL;
}
int castperm_ready(void) {
    pthread_t t;
    if (dpkg_owner_ready(DPKG_INFO)) return 1;
    int was = atomic_load(&reading);
    if (was == 1) return 0;
    atomic_store(&reading, was < 0 ? 0 : 1);
    if (was < 0 || pthread_create(&t, NULL, lists_read, NULL)) { atomic_store(&reading, 0); return 1; }     /* the next time, again */
    pthread_detach(t);
    return 0;
}
int castperm_any_no(void) {
    static PermEntry all[512];
    for (int i = 0; i < nheld; i++) if (held[i].state == CASTPERM_DENY) return 1;
    int m = perm_list(all, 512);
    for (int i = 0; i < m; i++) if (all[i].perm == PERM_SCREEN && all[i].state == PERM_DENY) return 1;
    return 0;
}

/* the file the process runs, as its path says (an updated one's too); 0 ok. An interpreter's says nothing of the program */
static int file_of(int pid, char *exe, size_t n) {
    static const char del[] = " (deleted)";
    char p[48];
    if (pid <= 0) return -1;
    snprintf(p, sizeof p, "/proc/%d/exe", pid);
    ssize_t l = readlink(p, exe, n - 1);
    if (l <= 0) return -1;
    exe[l] = 0;
    if ((size_t)l > sizeof del - 1 && !strcmp(exe + l - (sizeof del - 1), del)) exe[l - (sizeof del - 1)] = 0;
    return launchid_interpreter(exe) ? -1 : 0;
}

int castperm_denied(const char *who, int sure, int pid, char *out, size_t n) {
    if (n) out[0] = 0;
    if (!who) who = "";
    if (castperm_get(who) == CASTPERM_DENY) { snprintf(out, n, "%s", who); return 1; }
    if (sure && strncmp(who, "desktop:", 8)) return 0;              /* a Flatpak app: its scope says all there is */
    static PermEntry all[512];
    char mine[PATH_MAX] = "", prog[PATH_MAX];
    int m = perm_list(all, 512), read = 0, maybe = 0;
    for (int i = 0; i < nheld + m; i++) {
        const PermEntry *e = i < nheld ? NULL : &all[i - nheld];
        const char *app = e ? e->app : held[i].who;
        if (e ? e->perm != PERM_SCREEN || e->state != PERM_DENY : held[i].state != CASTPERM_DENY) continue;
        if (strncmp(app, "desktop:", 8)) continue;
        if (!read) {
            read = 1;
            if (sure ? apps_system_program(who + 8, mine, sizeof mine) : file_of(pid, mine, sizeof mine)) return 0;
        }
        int same = !apps_system_program(app + 8, prog, sizeof prog) && !strcmp(prog, mine);
        if (!same && !sure) same = entry_brought(app + 8, mine);        /* the program its package brought (Chrome's entry starts a script) */
        if (same > 0) { snprintf(out, n, "%s", app); return 1; }
        if (same < 0) maybe = -1;
    }
    return maybe;
}
