/* castperm.c — see castperm.h */
#include "castperm.h"
#include "launchid.h"
#include "perms.h"
#include "../apps.h"
#include "../pkg/status.h"

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define DPKG_INFO "/var/lib/dpkg/info"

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

int castperm_get(const char *who) {
    if (!castperm_name_ok(who)) return CASTPERM_ASK;
    PermState s = perm_get(who, PERM_SCREEN);
    return s == PERM_ALLOW ? CASTPERM_ALLOW : s == PERM_DENY ? CASTPERM_DENY : CASTPERM_ASK;
}

int castperm_set(const char *who, int state) {
    if (!castperm_name_ok(who)) return -1;
    return perm_set(who, PERM_SCREEN, state == CASTPERM_ALLOW ? PERM_ALLOW : state == CASTPERM_DENY ? PERM_DENY : PERM_ASK);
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
    char mine[PATH_MAX] = "", brought[128] = "", prog[PATH_MAX], file[PATH_MAX], theirs[128];
    int m = perm_list(all, 512), read = 0;
    for (int i = 0; i < m; i++) {
        if (all[i].perm != PERM_SCREEN || all[i].state != PERM_DENY || strncmp(all[i].app, "desktop:", 8)) continue;
        if (!read) {
            read = 1;
            if (sure ? apps_system_program(who + 8, mine, sizeof mine) : file_of(pid, mine, sizeof mine)) return 0;
            if (!sure && dpkg_owner(DPKG_INFO, mine, brought, sizeof brought)) brought[0] = 0;
        }
        const char *id = all[i].app + 8;
        int same = !apps_system_program(id, prog, sizeof prog) && !strcmp(prog, mine);
        if (!same && !sure && brought[0])
            same = !apps_system_file(id, file, sizeof file) && !dpkg_owner(DPKG_INFO, file, theirs, sizeof theirs) && !strcmp(brought, theirs);
        if (same) { snprintf(out, n, "%s", all[i].app); return 1; }
    }
    return 0;
}
