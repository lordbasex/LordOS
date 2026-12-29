/* fsasync.c — lord.fs.listAsync / statAsync / trashAsync / freeAsync / mkdirAsync / renameAsync / duAsync: the calls Files makes on a folder that may be
 * slow to answer (duAsync: a folder's size, for Settings → Flatpak and Web Apps: a walk of hundreds of thousands of files) (a Cloud account mounted by rclone, a Connect to Server or SMB/NFS share), run on worker threads.
 *
 * lord-server is one thread for input, layout, painting and JS. A readdir, stat or rename on a FUSE mount waits for the
 * daemon behind it (rclone asks the provider; while it deletes or lists a folder the kernel also holds that folder's
 * lock, so every other lookup in it waits too): on the interface's thread that froze the whole desktop (0.8.8.7 fix).
 * Here each request is resolved, checked and run on a worker; the answer comes back through an eventfd the main loop
 * polls, and lord-server calls __lordFsReply(req, answer).
 *
 * Security: the request carries the path exactly as JS gave it. The worker resolves it with the same fsops.c functions
 * the synchronous lord.fs calls use (fsops_resolve_readable / _target / _stat: the roots, the pseudo-filesystems, the
 * protected folders, a share that stopped answering), then fstrash_put adds its own checks (fsops_protected_below).
 * Nothing new is reachable: the operations are a closed list (list, stat, free, du, and four writes lord.fs already had:
 * move to the Trash, new folder, rename, and (0.8.9.6.2, writeAsync) writing a file), each the synchronous call's own
 * checks and code on another thread. In 0.8.10.5 what those four already had below them, off this thread too: reading a file
 * (readAsync), making the file a helper fills (makeAsync), putting back from the Trash, deleting from it and emptying it.
 *
 * Writing a file (writeAsync), so that nothing lord.fs.write gives is lost by doing it later:
 *   - where: the folder is opened when it is asked (O_PATH) and all goes through that descriptor. A disk or a safe that is closed
 *     meanwhile and leaves its folder behind never gets the text in it, the rules are asked again about where that descriptor is now,
 *     and nothing can be put between that and the write. On a cloud or network mount, whose folder isn't touched on the interface's
 *     thread, the worker opens it and it has to be on the mount it was on;
 *   - order: the writes to one file run one at a time, as asked, and one that waits for another holds no worker. lord.fs.write waits
 *     for them (fsasync_wait_write);
 *   - what is told: { ok } after the file and its name are on the disk, else the error lord.fs.write gives;
 *   - limits: FSA_WRITE_BYTES of text waiting, FSA_DEV_WRITERS workers for one disk (a dead one leaves the others to the rest);
 *   - the end: fsasync_finish waits for what was asked to change (main.c, before the session ends).
 * FSA_FN runs a function of lord-server's own that a native call names in C (lord.media.camerasAsync: the camera list
 * lord.media.cameras makes), never one chosen from JS: the same code as the synchronous call, on another thread. */
#include "fsasync.h"
#include "fsops.h"
#include "errcode.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/eventfd.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#ifdef FSASYNC_TEST
void (*fsasync_test_hook)(int op, const char *path);
#endif

typedef struct Req {
    int req, op, dirfd;
    double ms;
    char *path, *path2, *json, *data;       /* path2 of a write: the file, which orders it */
    size_t len;
    uint64_t dev, mount;                    /* the mount it changes something on (0: nothing), and the one a write has to be on (0: dirfd says) */
    FsaFn fn;
    int how, origin, cancel, ok;            /* FSA_MAKE, FSA_KEEP, FSA_READ (how: FSR_*) */
    int src;                                /* FSA_MAKE filled from here, with len bytes; 0 none */
    FsaMade out;
    FsaEnd end;
    void *ud;
    uint64_t far;                           /* the mount of another computer it is on (fsops.h); 0: this one's */
    int lost, behind, hold;                 /* answered while its call goes on; a write behind one of those; who still uses a lost one */
    struct Req *next, *wnext;
} Req;
#define FAR_EACH 3                          /* workers on one mount of another computer at once, and on all of them: some are always left */
#define FAR_ALL (FSA_THREADS - 2)

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static Req *todo, *todo_tail, *done, *done_tail;
static int nthreads, nidle, ntodo, inflight, next_req = 1, efd = -1;
static pthread_cond_t wcv = PTHREAD_COND_INITIALIZER;
static Req *writes;                 /* what makes or replaces a file (ordered()): queued or running, oldest first (path2: the resolved file) */
static Req *active[FSA_THREADS];    /* what the workers are at */
static size_t wbytes;               /* what they hold */
static size_t rbytes;               /* read and not delivered yet */
static unsigned nbad;               /* writes that ended badly, since the start */
static int nchange;                 /* requests that change something, writes too, queued or running */

/* ---- a small JSON writer (strings as valid UTF-8: a byte that isn't becomes U+FFFD) ---- */

typedef struct { char *p; size_t n, cap; int oom; } Jw;

static void jw_raw(Jw *w, const char *s, size_t l) {
    if (w->oom) return;
    if (w->n + l + 1 > w->cap) {
        size_t cap = w->cap ? w->cap : 4096;
        while (w->n + l + 1 > cap) cap *= 2;
        char *q = realloc(w->p, cap);
        if (!q) { w->oom = 1; return; }
        w->p = q;
        w->cap = cap;
    }
    memcpy(w->p + w->n, s, l);
    w->n += l;
    w->p[w->n] = 0;
}
static void jw_s(Jw *w, const char *s) { jw_raw(w, s, strlen(s)); }

static size_t utf8_len(const unsigned char *s) {
    unsigned c = s[0];
    size_t n = c >= 0xf0 && c <= 0xf4 ? 4 : c >= 0xe0 ? 3 : c >= 0xc2 && c < 0xe0 ? 2 : 0;
    if (!n || c > 0xf4) return 0;
    for (size_t i = 1; i < n; i++) if ((s[i] & 0xc0) != 0x80) return 0;
    if (n == 3 && ((c == 0xe0 && s[1] < 0xa0) || (c == 0xed && s[1] >= 0xa0))) return 0;     /* overlong, surrogates */
    if (n == 4 && ((c == 0xf0 && s[1] < 0x90) || (c == 0xf4 && s[1] >= 0x90))) return 0;
    return n;
}

static void jw_str(Jw *w, const char *s) {
    jw_raw(w, "\"", 1);
    for (const unsigned char *p = (const unsigned char *)s; *p; ) {
        if (*p == '"' || *p == '\\') { char e[2] = { '\\', (char)*p }; jw_raw(w, e, 2); p++; }
        else if (*p < 0x20) { char e[8]; snprintf(e, sizeof e, "\\u%04x", *p); jw_s(w, e); p++; }
        else if (*p < 0x80) { jw_raw(w, (const char *)p, 1); p++; }
        else {
            size_t l = utf8_len(p);
            if (l) { jw_raw(w, (const char *)p, l); p += l; }
            else { jw_s(w, "\xef\xbf\xbd"); p++; }
        }
    }
    jw_raw(w, "\"", 1);
}

