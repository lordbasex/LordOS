/* castperm.c — see castperm.h */
#include "castperm.h"
#include "launchid.h"
#include "perms.h"
#include "../apps.h"
#include "../pkg/status.h"

#include <ctype.h>
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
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

int castperm_whole(const char *who) {
    return castperm_get(who) == CASTPERM_ALLOW && castperm_name_ok(who) && held_find(who) < 0 && perm_get(who, PERM_SCREEN_WHOLE) == PERM_ALLOW;
}
int castperm_whole_set(const char *who, int on) {
    if (!castperm_name_ok(who)) return -1;
    if (!on) return perm_get(who, PERM_SCREEN_WHOLE) == PERM_ASK ? 0 : perm_set(who, PERM_SCREEN_WHOLE, PERM_ASK);
    if (castperm_get(who) != CASTPERM_ALLOW || held_find(who) >= 0) return -1;
    if (!perm_set(who, PERM_SCREEN_WHOLE, PERM_ALLOW)) return 0;
    perm_set(who, PERM_SCREEN_WHOLE, PERM_ASK);
    return -1;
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
