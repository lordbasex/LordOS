/* safelist.c — the safes that are open (safelist.h). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "safelist.h"
#include "safehide.h"
#include "../fsops.h"

#include <ctype.h>
#include <stdarg.h>
#include <dirent.h>
#include <errno.h>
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

/* the one disk below dev, by its name; how many there are */
static int below(const char *dev, char *name, size_t n) {
    char p[256];
    int k = 0;
    name[0] = 0;
    snprintf(p, sizeof p, "%s/block/%.32s/slaves", safelist_sys, dev);
    DIR *s = opendir(p);
    struct dirent *l;
    while (s && (l = readdir(s))) if (l->d_name[0] != '.') { k++; snprintf(name, n, "%.32s", l->d_name); }
    if (s) closedir(s);
    return k;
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
        if (safedm_parse(u, &uid, &x->id, NULL) || uid != (unsigned)getuid()) continue;
        if (line_of(u, sizeof u, "%s/block/%.32s/dev", safelist_sys, e->d_name) || sscanf(u, "%u:%u", &x->maj, &x->min) != 2) continue;
        char d1[40], d2[40];
        /* no disk below: closed for certain at a sign-out while a program had a file open. No key, and not open. With one it is open, also when its file
         * can't be told: it is known by its number */
        if (!below(e->d_name, d1, sizeof d1)) continue;
        n++;
        /* a safe whose file grows has one more mapping between the cipher and the loop device (disk/safe_grow.c) */
        if (safedm_devname(d1) && !line_of(u, sizeof u, "%s/block/%.32s/dm/uuid", safelist_sys, d1) && !strncmp(u, SAFEDM_IN_UUID, sizeof SAFEDM_IN_UUID - 1) &&
            below(d1, d2, sizeof d2)) { x->grows = 1; memcpy(d1, d2, sizeof d1); }
        if (x->grows) {
            uint64_t v;
            const char *q;
            if (!line_of(u, sizeof u, "%s/block/%.32s/size", safelist_sys, e->d_name) && (q = safedm_num(u, UINT64_MAX / 512, &v)) && !*q) x->max = v * 512;
            if (!line_of(u, sizeof u, "%s/block/%.32s/loop/offset", safelist_sys, d1) && (q = safedm_num(u, INT64_MAX, &v)) && !*q) x->off = v;
            if (!x->off) x->max = 0;                                     /* not known: it isn't made larger */
        }
        x->readonly = !line_of(u, sizeof u, "%s/block/%.32s/ro", safelist_sys, e->d_name) && u[0] == '1';
        if (!strncmp(d1, "loop", 4)) line_of(x->file, sizeof x->file, "%s/block/%.32s/loop/backing_file", safelist_sys, d1);
    }
    if (d) closedir(d);
    mounts_of(o, n);
    return n;
}

int safelist_gone(const SafeId *id) { return safedm_disk_gone(safelist_sys, id); }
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
static char *in[SAFE_OPEN_MAX * 2];
static int nin, nopen_;
static volatile int was;

int (*safelist_remote)(const char *path);

int safelist_room(const char *mount, struct statvfs *v) {
    char p[256], *line = NULL;
    size_t cap = 0;
    int fd = mount[0] ? open(mount, O_PATH | O_DIRECTORY | O_CLOEXEC) : -1, id = -1, r = -1;
    if (fd < 0) return -1;
    snprintf(p, sizeof p, "/proc/self/fdinfo/%d", fd);
    FILE *f = fopen(p, "re");
    while (f && id < 0 && getline(&line, &cap, f) > 0) if (sscanf(line, "mnt_id: %d", &id) != 1) id = -1;
    if (f) fclose(f);
    snprintf(p, sizeof p, "%s/self/mountinfo", safelist_proc);
    f = id < 0 ? NULL : fopen(p, "re");
    for (int x; f && getline(&line, &cap, f) > 0;) {
        unsigned ma, mi;
        if (sscanf(line, "%d %*d %u:%u", &x, &ma, &mi) != 3 || x != id) continue;
        if (safelist_dev(makedev(ma, mi)) && !fstatvfs(fd, v)) r = 0;
        break;
    }
    if (f) fclose(f);
    free(line);
    close(fd);
    return r;
}

void safelist_will_open(void) {
    char p[PATH_MAX];
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (was) return;
    was = 1;
    /* an empty file: that it is there is all it says (safehide.h) */
    if (!rt || snprintf(p, sizeof p, "%s/lordos/" SAFEHIDE_FLAG, rt) >= (int)sizeof p) return;
    int fd = open(p, O_WRONLY | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd >= 0) close(fd);
}
int safelist_was_open(void) { return was; }
static int flagged(void) { char p[PATH_MAX]; const char *rt = getenv("XDG_RUNTIME_DIR"); return !was && rt && snprintf(p, sizeof p, "%s/lordos/" SAFEHIDE_FLAG, rt) < (int)sizeof p && !access(p, F_OK); }

int safelist_dev(dev_t dev) {
    char u[160];
    unsigned uid;
    SafeId id;
    return major(dev) && !line_of(u, sizeof u, "%s/dev/block/%u:%u/dm/uuid", safelist_sys, major(dev), minor(dev)) && !safedm_parse(u, &uid, &id, NULL);
}