static void jw_num(Jw *w, double v) { char b[40]; snprintf(b, sizeof b, "%.17g", v); jw_s(w, b); }
static void jw_key(Jw *w, const char *k) { jw_str(w, k); jw_raw(w, ":", 1); }

static char *error_json(const char *line) {
    Jw w = { 0 };
    jw_s(&w, "{\"error\":");
    jw_str(&w, line);
    jw_s(&w, "}");
    if (w.oom) { free(w.p); return NULL; }
    return w.p;
}

static char *errno_json(int e) { char l[128]; lerr_set(l, sizeof l, "sys.errno", "errno", lerr_errno(e), NULL); return error_json(l); }

/* the same answers lord.fs's synchronous calls throw (js_sys.c fs_path_error) */
static char *path_error(int r, int down, const char *path) {
    if (r == -1 && !down && fsops_name_too_long(path)) return error_json("fs.nameTooLong max=255");
    return error_json(r == -4 ? "fs.growing" : r == -3 ? "fs.waiting" : r == -2 ? "fs.protected" : down ? "share.notResponding" : "fs.outsideHome");
}

/* ---- the operations ---- */

/* max: entries kept; fsops_list is asked for one more, so an entry past it means the folder had more (truncated) */
/* lean: only what lord.fs.list gives (name, link, dir, locked, size, mtime): Files' local folders, whose extra columns
 * ask lord.fs.stat; a folder of 100 000 entries is then about a third of the JSON and of the objects JS keeps */
typedef struct { Jw *w; int n, max, truncated, lean; size_t bytes; uid_t uid; gid_t gid; char user[64], group[64]; } ListAcc;

static void name_cached(ListAcc *a, const FsEntry *e) {
    /* one listing is nearly always one owner: the names are looked up when it changes */
    if (!a->user[0] || e->uid != a->uid) { a->uid = e->uid; fsops_user_name(e->uid, a->user, sizeof a->user); }
    if (!a->group[0] || e->gid != a->gid) { a->gid = e->gid; fsops_group_name(e->gid, a->group, sizeof a->group); }
}

static void list_cb(void *ud, const FsEntry *e) {
    ListAcc *a = ud;
    Jw *w = a->w;
    if (a->n >= a->max || w->n >= a->bytes) { a->truncated = 1; return; }
    if (!a->lean) name_cached(a, e);
    jw_s(w, a->n++ ? ",{" : "{");
    jw_key(w, "name"); jw_str(w, e->name);
    jw_s(w, e->link ? ",\"link\":true" : ",\"link\":false");
    jw_s(w, e->dir ? ",\"dir\":true" : ",\"dir\":false");
    if (e->locked) jw_s(w, ",\"locked\":true");
    jw_s(w, ",\"size\":"); jw_num(w, e->size);
    if (!e->dir) { jw_s(w, ",\"disk\":"); jw_num(w, e->disk); }
    jw_s(w, ",\"mtime\":"); jw_num(w, e->mtime);
    if (a->lean) { jw_s(w, "}"); return; }
    /* what the list view's extra columns ask lord.fs.stat for, so they don't ask the slow file system again */
    char mode[8];
    snprintf(mode, sizeof mode, "%04o", e->mode & 07777);
    jw_s(w, ",\"mode\":"); jw_str(w, mode);
    jw_s(w, ",\"user\":"); jw_str(w, a->user);
    jw_s(w, ",\"group\":"); jw_str(w, a->group);
    jw_s(w, ",\"atime\":"); jw_num(w, e->atime);
    jw_s(w, ",\"ctime\":"); jw_num(w, e->ctime);
    jw_s(w, "}");
}

/* how: 0 at most FSA_LIST_MAX entries, 1 the whole folder (FSA_LIST_ALL_MAX), 2 the whole folder, lean */
static char *op_list(const char *path, int how) {
    int all = how >= 1;
    char dir[PATH_MAX];
    int down = 0, r = fsops_resolve_readable(path, dir, &down);
    if (r == -2) return error_json("fs.systemFolder");
    if (r) return error_json(down ? "share.notResponding" : "fs.outsideHome");
    Jw w = { 0 };
    jw_s(&w, "{\"path\":");
    jw_str(&w, dir);
    jw_s(&w, ",\"entries\":[");
    ListAcc a = { &w, 0, all ? FSA_LIST_ALL_MAX : FSA_LIST_MAX, 0, how == 2, all ? FSA_LIST_ALL_BYTES : (size_t)-1, 0, 0, "", "" };
    if (fsops_list(dir, a.max + 1, list_cb, &a) < 0) { int e = errno; free(w.p); return errno_json(e); }
    jw_s(&w, a.truncated ? "],\"truncated\":true}" : "]}");
    if (w.oom) { free(w.p); return error_json("sys.outOfMemory"); }
    return w.p;
}

static char *op_stat(const char *path) {
    char target[PATH_MAX + 300];
    int down = 0, r = fsops_resolve_stat(path, target, sizeof target, &down);
    if (r == -1) return path_error(r, down, path);
    FsStat *s = malloc(sizeof *s);
    if (!s) return error_json("sys.outOfMemory");
    if (fsops_stat(target, r == 0, s)) { int e = errno; free(s); return errno_json(e); }
    Jw w = { 0 };
    char mode[8];
    snprintf(mode, sizeof mode, "%04o", s->mode & 07777);
    jw_s(&w, "{\"stat\":{\"name\":"); jw_str(&w, s->name);
    jw_s(&w, ",\"path\":"); jw_str(&w, s->path);
    jw_s(&w, s->dir ? ",\"dir\":true" : ",\"dir\":false");
    jw_s(&w, s->link ? ",\"link\":true" : ",\"link\":false");
    if (s->has_target) { jw_s(&w, ",\"target\":"); jw_str(&w, s->target); }
    jw_s(&w, ",\"mode\":"); jw_str(&w, mode);
    jw_s(&w, ",\"size\":"); jw_num(&w, s->size);
    if (!s->dir) { jw_s(&w, ",\"disk\":"); jw_num(&w, s->disk); }
    jw_s(&w, ",\"user\":"); jw_str(&w, s->user);
    jw_s(&w, ",\"group\":"); jw_str(&w, s->group);
    jw_s(&w, ",\"mtime\":"); jw_num(&w, s->mtime);
    jw_s(&w, ",\"atime\":"); jw_num(&w, s->atime);
    jw_s(&w, ",\"ctime\":"); jw_num(&w, s->ctime);
    if (s->has_btime) { jw_s(&w, ",\"btime\":"); jw_num(&w, s->btime); }
    /* the same `protected` as lord.fs.stat's (the desktop resolves its folder with statAsync, sdk/deskicons.js) */
    jw_s(&w, fsops_stat_protected(r, target) ? ",\"protected\":true" : ",\"protected\":false");
    /* and its mark of a file that a Machines guest sent: Files never opens a runnable one by itself */
    if (s->quarantine) { jw_s(&w, ",\"quarantine\":true,\"fromMachine\":"); jw_str(&w, s->from); }
    jw_s(&w, s->writable ? ",\"writable\":true}}" : ",\"writable\":false}}");
    free(s);
    if (w.oom) { free(w.p); return error_json("sys.outOfMemory"); }
    return w.p;
}

