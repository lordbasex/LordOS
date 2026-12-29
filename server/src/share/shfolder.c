/* shfolder.c — the check of a folder to share (see shfolder.h). libc only. */
#include "shfolder.h"
#include "shconf.h"
#include "shserved.h"
#include "../fsprotect.h"
#include "../sec/json.h"
#include "../disk/safedm.h"

#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <linux/openat2.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/vfs.h>
#include <sys/wait.h>
#include <unistd.h>

const char *shf_word(ShFolder r) {
    static const char *const w[SHF_COUNT] = { "ok", "gone", "link", "home", "owner", "protected", "vault", "fs", "failed", "moved" };
    return r >= 0 && r < SHF_COUNT ? w[r] : "failed";
}

/* the disks' own file systems, where a mount can carry an id map; everything else is refused, so a network share, a
 * cloud folder, a vault's FUSE mount or a /proc-like one never gets here by being forgotten in a list */
static int fs_ok(int fd) {
    struct statfs s;
    if (fstatfs(fd, &s)) return 0;
    switch ((unsigned long)s.f_type) {
    case 0xEF53: case 0x9123683EUL: case 0x58465342UL: case 0xF2F52010UL: case 0x01021994UL: return 1;   /* ext4, btrfs, xfs, f2fs, tmpfs */
    default: return 0;
    }
}

const char *shf_sys = "/sys";

/* An open safe (docs/ENCRYPTED-DISKS.md) is ext4 like any disk. Shared, what is in it would leave its encryption, and the
 * service would keep it from closing. Safes open under /media, which is refused already; this one is for a safe reached
 * by another way, and for the day disks are accepted */
static int in_safe(dev_t dev) {
    char p[256], u[160];
    unsigned uid;
    SafeId id;
    int n = snprintf(p, sizeof p, "%s/dev/block/%u:%u/dm/uuid", shf_sys, major(dev), minor(dev));
    int fd = n > 0 && (size_t)n < sizeof p ? open(p, O_RDONLY | O_CLOEXEC) : -1;
    ssize_t r = fd >= 0 ? read(fd, u, sizeof u - 1) : -1;
    if (fd >= 0) close(fd);
    if (r <= 0) return 0;
    u[r] = 0;
    u[strcspn(u, "\n")] = 0;
    return !safedm_parse(u, &uid, &id, NULL);
}

int shf_vault_hit(const char *home, const char *shared) {
    static const char head[] = "lordos-vault-place 1\n";
    char p[PATH_MAX + 64];
    int n = snprintf(p, sizeof p, "%s%s/place", home, VAULT_DIR);
    if (n < 0 || (size_t)n >= sizeof p) return 1;
    int fd = open(p, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK | O_NOCTTY);
    if (fd < 0) return errno != ENOENT && errno != ENOTDIR;     /* no record: the vault is in our own folder (fsprotect_paths) */
    size_t cap = 4 * PATH_MAX + 512, len = 0;
    char *b = malloc(cap);
    struct stat st;
    int hit = 1;
    if (b && !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size < (off_t)cap) {
        for (ssize_t r; len < cap - 1 && (r = read(fd, b + len, cap - 1 - len)) != 0;) {
            if (r < 0) { if (errno == EINTR) continue; len = 0; break; }
            len += (size_t)r;
        }
        b[len] = 0;
        if (!strncmp(b, head, sizeof head - 1)) {
            hit = 0;
            for (char *s = b, *e; !hit && (e = strchr(s, '\n')); s = e + 1) {
                *e = 0;
                const char *f = !strncmp(s, "path /", 6) ? s + 5 : !strncmp(s, "old-path /", 10) ? s + 9 : NULL;
                hit = f && sh_path_in(shared, f);
            }
        }
    }
    close(fd);
    free(b);
    return hit;
}

/* ---- what the person may keep anywhere and the session trusts ----
 * The rule (docs/FOLDER-SHARING.md section 7): a folder that has one of these isn't shared, so none is ever changed from
 * outside and believed afterwards. Where they are is in the person's own files, read with their own rights; a path "/…",
 * "~/…" or below the home. */
