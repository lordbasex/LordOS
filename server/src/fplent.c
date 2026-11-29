/* fplent.c — "Open with" for a Flatpak app through a lent copy, put back atomically (see fplent.h). */
#include "fplent.h"
#include "fpak.h"
#include "fsops.h"
#include "hw/jbuf.h"
#include "sec/cgroup.h"
#include "sec/pathcanon.h"

#include <dirent.h>
#include <pthread.h>
#include <sys/eventfd.h>
#include <sys/xattr.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/inotify.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#ifdef __has_include
#  if __has_include(<linux/openat2.h>)
#    include <linux/openat2.h>
#    define HAVE_OPENAT2 1
#  endif
#endif
#ifndef RENAME_NOREPLACE
#  define RENAME_NOREPLACE (1 << 0)
#endif
#ifndef RENAME_EXCHANGE
#  define RENAME_EXCHANGE (1 << 1)
#endif

enum { SC_NONE, SC_WAIT, SC_UP, SC_GONE };

typedef struct {
    int state;                                  /* FPLENT_S_* */
    char token[33];
    char id[FPAK_ID_MAX + 1];
    char app[72];
    char src[PATH_MAX];                         /* the file the person opened */
    char orig[PATH_MAX];                        /* where the app's version goes: src, or its kept version */
    char name[NAME_MAX + 1];                    /* the copy's name in its folder (src's) */
    /* the file at orig as LordOS last saw or wrote it */
    unsigned long long dev, ino, size;
    long long msec, mnsec;
    unsigned mode;
    /* the copy as it was made or last put back */
    unsigned long long cino, csize;
    long long cmsec, cmnsec;
    int conflict;
    int dirfd;                                  /* the lent folder */
    int wd_dir, wd_scope;
    int scope;
    double wait_until, next_try, due;
    int dirty, told, launched;
    /* the worker (no file copy, write or fsync ever runs on lord-server's main thread) */
    int busy;                                   /* a job of this copy is with the worker */
    int exiting;                                /* the app has exited: put back, then clean up */
    int recovering;                             /* fplent_recover asked: clean up when put back, say when not */
    unsigned gen;                               /* which use of the slot a finished job belongs to */
    void (*done)(int h, const char *copy, void *ud);   /* fplent_prepare's: the copy is ready (or not) */
    void *ud;
} Lent;

static Lent lents[FPLENT_MAX];
static int ready, ino = -1, recfd = -1;
static char home[PATH_MAX], cgbase[PATH_MAX];
static char label[FPLENT_LABEL_MAX + 1] = "{name} (from {app})";
static FplentEmit emit;

void fplent_on_event(FplentEmit fn) { emit = fn; }

static double mono_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static int path_under(const char *path, const char *dir) {
    size_t n = strlen(dir);
    return n && !strncmp(path, dir, n) && (path[n] == '/' || !path[n]);
}

/* a segment starting with '.' below the home (dot-files, ~/.config…): never lent writable (fplend.c's rule) */
static int hidden_below_home(const char *path) {
    const char *p = path + strlen(home);
    for (; (p = strchr(p, '/')); p++)
        if (p[1] == '.') return 1;
    return 0;
}

static int open_nolink(int dirfd, const char *path, int flags, mode_t mode) {
#if defined(HAVE_OPENAT2) && defined(SYS_openat2)
    struct open_how how;
    memset(&how, 0, sizeof how);
    how.flags = (uint64_t)(flags | O_CLOEXEC | O_NOFOLLOW);
    how.mode = (flags & O_CREAT) ? mode : 0;
    how.resolve = RESOLVE_NO_SYMLINKS | RESOLVE_NO_MAGICLINKS | (dirfd != AT_FDCWD ? RESOLVE_BENEATH : 0);
    return (int)syscall(SYS_openat2, dirfd, path, &how, sizeof how);
#else
    (void)dirfd; (void)path; (void)flags; (void)mode;
    errno = ENOSYS;
    return -1;
#endif
}

/* a canonical folder path, opened with no link on the way and named by the kernel by that very string */
static int open_dir_canonical(const char *path) {
    if (!path_canonical(path)) return -1;
    int fd = open_nolink(AT_FDCWD, path, O_RDONLY | O_DIRECTORY, 0);
    if (fd < 0) return -1;
    char link[64], real[PATH_MAX + 1];
    snprintf(link, sizeof link, "/proc/self/fd/%d", fd);
    ssize_t n = readlink(link, real, sizeof real);
    if (n <= 0 || n >= (ssize_t)sizeof real || (real[n] = 0, strcmp(real, path))) { close(fd); return -1; }
    return fd;
}

/* Folders whose rename is atomic and local. Everything else (NFS, SMB, FUSE such as rclone's cloud mounts or sshfs,
 * 9p, Ceph…) is refused: there the put-back could be a copy and a delete, or happen elsewhere later. */
static int local_fs(int fd) {
    struct statfs s;
    if (fstatfs(fd, &s)) return 0;
    static const unsigned long long ok[] = {
        0xEF53,         /* ext2/3/4 */
        0x9123683E,     /* btrfs */
        0x58465342,     /* xfs */
        0x01021994,     /* tmpfs */
        0xF2F52010,     /* f2fs */
        0x2FC12FC1,     /* zfs */
        0xCA451A4E,     /* bcachefs */
        0x3153464A,     /* jfs */
        0x52654973,     /* reiserfs */
        0x4D44,         /* vfat */
        0x2011BAB0,     /* exfat */
        0x7366746E,     /* ntfs3 */
        0x794C7630,     /* overlayfs (a live session's root) */
    };
    for (size_t i = 0; i < sizeof ok / sizeof ok[0]; i++) if ((unsigned long long)(unsigned long)s.f_type == ok[i]) return 1;
    return 0;
}

static int rand_hex(char *out, size_t bytes) {
    unsigned char b[32];
    if (bytes > sizeof b || getrandom(b, bytes, 0) != (ssize_t)bytes) return -1;
    for (size_t i = 0; i < bytes; i++) snprintf(out + 2 * i, 3, "%02x", b[i]);
    return 0;
}

static int token_ok(const char *t) {
    if (!t || strlen(t) != 32) return 0;
    for (const char *c = t; *c; c++) if (!((*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'f'))) return 0;
    return 1;
}

static int name_ok(const char *n) {
    size_t l = n ? strlen(n) : 0;
    if (!l || l > NAME_MAX || !strcmp(n, ".") || !strcmp(n, "..") || strchr(n, '/')) return 0;
    for (const char *c = n; *c; c++) if ((unsigned char)*c < 0x20 || *c == 0x7f) return 0;
    return 1;
}

static int same_stat(const struct stat *st, unsigned long long dev, unsigned long long inode, unsigned long long size,
                     long long sec, long long nsec) {
    return (unsigned long long)st->st_dev == dev && (unsigned long long)st->st_ino == inode && (unsigned long long)st->st_size == size &&
           (long long)st->st_mtim.tv_sec == sec && (long long)st->st_mtim.tv_nsec == nsec;
}

static void take_orig(Lent *l, const struct stat *st) {
    l->dev = (unsigned long long)st->st_dev;
    l->ino = (unsigned long long)st->st_ino;
    l->size = (unsigned long long)st->st_size;
    l->msec = (long long)st->st_mtim.tv_sec;
    l->mnsec = (long long)st->st_mtim.tv_nsec;
    l->mode = (unsigned)(st->st_mode & 0777);
}

static void take_copy(Lent *l, const struct stat *st) {
    l->cino = (unsigned long long)st->st_ino;
    l->csize = (unsigned long long)st->st_size;
    l->cmsec = (long long)st->st_mtim.tv_sec;
    l->cmnsec = (long long)st->st_mtim.tv_nsec;
}

/* ---- events to the desktop ---- */