/* the folder of path, open, and its last name in it: 0, or -1 with *json the answer. real: where that is now */
static int open_at(const char *path, char *real, size_t n, const char **name, int *fd, char **json) {
    char target[PATH_MAX + 300], dir[PATH_MAX];
    int down = 0, r = fsops_resolve_target(path, target, sizeof target, dir, sizeof dir, &down);
    *fd = -1;
    if (r) { *json = path_error(r, down, path); return -1; }
    if ((*fd = fsops_open_dir(dir)) < 0) { *json = errno_json(errno); return -1; }
    r = fsops_target_at(*fd, strrchr(target, '/') + 1, real, n);
    if (r) { *json = r == -5 ? errno_json(ENOENT) : path_error(r, 0, path); close(*fd); *fd = -1; return -1; }
    *name = strrchr(real, '/') + 1;
    return 0;
}

static char *op_trash(const char *path) {
    char real[PATH_MAX + 300], err[256] = "", *json = NULL;
    const char *name;
    int fd;
    if (open_at(path, real, sizeof real, &name, &fd, &json)) return json;
    int bad = fstrash_put_at(fd, name, real, NULL, 0, err, sizeof err);
    close(fd);
    return bad ? error_json(err[0] ? err : "fs.noTrash") : strdup("{\"ok\":true}");
}

static char *op_free(const char *path) {
    char real[PATH_MAX];
    int down = 0;
    if (fsops_resolve_readable(path, real, &down)) return path_error(-1, down, NULL);
    struct statvfs vs;
    if (statvfs(real, &vs)) return errno_json(errno);
    char b[128];
    double more = fsops_more(real);
    snprintf(b, sizeof b, "{\"total\":%.17g,\"free\":%.17g}", (double)vs.f_blocks * vs.f_frsize + more, (double)vs.f_bavail * vs.f_frsize + more);
    return strdup(b);
}

/* as lord.fs.mkdir: a new folder (the parent must exist) */
static char *op_mkdir(const char *path) {
    char real[PATH_MAX + 300], *json = NULL;
    const char *name;
    int fd;
    if (open_at(path, real, sizeof real, &name, &fd, &json)) return json;
    int e = fsfar_given_up() || mkdirat(fd, name, 0755) ? errno : 0;
    close(fd);
    return e && e != EEXIST ? errno_json(e) : strdup("{\"ok\":true}");
}

/* as lord.fs.rename: both names resolved like destinations, then fsops_rename's own checks. replace: as lord.fs.trash(to) before it */
static char *op_rename(const char *from, const char *to, int replace) {
    char a[PATH_MAX + 300], b[PATH_MAX + 300], err[256] = "", *json = NULL;
    const char *an, *bn;
    int af, bf;
    if (open_at(from, a, sizeof a, &an, &af, &json)) return json;
    if (open_at(to, b, sizeof b, &bn, &bf, &json)) { close(af); return json; }
    int bad = (replace ? fsops_replace_at : fsops_rename_at)(af, an, a, bf, bn, b, err, sizeof err);
    close(af);
    close(bf);
    return bad ? error_json(err[0] ? err : "sys.unknown") : strdup("{\"ok\":true}");
}

/* as lord.fs.du: a readable folder's size, never walked into another filesystem, and not at all on a cloud or network
 * mount (its server could keep a worker for minutes; Cloud asks the provider instead) */
static char *op_du(const char *path, double ms) {
    char real[PATH_MAX];
    int down = 0;
    if (fsops_resolve_readable(path, real, &down)) return path_error(-1, down, NULL);
    FsDu d = { 0 };
    int remote = fsops_remote_path(real);
    if (!remote) fs_du(real, ms, &d);
    char b[200];
    snprintf(b, sizeof b, "{\"size\":%.17g,\"files\":%ld,\"dirs\":%ld,\"complete\":%s,\"remote\":%s}", d.size, d.files, d.dirs,
             d.complete ? "true" : "false", remote ? "true" : "false");
    return strdup(b);
}

/* the name of a request's file in the folder that was opened when it was asked (r->dirfd), its path now in real; NULL and the answer in *json */
static const char *in_folder(Req *r, char *real, size_t n, char **json) {
    const char *name;
    if (r->dirfd < 0) {             /* a cloud or network folder */
        if (open_at(r->path, real, n, &name, &r->dirfd, json)) return NULL;
        if (r->mount && fsops_mount_id_at(r->dirfd) != r->mount) { *json = errno_json(ENODEV); return NULL; }
        return name;
    }
    int t = fsops_target_at(r->dirfd, strrchr(r->path2, '/') + 1, real, n);
    if (t) { *json = t == -5 ? errno_json(ENODEV) : path_error(t, 0, r->path); return NULL; }
    return strrchr(real, '/') + 1;
}

/* as lord.fs.write (js_sys.c f_fs_write), in the folder opened when it was asked */
static char *op_write(Req *r) {
#ifdef FSASYNC_TEST
    if (fsasync_test_hook) fsasync_test_hook(FSA_WRITE, r->path);
#endif
    char real[PATH_MAX + 300], err[256] = "", *json = NULL;
    const char *name = in_folder(r, real, sizeof real, &json);
    if (!name) return json;
    fsops_room(real, r->len);
    return fsops_write_at(r->dirfd, name, r->data, r->len, 1, err, sizeof err) ? error_json(err) : strdup("{\"ok\":true}");
}

/* a write's error says it is one: JavaScript that didn't ask (it did before a change of desktop style) still tells it */
static char *write_told(char *json) {
    char *b = NULL;
    if (!json || strncmp(json, "{\"error\"", 8) || asprintf(&b, "{\"write\":true,%s", json + 1) < 0) return json;
    free(json);
    return b;
}

static int cancelled(const Req *r) { return __atomic_load_n(&r->cancel, __ATOMIC_ACQUIRE); }

static int regular(int fd) { struct stat st; return !fstat(fd, &st) && S_ISREG(st.st_mode); }

/* what is there opened to be written over, emptied: a regular file, never through a link */
static int open_over(Req *r, const char *name) {
    int fd = openat(r->dirfd, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd >= 0) { r->out.made = 1; return fd; }
    if (errno != EEXIST || (fd = openat(r->dirfd, name, O_WRONLY | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC)) < 0) return -1;
    if (!regular(fd)) { close(fd); errno = EINVAL; return -1; }
    if (cancelled(r) || fsfar_given_up() || ftruncate(fd, 0) || fcntl(fd, F_SETFL, 0)) { int e = cancelled(r) ? ECANCELED : errno; close(fd); errno = e; return -1; }
    return fd;
}

static int fill(int fd, int src, size_t size) {
    char b[1 << 16];
    for (size_t at = 0; at < size; ) {
        ssize_t n = pread(src, b, size - at < sizeof b ? size - at : sizeof b, (off_t)at);
        if (n <= 0) return n ? errno : EIO;
        for (ssize_t w = 0; w < n; ) {
            ssize_t k = write(fd, b + w, (size_t)(n - w));
            if (k < 0 && errno == EINTR) continue;
            if (k <= 0) return k ? errno : EIO;
            w += k;
        }
        at += (size_t)n;
    }
    return 0;
}