static int place_hit(const char *home, const char *shared, const char *path, const char *in) {   /* in: that folder in it, whole */
    char p[2 * PATH_MAX];
    const char *more = in ? in : "";
    if (!path || !path[0]) return 0;
    int n = path[0] == '/' ? snprintf(p, sizeof p, "%s%s", path, more) : snprintf(p, sizeof p, "%s/%s%s", home, path + (path[0] == '~' && path[1] == '/' ? 2 : 0), more);
    return n < 0 || n >= PATH_MAX || (in ? sh_tree_in(shared, p, 1) : sh_path_in(shared, p));
}
/* one of those files: 0 and it is parsed, 1 it isn't there, 2 it isn't JSON (in most, the session finds no place in it either), -1 it can't be told */
static int own_json(const char *home, const char *file, JDoc *d) {
    char p[PATH_MAX + 64];
    int n = snprintf(p, sizeof p, "%s/.config/lordos/%s", home, file);
    if (n < 0 || (size_t)n >= sizeof p) return -1;
    int fd = open(p, O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOCTTY);
    if (fd < 0) return errno == ENOENT || errno == ENOTDIR ? 1 : -1;
    struct stat st;
    char *buf = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size < (16 << 20) ? malloc((size_t)st.st_size + 1) : NULL;
    size_t len = 0;
    for (ssize_t r; buf && len < (size_t)st.st_size && (r = read(fd, buf + len, (size_t)st.st_size - len)) != 0;) {
        if (r < 0) { if (errno == EINTR) continue; break; }
        len += (size_t)r;
    }
    close(fd);
    n = !buf ? -1 : json_parse(buf, len, d, NULL, 0) ? 2 : 0;
    free(buf);
    return n;
}
/* a folder of root's where nobody else may write; its data */
static int roots_dir(int fd, struct statx *st) {
    return fd >= 0 && !statx(fd, "", AT_EMPTY_PATH, STATX_BASIC_STATS | STATX_MNT_ID, st) && (st->stx_mask & STATX_MNT_ID) &&
           S_ISDIR(st->stx_mode) && !st->stx_uid && !(st->stx_mode & 022);
}
/* The folder that a disk leaves behind: udisks makes /media/<user>/<disk>, root's and 0700, and after a restart with the
 * disk mounted it is still there, empty, until the disk is opened again. The person can't look in it, but the disk isn't
 * there, as when the folder isn't either. 1 only when all of this is certain, following no link: each folder on dest's way
 * is root's and nobody else may write in it, so nobody else put the next one there; the last one is closed to everybody
 * else, has no folder in it, and isn't a mount, by the kernel's word and by its parent's; and it isn't the shared folder
 * (path), nor above or below it. Any other folder that can't be read is not this, and stays "it can't be told" */
