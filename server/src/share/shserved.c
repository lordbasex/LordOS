/* shserved.c — see shserved.h. */
#include "shserved.h"
#include "shconf.h"
#include "../fsprotect.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *sh_mountinfo = "/proc/self/mountinfo";

typedef struct { char dev[32], root[PATH_MAX], at[PATH_MAX]; } Mount;

static void unescape(char *s) {                                 /* \040 and friends */
    char *o = s;
    for (; *s; s++) {
        if (s[0] == '\\' && s[1] >= '0' && s[1] <= '3' && s[2] >= '0' && s[2] <= '7' && s[3] >= '0' && s[3] <= '7') {
            *o++ = (char)((s[1] - '0') * 64 + (s[2] - '0') * 8 + (s[3] - '0'));
            s += 3;
        } else *o++ = *s;
    }
    *o = 0;
}
/* the line at p; its end. bad: it isn't one, or it doesn't fit */
static const char *line(const char *p, Mount *m, int *bad) {
    const char *e = strchrnul(p, '\n');
    char b[2 * PATH_MAX + 128];
    size_t n = (size_t)(e - p);
    *bad = 1;
    if (n < sizeof b) {
        memcpy(b, p, n);
        b[n] = 0;
        if (sscanf(b, "%*u %*u %31s %4095s %4095s", m->dev, m->root, m->at) == 3 && strlen(m->root) < PATH_MAX - 1 && strlen(m->at) < PATH_MAX - 1) {
            unescape(m->root);
            unescape(m->at);
            *bad = 0;
        }
    }
    return *e ? e + 1 : e;
}

int sh_served_in(const char *t, const char *dir) {
    Mount *m = malloc(sizeof *m), *on = malloc(sizeof *on);     /* on: the mount dir is in, the last one of those with the longest path */
    char *in = malloc(2 * PATH_MAX);
    size_t best = 0;
    int hit = 1, bad, found = 0, any = 0;
    if (!m || !on || !in || !dir || dir[0] != '/') goto out;
    for (const char *p = t; *p;) {
        p = line(p, m, &bad);
        if (bad) continue;
        if (fsprotect_under(m->at, SH_MOUNTS)) { any = 1; continue; }
        size_t l = strlen(m->at);
        if (strcmp(m->at, "/") && !fsprotect_under(dir, m->at)) continue;
        if (l >= best) { best = l; *on = *m; found = 1; }
    }
    if (!any) { hit = 0; goto out; }
    if (!found) goto out;
    /* where dir is in its own file system: the same folder has one such place, whatever paths lead to it */
    snprintf(in, 2 * PATH_MAX, "%s%s", strcmp(on->root, "/") ? on->root : "", strcmp(on->at, "/") ? dir + strlen(on->at) : dir);
    hit = 0;
    for (const char *p = t; *p && !hit;) {
        p = line(p, m, &bad);
        if (!bad && fsprotect_under(m->at, SH_MOUNTS)) hit = !strcmp(m->dev, on->dev) && (!strcmp(m->root, "/") || fsprotect_under(in, m->root));
    }
out:
    free(m); free(on); free(in);
    return hit;
}

int sh_dir_served(const char *dir) {
    FILE *f = fopen(sh_mountinfo, "re");
    char *t = NULL;
    size_t n = 0;
    int hit = 1;
    if (f && getdelim(&t, &n, 0, f) > 0) hit = sh_served_in(t, dir);
    free(t);
    if (f) fclose(f);
    return hit;
}

int sh_file_served(const char *file) {
    char d[PATH_MAX];
    const char *s = file ? strrchr(file, '/') : NULL;
    if (!s || (size_t)(s - file) >= sizeof d) return 1;
    memcpy(d, file, (size_t)(s - file));
    d[s - file] = 0;
    return sh_dir_served(d[0] ? d : "/");
}