/* a folder's own changes on the disk (dirfd is O_PATH) */
static void fsync_dir(int dirfd) {
    int d = openat(dirfd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (d >= 0) { (void)!fsync(d); close(d); }
}

static char *op_make(Req *r) {
#ifdef FSASYNC_TEST
    if (fsasync_test_hook) fsasync_test_hook(FSA_MAKE, r->path);
#endif
    static _Atomic unsigned seq;
    char real[PATH_MAX + 300] = "", *json = NULL;
    int fd = -1, e_fill, kit = r->how == FSO_KIT;
    if (cancelled(r)) return errno_json(ECANCELED);
    const char *name = in_folder(r, real, sizeof real, &json);
    if (name) fsops_room(real, r->src ? r->len : 1);
    if (!name) {
        if (!kit) return json;
        int prot = json && strstr(json, "fs.protected") != NULL;
        free(json);
        return error_json(prot ? "cloud.kitProtected" : "cloud.kitFailed");
    }
    if (kit) {
        char dir[PATH_MAX + 300], clouds[PATH_MAX];
        snprintf(dir, sizeof dir, "%.*s", (int)(name - 1 - real), real);
        snprintf(clouds, sizeof clouds, "%s/Cloud", fsops_home());
        size_t n = strlen(clouds);
        if ((!strncmp(dir, clouds, n) && (!dir[n] || dir[n] == '/')) || fsops_remote_path(dir) || fsops_cloud_path(dir)) return error_json("cloud.kitInCloud");
    }
    if (r->how == FSO_PART || r->how == FSO_PART_OVER) {
        struct stat st;
        char tmp[80];
        if (r->how == FSO_PART && !fstatat(r->dirfd, name, &st, AT_SYMLINK_NOFOLLOW)) return error_json("fs.exists");
        for (int i = 0; i < 20 && fd < 0; i++) {
            snprintf(tmp, sizeof tmp, ".lordos-make-%d-%u.part", (int)getpid(), ++seq);
            fd = openat(r->dirfd, tmp, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0644);
            if (fd < 0 && errno != EEXIST) break;
        }
        if (fd >= 0) {
            r->out.made = 1;
            if (asprintf(&r->out.tmp, "%.*s%s", (int)(name - real), real, tmp) < 0) { r->out.tmp = NULL; unlinkat(r->dirfd, tmp, 0); close(fd); return error_json("sys.outOfMemory"); }
        }
    } else if (r->how == FSO_NEW || r->how == FSO_PRIVATE) {
        fd = openat(r->dirfd, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, r->how == FSO_NEW ? 0644 : 0600);
        r->out.made = fd >= 0;
    } else fd = open_over(r, name);
    if (fd < 0) return errno == EEXIST ? error_json("fs.exists") : kit && errno != ECANCELED ? error_json("cloud.kitFailed") : errno_json(errno);
    r->out.fd = fd;
    if (r->src && ((e_fill = fill(fd, r->src, r->len)) || fsync(fd))) { if (!e_fill) e_fill = errno; r->out.dirfd = r->dirfd; r->dirfd = -1; r->out.real = strdup(real); return errno_json(e_fill); }
    if (r->src) { fsync_dir(r->dirfd); close(fd); r->out.fd = -1; return strdup("{\"ok\":true}"); }
    r->out.dirfd = r->dirfd;
    r->dirfd = -1;
    r->out.real = strdup(real);
    if (!r->out.real) return error_json("sys.outOfMemory");         /* what was made is dropped (fsasync_dispatch) */
    return strdup("{\"ok\":true}");
}

static char *op_keep(Req *r) {
#ifdef FSASYNC_TEST
    if (fsasync_test_hook) fsasync_test_hook(FSA_KEEP, r->path);
#endif
    char real[PATH_MAX + 300] = "", realtmp[PATH_MAX + 600], err[256] = "", *json = NULL;
    const char *tmp = r->data, *name = in_folder(r, real, sizeof real, &json);
    if (!name && r->dirfd < 0) return json;                 /* its folder is gone, and the temporary file with it */
    int bad = !name || !r->ok;
    if (!bad) {
        snprintf(realtmp, sizeof realtmp, "%.*s%s", (int)(name - real), real, tmp);
        if (!r->how) bad = fsops_rename_at(r->dirfd, tmp, realtmp, r->dirfd, name, real, err, sizeof err);
        else if ((bad = fsfar_given_up() || renameat(r->dirfd, tmp, r->dirfd, name))) lerr_set(err, sizeof err, "sys.errno", "errno", lerr_errno(errno), NULL);
    }
    if (bad) unlinkat(r->dirfd, tmp, 0);
    if (json) return json;
    return bad && r->ok ? error_json(err[0] ? err : "sys.unknown") : strdup("{\"ok\":true}");
}

/* what was made and nobody took: deleted if that name is still the same file */
static void op_drop(Req *r) {
    FsaMade *m = &r->out;
#ifdef FSASYNC_TEST
    if (fsasync_test_hook) fsasync_test_hook(FSA_DROP, r->path);
#endif
    const char *p = m->tmp ? m->tmp : m->real, *name = p ? strrchr(p, '/') + 1 : NULL;
    struct stat a, b;
    if (m->made && name && m->dirfd >= 0 && m->fd >= 0 && !fstat(m->fd, &a) && !fstatat(m->dirfd, name, &b, AT_SYMLINK_NOFOLLOW) &&
        a.st_dev == b.st_dev && a.st_ino == b.st_ino) unlinkat(m->dirfd, name, 0);
    if (m->fd >= 0) close(m->fd);
    m->fd = -1;
}

/* as lord.fs.read */
static char *op_read(Req *r) {
    char real[PATH_MAX], line[160];
    int down = 0;
    struct stat st;
    if (fsops_resolve_readable(r->path, real, &down)) return error_json(down ? "share.notResponding" : "fs.outsideHome");
    int fd = open(real, O_RDONLY | O_CLOEXEC | O_NOCTTY | O_NONBLOCK | O_NOFOLLOW);
    if (fd < 0) return errno == ENXIO ? error_json("fs.notFile") : errno_json(errno);
    char *json = NULL, *b = NULL;
    size_t n = 0;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode)) json = error_json("fs.notFile");
    else if (r->how == FSR_FILE) {
        if (fcntl(fd, F_SETFL, 0)) json = errno_json(errno);
        else { r->out.fd = fd; r->out.real = strdup(real); return strdup("{\"ok\":true}"); }
    }
    else if (st.st_size > FSA_READ_MAX) { lerr_set(line, sizeof line, "fs.tooLarge", "max", "8 MB", NULL); json = error_json(line); }
    else {
        /* one more than its size: a file of /etc or a FUSE mount may say less than it has */
        size_t cap = st.st_size > 0 ? (size_t)st.st_size + 1 : 65536;
        b = malloc(cap);
        while (b && n < FSA_READ_MAX) {
            if (n == cap) {
                size_t more = cap * 2 > FSA_READ_MAX ? FSA_READ_MAX : cap * 2;
                char *q = realloc(b, more);
                if (!q) { free(b); b = NULL; break; }
                b = q;
                cap = more;
            }
            ssize_t k = read(fd, b + n, cap - n);
            if (k < 0 && errno == EINTR) continue;
            if (k < 0) { json = errno_json(errno); break; }
            if (!k) break;
            n += (size_t)k;
        }
        if (!b && !json) json = error_json("sys.outOfMemory");
    }
    close(fd);
    if (json) { free(b); return json; }
    r->data = b;
    r->len = n;
    return strdup("{\"ok\":true}");
}

