/* safelist.c — the safes that are open (safelist.h). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "safelist.h"
#include "safehide.h"

#include <ctype.h>
#include <stdarg.h>
#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

const char *safelist_sys = "/sys", *safelist_proc = "/proc";

static int line_of(char *out, size_t n, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static int line_of(char *out, size_t n, const char *fmt, ...) {
    char p[PATH_MAX];
    va_list ap;
    va_start(ap, fmt);
    int l = vsnprintf(p, sizeof p, fmt, ap);
    va_end(ap);
    out[0] = 0;
    if (l >= (int)sizeof p) return -1;
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    ssize_t r = read(fd, out, n - 1);
    close(fd);
    if (r <= 0) { out[0] = 0; return -1; }
    out[r] = 0;
    if (out[r - 1] == '\n') out[r - 1] = 0;
    return 0;
}

static void unescape(char *s) {
    char *o = s;
    for (; *s; s++) {
        if (s[0] == '\\' && s[1] >= '0' && s[1] <= '3' && s[2] >= '0' && s[2] <= '7' && s[3] >= '0' && s[3] <= '7') {
            *o++ = (char)((s[1] - '0') * 64 + (s[2] - '0') * 8 + (s[3] - '0'));
            s += 3;
        } else *o++ = *s;
    }
    *o = 0;
}

static void mounts_of(SafeOpen *o, int n) {
    char p[256], *line = NULL;
    size_t cap = 0;
    snprintf(p, sizeof p, "%s/self/mountinfo", safelist_proc);
    FILE *f = n ? fopen(p, "re") : NULL;
    while (f && getline(&line, &cap, f) > 0) {
        unsigned ma, mi;
        int at = 0;
        if (sscanf(line, "%*u %*u %u:%u %*s %n", &ma, &mi, &at) != 2 || !at) continue;
        char *m = line + at;
        m[strcspn(m, " \n")] = 0;
        for (int i = 0; i < n; i++) if (o[i].maj == ma && o[i].min == mi && !o[i].mount[0]) { snprintf(o[i].mount, sizeof o[i].mount, "%s", m); unescape(o[i].mount); }
    }
    free(line);
    if (f) fclose(f);
}

int safelist(SafeOpen *o, int max) {
    char p[256];
    snprintf(p, sizeof p, "%s/block", safelist_sys);
    DIR *d = opendir(p);
    struct dirent *e;
    int n = 0;
    while (d && n < max && (e = readdir(d))) {
        char u[160];
        unsigned uid;
        if (!safedm_devname(e->d_name) || line_of(u, sizeof u, "%s/block/%.32s/dm/uuid", safelist_sys, e->d_name)) continue;
        SafeOpen *x = &o[n];
        memset(x, 0, sizeof *x);
        if (safedm_parse(u, &uid, &x->id) || uid != (unsigned)getuid()) continue;
        if (line_of(u, sizeof u, "%s/block/%.32s/dev", safelist_sys, e->d_name) || sscanf(u, "%u:%u", &x->maj, &x->min) != 2) continue;
        snprintf(p, sizeof p, "%s/block/%.32s/slaves", safelist_sys, e->d_name);
        DIR *s = opendir(p);
        struct dirent *l;
        while (s && (l = readdir(s))) if (!strncmp(l->d_name, "loop", 4)) line_of(x->file, sizeof x->file, "%s/block/%.32s/loop/backing_file", safelist_sys, l->d_name);
        if (s) closedir(s);
        n++;
    }
    if (d) closedir(d);
    mounts_of(o, n);
    return n;
}

int safelist_find(const SafeId *id, SafeOpen *o) {
    SafeOpen *l = malloc(sizeof *l * SAFE_OPEN_MAX * 2);
    int n = l ? safelist(l, SAFE_OPEN_MAX * 2) : 0, hit = 0;
    for (int i = 0; i < n && !hit; i++)
        if (l[i].id.maj == id->maj && l[i].id.min == id->min && l[i].id.ino == id->ino) { hit = 1; if (o) *o = l[i]; }
    free(l);
    return hit;
}

int safelist_io(const SafeOpen *o, uint64_t *n) {
    char t[512];
    unsigned long long rd, wr;
    if (line_of(t, sizeof t, "%s/dev/block/%u:%u/stat", safelist_sys, o->maj, o->min) ||
        sscanf(t, "%*u %*u %llu %*u %*u %*u %llu", &rd, &wr) != 2) return -1;
    *n = rd + wr;
    return 0;
}

/* ---- what is inside ---- */

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static char *in[SAFE_OPEN_MAX * 2], *of[SAFE_OPEN_MAX * 2];
static int nin, nof;
#define EVER_MAX 64
static char *ever[EVER_MAX];
static unsigned dev[SAFE_OPEN_MAX * 2][2];       /* the open ones' devices */
static int ndev;
static int n_ever;