static int leftover(const char *dest, const char *path, const char *shared) {
    char p[PATH_MAX], *next = p;
    struct statx up = { 0 }, st = { 0 };
    struct stat q;
    if (!sh_path_ok(dest) || !sh_path_ok(path)) return 0;
    snprintf(p, sizeof p, "%s", dest + 1);
    int fd = open("/", O_PATH | O_DIRECTORY | O_CLOEXEC), ok = roots_dir(fd, &st);
    for (char *c; ok && (c = strsep(&next, "/"));) {
        int in = openat(fd, c, O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        close(fd);
        fd = in;
        up = st;
        ok = roots_dir(fd, &st);
    }
    if (fd >= 0) close(fd);
    if (!ok || (st.stx_mode & 07777) != 0700) return 0;
    if (st.stx_nlink != 2 && (st.stx_nlink != 1 || st.stx_size)) return 0;         /* btrfs always says 1 */
    if (!(st.stx_attributes_mask & STATX_ATTR_MOUNT_ROOT) || (st.stx_attributes & STATX_ATTR_MOUNT_ROOT)) return 0;
    if (st.stx_mnt_id != up.stx_mnt_id || st.stx_dev_major != up.stx_dev_major || st.stx_dev_minor != up.stx_dev_minor) return 0;
    snprintf(p, sizeof p, "%s", path);
    for (char *e; (e = strrchr(p, '/')); *e = 0)                /* the shared folder and each one above it */
        if (stat(p, &q) || (q.st_ino == st.stx_ino && major(q.st_dev) == st.stx_dev_major && minor(q.st_dev) == st.stx_dev_minor)) return 0;
    return !sh_served_below(shared, dest);                      /* in it, or it in this one, by any other name */
}
/* the folder of the backups in a destination (backup/engine.h BK_DIRNAME): a copy of the home, which a restore believes. All of
 * the jobs' are in it */
static int dest_hit(const char *home, const char *path, const char *shared, const char *dest) {
    return !(dest && leftover(dest, path, shared)) && place_hit(home, shared, dest, "/LordOS-Backups");
}
/* Backups' jobs (backup/jobs.h; that reader isn't linked here, on root's side): each destination of each one. A file that can't be
 * understood isn't "no jobs": it can't be told. A newer LordOS's is read for what it has as here: its other destinations have no path */
static int jobs_hit(const char *home, const char *path, const char *shared) {
    JDoc d;
    int r = own_json(home, "backup-jobs.json", &d), hit;
    if (r) return r != 1;
    const JVal *jobs = json_get(d.root, "jobs");
    int newer = json_num(d.root, "version", 0) > 1;
    hit = !jobs || jobs->type != J_ARR;
    for (const JVal *j = hit ? NULL : jobs->kid; j && !hit; j = j->next) {
        const JVal *ds = json_get(j, "dests");
        hit = !ds || ds->type != J_ARR;
        for (const JVal *e = hit ? NULL : ds->kid; e && !hit; e = e->next) {
            const char *dest = json_str(e, "path");
            hit = dest ? dest_hit(home, path, shared, dest) : !newer;
        }
    }
    json_free(&d);
    return hit;
}
static int kept_hit(const char *home, const char *path, const char *shared) {
    JDoc d;
    int r, hit = 0;
    /* the Terminal's configuration (termconf.c): it can type commands */
    if ((r = own_json(home, "settings.json", &d)) < 0) return 1;
    if (!r) { hit = place_hit(home, shared, json_str(d.root, "terminalConfigPath"), NULL); json_free(&d); }
    /* the folders of the backups: what an older LordOS uses, and every job's */
    if (!hit && (r = own_json(home, "backup.json", &d)) < 0) return 1;
    if (!hit && !r) {
        hit = dest_hit(home, path, shared, json_str(d.root, "dest"));
        json_free(&d);
    }
    if (!hit) hit = jobs_hit(home, path, shared);
    /* the certificate authorities of Databases' favorites (sql/sqlc.c): they decide which server is believed */
    if (!hit && (r = own_json(home, "databases/favorites.json", &d)) < 0) return 1;
    if (!hit && !r) {
        const JVal *fs = json_get(d.root, "favorites");
        for (const JVal *f = fs && fs->type == J_ARR ? fs->kid : NULL; f && !hit; f = f->next) hit = place_hit(home, shared, json_str(json_get(f, "tls"), "ca"), NULL);
        json_free(&d);
    }
    return hit;
}

/* LordOS's own places (fsprotect_paths) and the Machines library: is one of them there, whole or in part, or does it lead through it? */
static int own_hit(const char *home, const char *shared) {
    char p[PATH_MAX + 128];
    for (int i = 0; fsprotect_paths[i]; i++) if (snprintf(p, sizeof p, "%s%s", home, fsprotect_paths[i]) >= PATH_MAX || sh_tree_in(shared, p, 0)) return 1;
    return snprintf(p, sizeof p, "%s/Machines", home) >= PATH_MAX || sh_tree_in(shared, p, 0);
}

ShFolder shf_check(const char *path, const char *home, uid_t uid, int *out) {
    *out = -1;
    char h[PATH_MAX], *shared = NULL, back[PATH_MAX], self[40];
    if (!sh_path_ok(path) || !home || home[0] != '/' || !realpath(home, h)) return SHF_HOME;
    if (!sh_path_in_home(path, h)) return SHF_HOME;
    struct open_how how = { .flags = O_PATH | O_DIRECTORY | O_CLOEXEC, .resolve = RESOLVE_NO_SYMLINKS | RESOLVE_NO_MAGICLINKS };
    int fd = (int)syscall(SYS_openat2, AT_FDCWD, path, &how, sizeof how);
    if (fd < 0) return errno == ELOOP ? SHF_LINK : errno == ENOSYS || errno == EPERM ? SHF_FAILED : SHF_GONE;
    struct stat st;
    ShFolder r = SHF_OK;
    ssize_t n;
    snprintf(self, sizeof self, "/proc/self/fd/%d", fd);
    if (fstat(fd, &st) || !S_ISDIR(st.st_mode)) r = SHF_GONE;
    else if (!fs_ok(fd) || in_safe(st.st_dev)) r = SHF_FS;
    else if (st.st_uid != uid) r = SHF_OWNER;
    else if (!(shared = sh_if_shared(path))) r = SHF_FAILED;
    else if (own_hit(h, shared) || kept_hit(h, path, shared)) r = SHF_PROTECTED;
    else if (shf_vault_hit(h, shared)) r = SHF_VAULT;
    /* the checks above read names; the descriptor must still be what those names mean */
    else if ((n = readlink(self, back, sizeof back - 1)) < 0 || (back[n] = 0, strcmp(back, path))) r = SHF_GONE;
    free(shared);
    if (r != SHF_OK) { close(fd); return r; }
    *out = fd;
    return SHF_OK;
}

static int send_answer(int s, ShFolder r, int fd) {
    char b = (char)r;
    struct iovec io = { &b, 1 };
    union { struct cmsghdr h; char b[CMSG_SPACE(sizeof(int))]; } cm;
    memset(&cm, 0, sizeof cm);
    struct msghdr m = { .msg_iov = &io, .msg_iovlen = 1 };
    if (fd >= 0) {
        m.msg_control = cm.b;
        m.msg_controllen = sizeof cm.b;
        struct cmsghdr *c = CMSG_FIRSTHDR(&m);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN(sizeof fd);
        memcpy(CMSG_DATA(c), &fd, sizeof fd);
    }
    return sendmsg(s, &m, MSG_NOSIGNAL) == 1 ? 0 : -1;
}

ShFolder shf_open(const char *path, const char *home, const char *user, uid_t uid, gid_t gid, int *out, uint64_t *ino) {
    *out = -1;
    int sp[2];
    if (!uid || !gid || socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sp)) return SHF_FAILED;
    /* a file system that stopped answering must not hold the service's start: the child has a few seconds */
    struct timeval tv = { .tv_sec = 10 };
    setsockopt(sp[0], SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    pid_t p = fork();
    if (p < 0) { close(sp[0]); close(sp[1]); return SHF_FAILED; }
    if (!p) {
        close(sp[0]);
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        if (initgroups(user, gid) || setresgid(gid, gid, gid) || setresuid(uid, uid, uid) || !setuid(0)) _exit(1);
        prctl(PR_SET_DUMPABLE, 0);
        prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
        int fd;
        ShFolder r = shf_check(path, home, uid, &fd);
        _exit(send_answer(sp[1], r, fd) ? 1 : 0);
    }
    close(sp[1]);
    char b = (char)SHF_FAILED;
    struct iovec io = { &b, 1 };
    union { struct cmsghdr h; char b[CMSG_SPACE(sizeof(int))]; } cm;
    struct msghdr m = { .msg_iov = &io, .msg_iovlen = 1, .msg_control = cm.b, .msg_controllen = sizeof cm.b };
    ssize_t n;
    do n = recvmsg(sp[0], &m, MSG_CMSG_CLOEXEC); while (n < 0 && errno == EINTR);
    int fd = -1;
    struct cmsghdr *c = n == 1 ? CMSG_FIRSTHDR(&m) : NULL;
    if (c && c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS && c->cmsg_len == CMSG_LEN(sizeof fd)) memcpy(&fd, CMSG_DATA(c), sizeof fd);
    close(sp[0]);
    if (n != 1) kill(p, SIGKILL);
    /* a child stuck in the kernel on a dead disk can't be waited for: it is reaped when it can be */
    for (int i = 0; i < 100 && waitpid(p, NULL, WNOHANG) == 0; i++) usleep(10000);
    ShFolder r = n == 1 && b >= 0 && b < SHF_COUNT ? (ShFolder)b : SHF_FAILED;
    struct stat st;
    if (r == SHF_OK && (fd < 0 || fstat(fd, &st) || !S_ISDIR(st.st_mode) || st.st_uid != uid)) r = SHF_FAILED;
    if (r != SHF_OK) { if (fd >= 0) close(fd); return r; }
    if (ino) *ino = (uint64_t)st.st_ino;
    *out = fd;
    return SHF_OK;
}