/* what makes, replaces or takes away one file: one at a time for the same file, as asked */
static int ordered(int op) { return op == FSA_WRITE || op == FSA_MAKE || op == FSA_KEEP || op == FSA_DROP; }
static int changes(int op) { return ordered(op) || op == FSA_MKDIR || op == FSA_RENAME || op == FSA_TRASH || op == FSA_RESTORE || op == FSA_REPLACE; }

/* (with mu held) may this start. What changes a disk: a worker left for it. A write: no older one to the same file too, whatever
 * the case of its letters (a FAT or exFAT disk opens A.TXT for a.txt) */
static int may_run(Req *r) {
    if (r->op == FSA_READ && rbytes >= FSA_READ_BYTES) return 0;
    if (r->far) {
        int each = 0, all = 0;
        for (int i = 0; i < FSA_THREADS; i++) if (active[i] && active[i]->far) { all++; each += active[i]->far == r->far; }
        if (each >= FAR_EACH || all >= FAR_ALL) return 0;
    }
    if (ordered(r->op)) for (const Req *w = writes; w && w != r; w = w->wnext) if (!strcasecmp(w->path2, r->path2)) {
        if (!w->lost) return 0;
        r->behind = 1;              /* that one may still land, and this would land before it: refused (worker) */
        break;
    }
    if (!r->dev) return 1;
    int on = 0;
    for (int i = 0; i < FSA_THREADS; i++) on += active[i] && active[i]->dev == r->dev;
    return on < FSA_DEV_WRITERS;
}
/* (with mu held) the first request that can run now, out of the queue; NULL: none */
static Req *take(void) {
    for (Req **p = &todo, *before = NULL; *p; before = *p, p = &(*p)->next) {
        Req *r = *p;
        if (!may_run(r)) continue;
        *p = r->next;
        if (todo_tail == r) todo_tail = before;
        r->next = NULL;
        for (int i = 0; i < FSA_THREADS; i++) if (!active[i]) { active[i] = r; break; }
        ntodo--;
        return r;
    }
    return NULL;
}
static void writes_remove(Req *r) {
    for (Req **p = &writes; *p; p = &(*p)->wnext) if (*p == r) { *p = r->wnext; break; }
    if (r->op == FSA_WRITE) wbytes -= r->len;
    if (r->src) close(r->src);
    r->src = 0;
    if (r->dirfd >= 0) close(r->dirfd);
    r->dirfd = -1;
    free(r->data);
    r->data = NULL;
}
static void made_free(FsaMade *m) {
    fsfar_close(m->fd);
    fsfar_close(m->dirfd);
    free(m->real);
    free(m->tmp);
    *m = (FsaMade){ .fd = -1, .dirfd = -1 };
}

void fsasync_wait_write(const char *target) {
    if (!target) return;
    pthread_mutex_lock(&mu);
    for (;;) {
        int busy = 0;
        for (const Req *w = writes; w; w = w->wnext) if (!strcasecmp(w->path2, target)) { busy = 1; break; }
        if (!busy) break;
        pthread_cond_wait(&wcv, &mu);
    }
    pthread_mutex_unlock(&mu);
}

int fsasync_pending(void) {
    pthread_mutex_lock(&mu);
    int n = nchange;
    pthread_mutex_unlock(&mu);
    return n;
}

int fsasync_unsaved(unsigned *bad) {
    pthread_mutex_lock(&mu);
    int n = 0;
    for (const Req *w = writes; w; w = w->wnext) n += w->op != FSA_DROP;
    *bad = nbad;
    pthread_mutex_unlock(&mu);
    return n;
}

static struct timespec in_ms(double ms) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    long long ns = t.tv_nsec + (long long)(ms * 1e6);
    t.tv_sec += (time_t)(ns / 1000000000);
    t.tv_nsec = (long)(ns % 1000000000);
    return t;
}

static int below(const char *p, const char *dir, size_t n) { return p && !strncmp(p, dir, n) && (!p[n] || p[n] == '/'); }
static int changing(const Req *r, const char *dir, size_t n) {
    return r && (ordered(r->op) || r->dev) && (below(r->path, dir, n) || below(r->path2, dir, n));
}
int fsasync_wait_below(const char *dir, double ms) {
    struct timespec t = in_ms(ms);
    size_t n = strlen(dir);
    if (!n) return 0;
    pthread_mutex_lock(&mu);
    for (int late = 0;; late = pthread_cond_clockwait(&wcv, &mu, CLOCK_MONOTONIC, &t) == ETIMEDOUT) {
        int left = 0;
        for (const Req *r = todo; r; r = r->next) left += changing(r, dir, n);
        for (int i = 0; i < FSA_THREADS; i++) left += changing(active[i], dir, n);
        if (!left || late) { pthread_mutex_unlock(&mu); return left; }
    }
}

int fsasync_finish(double ms) {
    struct timespec t = in_ms(ms);
    pthread_mutex_lock(&mu);
    /* no helper is left to fill a file made now (one that is written whole here goes on), nor to take one that was: it goes */
    for (Req *w = writes; w; w = w->wnext) if (w->op == FSA_MAKE && !w->src) __atomic_store_n(&w->cancel, 1, __ATOMIC_RELEASE);
    while (nchange && pthread_cond_clockwait(&wcv, &mu, CLOCK_MONOTONIC, &t) != ETIMEDOUT) { }
    int n = nchange;
    for (Req *r = done; r; r = r->next) if (r->op == FSA_MAKE && r->out.fd >= 0) {
        op_drop(r);
        free(r->json);
        r->json = errno_json(ECANCELED);
    }
    pthread_mutex_unlock(&mu);
    return n;
}

/* as lord.fs.restore, removeFromTrash and emptyTrash */
static char *op_trash_id(const char *id, int (*fn)(const char *, char *, size_t)) {
    char err[256] = "";
    return fn(id, err, sizeof err) ? error_json(err[0] ? err : "sys.unknown") : strdup("{\"ok\":true}");
}
static char *op_empty(double asked) {
    char b[48];
    snprintf(b, sizeof b, "{\"ok\":true,\"count\":%d}", fstrash_empty_asked(asked));
    return strdup(b);
}

static char *run(int op, const char *path, const char *path2, double ms, FsaFn fn) {
#ifdef FSASYNC_TEST
    if (fsasync_test_hook) fsasync_test_hook(op, path);
#endif
    switch (op) {
    case FSA_FN: return fn ? fn(path) : error_json("sys.badArgument");
    case FSA_LIST: return op_list(path, ms >= 2 ? 2 : ms > 0);
    case FSA_STAT: return op_stat(path);
    case FSA_TRASH: return op_trash(path);
    case FSA_FREE: return op_free(path);
    case FSA_MKDIR: return op_mkdir(path);
    case FSA_RENAME: case FSA_REPLACE: return path2 ? op_rename(path, path2, op == FSA_REPLACE) : error_json("sys.badArgument");
    case FSA_DU: return op_du(path, ms);
    case FSA_RESTORE: return op_trash_id(path, fstrash_restore);
    case FSA_REMOVE: return op_trash_id(path, fstrash_remove);
    case FSA_EMPTY: return op_empty(ms);
    default: return error_json("sys.badArgument");
    }
}

