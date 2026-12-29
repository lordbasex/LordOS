/* stuckfs.c — a test tool, never installed: a share whose server stops answering without closing anything, as a computer that
 * went to sleep does (GitHub #698).
 *
 *   stuckfs SOURCE MOUNT_NAME CONTROL -- COMMAND ARG...
 *
 * runs COMMAND in a user and mount namespace of its own (no root, none of this computer's mounts change) where
 * /media/$USER/MOUNT_NAME is a FUSE file system that shows the folder SOURCE, listed as fuse.rclone, one of the types LordOS
 * takes for a network share. While the file CONTROL exists nothing asked of it is answered, for as long as that lasts; once
 * CONTROL is deleted everything that waited is. A number in CONTROL is for how many milliseconds since it was written (a
 * test of what stands still while the share does can't delete it). "error N" in it: each request fails after N ms instead,
 * as the kernel's cifs does once it gave the server up. The exit status is COMMAND's; 77 when the system doesn't let it (no
 * user namespaces, no /dev/fuse). STUCKFS_LOG=FILE: one line per request (its number and name).
 *
 * The protocol is spoken by hand (linux/fuse.h) so that no library is needed. One thread, one request at a time. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/fuse.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define NODES 65536
#define BUF (1 << 20)

static char *node[NODES];               /* node id → its path below SOURCE ("" for the top) */
static int nnode = 2;
static const char *source, *control;
static FILE *logf;

static void skip(const char *what) { printf("skipped: %s (%s)\n", what, strerror(errno)); exit(77); }
static void put(const char *file, const char *text) {
    int fd = open(file, O_WRONLY | O_CLOEXEC);
    if (fd < 0 || write(fd, text, strlen(text)) < 0) skip(file);
    close(fd);
}
static int answer(int fd, uint64_t unique, int err, const void *data, size_t len) {
    struct fuse_out_header h = { .len = (uint32_t)(sizeof h + (err ? 0 : len)), .error = -err, .unique = unique };
    struct iovec v[2] = { { &h, sizeof h }, { (void *)(uintptr_t)data, err ? 0 : len } };
    return writev(fd, v, 2) < 0 ? -1 : 0;
}
static int path_of(uint64_t id, const char *name, char *out, size_t n) {
    if (id >= NODES || !node[id]) return -1;
    return (size_t)snprintf(out, n, "%s%s%s%s", source, node[id], name ? "/" : "", name ? name : "") >= n ? -1 : 0;
}
static uint64_t id_of(uint64_t up, const char *name) {
    char p[PATH_MAX];
    if ((size_t)snprintf(p, sizeof p, "%s/%s", node[up], name) >= sizeof p) return 0;
    for (int i = 2; i < nnode; i++) if (node[i] && !strcmp(node[i], p)) return (uint64_t)i;
    if (nnode >= NODES || !(node[nnode] = strdup(p))) return 0;
    return (uint64_t)nnode++;
}
static void fill(struct fuse_attr *a, const struct stat *st, uint64_t id) {
    *a = (struct fuse_attr){ .ino = id, .size = (uint64_t)st->st_size, .blocks = (uint64_t)st->st_blocks, .atime = (uint64_t)st->st_atime, .mtime = (uint64_t)st->st_mtime,
        .ctime = (uint64_t)st->st_ctime, .mode = st->st_mode, .nlink = (uint32_t)st->st_nlink, .uid = getuid(), .gid = getgid(), .blksize = 4096 };
}
static void entry(int fd, uint64_t unique, uint64_t up, const char *name) {
    char p[PATH_MAX];
    struct stat st;
    struct fuse_entry_out e = { .entry_valid = 1, .attr_valid = 1 };          /* a second, as cifs keeps them */
    if (path_of(up, name, p, sizeof p) || lstat(p, &st)) { answer(fd, unique, errno ? errno : ENOENT, NULL, 0); return; }
    if (!(e.nodeid = id_of(up, name))) { answer(fd, unique, ENOMEM, NULL, 0); return; }
    fill(&e.attr, &st, e.nodeid);
    answer(fd, unique, 0, &e, sizeof e);
}

