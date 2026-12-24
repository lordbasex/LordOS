/* shserved.c — see shserved.h. */
#include "shserved.h"
#include "shconf.h"
#include "../fsprotect.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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

static int inside(const char *p, const char *root) { return !strcmp(root, "/") || fsprotect_under(p, root); }

/* below: a share in dir counts too */
static int look(const char *t, const char *dir, int below) {
    Mount *m = malloc(sizeof *m), *on = malloc(sizeof *on), *o = malloc(sizeof *o);     /* on: the mount dir is in, the last one of those with the longest path */
    char *in = malloc(2 * PATH_MAX);
    size_t best = 0;
    int hit = 1, bad, found = 0, any = 0;
    if (!m || !on || !o || !in || !dir || dir[0] != '/') goto out;
    for (const char *p = t; *p;) {
        p = line(p, m, &bad);
        if (bad) continue;
        if (fsprotect_under(m->at, SH_MOUNTS)) { any = 1; continue; }
        if (!inside(dir, m->at)) continue;
        size_t l = strlen(m->at);
        if (l >= best) { best = l; *on = *m; found = 1; }
    }
    if (!any) { hit = 0; goto out; }
    if (!found) goto out;
    /* where dir is in its own file system: the same folder has one such place, whatever paths lead to it */
    snprintf(in, 2 * PATH_MAX, "%s%s", strcmp(on->root, "/") ? on->root : "", strcmp(on->at, "/") ? dir + strlen(on->at) : dir);
    if (!in[0]) strcpy(in, "/");
    hit = 0;
    for (const char *p = t; *p && !hit;) {
        p = line(p, m, &bad);
        if (bad || !fsprotect_under(m->at, SH_MOUNTS)) continue;
        if (!strcmp(m->dev, on->dev)) hit = inside(in, m->root) || (below && inside(m->root, in));
        for (const char *q = t; below && *q && !hit;) {         /* and the disks mounted somewhere in dir */
            q = line(q, o, &bad);
            if (!bad && !fsprotect_under(o->at, SH_MOUNTS) && fsprotect_under(o->at, dir) && !strcmp(o->dev, m->dev)) hit = inside(m->root, o->root) || inside(o->root, m->root);
        }
    }
out:
    free(m); free(on); free(o); free(in);
    return hit;
}
int sh_served_in(const char *t, const char *dir) { return look(t, dir, 0); }
int sh_served_below(const char *t, const char *dir) { return look(t, dir, 1); }

static char *mounts(void) {
    FILE *f = fopen(sh_mountinfo, "re");
    char *t = NULL;
    size_t n = 0;
    if (f && getdelim(&t, &n, 0, f) <= 0) { free(t); t = NULL; }
    if (f) fclose(f);
    return t;
}
static int at_served(const char *real, const void *text) { return sh_served_in(text, real); }

int sh_dir_served(const char *dir) {
    char *t = mounts();
    int hit = !t || sh_served_in(t, dir);
    free(t);
    return hit;
}
int sh_file_served(const char *path) {
    char *t = mounts();
    int hit = !t || (strstr(t, SH_MOUNTS "/") && fsprotect_walk(path, at_served, t));   /* nothing is shared: nothing to follow */
    free(t);
    return hit;
}
int sh_tree_served(const char *dir) {
    char q[PATH_MAX], *t = mounts();
    int hit = !t || (strstr(t, SH_MOUNTS "/") && (fsprotect_walk(dir, at_served, t) || fsprotect_resolve(dir, q, sizeof q) || sh_served_below(t, q)));
    free(t);
    return hit;
}
int sh_fd_served(int fd) {
    char l[64], p[PATH_MAX];
    snprintf(l, sizeof l, "/proc/self/fd/%d", fd);
    ssize_t n = readlink(l, p, sizeof p - 1);
    p[n > 0 ? n : 0] = 0;
    return p[0] != '/' || sh_file_served(p);
}