/* ---- the workers ---- */

static void req_free(Req *r) {
    made_free(&r->out);
    free(r->data);
    free(r->json);
    free(r->path);
    free(r->path2);
    free(r);
}
static void perform(void *arg);
/* A request on another computer's file system that didn't answer (GitHub #698): whoever asked is told now, with a copy of it, and the
 * request stays with its call until the kernel lets that one go. A write keeps its place meanwhile: it may still land */
static Req *lost_answer(const Req *r) {
    Req *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    c->req = r->req;
    c->op = r->op;
    c->how = r->how;
    c->origin = r->origin;
    c->end = r->end;
    c->ud = r->ud;
    c->dirfd = c->out.fd = c->out.dirfd = -1;
    c->json = error_json("share.notResponding");
    if (c->op == FSA_WRITE) c->json = write_told(c->json);
    if (c->json) return c;
    free(c);
    return NULL;
}
/* (with mu held) */
static void let_go(Req *r) { if (--r->hold == 0) req_free(r); }
static void perform_late(void *arg) {
    Req *r = arg;
    if (r->op == FSA_MAKE && r->out.fd >= 0) op_drop(r);        /* made after all, for nobody */
    pthread_mutex_lock(&mu);
    if (ordered(r->op)) writes_remove(r);
    pthread_cond_broadcast(&cv);
    pthread_cond_broadcast(&wcv);
    let_go(r);
    pthread_mutex_unlock(&mu);
}
/* 0: done, or refused: r has its answer. -1: *c has it, and r isn't ours any more */
static int perform_far(Req *r, Req **c) {
    if (r->behind) {
        r->json = error_json("share.notResponding");
        if (r->op == FSA_WRITE) r->json = write_told(r->json);
        return 0;
    }
    if (!(*c = lost_answer(r))) { r->json = NULL; return 0; }
    r->hold = 2;
    if (!fsfar_call(fsfar_mount(r->path, NULL, 0) ? r->path : r->path2, perform, r, perform_late)) { req_free(*c); *c = NULL; return 0; }
    pthread_mutex_lock(&mu);
    r->lost = 1;
    for (int i = 0; i < FSA_THREADS; i++) if (active[i] == r) active[i] = NULL;
    if (changes(r->op)) nchange--;
    if (r->op == FSA_WRITE) nbad++;
    pthread_cond_broadcast(&cv);
    pthread_cond_broadcast(&wcv);
    let_go(r);
    pthread_mutex_unlock(&mu);
    return -1;
}

static void perform(void *arg) {
    Req *r = arg;
    fsfar_stop_on(&r->cancel);                  /* whoever waited for it gave up (fsasync_claim) */
    if (cancelled(r) && changes(r->op) && r->op != FSA_MAKE && r->op != FSA_DROP) { r->json = errno_json(ECANCELED); if (r->op == FSA_WRITE) r->json = write_told(r->json); }
    else
        switch (r->op) {
        case FSA_WRITE: r->json = write_told(op_write(r)); break;
        case FSA_MAKE: r->json = op_make(r); break;
        case FSA_KEEP: r->json = op_keep(r); break;
        case FSA_DROP: op_drop(r); break;
        case FSA_READ:
#ifdef FSASYNC_TEST
            if (fsasync_test_hook) fsasync_test_hook(FSA_READ, r->path);
#endif
            r->json = op_read(r);
            break;
        default: r->json = run(r->op, r->path, r->path2, r->ms, r->fn);
        }
    fsfar_stop_on(NULL);
}

static void *worker(void *arg) {
    (void)arg;
    for (;;) {
        pthread_mutex_lock(&mu);
        Req *r, *c = NULL;
        while (!(r = take())) { nidle++; pthread_cond_wait(&cv, &mu); nidle--; }
        pthread_mutex_unlock(&mu);
        if (!r->far) perform(r);
        else if (perform_far(r, &c)) {
            pthread_mutex_lock(&mu);
            if (done_tail) done_tail->next = c; else done = c;
            done_tail = c;
            pthread_cond_broadcast(&wcv);
            pthread_mutex_unlock(&mu);
            uint64_t one = 1;
            ssize_t w = write(efd, &one, sizeof one);
            (void)w;
            continue;
        }
        pthread_mutex_lock(&mu);
        if (r->op == FSA_READ) rbytes += r->len;
        if (ordered(r->op)) writes_remove(r);
        for (int i = 0; i < FSA_THREADS; i++) if (active[i] == r) active[i] = NULL;
        if (r->dev || r->far || ordered(r->op)) pthread_cond_broadcast(&cv);        /* one that waited for it may start */
        if (r->op == FSA_WRITE && (!r->json || !strncmp(r->json, "{\"write\"", 8))) nbad++;
        if (changes(r->op)) nchange--;
        if (done_tail) done_tail->next = r; else done = r;
        done_tail = r;
        pthread_cond_broadcast(&wcv);
        pthread_mutex_unlock(&mu);
        uint64_t one = 1;
        ssize_t w = write(efd, &one, sizeof one);
        (void)w;
    }
    return NULL;
}

static int spawn(void) {
    pthread_t th;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&at, 256 * 1024);
    sigset_t all, old;
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, &old);        /* signals stay with the main thread */
    int e = pthread_create(&th, &at, worker, NULL);
    pthread_sigmask(SIG_SETMASK, &old, NULL);
    pthread_attr_destroy(&at);
    return e ? -1 : 0;
}

static int submit(int op, const char *path, const char *path2, double ms, char *err, size_t errlen);
static int enqueue(int op, const char *path, const char *path2, double ms, FsaFn fn, const Req *w, char *err, size_t errlen);

int fsasync_submit(int op, const char *path, char *err, size_t errlen) {
    /* ms of an emptying: when it was asked. What is sent to the Trash while it waits for a worker isn't its */
    return op == FSA_DU ? fsasync_submit_du(path, 0, err, errlen) : submit(op, path, NULL, op == FSA_EMPTY ? fstrash_now() : 0, err, errlen);
}
int fsasync_submit2(int op, const char *path, const char *path2, char *err, size_t errlen) {
    if (op == FSA_DU) { lerr_set(err, errlen, "sys.badArgument", NULL); return -1; }
    return submit(op, path, path2, 0, err, errlen);
}

/* path as given, from the home folder when it is relative, without "//", "/./" and "/../": nothing is looked at */
void fsasync_lexical(const char *path, char *out, size_t n) {
    char full[PATH_MAX * 2];
    snprintf(full, sizeof full, "%s%s%s", path[0] == '/' ? "" : fsops_home(), path[0] == '/' ? "" : "/", path);
    size_t o = 0;
    out[0] = 0;
    for (char *save = NULL, *c = strtok_r(full, "/", &save); c; c = strtok_r(NULL, "/", &save)) {
        if (!strcmp(c, ".")) continue;
        if (!strcmp(c, "..")) { char *sl = strrchr(out, '/'); if (sl) *sl = 0; o = strlen(out); continue; }
        size_t l = strlen(c);
        if (o + l + 2 > n) break;
        out[o++] = '/';
        memcpy(out + o, c, l + 1);
        o += l;
    }
    if (!o) snprintf(out, n, "/");
}