int safelist_outside(const char *path) {
    char todo[PATH_MAX * 2], done[PATH_MAX] = "";
    int links = 0;
    if (!path || (path[0] != '/' && strncmp(path, "~/", 2))) return 0;
    const char *h = path[0] == '~' ? getenv("HOME") : "";
    if (!h || snprintf(todo, sizeof todo, "%s%s", h, path + (path[0] == '~')) >= PATH_MAX) return 0;
    for (char *p = todo; *p;) {
        while (*p == '/') p++;
        if (!*p) break;
        size_t n = strcspn(p, "/"), dl = strlen(done);
        if (n == 1 && p[0] == '.') { p += n; continue; }
        if (n == 2 && p[0] == '.' && p[1] == '.') { char *s = strrchr(done, '/'); if (s) *s = 0; p += n; continue; }
        if (dl + n + 2 > sizeof done) return 0;
        done[dl] = '/';
        memcpy(done + dl + 1, p, n);
        done[dl + 1 + n] = 0;
        p += n;
        struct stat st;
        if ((safelist_remote && safelist_remote(done)) || lstat(done, &st) || safelist_dev(st.st_dev)) return 0;
        if (!S_ISLNK(st.st_mode)) continue;
        char to[PATH_MAX], rest[PATH_MAX * 2];
        ssize_t r = readlink(done, to, sizeof to - 1);
        if (r <= 0 || ++links > 40) return 0;
        to[r] = 0;
        if (snprintf(rest, sizeof rest, "%s%s", to, p) >= (int)sizeof rest) return 0;
        snprintf(todo, sizeof todo, "%s", rest);
        p = todo;
        char *s = strrchr(done, '/');
        if (to[0] == '/') done[0] = 0; else if (s) *s = 0;
    }
    return 1;
}

int safelist_mount_of(const char *path, char *out, size_t n) {
    struct stat st;
    out[0] = 0;
    if (!path || path[0] != '/' || !safelist_was_open() || (safelist_remote && safelist_remote(path)) || stat(path, &st)) return 0;
    SafeOpen *l = malloc(sizeof *l * SAFE_OPEN_MAX * 2);
    int k = l ? safelist(l, SAFE_OPEN_MAX * 2) : 0;
    for (int i = 0; i < k && !out[0]; i++)
        if (l[i].mount[0] && l[i].maj == major(st.st_dev) && l[i].min == minor(st.st_dev) && strlen(l[i].mount) < n) snprintf(out, n, "%s", l[i].mount);
    free(l);
    return out[0] != 0;
}

int safelist_seen_dir(const char *archive, const char *name, char *out, size_t n) {
    char mount[PATH_MAX];
    out[0] = 0;
    size_t l = name ? strspn(name, "0123456789abcdef") : 0;
    if (!l || l > 8 || name[l]) return -EINVAL;
    if (!safelist_mount_of(archive, mount, sizeof mount)) return -EXDEV;
    struct stat top, st;
    int fd = open(mount, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC), e = 0;
    if (fd < 0) return -errno;
    if (fstat(fd, &top) || !safelist_dev(top.st_dev)) { close(fd); return -EXDEV; }
    const char *const step[] = { SAFELIST_SEEN, name };
    for (int i = 0; i < 2; i++) {
        if (mkdirat(fd, step[i], 0700) && errno != EEXIST) e = -errno;
        int next = e ? -1 : openat(fd, step[i], O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (!e && next < 0) e = -errno;
        close(fd);
        if (!e && (fstat(next, &st) || st.st_dev != top.st_dev)) e = -EXDEV;       /* something mounted there */
        if (e) { if (next >= 0) close(next); return e; }
        fd = next;
    }
    if (snprintf(out, n, "%s/" SAFELIST_SEEN "/%s", mount, name) >= (int)n) { out[0] = 0; close(fd); return -ENAMETOOLONG; }
    return fd;
}

int safelist_seen_clear(const char *mount) {
    char p[PATH_MAX];
    struct stat st;
    if (snprintf(p, sizeof p, "%s/" SAFELIST_SEEN, mount) >= (int)sizeof p) return -1;
    if (lstat(p, &st)) return errno == ENOENT ? 0 : -1;
    return S_ISDIR(st.st_mode) ? fsops_drop(p) : unlink(p);
}

void safelist_refresh(void) {
    SafeOpen *l = malloc(sizeof *l * SAFE_OPEN_MAX * 2);
    int n = l ? safelist(l, SAFE_OPEN_MAX * 2) : 0;
    pthread_mutex_lock(&mu);
    while (nin) free(in[--nin]);
    nopen_ = n;
    for (int i = 0; i < n; i++) {
        if (l[i].mount[0] && (in[nin] = strdup(l[i].mount))) nin++;
    }
    pthread_mutex_unlock(&mu);
    free(l);
    if (n || flagged()) safelist_will_open();      /* one from an earlier session, or a lord-server that started again in this one */
}

int safelist_inside(const char *real) {
    int hit = 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; real && i < nin && !hit; i++) { size_t l = strlen(in[i]); hit = !strncmp(real, in[i], l) && (!real[l] || real[l] == '/'); }
    pthread_mutex_unlock(&mu);
    return hit;
}

/* read again each time: another program can have renamed the file since it opened */
int safelist_holds(const char *real) {
    size_t l = real ? strlen(real) : 0;
    pthread_mutex_lock(&mu);
    int any = nopen_ > 0;
    pthread_mutex_unlock(&mu);
    if (!l || !any) return 0;
    SafeOpen *o = malloc(sizeof *o * SAFE_OPEN_MAX * 2);
    if (!o) return 1;
    struct stat st;
    int n = safelist(o, SAFE_OPEN_MAX * 2), hit = 0, is = !(safelist_remote && safelist_remote(real)) && !lstat(real, &st) && S_ISREG(st.st_mode);
    for (int i = 0; i < n && !hit; i++)
        hit = (!strncmp(o[i].file, real, l) && (!o[i].file[l] || o[i].file[l] == '/')) ||
              (is && o[i].id.ino == st.st_ino && o[i].id.maj == major(st.st_dev) && o[i].id.min == minor(st.st_dev));
    free(o);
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