/* with mu */
static void remember_folder(const char *path) {
    for (int k = 0; k < n_ever; k++) if (!strcmp(ever[k], path)) return;
    if (n_ever == EVER_MAX) { free(ever[0]); memmove(ever, ever + 1, sizeof *ever * (size_t)--n_ever); }
    if (!(ever[n_ever] = strdup(path))) return;
    n_ever++;
    /* the process that writes the log hides what is under them (safehide.h): memory of the session's, gone with it */
    char p[PATH_MAX];
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (!rt || snprintf(p, sizeof p, "%s/lordos/" SAFEHIDE_FILE, rt) >= (int)sizeof p) return;
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    for (int i = 0; fd >= 0 && i < n_ever; i++) if (!strchr(ever[i], '\n')) dprintf(fd, "%s\n", ever[i]);
    if (fd >= 0) close(fd);
}

void safelist_refresh(void) {
    SafeOpen *l = malloc(sizeof *l * SAFE_OPEN_MAX * 2);
    int n = l ? safelist(l, SAFE_OPEN_MAX * 2) : 0;
    pthread_mutex_lock(&mu);
    while (nin) free(in[--nin]);
    while (nof) free(of[--nof]);
    ndev = 0;
    for (int i = 0; i < n; i++) {
        if (l[i].mount[0]) remember_folder(l[i].mount);
        if (l[i].mount[0] && (in[nin] = strdup(l[i].mount))) nin++;
        if (l[i].mount[0]) { dev[ndev][0] = l[i].maj; dev[ndev++][1] = l[i].min; }
        if (l[i].file[0] && (of[nof] = strdup(l[i].file))) nof++;
    }
    pthread_mutex_unlock(&mu);
    free(l);
}

int safelist_inside(const char *real) {
    int hit = 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; real && i < nin && !hit; i++) { size_t l = strlen(in[i]); hit = !strncmp(real, in[i], l) && (!real[l] || real[l] == '/'); }
    pthread_mutex_unlock(&mu);
    return hit;
}

void safelist_folders(void (*fn)(const char *path, int open, void *ctx), void *ctx) {
    pthread_mutex_lock(&mu);
    for (int i = 0; i < n_ever; i++) { int o = 0; for (int k = 0; k < nin; k++) o |= !strcmp(in[k], ever[i]); fn(ever[i], o, ctx); }
    pthread_mutex_unlock(&mu);
}

static int under_ever(const char *p) {
    int hit = 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < n_ever && !hit; i++) { size_t l = strlen(ever[i]); hit = !strncmp(p, ever[i], l) && (!p[l] || p[l] == '/'); }
    pthread_mutex_unlock(&mu);
    return hit;
}

/* is the file system of st an open safe's? Then, for one mounted at another place too (a bind mount), which */
static int another_mount(const struct stat *st, const char *path, char *at, size_t n) {
    int mine = 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < ndev; i++) mine |= dev[i][0] == major(st->st_dev) && dev[i][1] == minor(st->st_dev);
    pthread_mutex_unlock(&mu);
    if (!mine) return 0;
    char p[256], *line = NULL;
    size_t cap = 0, best = 0;
    snprintf(p, sizeof p, "%s/self/mountinfo", safelist_proc);
    FILE *f = fopen(p, "re");
    while (f && getline(&line, &cap, f) > 0) {
        unsigned ma, mi;
        int o = 0;
        if (sscanf(line, "%*u %*u %u:%u %*s %n", &ma, &mi, &o) != 2 || !o || ma != major(st->st_dev) || mi != minor(st->st_dev)) continue;
        char *m = line + o;
        m[strcspn(m, " \n")] = 0;
        unescape(m);
        size_t ml = strlen(m);
        if (ml > best && !strncmp(path, m, ml) && (!path[ml] || path[ml] == '/')) { best = ml; snprintf(at, n, "%s", m); }
    }
    free(line);
    if (f) fclose(f);
    return best > 0;
}