/* the file a request is for, which orders those to it, and its folder, open from now on. A cloud or network one isn't touched here: the
 * path as given, tidied, and the mount it is on */
static int bind_to(const char *path, char *target, size_t n, Req *w, char *err, size_t errlen) {
    char dir[PATH_MAX];
    int down = 0, r = 0;
    if (!path || !path[0] || strlen(path) >= PATH_MAX) { lerr_set(err, errlen, "sys.badArgument", NULL); return -1; }
    fsasync_lexical(path, target, n);
    if (!strcmp(target, "/")) r = -1;
    else if ((w->mount = fsfar_mount(path, NULL, 0))) { }
    /* -4: a safe that grows. What is asked here is done by a worker, which waits as any other program does; only looking is done here.
     * Refused, whoever asked would have to do it on this thread, which is what mustn't wait (media.c keep) */
    else if (!(r = fsops_resolve_target(path, target, n, dir, sizeof dir, &down)) || r == -4) {
        r = 0;
        w->dirfd = fsops_open_dir(dir);
        if (w->dirfd < 0) { lerr_set(err, errlen, "sys.errno", "errno", lerr_errno(errno), NULL); return -1; }
    }
    if (!r) return 0;
    if (r == -1 && !down && fsops_name_too_long(path)) lerr_set(err, errlen, "fs.nameTooLong", "max", "255", NULL);
    else lerr_set(err, errlen, r == -3 ? "fs.waiting" : r == -2 ? "fs.protected" : down ? "share.notResponding" : "fs.outsideHome", NULL);
    return -1;
}

int fsasync_submit_write(const char *path, const char *data, size_t len, char *err, size_t errlen) {
    if (!data && len) { lerr_set(err, errlen, "sys.badArgument", NULL); return -1; }
    if (len > FSA_WRITE_MAX) { lerr_set(err, errlen, "fs.tooLarge", "max", "32 MB", NULL); return -1; }
    char target[PATH_MAX * 2];
    Req w = { .dirfd = -1, .len = len };
    if (bind_to(path, target, sizeof target, &w, err, errlen)) return -1;
    int id = -1;
    if (!(w.data = malloc(len ? len : 1))) lerr_set(err, errlen, "sys.outOfMemory", NULL);
    else {
        if (len) memcpy(w.data, data, len);
        id = enqueue(FSA_WRITE, path, target, 0, NULL, &w, err, errlen);
    }
    if (id < 0) { free(w.data); if (w.dirfd >= 0) close(w.dirfd); }
    return id;
}

static int submit_make(const char *path, int how, int src, size_t size, int origin, FsaEnd end, void *ud, char *err, size_t errlen) {
    char target[PATH_MAX * 2];
    Req w = { .dirfd = -1, .how = how, .src = src, .len = size, .origin = origin, .end = end, .ud = ud };
    if (how < FSO_NEW || how > FSO_PART_OVER || !end) { lerr_set(err, errlen, "sys.badArgument", NULL); return -1; }
    if (bind_to(path, target, sizeof target, &w, err, errlen)) {
        if (how == FSO_KIT) lerr_set(err, errlen, strncmp(err, "fs.protected", 12) ? "cloud.kitFailed" : "cloud.kitProtected", NULL);
        return -1;
    }
    int id = enqueue(FSA_MAKE, path, target, 0, NULL, &w, err, errlen);
    if (id < 0 && w.dirfd >= 0) close(w.dirfd);
    return id;
}

int fsasync_submit_make(const char *path, int how, int origin, FsaEnd end, void *ud, char *err, size_t errlen) {
    return submit_make(path, how, 0, 0, origin, end, ud, err, errlen);
}

int fsasync_submit_fill(const char *path, int src, size_t size, int origin, FsaEnd end, void *ud, char *err, size_t errlen) {
    int id = -1;
    if (src > 0) id = submit_make(path, FSO_NEW, src, size, origin, end, ud, err, errlen);
    else lerr_set(err, errlen, "sys.badArgument", NULL);
    if (id < 0 && src >= 0) close(src);
    return id;
}

void fsasync_cancel(int req) {
    pthread_mutex_lock(&mu);
    for (Req *w = writes; w; w = w->wnext) if (w->op == FSA_MAKE && w->req == req) __atomic_store_n(&w->cancel, 1, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&mu);
}

int fsasync_submit_keep(const char *tmp, const char *dst, int ok, int over, FsaEnd end, void *ud, char *err, size_t errlen) {
    char target[PATH_MAX * 2];
    const char *name = tmp ? strrchr(tmp, '/') : NULL, *base = dst ? strrchr(dst, '/') : NULL;
    Req w = { .dirfd = -1, .ok = ok, .how = over, .end = end, .ud = ud };
    /* beside each other: the folder is asked about once */
    if (!name || !base || name - tmp != base - dst || strncmp(tmp, dst, (size_t)(name - tmp))) { lerr_set(err, errlen, "sys.badArgument", NULL); return -1; }
    if (bind_to(dst, target, sizeof target, &w, err, errlen)) return -1;
    int id = -1;
    if (!(w.data = strdup(name + 1))) lerr_set(err, errlen, "sys.outOfMemory", NULL);
    else id = enqueue(FSA_KEEP, dst, target, 0, NULL, &w, err, errlen);
    if (id < 0) { free(w.data); if (w.dirfd >= 0) close(w.dirfd); }
    return id;
}

void fsasync_drop(FsaMade *m) {
    char err[160];
    if (m->fd < 0 || !m->made || !m->real || m->dirfd < 0) { made_free(m); return; }
    Req w = { .dirfd = -1, .out = *m };
    if (enqueue(FSA_DROP, m->real, m->real, 0, NULL, &w, err, sizeof err) < 0) {
        if (!fsfar_mount(m->real, NULL, 0)) { Req r = { .out = *m, .path = m->real }; op_drop(&r); *m = r.out; }
        made_free(m);
    }
    else *m = (FsaMade){ .fd = -1, .dirfd = -1 };
}

int fsasync_submit_read(const char *path, int as, int origin, FsaEnd end, void *ud, char *err, size_t errlen) {
    Req w = { .dirfd = -1, .how = as, .origin = origin, .end = end, .ud = ud };
    if (!path || !path[0] || strlen(path) >= PATH_MAX || !end) { lerr_set(err, errlen, "sys.badArgument", NULL); return -1; }
    return enqueue(FSA_READ, path, NULL, 0, NULL, &w, err, errlen);
}

int fsasync_submit_list(const char *path, int all, int lean, char *err, size_t errlen) {
    return submit(FSA_LIST, path, NULL, all ? (lean ? 2 : 1) : 0, err, errlen);      /* ms carries op_list's how */
}

int fsasync_submit_du(const char *path, double ms, char *err, size_t errlen) {
    if (!(ms > 0)) ms = 800;                        /* lord.fs.du's own default */
    if (ms > FSA_DU_MAX_MS) ms = FSA_DU_MAX_MS;
    return submit(FSA_DU, path, NULL, ms, err, errlen);
}

