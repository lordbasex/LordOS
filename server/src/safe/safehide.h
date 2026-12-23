/* safehide.h — the names of the files inside a safe don't go into LordOS's logs (docs/ENCRYPTED-DISKS.md section 7). Used by
 * lordlog.c's stamping child, where every line of lord-server's and the shell's passes. libc only.
 *
 * In a line that names something under /media/<user>/<disk>/, what comes after the disk is cut unless that disk is mounted now
 * and is not a safe's: a safe that has just closed looks like a disk that isn't there, so both are cut. The names have spaces,
 * so nothing says where a path ends: the rest of the line goes with it, and "*" stands for it. */
#ifndef LORD_SAFE_SAFEHIDE_H
#define LORD_SAFE_SAFEHIDE_H

#include "../disk/safedm.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 1: base ("/media/ana/Papers", n bytes, as written) is a mounted disk that isn't a safe's. sys and proc: "/sys", "/proc" */
static inline int safehide_plain_disk(const char *base, size_t n, const char *sys, const char *proc) {
    char p[512], *line = NULL;
    size_t cap = 0;
    int plain = 0;
    snprintf(p, sizeof p, "%s/self/mountinfo", proc);
    FILE *f = fopen(p, "re");
    while (f && getline(&line, &cap, f) > 0) {
        unsigned ma, mi;
        int at = 0;
        if (sscanf(line, "%*u %*u %u:%u %*s %n", &ma, &mi, &at) != 2 || !at) continue;
        char *m = line + at, *o = m, *e = m + strcspn(m, " \n");
        for (char *s = m; s < e; s++) {
            if (s[0] == '\\' && e - s > 3 && s[1] >= '0' && s[1] <= '3') { *o++ = (char)((s[1] - '0') * 64 + (s[2] - '0') * 8 + (s[3] - '0')); s += 3; }
            else *o++ = *s;
        }
        if ((size_t)(o - m) != n || memcmp(m, base, n)) continue;
        char u[64] = "";
        snprintf(p, sizeof p, "%s/dev/block/%u:%u/dm/uuid", sys, ma, mi);
        FILE *d = fopen(p, "re");
        if (d) { if (!fgets(u, sizeof u, d)) u[0] = 0; fclose(d); }
        plain = strncmp(u, SAFEDM_UUID, sizeof SAFEDM_UUID - 1) != 0;
    }
    free(line);
    if (f) fclose(f);
    return plain;
}

/* The other ways a safe was reached by, a link in the home (safelist.c writes them, one a line, in the session's runtime folder) */
#define SAFEHIDE_FILE "safe-folders"

/* cuts line in place; the new length. ways: that file, or NULL */
static inline size_t safehide(char *line, size_t n, const char *sys, const char *proc, const char *ways) {
    FILE *w = ways && strchr(line, '/') ? fopen(ways, "re") : NULL;
    char *one = NULL;
    size_t cap = 0;
    while (w && getline(&one, &cap, w) > 0) {
        size_t l = strcspn(one, "\n");
        one[l] = 0;
        for (char *p = l ? strstr(line, one) : NULL; p; p = strstr(p + 1, one)) if (p[l] == '/' && p[l + 1]) { p[l + 1] = '*'; p[l + 2] = 0; n = (size_t)(p + l + 2 - line); }
    }
    free(one);
    if (w) fclose(w);
    for (char *p = line; (p = strstr(p, "/media/")); p += 7) {
        char *user = p + 7, *disk = strchr(user, '/');
        if (!disk || disk == user || !disk[1]) continue;
        char *rest = strchr(disk + 1, '/');
        if (!rest || !rest[1] || safehide_plain_disk(p, (size_t)(rest - p), sys, proc)) continue;
        rest[1] = '*';
        rest[2] = 0;
        return (size_t)(rest + 2 - line);
    }
    return n;
}

#endif