/* waits while the server is asleep. 1: this request fails */
static int asleep(void) {
    for (;;) {
        char t[32] = "";
        struct stat st;
        struct timespec now;
        int fd = open(control, O_RDONLY | O_CLOEXEC);
        if (fd < 0) return 0;
        if (read(fd, t, sizeof t - 1) < 0 || fstat(fd, &st)) t[0] = 0;
        close(fd);
        if (!strncmp(t, "error ", 6)) { usleep((useconds_t)atoi(t + 6) * 1000); return 1; }
        clock_gettime(CLOCK_REALTIME, &now);
        long long ms = (now.tv_sec - st.st_mtim.tv_sec) * 1000LL + (now.tv_nsec - st.st_mtim.tv_nsec) / 1000000;
        if (atoi(t) > 0 && ms >= atoi(t)) return 0;
        usleep(20000);
    }
}

static void serve(int fd) {
    static char in[BUF + 4096], out[BUF];
    node[1] = strdup("");
    for (;;) {
        ssize_t got = read(fd, in, sizeof in);
        if (got < 0 && (errno == EINTR || errno == ENOENT || errno == EAGAIN)) continue;
        if (got < (ssize_t)sizeof(struct fuse_in_header)) return;
        const struct fuse_in_header *h = (const void *)in;
        const void *arg = in + sizeof *h;
        const char *name = arg;
        char p[PATH_MAX], q[PATH_MAX];
        struct stat st;
        if (logf) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); fprintf(logf, "%ld.%03ld op %u node %s\n", (long)t.tv_sec, t.tv_nsec / 1000000, h->opcode, h->nodeid < NODES && node[h->nodeid] ? node[h->nodeid] : "?"); fflush(logf); }
        if (h->opcode != FUSE_INIT && asleep() && h->opcode != FUSE_FORGET && h->opcode != FUSE_BATCH_FORGET && h->opcode != FUSE_INTERRUPT) { answer(fd, h->unique, EHOSTDOWN, NULL, 0); continue; }
        errno = 0;
        if (h->opcode != FUSE_INIT && path_of(h->nodeid ? h->nodeid : 1, NULL, p, sizeof p)) { answer(fd, h->unique, ESTALE, NULL, 0); continue; }
        switch (h->opcode) {
        case FUSE_INIT: {
            const struct fuse_init_in *i = arg;
            struct fuse_init_out o = { .major = FUSE_KERNEL_VERSION, .minor = FUSE_KERNEL_MINOR_VERSION, .max_readahead = i->max_readahead, .max_write = 128 * 1024,
                .max_background = 12, .congestion_threshold = 9, .flags = i->flags & (FUSE_ASYNC_READ | FUSE_BIG_WRITES) };
            answer(fd, h->unique, 0, &o, sizeof o);
            break;
        }
        case FUSE_FORGET: case FUSE_BATCH_FORGET: case FUSE_INTERRUPT: break;             /* no answer */
        case FUSE_LOOKUP: entry(fd, h->unique, h->nodeid, name); break;
        case FUSE_GETATTR: {
            struct fuse_attr_out o = { .attr_valid = 1 };
            if (lstat(p, &st)) { answer(fd, h->unique, errno, NULL, 0); break; }
            fill(&o.attr, &st, h->nodeid);
            answer(fd, h->unique, 0, &o, sizeof o);
            break;
        }
        case FUSE_SETATTR: {
            const struct fuse_setattr_in *s = arg;
            struct fuse_attr_out o = { .attr_valid = 1 };
            if (((s->valid & FATTR_SIZE) && truncate(p, (off_t)s->size)) || lstat(p, &st)) { answer(fd, h->unique, errno, NULL, 0); break; }
            fill(&o.attr, &st, h->nodeid);
            answer(fd, h->unique, 0, &o, sizeof o);
            break;
        }
        case FUSE_ACCESS: answer(fd, h->unique, 0, NULL, 0); break;
        case FUSE_STATFS: {
            struct statvfs v;
            struct fuse_statfs_out o = { 0 };
            if (statvfs(p, &v)) { answer(fd, h->unique, errno, NULL, 0); break; }
            o.st = (struct fuse_kstatfs){ .blocks = v.f_blocks, .bfree = v.f_bfree, .bavail = v.f_bavail, .files = v.f_files, .ffree = v.f_ffree, .bsize = (uint32_t)v.f_bsize, .namelen = 255, .frsize = (uint32_t)v.f_frsize };
            answer(fd, h->unique, 0, &o, sizeof o);
            break;
        }
        case FUSE_OPEN: case FUSE_OPENDIR: {
            const struct fuse_open_in *o = arg;
            struct fuse_open_out r = { .fh = 0 };
            int f = open(p, h->opcode == FUSE_OPENDIR ? O_RDONLY | O_DIRECTORY | O_CLOEXEC : (int)(o->flags & (O_ACCMODE | O_TRUNC)) | O_CLOEXEC);
            r.fh = (uint64_t)f;
            answer(fd, h->unique, f < 0 ? errno : 0, &r, sizeof r);
            break;
        }
        case FUSE_CREATE: {
            const struct fuse_create_in *c = arg;
            struct { struct fuse_entry_out e; struct fuse_open_out o; } r;
            memset(&r, 0, sizeof r);
            name = (const char *)(c + 1);
            int f = path_of(h->nodeid, name, q, sizeof q) ? -1 : open(q, (int)(c->flags & (O_ACCMODE | O_TRUNC | O_EXCL)) | O_CREAT | O_CLOEXEC, c->mode & 0777);
            if (f < 0 || fstat(f, &st)) { answer(fd, h->unique, errno ? errno : EIO, NULL, 0); break; }
            r.e.nodeid = id_of(h->nodeid, name);
            r.e.entry_valid = r.e.attr_valid = 1;
            fill(&r.e.attr, &st, r.e.nodeid);
            r.o.fh = (uint64_t)f;
            answer(fd, h->unique, 0, &r, sizeof r);
            break;
        }
        case FUSE_READ: {
            const struct fuse_read_in *r = arg;
            ssize_t k = pread((int)r->fh, out, r->size < sizeof out ? r->size : sizeof out, (off_t)r->offset);
            answer(fd, h->unique, k < 0 ? errno : 0, out, k < 0 ? 0 : (size_t)k);
            break;
        }
        case FUSE_WRITE: {
            const struct fuse_write_in *w = arg;
            struct fuse_write_out o = { 0 };
            ssize_t k = pwrite((int)w->fh, w + 1, w->size, (off_t)w->offset);
            o.size = k < 0 ? 0 : (uint32_t)k;
            answer(fd, h->unique, k < 0 ? errno : 0, &o, sizeof o);
            break;
        }
        case FUSE_READDIR: {
            const struct fuse_read_in *r = arg;
            DIR *d = opendir(p);
            struct dirent *e;
            size_t n = 0;
            uint64_t at = 0;
            while (d && (e = readdir(d))) {
                size_t l = strlen(e->d_name), all = FUSE_DIRENT_ALIGN(FUSE_NAME_OFFSET + l);
                if (++at <= r->offset) continue;
                if (n + all > r->size || n + all > sizeof out) break;
                struct fuse_dirent *f = (void *)(out + n);
                memset(f, 0, all);
                *f = (struct fuse_dirent){ .ino = e->d_ino, .off = at, .namelen = (uint32_t)l, .type = e->d_type };
                memcpy(f->name, e->d_name, l);
                n += all;
            }
            if (d) closedir(d);
            answer(fd, h->unique, 0, out, n);
            break;
        }
        case FUSE_RELEASE: case FUSE_RELEASEDIR: { const struct fuse_release_in *r = arg; close((int)r->fh); answer(fd, h->unique, 0, NULL, 0); break; }
        case FUSE_FLUSH: case FUSE_FSYNC: case FUSE_FSYNCDIR: answer(fd, h->unique, 0, NULL, 0); break;
        case FUSE_MKDIR: {
            const struct fuse_mkdir_in *m = arg;
            name = (const char *)(m + 1);
            if (path_of(h->nodeid, name, q, sizeof q) || mkdir(q, m->mode & 0777)) answer(fd, h->unique, errno ? errno : EIO, NULL, 0);
            else entry(fd, h->unique, h->nodeid, name);
            break;
        }
        case FUSE_UNLINK: case FUSE_RMDIR:
            answer(fd, h->unique, path_of(h->nodeid, name, q, sizeof q) || (h->opcode == FUSE_RMDIR ? rmdir(q) : unlink(q)) ? errno ? errno : EIO : 0, NULL, 0);
            break;
        case FUSE_RENAME2: answer(fd, h->unique, EINVAL, NULL, 0); break;       /* rclone doesn't take its flags either */
        case FUSE_RENAME: {
            const struct fuse_rename_in *r = arg;
            name = (const char *)(r + 1);
            const char *to = name + strlen(name) + 1;
            if (path_of(h->nodeid, name, p, sizeof p) || path_of(r->newdir, to, q, sizeof q) || rename(p, q)) { answer(fd, h->unique, errno ? errno : EIO, NULL, 0); break; }
            char was[PATH_MAX], now[PATH_MAX];
            snprintf(was, sizeof was, "%s", p + strlen(source));
            snprintf(now, sizeof now, "%s", q + strlen(source));
            size_t l = strlen(was);
            for (int i = 2; i < nnode; i++) {
                if (!node[i]) continue;
                if (!strcmp(node[i], now)) { node[i][0] = '\1'; continue; }                /* the one it replaced */
                if (strncmp(node[i], was, l) || (node[i][l] && node[i][l] != '/')) continue;
                char *n = NULL;
                if (asprintf(&n, "%s%s", now, node[i] + l) > 0) node[i] = n;
            }
            answer(fd, h->unique, 0, NULL, 0);
            break;
        }
        case FUSE_DESTROY: return;
        default: answer(fd, h->unique, ENOSYS, NULL, 0);
        }
    }
}