int fsasync_submit_fn(FsaFn fn, const char *arg, char *err, size_t errlen) {
    if (!fn || !arg || strlen(arg) >= PATH_MAX) { lerr_set(err, errlen, "sys.badArgument", NULL); return -1; }
    return enqueue(FSA_FN, arg, NULL, 0, fn, NULL, err, errlen);
}

static int submit(int op, const char *path, const char *path2, double ms, char *err, size_t errlen) {
    if (op < FSA_LIST || op > FSA_REPLACE || op == FSA_WRITE || op == FSA_FN || !path || !path[0] || strlen(path) >= PATH_MAX ||
        (op == FSA_RENAME || op == FSA_REPLACE) != (path2 != NULL) || (path2 && (!path2[0] || strlen(path2) >= PATH_MAX))) {
        lerr_set(err, errlen, "sys.badArgument", NULL);
        return -1;
    }
    return enqueue(op, path, path2, ms, NULL, NULL, err, errlen);
}

static int enqueue(int op, const char *path, const char *path2, double ms, FsaFn fn, const Req *w, char *err, size_t errlen) {
    uint64_t dev = changes(op) || op == FSA_REMOVE ? fsops_mount_id(ordered(op) ? path2 : path) : 0;
    uint64_t far = op == FSA_FN || op == FSA_EMPTY ? 0 : fsfar_mount(path, NULL, 0);
    if (!far && path2 && !ordered(op)) far = fsfar_mount(path2, NULL, 0);
    if (dev && far) dev = far;
    pthread_mutex_lock(&mu);
    if (efd < 0) efd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (efd < 0) { pthread_mutex_unlock(&mu); lerr_set(err, errlen, "sys.errno", "errno", lerr_errno(errno), NULL); return -1; }
    if (inflight >= FSA_QUEUE || (op == FSA_WRITE && wbytes && wbytes + w->len > FSA_WRITE_BYTES)) { pthread_mutex_unlock(&mu); lerr_set(err, errlen, "fs.busy", NULL); return -1; }
    Req *r = calloc(1, sizeof *r);
    if (!r || !(r->path = strdup(path)) || (path2 && !(r->path2 = strdup(path2)))) {
        if (r) free(r->path);
        free(r);
        pthread_mutex_unlock(&mu);
        lerr_set(err, errlen, "sys.outOfMemory", NULL);
        return -1;
    }
    /* a new worker when none is free (one waiting on a server that stopped answering never holds the others up),
     * up to FSA_THREADS; past that the request waits its turn, still off the interface's thread */
    if (ntodo + 1 > nidle && nthreads < FSA_THREADS && !spawn()) nthreads++;
    if (!nthreads) { free(r->path); free(r->path2); free(r); pthread_mutex_unlock(&mu); lerr_set(err, errlen, "sys.errno", "errno", lerr_errno(EAGAIN), NULL); return -1; }
    r->op = op;
    r->ms = ms;
    r->fn = fn;
    r->dirfd = r->out.fd = r->out.dirfd = -1;
    if (changes(op)) nchange++;
    r->dev = dev;
    r->far = far;
    if (w) {                        /* the copy of the text and the folder are the request's from here */
        r->data = w->data;
        r->len = w->len;
        r->dirfd = w->dirfd;
        r->mount = w->mount;
        r->how = w->how;
        r->origin = w->origin;
        r->ok = w->ok;
        r->src = w->src;
        r->end = w->end;
        r->ud = w->ud;
        if (op == FSA_DROP) r->out = w->out;
    }
    if (ordered(op)) {
        if (op == FSA_WRITE) wbytes += w->len;
        Req **p = &writes;
        while (*p) p = &(*p)->wnext;
        *p = r;
    }
    r->req = next_req++;
    if (next_req <= 0) next_req = 1;
    if (todo_tail) todo_tail->next = r; else todo = r;
    todo_tail = r;
    ntodo++;
    inflight++;
    int id = r->req;
    pthread_cond_signal(&cv);
    pthread_mutex_unlock(&mu);
    return id;
}

int fsasync_fd(void) {
    pthread_mutex_lock(&mu);
    int fd = efd;
    pthread_mutex_unlock(&mu);
    return fd;
}

int fsasync_claim(int req, double ms, char **json, char **data, size_t *len) {
    struct timespec t = in_ms(ms);
    *json = NULL;
    if (data) *data = NULL;
    pthread_mutex_lock(&mu);
    for (int late = 0;; late = pthread_cond_clockwait(&wcv, &mu, CLOCK_MONOTONIC, &t) == ETIMEDOUT) {
        Req *before = NULL, *r = done;
        for (; r && r->req != req; r = r->next) before = r;
        if (r) {
            if (before) before->next = r->next; else done = r->next;
            if (done_tail == r) done_tail = before;
            inflight--;
            if (r->op == FSA_READ) { rbytes -= r->len; pthread_cond_broadcast(&cv); }
            pthread_mutex_unlock(&mu);
            *json = r->json;
            r->json = NULL;
            if (data) { *data = r->data; *len = r->len; r->data = NULL; }
            req_free(r);
            return 0;
        }
        if (late) {                 /* nothing begins any more in the name of whoever was told no */
            for (Req *q = todo; q; q = q->next) if (q->req == req) __atomic_store_n(&q->cancel, 1, __ATOMIC_RELEASE);
            for (int i = 0; i < FSA_THREADS; i++) if (active[i] && active[i]->req == req) __atomic_store_n(&active[i]->cancel, 1, __ATOMIC_RELEASE);
            pthread_mutex_unlock(&mu);
            return -1;
        }
    }
}

int fsasync_dispatch(FsaReplyFn fn, void *ud) {
    uint64_t v;
    int fd = fsasync_fd();
    if (fd >= 0) { ssize_t n = read(fd, &v, sizeof v); (void)n; }
    pthread_mutex_lock(&mu);
    Req *list = done;
    done = done_tail = NULL;
    pthread_mutex_unlock(&mu);
    int n = 0;
    while (list) {
        Req *r = list;
        list = r->next;
        const char *json = r->json ? r->json : "{\"error\":\"sys.outOfMemory\"}";
        int ok = !strncmp(json, "{\"ok\"", 5);
        if (r->end) {
            FsaResult res = { .req = r->req, .json = json, .origin = r->origin, .made = r->out.fd >= 0 && ok ? &r->out : NULL,
                              .data = r->op == FSA_READ && ok ? r->data : NULL, .len = r->len, .as = r->how };
            r->end(r->ud, &res);
        } else if (r->op != FSA_DROP && r->op != FSA_KEEP) fn(ud, r->req, json);
        if (r->op == FSA_MAKE && r->out.fd >= 0) fsasync_drop(&r->out);         /* nobody took it: closed, and deleted if it was made */
        n++;
        pthread_mutex_lock(&mu);
        inflight--;
        if (r->op == FSA_READ) { rbytes -= r->len; pthread_cond_broadcast(&cv); }
        pthread_mutex_unlock(&mu);
        req_free(r);
    }
    return n;
}