int (*safelist_remote)(const char *path);

int safelist_leads(const char *path) {
    char todo[PATH_MAX * 2], done[PATH_MAX] = "", way[PATH_MAX] = "", given[PATH_MAX];
    int links = 0, first = 1;
    pthread_mutex_lock(&mu);
    int any = n_ever;
    pthread_mutex_unlock(&mu);
    if (!any || !path || (path[0] != '/' && strncmp(path, "~/", 2))) return 0;
    const char *h = path[0] == '~' ? getenv("HOME") : "";
    if (!h || snprintf(given, sizeof given, "%s%s", h, path + (path[0] == '~')) >= (int)sizeof given) return 0;
    if (under_ever(given)) return 1;
    snprintf(todo, sizeof todo, "%s", given);
    /* one component at a time; `way` is how far of the path as it was given `done` stands for */
    char *p = todo;
    size_t taken = 0;                        /* bytes of `given` used up, while no link was followed after them */
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        size_t n = strcspn(p, "/"), dl = strlen(done);
        if (first) { const char *g = given + taken; g += strspn(g, "/"); g += strcspn(g, "/"); taken = (size_t)(g - given); snprintf(way, sizeof way, "%.*s", (int)taken, given); }
        if (n == 1 && p[0] == '.') { p += n; continue; }
        if (n == 2 && p[0] == '.' && p[1] == '.') { char *s = strrchr(done, '/'); if (s) *s = 0; p += n; continue; }
        if (dl + n + 2 > sizeof done) return 0;
        done[dl] = '/';
        memcpy(done + dl + 1, p, n);
        done[dl + 1 + n] = 0;
        p += n;
        if (under_ever(done)) {
            /* what it was given by, up to where it got there, is one more name of that folder */
            pthread_mutex_lock(&mu);
            if (way[0]) remember_folder(way);
            pthread_mutex_unlock(&mu);
            return 1;
        }
        struct stat st;
        if (safelist_remote && safelist_remote(done)) return 0;
        if (lstat(done, &st)) continue;      /* not there (yet, or any more): the rest is as it is written */
        if (S_ISLNK(st.st_mode)) {
            char to[PATH_MAX], rest[PATH_MAX * 2];
            ssize_t r = readlink(done, to, sizeof to - 1);
            if (r <= 0 || ++links > 40) return 0;
            to[r] = 0;
            if (snprintf(rest, sizeof rest, "%s%s", to, p) >= (int)sizeof rest) return 0;
            snprintf(todo, sizeof todo, "%s", rest);
            p = todo;
            /* its components aren't the given path's: `way` waits until they are done. The simplest true thing is to keep the
             * way up to this link, which is what led there */
            first = 0;
            if (to[0] == '/') done[0] = 0; else { char *s = strrchr(done, '/'); if (s) *s = 0; }
            continue;
        }
        char at[PATH_MAX];
        if (S_ISDIR(st.st_mode) && major(st.st_dev) && another_mount(&st, done, at, sizeof at)) {
            pthread_mutex_lock(&mu);
            remember_folder(at);
            if (way[0]) remember_folder(way);
            pthread_mutex_unlock(&mu);
            return 1;
        }
    }
    return 0;
}

int safelist_holds(const char *real) {
    int hit = 0;
    size_t l = real ? strlen(real) : 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; l && i < nof && !hit; i++) hit = !strncmp(of[i], real, l) && (!of[i][l] || of[i][l] == '/');
    pthread_mutex_unlock(&mu);
    return hit;
}

/* ---- who is using it ---- */