int main(int argc, char **argv) {
    char map[64], top[300], at[600], real[PATH_MAX], opt[160];
    const char *user = getenv("USER");
    if (argc < 6 || strcmp(argv[4], "--") || !user || strlen(user) > 250 || strlen(argv[2]) > 250 || strchr(argv[2], '/')) { fprintf(stderr, "usage: stuckfs SOURCE MOUNT_NAME CONTROL -- COMMAND ARG...\n"); return 2; }
    if (!realpath(argv[1], real)) { perror(argv[1]); return 2; }
    source = real;
    control = argv[3];
    if (getenv("STUCKFS_LOG")) logf = fopen(getenv("STUCKFS_LOG"), "ae");
    uid_t u = getuid();
    gid_t g = getgid();
    if (unshare(CLONE_NEWUSER | CLONE_NEWNS)) skip("needs user namespaces");
    put("/proc/self/setgroups", "deny");
    snprintf(map, sizeof map, "%u %u 1", (unsigned)u, (unsigned)u);
    put("/proc/self/uid_map", map);
    snprintf(map, sizeof map, "%u %u 1", (unsigned)g, (unsigned)g);
    put("/proc/self/gid_map", map);
    if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL)) skip("needs a mount namespace of its own");
    if (mount("tmpfs", "/media", "tmpfs", 0, "size=1m")) skip("needs a /media of its own");
    snprintf(top, sizeof top, "/media/%s", user);
    snprintf(at, sizeof at, "%s/%s", top, argv[2]);
    if (mkdir(top, 0755) || mkdir(at, 0755)) skip(at);
    int fd = open("/dev/fuse", O_RDWR | O_CLOEXEC);
    if (fd < 0) skip("needs /dev/fuse");
    snprintf(opt, sizeof opt, "fd=%d,rootmode=40000,user_id=%u,group_id=%u,allow_other", fd, (unsigned)u, (unsigned)g);
    if (mount("stuck:", at, "fuse.rclone", MS_NOSUID | MS_NODEV, opt)) skip("needs FUSE in a user namespace");
    pid_t srv = fork();
    if (srv < 0) skip("fork");
    if (!srv) { prctl(PR_SET_PDEATHSIG, SIGKILL); serve(fd); _exit(0); }
    close(fd);
    pid_t kid = fork();
    if (!kid) { execvp(argv[5], argv + 5); perror(argv[5]); _exit(127); }
    int st = 0;
    while (kid > 0 && waitpid(kid, &st, 0) < 0 && errno == EINTR) { }
    kill(srv, SIGKILL);                 /* with the server gone the kernel answers what still waited, and nobody stays behind */
    waitpid(srv, NULL, 0);
    return kid < 0 ? 1 : WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
}