static void tell(const char *state, const Lent *l, const char *saved) {
    if (!emit) return;
    HBuf b = { 0 };
    hb_printf(&b, "{\"state\":");
    hb_str(&b, state);
    if (l) {
        const char *slash = strrchr(l->src, '/');
        char folder[PATH_MAX];
        snprintf(folder, sizeof folder, "%.*s", slash ? (int)(slash - l->src) : 0, l->src);
        hb_printf(&b, ",\"token\":");
        hb_str(&b, l->token);
        hb_printf(&b, ",\"app\":");
        hb_str(&b, l->app);
        hb_printf(&b, ",\"name\":");
        hb_str(&b, l->name);
        hb_printf(&b, ",\"folder\":");
        hb_str(&b, folder[0] ? folder : "/");
        if (saved) {
            const char *s = strrchr(saved, '/');
            hb_printf(&b, ",\"saved\":");
            hb_str(&b, s ? s + 1 : saved);
            hb_printf(&b, ",\"path\":");
            hb_str(&b, saved);
        }
    }
    hb_printf(&b, "}");
    char *j = hb_take(&b);
    if (j) emit("flatpak-lent", j);
    free(j);
}

/* for a refusal at launch: only the name and the app */
static void tell_refused(const char *state, const char *app, const char *path) {
    Lent tmp;
    memset(&tmp, 0, sizeof tmp);
    snprintf(tmp.app, sizeof tmp.app, "%s", app);
    snprintf(tmp.src, sizeof tmp.src, "%s", path);
    const char *s = strrchr(path, '/');
    snprintf(tmp.name, sizeof tmp.name, "%s", s ? s + 1 : path);
    tell(state, &tmp, NULL);
}

/* ---- records: ~/.local/share/lordos/lent/<token> ---- */