/* the program's name: its own file's, and a system app's of ours by its id ("lord-server --app editor") */
static void app_name(const char *pid, char *out, size_t n) {
    char p[PATH_MAX], cmd[512] = "", t[PATH_MAX];
    out[0] = 0;
    snprintf(p, sizeof p, "%s/%.16s/cmdline", safelist_proc, pid);
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    ssize_t r = fd >= 0 ? read(fd, cmd, sizeof cmd - 1) : -1;
    if (fd >= 0) close(fd);
    const char *end = cmd + (r > 0 ? r : 0), *arg = cmd + strlen(cmd) + 1;
    if (arg < end && !strcmp(arg, "--app") && (arg += 6) < end) { snprintf(out, n, "%s", arg); out[0] = (char)toupper((unsigned char)out[0]); return; }
    snprintf(p, sizeof p, "%s/%.16s/exe", safelist_proc, pid);
    r = readlink(p, t, sizeof t - 1);
    if (r > 0) { t[r] = 0; char *b = strrchr(t, '/'); snprintf(out, n, "%.63s", b ? b + 1 : t); char *del = strstr(out, " (deleted)"); if (del) *del = 0; }
    if (!out[0]) line_of(out, n, "%s/%.16s/comm", safelist_proc, pid);
    if (n > 7 && !strcmp(out, "soffice.bin")) snprintf(out, n, "LibreOffice");
}

/* path is in that file system: what a link of /proc/<pid> leads to */
static int on_it(const char *link, const SafeOpen *o, char *to, size_t n) {
    struct stat st;
    if (stat(link, &st) || major(st.st_dev) != o->maj || minor(st.st_dev) != o->min) return 0;
    ssize_t r = readlink(link, to, n - 1);
    to[r > 0 ? r : 0] = 0;
    char *del = strstr(to, " (deleted)");
    if (del && !del[10]) *del = 0;
    const char *b = strrchr(to, '/');
    if (b && !S_ISDIR(st.st_mode)) memmove(to, b + 1, strlen(b + 1) + 1); else to[0] = 0;     /* a folder: no file to name */
    return 1;
}

int safelist_users(const SafeOpen *o, SafeUser *u, int max) {
    DIR *d = opendir(safelist_proc);
    struct dirent *e;
    int n = 0;
    while (d && n < max && (e = readdir(d))) {
        char p[PATH_MAX], to[PATH_MAX], file[256] = "";
        if (!isdigit((unsigned char)e->d_name[0]) || atoi(e->d_name) == getpid()) continue;
        int hit = 0;
        static const char *const one[] = { "cwd", "root", "exe", NULL };
        for (int i = 0; one[i] && !hit; i++) { snprintf(p, sizeof p, "%s/%.16s/%s", safelist_proc, e->d_name, one[i]); hit = on_it(p, o, to, sizeof to); }
        for (int w = 0; w < 2 && !file[0]; w++) {              /* its open files, then what it has mapped */
            snprintf(p, sizeof p, "%s/%.16s/%s", safelist_proc, e->d_name, w ? "map_files" : "fd");
            DIR *f = opendir(p);
            struct dirent *l;
            size_t pl = strlen(p);
            while (f && !file[0] && (l = readdir(f))) {
                if (l->d_name[0] == '.') continue;
                snprintf(p + pl, sizeof p - pl, "/%.64s", l->d_name);
                if (on_it(p, o, to, sizeof to)) { hit = 1; snprintf(file, sizeof file, "%.255s", to); }
            }
            if (f) closedir(f);
        }
        if (!hit && !o->mount[0]) {                            /* unmounted here: who still has it in its own view */
            char *line = NULL, want[32];
            size_t cap = 0;
            snprintf(want, sizeof want, " %u:%u ", o->maj, o->min);
            snprintf(p, sizeof p, "%s/%.16s/mountinfo", safelist_proc, e->d_name);
            FILE *f = fopen(p, "re");
            while (f && !hit && getline(&line, &cap, f) > 0) hit = strstr(line, want) != NULL;
            free(line);
            if (f) fclose(f);
        }
        if (!hit) continue;
        app_name(e->d_name, u[n].app, sizeof u[n].app);
        snprintf(u[n].file, sizeof u[n].file, "%s", file);
        n++;
    }
    if (d) closedir(d);
    return n;
}
