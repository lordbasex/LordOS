/* shserved.c — see shserved.h. */
#include "shserved.h"
#include "shconf.h"
#include "../fsprotect.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

const char *sh_mountinfo = "/proc/self/mountinfo";

#define FIELD (4 * PATH_MAX)                                    /* a path with each character escaped */
_Static_assert(FIELD == 16384, "the widths in line()");
typedef struct { char dev[32], root[FIELD], at[FIELD]; } Mount;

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
    char b[2 * FIELD + 128];
    size_t n = (size_t)(e - p);
    *bad = 1;
    if (n < sizeof b) {
        memcpy(b, p, n);
        b[n] = 0;
        if (sscanf(b, "%*u %*u %31s %16383s %16383s", m->dev, m->root, m->at) == 3) {
            unescape(m->root);
            unescape(m->at);
            *bad = 0;
        }
    }
    return *e ? e + 1 : e;
}

static int inside(const char *p, const char *root) { return !strcmp(root, "/") || fsprotect_under(p, root); }

/* Where dir is in its own file system: the disk, and the path from its top. The same folder has one such place, whatever paths,
 * bind mounts or disks mounted twice lead to it. 0, or -1 */
static int place(const char *t, const char *dir, char dev[32], char *in, size_t cap) {
    Mount *m = malloc(sizeof *m);
    size_t best = 0;
    int bad, r = -1;
    for (const char *p = t; m && dir && dir[0] == '/' && *p;) {
        p = line(p, m, &bad);
        if (bad || fsprotect_under(m->at, SH_MOUNTS) || !inside(dir, m->at)) continue;
        size_t l = strlen(m->at);
        if (l < best) continue;             /* the last one of those with the longest path is the one dir is on */
        best = l;
        const char *rest = strcmp(m->at, "/") ? dir + l : dir;
        int n = snprintf(in, cap, "%s%s", strcmp(m->root, "/") ? m->root : "", strcmp(rest, "/") ? rest : "");
        if (n == 0) n = snprintf(in, cap, "/");
        r = n < 0 || (size_t)n >= cap ? -1 : 0;
        memcpy(dev, m->dev, 32);
    }
    free(m);
    return r;
}

/* below: a share in dir counts too, also on a disk mounted somewhere in it */
static int look(const char *t, const char *dir, int below) {
    Mount *m = malloc(sizeof *m), *o = malloc(sizeof *o);
    char *in = malloc(2 * PATH_MAX), dev[32];
    int hit = 1, bad, known = -1;           /* -1: where dir is hasn't been needed yet */
    for (const char *p = t; m && o && in && *p;) {
        p = line(p, m, &bad);
        if (bad || !fsprotect_under(m->at, SH_MOUNTS)) continue;
        if (known < 0 && (known = !place(t, dir, dev, in, 2 * PATH_MAX)) == 0) goto out;
        if (!strcmp(m->dev, dev) && (inside(in, m->root) || (below && inside(m->root, in)))) goto out;
        for (const char *q = t; below && *q;) {
            q = line(q, o, &bad);
            if (!bad && !fsprotect_under(o->at, SH_MOUNTS) && fsprotect_under(o->at, dir) && !strcmp(o->dev, m->dev) && (inside(m->root, o->root) || inside(o->root, m->root))) goto out;
        }
    }
    hit = !m || !o || !in;
out:
    free(m); free(o); free(in);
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

char *sh_if_shared(const char *real) {
    char *t = mounts(), *in = malloc(2 * PATH_MAX), dev[32], *o = NULL;
    size_t n = t ? strlen(t) : 0, k = 0;
    if (t && in && !place(t, real, dev, in, 2 * PATH_MAX) && (o = malloc(n + 8 * PATH_MAX + 128))) {
        for (const char *p = t, *e; *p; p = e) {                /* the others' shares aren't what is asked */
            e = strchrnul(p, '\n');
            if (*e) e++;
            const char *s = strstr(p, " " SH_MOUNTS "/");
            if (s && s < e) continue;
            memcpy(o + k, p, (size_t)(e - p));
            k += (size_t)(e - p);
        }
        k += (size_t)sprintf(o + k, "%s1 1 %s ", k && o[k - 1] != '\n' ? "\n" : "", dev);
        for (const char *c = in; *c; c++) k += (size_t)sprintf(o + k, strchr(" \t\n\\#", *c) ? "\\%03o" : "%c", *c);
        sprintf(o + k, " " SH_MOUNTS "/1 rw - x x rw\n");
    }
    free(t);
    free(in);
    return o;
}
int sh_path_in(const char *t, const char *path) { return !t || (strstr(t, SH_MOUNTS "/") && fsprotect_walk(path, at_served, t)); }    /* nothing is shared: nothing to follow */
int sh_tree_in(const char *t, const char *dir, int links) {
    char q[PATH_MAX], p[PATH_MAX + NAME_MAX + 2];
    if (!t) return 1;
    if (!strstr(t, SH_MOUNTS "/")) return 0;
    if (sh_path_in(t, dir) || fsprotect_resolve(dir, q, sizeof q) || sh_served_below(t, q)) return 1;
    DIR *d = links ? opendir(q) : NULL;
    int hit = links && !d && errno != ENOENT && errno != ENOTDIR;
    for (struct dirent *e; d && !hit && (e = readdir(d));) {
        struct stat st;
        if (fstatat(dirfd(d), e->d_name, &st, AT_SYMLINK_NOFOLLOW) || !S_ISLNK(st.st_mode)) continue;
        snprintf(p, sizeof p, "%s/%s", q, e->d_name);
        hit = sh_tree_in(t, p, 0);
    }
    if (d) closedir(d);
    return hit;
}

int sh_dir_served(const char *dir) {
    char *t = mounts();
    int hit = !t || sh_served_in(t, dir);
    free(t);
    return hit;
}
int sh_file_served(const char *path) {
    char *t = mounts();
    int hit = sh_path_in(t, path);
    free(t);
    return hit;
}
int sh_tree_served(const char *dir, int links) {
    char *t = mounts();
    int hit = sh_tree_in(t, dir, links);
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