static int save_record(const Lent *l) {
    if (recfd < 0) return -1;
    char tmp[64], text[3 * PATH_MAX + 1024];
    int n = snprintf(text, sizeof text,
                     "lordos-lent 1\nid=%s\napp=%s\nsrc=%s\norig=%s\nname=%s\ndev=%llu\nino=%llu\nsize=%llu\nmsec=%lld\nmnsec=%lld\n"
                     "mode=%o\ncino=%llu\ncsize=%llu\ncmsec=%lld\ncmnsec=%lld\nconflict=%d\n",
                     l->id, l->app, l->src, l->orig, l->name, l->dev, l->ino, l->size, l->msec, l->mnsec, l->mode, l->cino,
                     l->csize, l->cmsec, l->cmnsec, l->conflict);
    if (n < 0 || n >= (int)sizeof text) return -1;
    snprintf(tmp, sizeof tmp, ".%s.tmp", l->token);
    int fd = openat(recfd, tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return -1;
    int bad = write(fd, text, (size_t)n) != n || fsync(fd);
    close(fd);
    if (bad || renameat(recfd, tmp, recfd, l->token)) { unlinkat(recfd, tmp, 0); return -1; }
    return 0;
}

static void drop_record(const Lent *l) { if (recfd >= 0 && token_ok(l->token)) unlinkat(recfd, l->token, 0); }

static const char *rec_val(char *text, const char *key) {
    size_t kl = strlen(key);
    for (char *line = text; line && *line;) {
        char *nl = strchr(line, '\n');
        if (!strncmp(line, key, kl) && line[kl] == '=') {
            static char v[PATH_MAX + 1];
            size_t vl = nl ? (size_t)(nl - line - kl - 1) : strlen(line + kl + 1);
            if (vl >= sizeof v) return NULL;
            memcpy(v, line + kl + 1, vl);
            v[vl] = 0;
            return v;
        }
        line = nl ? nl + 1 : NULL;
    }
    return NULL;
}

/* a record read back: every field checked as if it came from anywhere (it is the person's file) */
static int load_record(const char *token, Lent *l) {
    int fd = openat(recfd, token, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != getuid() || st.st_size > 16384) {
        if (fd >= 0) close(fd);
        return -1;
    }
    char text[16385];
    ssize_t n = read(fd, text, sizeof text - 1);
    close(fd);
    if (n <= 0) return -1;
    text[n] = 0;
    if (strncmp(text, "lordos-lent 1\n", 14)) return -1;
    memset(l, 0, sizeof *l);
    l->dirfd = l->wd_dir = l->wd_scope = -1;
    memcpy(l->token, token, 32);
    l->token[32] = 0;
    const char *v;
#define STR(k, f) do { if (!(v = rec_val(text, k)) || snprintf(l->f, sizeof l->f, "%s", v) >= (int)sizeof l->f) return -1; } while (0)
#define NUM(k, f, conv) do { if (!(v = rec_val(text, k))) return -1; l->f = conv; } while (0)
    STR("id", id);
    STR("app", app);
    STR("src", src);
    STR("orig", orig);
    STR("name", name);
    NUM("dev", dev, strtoull(v, NULL, 10));
    NUM("ino", ino, strtoull(v, NULL, 10));
    NUM("size", size, strtoull(v, NULL, 10));
    NUM("msec", msec, strtoll(v, NULL, 10));
    NUM("mnsec", mnsec, strtoll(v, NULL, 10));
    NUM("mode", mode, (unsigned)strtoul(v, NULL, 8) & 0777);
    NUM("cino", cino, strtoull(v, NULL, 10));
    NUM("csize", csize, strtoull(v, NULL, 10));
    NUM("cmsec", cmsec, strtoll(v, NULL, 10));
    NUM("cmnsec", cmnsec, strtoll(v, NULL, 10));
    NUM("conflict", conflict, atoi(v) != 0);
#undef STR
#undef NUM
    const char *so = strrchr(l->orig, '/'), *ss = strrchr(l->src, '/');
    if (!fpak_id_ok(l->id) || !path_canonical(l->src) || !path_canonical(l->orig) || !path_under(l->src, home) ||
        !path_under(l->orig, home) || !name_ok(l->name) || !so || !ss || strcmp(ss + 1, l->name) ||
        (size_t)(so - l->orig) != (size_t)(ss - l->src) || strncmp(l->orig, l->src, (size_t)(so - l->orig)))
        return -1;                              /* the kept version is always in the original's own folder */
    for (char *c = l->app; *c; c++) if ((unsigned char)*c < 0x20 || *c == '/') *c = ' ';
    return 0;
}

/* ---- the lent folder ---- */

/* ~/.var/app/<id>[/lordos-lent[/<token>]] with no link on the way, owned by the person */
static int open_area(const char *id, const char *token) {
    char rel[PATH_MAX];
    if (snprintf(rel, sizeof rel, ".var/app/%s%s%s%s", id, token ? "/" FPLENT_DIR : "", token && token[0] ? "/" : "",
                 token ? token : "") >= (int)sizeof rel)
        return -1;
    int h = open_dir_canonical(home);
    if (h < 0) return -1;
    int fd = open_nolink(h, rel, O_RDONLY | O_DIRECTORY, 0);
    close(h);
    struct stat st;
    if (fd >= 0 && (fstat(fd, &st) || st.st_uid != getuid() || !S_ISDIR(st.st_mode))) { close(fd); fd = -1; }
    return fd;
}

/* everything in fd (at most a few levels, no link followed) */
static void remove_tree(int fd, int depth) {
    int d = dup(fd);
    DIR *dir = d >= 0 ? fdopendir(d) : NULL;
    if (!dir) { if (d >= 0) close(d); return; }
    struct dirent *e;
    int count = 0;
    while ((e = readdir(dir)) && count++ < 4096) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        struct stat st;
        if (fstatat(fd, e->d_name, &st, AT_SYMLINK_NOFOLLOW)) continue;
        if (S_ISDIR(st.st_mode)) {
            if (depth >= 8) continue;
            int sub = openat(fd, e->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            if (sub >= 0) { remove_tree(sub, depth + 1); close(sub); }
            unlinkat(fd, e->d_name, AT_REMOVEDIR);
        } else unlinkat(fd, e->d_name, 0);
    }
    closedir(dir);
}

static void unwatch(Lent *l) {
    if (ino >= 0 && l->wd_dir >= 0) inotify_rm_watch(ino, l->wd_dir);
    l->wd_dir = -1;
    if (ino >= 0 && l->wd_scope >= 0) {
        int shared = 0;
        for (int i = 0; i < FPLENT_MAX; i++) if (&lents[i] != l && lents[i].state && lents[i].wd_scope == l->wd_scope) shared = 1;
        if (!shared) inotify_rm_watch(ino, l->wd_scope);
    }
    l->wd_scope = -1;
}

static void free_slot(Lent *l) {
    unwatch(l);
    if (l->dirfd >= 0) close(l->dirfd);
    memset(l, 0, sizeof *l);
    l->dirfd = l->wd_dir = l->wd_scope = -1;
}


/* "<stem><label…>[ k]<.ext>" for the k-th kept version of name */
static int kept_name(const Lent *l, const char *label, int k, char *out, size_t n) {
    const char *dot = strrchr(l->name, '.');
    if (dot == l->name) dot = NULL;              /* ".bashrc"-like: no extension */
    size_t sl = dot ? (size_t)(dot - l->name) : strlen(l->name);
    const char *ext = dot ? dot : "";
    char num[16] = "";
    if (k > 1) snprintf(num, sizeof num, " %d", k);
    for (;;) {
        char stem[NAME_MAX + 1];
        snprintf(stem, sizeof stem, "%.*s", (int)sl, l->name);
        char res[NAME_MAX * 2 + FPLENT_LABEL_MAX + 64];
        size_t o = 0;
        for (const char *t = label; *t && o < sizeof res - 1;) {
            const char *v = NULL;
            if (!strncmp(t, "{name}", 6)) { v = stem; t += 6; }
            else if (!strncmp(t, "{app}", 5)) { v = l->app; t += 5; }
            if (v) { int w = snprintf(res + o, sizeof res - o, "%s", v); o += w > 0 ? (size_t)w : 0; if (o >= sizeof res) o = sizeof res - 1; }
            else res[o++] = *t++;
        }
        res[o] = 0;
        int w = snprintf(out, n, "%s%s%s", res, num, ext);
        if (w > 0 && (size_t)w < n && (size_t)w <= NAME_MAX) return 0;
        if (sl == 0) return -1;
        /* too long: a shorter stem, never cut inside a UTF-8 sequence */
        do sl--; while (sl > 0 && ((unsigned char)l->name[sl] & 0xC0) == 0x80);
    }
}

/* ---- the worker: every copy, write, fsync, rename and removal runs here, never on the main (compositor) thread ----
 * One thread, one queue. A job carries a snapshot of its lent copy (and fds of its own); its result comes back through an
 * eventfd that the main loop polls (fplent_fd2), and is applied there by fplent_dispatch. Only one job per copy at a
 * time (Lent.busy); a save noted meanwhile is put back after it. The policy checks that read lord-server's state
 * (fsops_protected_resolved, apps_grant_ok) run on the main thread before a job is queued; the worker opens every path
 * again with no link on the way and checks it is canonical. */

enum { J_COPY, J_PUT, J_CLEAN, J_DISCARD, J_SCAN };

typedef struct Job {
    struct Job *next;
    int kind, slot;
    unsigned gen;
    Lent l;                                     /* in: the copy as the main thread knows it; out: as the job left it */
    int dirfd, srcfd, lfd;                      /* the job's own fds (closed by the worker) */
    char label[FPLENT_LABEL_MAX + 1];
    int result, conflicted;                     /* J_PUT: 0 put back (or nothing to), 1 still changing, -1 failed */
    char why[128];
    int trashed;                                /* w_clean: other files the app saved in the lent folder, to the Trash */
    char trashed_path[PATH_MAX];                /* the last one's place in the Trash */
} Job;

static pthread_t worker;
static int worker_up, wake = -1;
static pthread_mutex_t qmu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t qcv = PTHREAD_COND_INITIALIZER, idlecv = PTHREAD_COND_INITIALIZER;
static Job *qhead, *qtail, *dhead, *dtail;
static int running, queued, puts_ok;
unsigned fplent_test_delay_ms;                  /* tests: the worker sleeps this long per MB copied (a slow disk) */

static void w_sleep_mb(void) {
    if (!fplent_test_delay_ms) return;
    struct timespec t = { fplent_test_delay_ms / 1000, (long)(fplent_test_delay_ms % 1000) * 1000000L };
    nanosleep(&t, NULL);
}

/* in → out, at most max bytes; 0 or -1 */
static int w_copy_fd(int in, int out, unsigned long long max) {
    if (lseek(in, 0, SEEK_SET) < 0) return -1;
    unsigned long long done = 0;
    int plain = 0;
    char *buf = NULL;
    for (;;) {
        ssize_t r;
        if (!plain) {
            r = copy_file_range(in, NULL, out, NULL, 1 << 20, 0);
            if (r < 0 && (errno == EXDEV || errno == EINVAL || errno == ENOSYS || errno == EOPNOTSUPP || errno == EBADF) && !done) {
                plain = 1;
                continue;
            }
        } else {
            if (!buf && !(buf = malloc(1 << 20))) return -1;
            r = read(in, buf, 1 << 20);
            for (ssize_t w = 0; r > 0 && w < r;) {
                ssize_t k = write(out, buf + w, (size_t)(r - w));
                if (k <= 0) { free(buf); return -1; }
                w += k;
            }
        }
        if (r < 0) { if (errno == EINTR) continue; free(buf); return -1; }
        if (r == 0) break;
        done += (unsigned long long)r;
        w_sleep_mb();
        if (done > max) { free(buf); errno = EFBIG; return -1; }
    }
    free(buf);
    return 0;
}

/* the original's user.* extended attributes onto the new file (where the filesystem has them; ACLs and other
 * namespaces are left out) */
static void w_copy_xattrs(int from, int to) {
    char names[8192], val[65536];
    ssize_t n = flistxattr(from, names, sizeof names);
    for (ssize_t i = 0; n > 0 && i < n; i += (ssize_t)strlen(names + i) + 1) {
        const char *k = names + i;
        if (strncmp(k, "user.", 5)) continue;
        ssize_t v = fgetxattr(from, k, val, sizeof val);
        if (v >= 0) fsetxattr(to, k, val, (size_t)v, 0);
    }
}

/* Anything else the app saved in the lent folder goes to the Trash, never deleted with the folder: the app's file
 * dialog starts in the copy's folder, so a "Save As" with another name (or another format) lands there. Nothing but the
 * copy's name is ever written in the original's folder (AGENTS.md), so the Trash keeps it, and the person is told.
 * Not moved: the copy itself (put back, or kept for recovery), hidden names (the app's lock file ".~lock.<name>#",
 * LordOS's and GLib's temporary files), empty files, links and files with a second name. 0, or -1 when one couldn't
 * go (then nothing is removed). */
static int trash_extras(Job *j) {
    int d = openat(j->dirfd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);   /* its own offset: remove_tree reads it next */
    DIR *dir = d >= 0 ? fdopendir(d) : NULL;
    if (!dir) { if (d >= 0) close(d); return 0; }
    struct dirent *e;
    int count = 0, bad = 0;
    while ((e = readdir(dir)) && count++ < 4096) {
        if (e->d_name[0] == '.' || !strcmp(e->d_name, j->l.name)) continue;
        struct stat st;
        if (fstatat(j->dirfd, e->d_name, &st, AT_SYMLINK_NOFOLLOW) || st.st_uid != getuid()) continue;
        if (S_ISREG(st.st_mode) ? (st.st_size == 0 || st.st_nlink != 1) : !S_ISDIR(st.st_mode)) continue;
        char path[PATH_MAX * 2], dest[PATH_MAX], err[128];
        snprintf(path, sizeof path, "%s/.var/app/%s/" FPLENT_DIR "/%s/%s", home, j->l.id, j->l.token, e->d_name);
        if (fstrash_put_at(j->dirfd, e->d_name, path, dest, sizeof dest, err, sizeof err)) {
            fprintf(stderr, "fplent: %s: a file the app saved in its lent folder could not go to the Trash (%s): the folder is kept\n", j->l.id, err);
            bad = 1;
            continue;
        }
        j->trashed++;
        snprintf(j->trashed_path, sizeof j->trashed_path, "%s", dest);
    }
    closedir(dir);
    return bad ? -1 : 0;
}

/* the copy, lock and temporary files, the folder and the record */
static void w_clean(Job *j) {
    if (j->dirfd >= 0 && trash_extras(j)) { drop_record(&j->l); return; }
    if (j->dirfd >= 0) remove_tree(j->dirfd, 0);
    int area = open_area(j->l.id, "");
    if (area >= 0) { unlinkat(area, j->l.token, AT_REMOVEDIR); close(area); }
    drop_record(&j->l);
}

/* the lent copy made: a temporary name in its folder, the original's text and times, then its own name; the record */
static void w_copy(Job *j) {
    Lent *l = &j->l;
    const char *tmp = ".lordos-copying.tmp";
    struct stat st, cs;
    j->result = -1;
    int cfd = openat(j->dirfd, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (cfd < 0 || w_copy_fd(j->srcfd, cfd, FPLENT_COPY_MAX) || fstat(j->srcfd, &st) ||
        !same_stat(&st, l->dev, l->ino, l->size, l->msec, l->mnsec)) {              /* changed meanwhile */
        snprintf(j->why, sizeof j->why, "%s", "the copy could not be made");
        goto out;
    }
    struct timespec ts[2] = { st.st_atim, st.st_mtim };
    if (futimens(cfd, ts) || fstat(cfd, &cs) || syscall(SYS_renameat2, j->dirfd, tmp, j->dirfd, l->name, RENAME_NOREPLACE)) goto out;
    take_copy(l, &cs);
    if (save_record(l)) { unlinkat(j->dirfd, l->name, 0); goto out; }
    j->result = 0;
out:
    if (cfd >= 0) close(cfd);
    if (j->result) {
        remove_tree(j->dirfd, 0);
        if (j->lfd >= 0) unlinkat(j->lfd, l->token, AT_REMOVEDIR);
    }
}

#define WFAIL(s) do { snprintf(j->why, sizeof j->why, "%s", (s)); j->result = -1; goto out; } while (0)

/* the app's version back in the original's folder, atomically (fplent.h) */
static void w_put(Job *j) {
    Lent *l = &j->l;
    int cfd = -1, pfd = -1, tfd = -1, ofd = -1;
    char tmp[64] = "";
    j->result = 0;
    j->conflicted = 0;
    cfd = openat(j->dirfd, l->name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (cfd < 0) { if (errno == ENOENT) goto out; WFAIL("the copy can't be opened"); }   /* the app removed it: nothing */
    struct stat cs, cs2;
    if (fstat(cfd, &cs) || !S_ISREG(cs.st_mode) || cs.st_uid != getuid() || cs.st_nlink != 1) WFAIL("the copy isn't a plain file of the person's");
    if ((unsigned long long)cs.st_size > FPLENT_COPY_MAX) WFAIL("the copy is too large");
    if ((unsigned long long)cs.st_ino == l->cino && (unsigned long long)cs.st_size == l->csize && (long long)cs.st_mtim.tv_sec == l->cmsec &&
        (long long)cs.st_mtim.tv_nsec == l->cmnsec)
        goto out;                               /* nothing new */
    /* the main thread checked the policy on this path; here it is opened the one way only */
    if (!path_canonical(l->orig) || !path_under(l->orig, home) || hidden_below_home(l->orig)) WFAIL("the original may not be written");
    const char *slash = strrchr(l->orig, '/');
    char parent[PATH_MAX], target[NAME_MAX + 1];
    snprintf(parent, sizeof parent, "%.*s", slash == l->orig ? 1 : (int)(slash - l->orig), l->orig);
    snprintf(target, sizeof target, "%s", slash + 1);
    pfd = open_dir_canonical(parent);
    if (pfd < 0) WFAIL("the original's folder isn't there any more");
    if (!local_fs(pfd)) WFAIL("the original's folder is on a network or cloud mount");
    snprintf(tmp, sizeof tmp, ".lordos-lent-");
    if (rand_hex(tmp + 13, 8)) { tmp[0] = 0; WFAIL("no random name"); }
    strcat(tmp, ".tmp");
    tfd = openat(pfd, tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (tfd < 0) { tmp[0] = 0; WFAIL(strerror(errno)); }
    if (w_copy_fd(cfd, tfd, FPLENT_COPY_MAX)) WFAIL(strerror(errno));
    if (fstat(cfd, &cs2) || cs2.st_size != cs.st_size || cs2.st_mtim.tv_sec != cs.st_mtim.tv_sec || cs2.st_mtim.tv_nsec != cs.st_mtim.tv_nsec) {
        j->result = 1;                          /* the app is still writing it */
        goto out;
    }
    struct stat os;
    ofd = openat(pfd, target, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    int same = ofd >= 0 && !fstat(ofd, &os) && S_ISREG(os.st_mode) && os.st_nlink == 1 &&
               same_stat(&os, l->dev, l->ino, l->size, l->msec, l->mnsec);
    if (fchmod(tfd, (same ? (unsigned)os.st_mode : l->mode) & 0777)) WFAIL(strerror(errno));
    if (same && os.st_gid != getgid() && fchown(tfd, (uid_t)-1, os.st_gid)) {}   /* the original's group when the person may */
    if (same) w_copy_xattrs(ofd, tfd);          /* its user.* tags (Files' colour labels, a download's origin…) */
    if (fsync(tfd)) WFAIL(strerror(errno));
    if (same) {
        if (!syscall(SYS_renameat2, pfd, tmp, pfd, target, RENAME_EXCHANGE)) {
            /* tmp names the old file now: it must be the very one lent, else it goes back and both are kept */
            struct stat old;
            if (!fstatat(pfd, tmp, &old, AT_SYMLINK_NOFOLLOW) && same_stat(&old, l->dev, l->ino, l->size, l->msec, l->mnsec)) {
                unlinkat(pfd, tmp, 0);
            } else {
                if (syscall(SYS_renameat2, pfd, tmp, pfd, target, RENAME_EXCHANGE)) { tmp[0] = 0; WFAIL("the original changed while it was put back"); }
                same = 0;
            }
        } else if (errno == EINVAL || errno == ENOSYS || errno == EOPNOTSUPP) {
            /* no exchange on this filesystem (vfat): checked once more, then a plain rename over it */
            if (!fstatat(pfd, target, &os, AT_SYMLINK_NOFOLLOW) && same_stat(&os, l->dev, l->ino, l->size, l->msec, l->mnsec)) {
                if (renameat(pfd, tmp, pfd, target)) WFAIL(strerror(errno));
            } else same = 0;
        } else WFAIL(strerror(errno));
    }
    if (!same) {
        /* the original changed or is gone: the app's version next to it, never over anything */
        char kept[NAME_MAX + 1];
        int done = 0;
        for (int k = 1; k < 100 && !done; k++) {
            if (kept_name(l, j->label, k, kept, sizeof kept)) WFAIL("no name for the kept version");
            int e = (int)syscall(SYS_renameat2, pfd, tmp, pfd, kept, RENAME_NOREPLACE);
            if (e && (errno == EINVAL || errno == ENOSYS || errno == EOPNOTSUPP)) {
                e = linkat(pfd, tmp, pfd, kept, 0);           /* fails on an existing name, as NOREPLACE */
                if (!e) unlinkat(pfd, tmp, 0);
            }
            if (!e) done = 1;
            else if (errno != EEXIST) WFAIL(strerror(errno));
        }
        if (!done) WFAIL("no free name for the kept version");
        tmp[0] = 0;
        if (snprintf(l->orig, sizeof l->orig, "%s/%s", strcmp(parent, "/") ? parent : "", kept) >= (int)sizeof l->orig) WFAIL("name");
        l->conflict = 1;
        j->conflicted = 1;
    }
    tmp[0] = 0;                                 /* it has its name now */
    fsync(pfd);
    struct stat ns;
    if (!fstat(tfd, &ns)) take_orig(l, &ns);
    take_copy(l, &cs);
    save_record(l);
    j->result = 0;
out:
    if (tmp[0] && pfd >= 0) unlinkat(pfd, tmp, 0);
    if (tfd >= 0) close(tfd);
    if (ofd >= 0) close(ofd);
    if (pfd >= 0) close(pfd);
    if (cfd >= 0) close(cfd);
}

static int same_content(int a, int b, unsigned long long size) {
    char *x = malloc(1 << 16), *y = malloc(1 << 16);
    int same = x && y && lseek(a, 0, SEEK_SET) == 0 && lseek(b, 0, SEEK_SET) == 0;
    for (unsigned long long done = 0; same && done < size;) {
        ssize_t r = read(a, x, 1 << 16), s = r > 0 ? read(b, y, (size_t)r) : -1;
        if (r <= 0 || s != r || memcmp(x, y, (size_t)r)) same = 0;
        else done += (unsigned long long)r;
    }
    free(x);
    free(y);
    return same;
}

/* a record of an earlier run: result 0 nothing to put back (removed), 1 kept for recovery */
static void w_scan(Job *j) {
    Lent *l = &j->l;
    int cfd = j->dirfd >= 0 ? openat(j->dirfd, l->name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC) : -1;
    struct stat cs, os;
    int nothing = cfd < 0 || fstat(cfd, &cs) || !S_ISREG(cs.st_mode);
    if (!nothing && (unsigned long long)cs.st_ino == l->cino && (unsigned long long)cs.st_size == l->csize &&
        (long long)cs.st_mtim.tv_sec == l->cmsec && (long long)cs.st_mtim.tv_nsec == l->cmnsec)
        nothing = 1;                                         /* put back already */
    if (!nothing && path_canonical(l->orig)) {
        int ofd = open_nolink(AT_FDCWD, l->orig, O_RDONLY | O_NONBLOCK, 0);
        if (ofd >= 0 && !fstat(ofd, &os) && S_ISREG(os.st_mode) && os.st_size == cs.st_size &&
            (unsigned long long)cs.st_size <= FPLENT_COPY_MAX && same_content(cfd, ofd, (unsigned long long)cs.st_size))
            nothing = 1;                                     /* the same text: lord-server stopped right after */
        if (ofd >= 0) close(ofd);
    }
    if (cfd >= 0) close(cfd);
    j->result = !nothing;
    if (nothing) w_clean(j);
}

/* to the Trash, never deleted outright: it is the person's work; then everything else */
static void w_discard(Job *j) {
    Lent *l = &j->l;
    j->result = 0;
    struct stat st;
    if (j->dirfd >= 0 && !fstatat(j->dirfd, l->name, &st, AT_SYMLINK_NOFOLLOW) && S_ISREG(st.st_mode)) {
        char path[PATH_MAX * 2], dest[PATH_MAX], err[128];
        snprintf(path, sizeof path, "%s/.var/app/%s/" FPLENT_DIR "/%s/%s", home, l->id, l->token, l->name);
        if (fstrash_put_at(j->dirfd, l->name, path, dest, sizeof dest, err, sizeof err)) {
            snprintf(j->why, sizeof j->why, "%s", err);
            j->result = -1;
            return;
        }
    }
    w_clean(j);
}

static void *w_main(void *arg) {
    (void)arg;
    pthread_mutex_lock(&qmu);
    for (;;) {
        while (!qhead) pthread_cond_wait(&qcv, &qmu);
        Job *j = qhead;
        qhead = j->next;
        if (!qhead) qtail = NULL;
        running = 1;
        pthread_mutex_unlock(&qmu);
        switch (j->kind) {
            case J_COPY: w_copy(j); break;
            case J_PUT: w_put(j); break;
            case J_CLEAN: w_clean(j); break;
            case J_DISCARD: w_discard(j); break;
            case J_SCAN: w_scan(j); break;
        }
        if (j->dirfd >= 0) close(j->dirfd);
        if (j->srcfd >= 0) close(j->srcfd);
        if (j->lfd >= 0) close(j->lfd);
        j->dirfd = j->srcfd = j->lfd = -1;
        pthread_mutex_lock(&qmu);
        j->next = NULL;
        if (dtail) dtail->next = j; else dhead = j;
        dtail = j;
        running = 0;
        queued--;
        uint64_t one = 1;
        if (write(wake, &one, sizeof one) < 0) {}
        pthread_cond_broadcast(&idlecv);
    }
    return NULL;
}

static int worker_start(void) {
    if (worker_up) return 0;
    if (wake < 0) wake = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (wake < 0) return -1;
    /* the worker never takes a signal meant for the main loop */
    sigset_t all, old;
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &old);
    int e = pthread_create(&worker, NULL, w_main, NULL);
    pthread_sigmask(SIG_SETMASK, &old, NULL);
    if (e) return -1;
    pthread_detach(worker);
    worker_up = 1;
    return 0;
}

/* a new job for slot s (its fds, if any, are the job's now); -1 when no worker or no memory (the fds are closed) */
static Job *job_new(int kind, int s, const Lent *l) {
    Job *j = calloc(1, sizeof *j);
    if (!j) return NULL;
    j->kind = kind;
    j->slot = s;
    j->gen = l->gen;
    j->l = *l;
    j->l.dirfd = j->l.wd_dir = j->l.wd_scope = -1;
    j->dirfd = j->srcfd = j->lfd = -1;
    snprintf(j->label, sizeof j->label, "%s", label);
    return j;
}

static int job_queue(Job *j) {
    if (!worker_up && worker_start()) {
        if (j->dirfd >= 0) close(j->dirfd);
        if (j->srcfd >= 0) close(j->srcfd);
        if (j->lfd >= 0) close(j->lfd);
        free(j);
        return -1;
    }
    pthread_mutex_lock(&qmu);
    j->next = NULL;
    if (qtail) qtail->next = j; else qhead = j;
    qtail = j;
    queued++;
    pthread_cond_signal(&qcv);
    pthread_mutex_unlock(&qmu);
    return 0;
}

/* the copy's folder again for a job (its own fd) */
static int dirfd_for(Lent *l) {
    if (l->dirfd < 0) l->dirfd = open_area(l->id, l->token);
    return l->dirfd >= 0 ? fcntl(l->dirfd, F_DUPFD_CLOEXEC, 3) : -1;
}

/* the slot goes now; its files go in the worker */
static void cleanup(Lent *l) {
    Job *j = job_new(J_CLEAN, (int)(l - lents), l);
    if (j) {
        j->dirfd = dirfd_for(l);
        job_queue(j);
    }
    free_slot(l);
}

static void put_fail(Lent *l, const char *why) {
    fprintf(stderr, "fplent: %s: the app's version of a lent file was not put back: %s\n", l->id, why);
    if (!l->told) { l->told = 1; tell("failed", l, NULL); }
}

/* a put-back of slot l in the worker, after the policy checks that read lord-server's state. 0 queued (or noted for
 * after the job already running), -1 not (the person was told) */
static int put_start(Lent *l) {
    if (l->busy) { l->dirty = 1; return 0; }
    l->dirty = 0;
    if (fsops_protected_resolved(l->orig) || !apps_grant_ok(l->orig)) { put_fail(l, "the original may not be written"); return -1; }
    Job *j = job_new(J_PUT, (int)(l - lents), l);
    if (!j) return -1;
    j->dirfd = dirfd_for(l);
    if (j->dirfd < 0) { free(j); put_fail(l, "the lent folder is gone"); return -1; }
    if (job_queue(j)) return -1;
    l->busy = 1;
    return 0;
}

/* ---- the app's scope ---- */

/* 1 populated, 0 empty, -1 not there */
static int scope_read(const Lent *l, int add, int *wd) {
    char p[PATH_MAX + 128], buf[256];
    if (snprintf(p, sizeof p, "%s/app-lordos-fp-%s.scope/cgroup.events", cgbase, l->id) >= (int)sizeof p) return -1;
    int fd = open(p, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    ssize_t n = read(fd, buf, sizeof buf - 1);
    close(fd);
    if (n <= 0) return -1;
    buf[n] = 0;
    if (add && ino >= 0 && *wd < 0) *wd = inotify_add_watch(ino, p, IN_MODIFY);
    char *s = strstr(buf, "populated ");
    return s ? s[10] == '1' : -1;
}

static void scope_check(Lent *l, double now) {
    if (l->scope == SC_NONE || l->scope == SC_GONE) return;
    int pop = scope_read(l, 1, &l->wd_scope);
    if (pop == 1) l->scope = SC_UP;
    else if (l->scope == SC_UP) l->scope = SC_GONE;         /* empty, or removed: every instance has exited */
    else if (now >= l->wait_until) l->scope = SC_GONE;       /* never started */
    l->next_try = now + 1000;
}


/* ---- the lent copy's life (main thread) ---- */

static int epfd = -1;                           /* fplent_fd: the inotify fd and the worker's eventfd */

static Lent *by_token(const char *t) {
    for (int i = 0; t && i < FPLENT_MAX; i++) if (lents[i].state && !strcmp(lents[i].token, t)) return &lents[i];
    return NULL;
}

static void keep(Lent *l) {
    unwatch(l);
    l->state = FPLENT_S_KEPT;
    l->exiting = 0;
    tell("pending", l, NULL);
}

/* the app has exited: put back, then everything goes; kept for recovery when it can't be put back */
static void finish(Lent *l) {
    if (l->exiting) return;
    l->exiting = 1;
    l->told = 1;                                /* one notice: "pending" */
    if (put_start(l)) keep(l);
}

int fplent_set_label(const char *t) {
    size_t n = t ? strlen(t) : 0;
    if (!n || n > FPLENT_LABEL_MAX || t[0] == '.' || strchr(t, '/') || strchr(t, '\\')) return -1;   /* never a hidden name */
    for (const char *c = t; *c; c++) if ((unsigned char)*c < 0x20 || *c == 0x7f) return -1;
    const char *a = strstr(t, "{name}"), *b = strstr(t, "{app}");
    if (!a || !b || strstr(a + 6, "{name}") || strstr(b + 5, "{app}")) return -1;
    snprintf(label, sizeof label, "%s", t);
    return 0;
}

static int slots;                               /* the slots' fds are -1, not 0 */
static void slots_setup(void) {
    if (slots) return;
    slots = 1;
    for (int i = 0; i < FPLENT_MAX; i++) { memset(&lents[i], 0, sizeof lents[i]); lents[i].dirfd = lents[i].wd_dir = lents[i].wd_scope = -1; }
}

static void apply(Job *j);

/* the worker's finished jobs, applied here */
static void completions(void) {
    uint64_t n;
    if (wake >= 0 && read(wake, &n, sizeof n) < 0) {}
    for (;;) {
        pthread_mutex_lock(&qmu);
        Job *j = dhead;
        if (j) { dhead = j->next; if (!dhead) dtail = NULL; }
        pthread_mutex_unlock(&qmu);
        if (!j) break;
        apply(j);
        free(j);
    }
}

static void wait_worker(void) {
    pthread_mutex_lock(&qmu);
    while (queued) pthread_cond_wait(&idlecv, &qmu);
    pthread_mutex_unlock(&qmu);
}

void fplent_reset(void) {
    slots_setup();
    wait_worker();                              /* nothing of the last run is still being written */
    for (int i = 0; i < FPLENT_MAX; i++) lents[i].state = 0;   /* finished jobs find no slot of theirs */
    completions();
    for (int i = 0; i < FPLENT_MAX; i++) free_slot(&lents[i]);
    if (ino >= 0) close(ino);
    if (recfd >= 0) close(recfd);
    if (epfd >= 0) close(epfd);
    ino = recfd = epfd = -1;
    ready = 0;
}

static unsigned gens;
static Lent *slot_new(void) {
    for (int i = 0; i < FPLENT_MAX; i++) {
        if (lents[i].state) continue;
        Lent *l = &lents[i];
        memset(l, 0, sizeof *l);
        l->dirfd = l->wd_dir = l->wd_scope = -1;
        l->gen = ++gens;
        return l;
    }
    return NULL;
}

/* the records of an earlier run: each looked at in the worker (it may compare a copy with its original) */
static void recover_scan(void) {
    int d = dup(recfd);
    DIR *dir = d >= 0 ? fdopendir(d) : NULL;
    if (!dir) { if (d >= 0) close(d); return; }
    struct dirent *e;
    while ((e = readdir(dir))) {
        if (e->d_name[0] == '.' && strstr(e->d_name, ".tmp")) { unlinkat(recfd, e->d_name, 0); continue; }
        if (!token_ok(e->d_name)) continue;
        Lent *l = slot_new();
        if (!l) break;
        unsigned gen = l->gen;
        if (load_record(e->d_name, l)) { fprintf(stderr, "fplent: a lent file's record isn't valid: removed\n"); unlinkat(recfd, e->d_name, 0); free_slot(l); continue; }
        l->gen = gen;
        l->state = FPLENT_S_KEPT;
        Job *j = job_new(J_SCAN, (int)(l - lents), l);
        if (!j) { free_slot(l); continue; }
        j->dirfd = dirfd_for(l);
        if (job_queue(j)) { free_slot(l); continue; }
        l->busy = 1;
    }
    closedir(dir);
}

int fplent_init(const char *h, const char *records, const char *cgroup_base) {
    fplent_reset();
    char real[PATH_MAX];
    if (!h || !realpath(h, real) || !records) return -1;
    snprintf(home, sizeof home, "%s", real);
    snprintf(cgbase, sizeof cgbase, "%s", cgroup_base ? cgroup_base : "");
    if (mkdir(records, 0700) && errno != EEXIST) return -1;
    recfd = open_dir_canonical(records);
    struct stat st;
    if (recfd < 0 || fstat(recfd, &st) || st.st_uid != getuid()) { if (recfd >= 0) close(recfd); recfd = -1; return -1; }
    if (st.st_mode & 077) fchmod(recfd, 0700);
    if (worker_start()) { close(recfd); recfd = -1; return -1; }
    ino = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    epfd = epoll_create1(EPOLL_CLOEXEC);
    struct epoll_event ev = { .events = EPOLLIN };
    if (epfd >= 0 && ino >= 0) { ev.data.fd = ino; epoll_ctl(epfd, EPOLL_CTL_ADD, ino, &ev); }
    if (epfd >= 0) { ev.data.fd = wake; epoll_ctl(epfd, EPOLL_CTL_ADD, wake, &ev); }
    ready = 1;
    recover_scan();
    return 0;
}

int fplent_start(void) {
    const char *h = getenv("HOME");
    char real[PATH_MAX], rec[PATH_MAX + 64], base[PATH_MAX + 32];
    if (!h || !realpath(h, real)) return -1;
    static const char *const steps[] = { "/.local", "/.local/share", "/.local/share/lordos", NULL };
    for (int i = 0; steps[i]; i++) { snprintf(rec, sizeof rec, "%s%s", real, steps[i]); mkdir(rec, 0700); }
    snprintf(rec, sizeof rec, "%s/.local/share/lordos/lent", real);
    /* the app scopes are beside lord-server's own leaf: .../lordos-session-<uid>/server */
    const char *self = cgroup_self();
    const char *sl = self ? strrchr(self, '/') : NULL;
    int has = sl && !strcmp(sl, "/server") && strstr(self, "/lordos-session-") &&
              snprintf(base, sizeof base, "/sys/fs/cgroup%.*s", (int)(sl - self), self) < (int)sizeof base;
    return fplent_init(real, rec, has ? base : NULL);
}

static int copy_path(const Lent *l, char *out, size_t n) {
    return snprintf(out, n, "%s/.var/app/%s/" FPLENT_DIR "/%s/%s", home, l->id, l->token, l->name) < (int)n ? 0 : -1;
}

int fplent_prepare(const char *id, const char *app, const char *orig, void (*done)(int h, const char *copy, void *ud), void *ud) {
    if (!ready || !id || !fpak_id_ok(id) || !orig || !done) return -1;
    /* the policy first: what the launcher would lend writable, under the home, never hidden or protected */
    if (!path_canonical(orig) || !path_under(orig, home) || !strcmp(orig, home) || hidden_below_home(orig) ||
        fsops_protected_resolved(orig) || !apps_grant_ok(orig))
        return -1;
    const char *slash = strrchr(orig, '/');
    if (!name_ok(slash + 1) || strchr(orig, '\n')) return -1;
    for (int i = 0; i < FPLENT_MAX; i++) {
        Lent *l = &lents[i];
        if (l->state == FPLENT_S_ACTIVE && !strcmp(l->id, id) && !strcmp(l->src, orig)) {
            char copy[PATH_MAX * 2];
            if (copy_path(l, copy, sizeof copy)) return -1;
            done(i, copy, ud);                  /* the same file, already lent to that app */
            return i;
        }
    }
    Lent *l = slot_new();
    if (!l) { fprintf(stderr, "fplent: %s: too many lent files\n", id); return -1; }
    int s = (int)(l - lents);
    snprintf(l->id, sizeof l->id, "%s", id);
    snprintf(l->app, sizeof l->app, "%s", app && app[0] ? app : id);
    for (char *c = l->app; *c; c++) if ((unsigned char)*c < 0x20 || *c == '/' || *c == '\\') *c = ' ';
    snprintf(l->src, sizeof l->src, "%s", orig);
    snprintf(l->orig, sizeof l->orig, "%s", orig);
    snprintf(l->name, sizeof l->name, "%s", slash + 1);
    char parent[PATH_MAX];
    snprintf(parent, sizeof parent, "%.*s", slash == orig ? 1 : (int)(slash - orig), orig);
    /* here only opens, a stat, a statfs and two mkdirs; the copy itself is the worker's */
    int pfd = -1, sfd = -1, area = -1, lfd = -1, r = -1, made = 0;
    struct stat st, cs;
    pfd = open_dir_canonical(parent);
    if (pfd < 0) goto out;
    sfd = openat(pfd, l->name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (sfd < 0 || fstat(sfd, &st) || !S_ISREG(st.st_mode) || st.st_uid != getuid() || st.st_nlink != 1) goto out;
    if (!local_fs(pfd)) { tell_refused("remote", l->app, orig); r = FPLENT_REFUSED; goto out; }
    if ((unsigned long long)st.st_size > FPLENT_COPY_MAX) { tell_refused("big", l->app, orig); r = FPLENT_REFUSED; goto out; }
    take_orig(l, &st);
    /* ~/.var/app/<id>/lordos-lent/<token>: the app's own area, which it can write: every step opened with no link */
    area = open_area(id, NULL);
    if (area < 0 || !local_fs(area)) goto out;
    if (mkdirat(area, FPLENT_DIR, 0700) && errno != EEXIST) goto out;
    lfd = open_nolink(area, FPLENT_DIR, O_RDONLY | O_DIRECTORY, 0);
    if (lfd < 0 || fstat(lfd, &cs) || cs.st_uid != getuid()) goto out;
    for (int k = 0; k < 4 && !made; k++) {
        if (rand_hex(l->token, 16)) goto out;
        if (!mkdirat(lfd, l->token, 0700)) made = 1;
        else if (errno != EEXIST) goto out;
    }
    if (!made) goto out;
    l->dirfd = open_nolink(lfd, l->token, O_RDONLY | O_DIRECTORY, 0);
    char copy[PATH_MAX * 2];
    if (l->dirfd < 0 || copy_path(l, copy, sizeof copy)) goto out;
    l->state = FPLENT_S_COPYING;
    l->scope = SC_NONE;
    l->done = done;
    l->ud = ud;
    Job *j = job_new(J_COPY, s, l);
    if (!j) { l->state = 0; goto out; }
    j->dirfd = fcntl(l->dirfd, F_DUPFD_CLOEXEC, 3);
    j->srcfd = sfd;
    j->lfd = lfd;
    sfd = lfd = -1;                             /* the job's now */
    if (job_queue(j)) { l->state = 0; made = 0; goto out; }
    l->busy = 1;
    r = s;
out:
    if (sfd >= 0) close(sfd);
    if (pfd >= 0) close(pfd);
    if (area >= 0) close(area);
    if (r < 0) {
        if (made && lfd >= 0) unlinkat(lfd, l->token, AT_REMOVEDIR);
        free_slot(l);
        if (r == -1) fprintf(stderr, "fplent: %s: the file could not be lent as a copy: opened as before\n", id);
    }
    if (lfd >= 0) close(lfd);
    return r;
}

void fplent_started(int h) {
    if (h < 0 || h >= FPLENT_MAX || lents[h].state != FPLENT_S_ACTIVE) return;
    Lent *l = &lents[h];
    l->launched = 1;
    if (l->wd_dir < 0 && ino >= 0 && l->dirfd >= 0) {
        char p[64];
        snprintf(p, sizeof p, "/proc/self/fd/%d", l->dirfd);
        l->wd_dir = inotify_add_watch(ino, p, IN_CLOSE_WRITE | IN_MOVED_TO | IN_ONLYDIR);
    }
    if (l->scope == SC_NONE && cgbase[0]) {
        double now = mono_ms();
        l->scope = SC_WAIT;
        l->wait_until = now + FPLENT_WAIT_MS;
        scope_check(l, now);
    }
}

void fplent_abort(int h) {
    if (h < 0 || h >= FPLENT_MAX || lents[h].state != FPLENT_S_ACTIVE) return;
    if (lents[h].launched) return;              /* a reused lend the app already has */
    cleanup(&lents[h]);
}

int fplent_fd(void) { return ready ? epfd : -1; }

static void apply(Job *j) {
    if (j->trashed) {                           /* the slot may be gone already (J_CLEAN): the job's own copy of it */
        fprintf(stderr, "fplent: %s: %d file(s) the app saved in its lent folder moved to the Trash\n", j->l.id, j->trashed);
        tell("trashed", &j->l, j->trashed_path);
    }
    Lent *l = &lents[j->slot];
    if (!l->state || l->gen != j->gen) return;  /* a job of a slot that went (fplent_reset) */
    double now = mono_ms();
    l->busy = 0;
    switch (j->kind) {
    case J_COPY: {
        void (*done)(int, const char *, void *) = l->done;
        void *ud = l->ud;
        l->done = NULL;
        if (j->result) {
            fprintf(stderr, "fplent: %s: the file could not be lent as a copy (%s): opened as before\n", l->id, j->why[0] ? j->why : "error");
            free_slot(l);
            if (done) done(-1, NULL, ud);
            break;
        }
        take_copy(l, &(struct stat){ .st_ino = (ino_t)j->l.cino, .st_size = (off_t)j->l.csize,
                                      .st_mtim = { (time_t)j->l.cmsec, (long)j->l.cmnsec } });
        l->state = FPLENT_S_ACTIVE;
        char copy[PATH_MAX * 2];
        if (copy_path(l, copy, sizeof copy)) { cleanup(l); if (done) done(-1, NULL, ud); break; }
        if (done) done(j->slot, copy, ud);       /* the launcher starts the app on it now */
        break;
    }
    case J_PUT:
        if (j->result == 0) {
            snprintf(l->orig, sizeof l->orig, "%s", j->l.orig);
            l->dev = j->l.dev; l->ino = j->l.ino; l->size = j->l.size; l->msec = j->l.msec; l->mnsec = j->l.mnsec;
            l->cino = j->l.cino; l->csize = j->l.csize; l->cmsec = j->l.cmsec; l->cmnsec = j->l.cmnsec;
            l->conflict = j->l.conflict;
            if (j->conflicted) tell("conflict", l, l->orig);
            l->told = l->exiting || l->recovering;
            puts_ok++;
        } else if (j->result == 1) {
            l->dirty = 1;
            l->due = now + FPLENT_SETTLE_MS;
        } else put_fail(l, j->why[0] ? j->why : "error");
        if (l->recovering) {
            if (j->result == 0 && !l->dirty) cleanup(l);
            else if (j->result < 0 || put_start(l)) { l->recovering = 0; tell("recover-failed", l, NULL); }
        } else if (l->exiting) {
            if (j->result == 0 && !l->dirty) cleanup(l);
            else if (j->result < 0 || put_start(l)) keep(l);
        }
        break;
    case J_SCAN:
        if (j->result == 0) { free_slot(l); break; }         /* nothing to put back: the worker removed it */
        fprintf(stderr, "fplent: %s: a lent copy wasn't put back before LordOS stopped: offered for recovery\n", l->id);
        tell("pending", l, NULL);
        break;
    case J_DISCARD:
        if (j->result == 0) { free_slot(l); break; }
        fprintf(stderr, "fplent: %s: the lent copy could not go to the Trash: %s\n", l->id, j->why);
        tell("discard-failed", l, NULL);
        break;
    default: break;
    }
}

void fplent_dispatch(void) {
    completions();
    if (ino < 0) return;
    char buf[8192] __attribute__((aligned(__alignof__(struct inotify_event))));
    double now = mono_ms();
    for (;;) {
        ssize_t n = read(ino, buf, sizeof buf);
        if (n <= 0) break;
        for (char *p = buf; p < buf + n;) {
            const struct inotify_event *ev = (const struct inotify_event *)p;
            p += sizeof *ev + ev->len;
            if (ev->wd < 0) {                   /* the queue overflowed: look at everything again */
                for (int i = 0; i < FPLENT_MAX; i++)
                    if (lents[i].state == FPLENT_S_ACTIVE) { lents[i].dirty = 1; lents[i].due = now + FPLENT_SETTLE_MS; scope_check(&lents[i], now); }
                continue;
            }
            for (int i = 0; i < FPLENT_MAX; i++) {
                Lent *l = &lents[i];
                if (l->state != FPLENT_S_ACTIVE) continue;
                if (ev->wd == l->wd_dir) {
                    if (ev->mask & IN_IGNORED) l->wd_dir = -1;
                    else if (ev->len && !strcmp(ev->name, l->name) && (ev->mask & (IN_CLOSE_WRITE | IN_MOVED_TO))) {
                        l->dirty = 1;
                        l->due = now + FPLENT_SETTLE_MS;
                    }
                } else if (ev->wd == l->wd_scope) {
                    if (ev->mask & IN_IGNORED) l->wd_scope = -1;
                    scope_check(l, now);
                }
            }
        }
    }
}

double fplent_timeout(double now) {
    double best = -1;
    for (int i = 0; i < FPLENT_MAX; i++) {
        const Lent *l = &lents[i];
        if (l->state != FPLENT_S_ACTIVE) continue;
        double t = -1;
        if (l->scope == SC_GONE && !l->exiting) t = 0;
        else if (l->dirty && !l->busy) t = l->due > now ? l->due - now : 0;
        if (l->scope == SC_WAIT || (l->scope == SC_UP && l->wd_scope < 0)) {
            double w = l->next_try > now ? l->next_try - now : 0;
            if (t < 0 || w < t) t = w;
        }
        if (t >= 0 && (best < 0 || t < best)) best = t;
    }
    return best;
}

void fplent_tick(double now) {
    for (int i = 0; i < FPLENT_MAX; i++) {
        Lent *l = &lents[i];
        if (l->state != FPLENT_S_ACTIVE) continue;
        if ((l->scope == SC_WAIT || (l->scope == SC_UP && l->wd_scope < 0)) && now >= l->next_try) scope_check(l, now);
        if (l->dirty && now >= l->due && !l->busy && l->scope != SC_GONE) put_start(l);
        if (l->scope == SC_GONE) finish(l);
    }
}

int fplent_idle(int timeout_ms) {
    double end = mono_ms() + timeout_ms;
    for (;;) {
        fplent_dispatch();
        pthread_mutex_lock(&qmu);
        int left = queued || dhead;
        pthread_mutex_unlock(&qmu);
        if (!left) return 0;
        if (mono_ms() >= end) return -1;
        struct pollfd pf = { wake, POLLIN, 0 };
        poll(&pf, 1, 20);
    }
}

int fplent_flush(void) {
    int before = puts_ok;
    for (int i = 0; i < FPLENT_MAX; i++) {
        Lent *l = &lents[i];
        if (l->state == FPLENT_S_ACTIVE && l->dirty && !l->busy) put_start(l);
    }
    fplent_idle(30000);
    return puts_ok - before;
}

int fplent_state(int h) { return h >= 0 && h < FPLENT_MAX ? lents[h].state : FPLENT_S_FREE; }

int fplent_pending_json(char *out, size_t n) {
    HBuf b = { 0 };
    hb_printf(&b, "[");
    int k = 0;
    for (int i = 0; i < FPLENT_MAX; i++) {
        const Lent *l = &lents[i];
        if (l->state != FPLENT_S_KEPT || l->busy) continue;   /* still being looked at, put back or trashed */
        const char *slash = strrchr(l->src, '/');
        char folder[PATH_MAX];
        snprintf(folder, sizeof folder, "%.*s", slash ? (int)(slash - l->src) : 0, l->src);
        hb_printf(&b, "%s{\"token\":", k++ ? "," : "");
        hb_str(&b, l->token);
        hb_printf(&b, ",\"app\":");
        hb_str(&b, l->app);
        hb_printf(&b, ",\"name\":");
        hb_str(&b, l->name);
        hb_printf(&b, ",\"folder\":");
        hb_str(&b, folder[0] ? folder : "/");
        hb_printf(&b, "}");
    }
    hb_printf(&b, "]");
    char *j = hb_take(&b);
    int r = j && strlen(j) < n ? (snprintf(out, n, "%s", j), k) : -1;
    free(j);
    return r;
}

/* queued: the result comes as a "flatpak-lent" event only when it fails ("recover-failed") */
int fplent_recover(const char *token) {
    Lent *l = token_ok(token) ? by_token(token) : NULL;
    if (!l || l->state != FPLENT_S_KEPT || l->busy) return -1;
    l->told = 1;                                /* the person is looking at it: no second notice */
    l->recovering = 1;
    if (put_start(l)) { l->recovering = 0; return -1; }
    return 0;
}

/* queued: "discard-failed" when the Trash refused it */
int fplent_discard(const char *token) {
    Lent *l = token_ok(token) ? by_token(token) : NULL;
    if (!l || l->state != FPLENT_S_KEPT || l->busy) return -1;
    Job *j = job_new(J_DISCARD, (int)(l - lents), l);
    if (!j) return -1;
    j->dirfd = dirfd_for(l);
    if (job_queue(j)) return -1;
    l->busy = 1;
    return 0;
}
