/* sandbox.c — sandbox for .lpk apps (see sandbox.h and docs/PRIVACY.md).
 *
 * Network decision: lord-server runs without root, so it can't create a network namespace
 * (unshare(CLONE_NEWNET) requires CAP_SYS_ADMIN). Instead, an app without the `network` permission
 * stays in the machine's netns but can't open network sockets: seccomp rejects
 * socket(AF_INET/AF_INET6/AF_PACKET) and Landlock (ABI ≥ 4) denies it TCP bind/connect. The
 * monitoring agent also sets per-cgroup nftables rules (defense in depth). AF_UNIX
 * sockets remain allowed: Wayland and the broker need them (the broker arrives as an already
 * connected fd, no connect). */
#include "sandbox.h"
#include "pathcanon.h"
#include "cgroup.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sched.h>
#include <signal.h>
#include <poll.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/random.h>
#include <sys/signalfd.h>
#include <sys/wait.h>
#include <sys/syscall.h>
#include <sys/stat.h>
#include <unistd.h>
#include <linux/capability.h>

#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <linux/hidraw.h>
#include <sys/socket.h>

#ifdef __has_include
#  if __has_include(<linux/openat2.h>)
#    include <linux/openat2.h>
#    define HAVE_OPENAT2 1
#  endif
#  if __has_include(<linux/landlock.h>)
#    include <linux/landlock.h>
#    define HAVE_LANDLOCK 1
#  endif
#endif

void sandbox_scope_name(const char *id, char *out, size_t n) { snprintf(out, n, "app-lordos-lpk-%s.scope", id); }

/* ---- no_new_privs and capabilities ---- */

#ifndef AT_EMPTY_PATH
#define AT_EMPTY_PATH 0x1000
#endif

static int apply_nopriv(void) { return prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == 0 ? 0 : -1; }

static int drop_caps(void) {
    struct __user_cap_header_struct hdr = { 0x20080522 /* _LINUX_CAPABILITY_VERSION_3 */, 0 };
    struct __user_cap_data_struct data[2] = { { 0, 0, 0 }, { 0, 0, 0 } };
    /* also drop the bounding set and the ambient ones (best effort) */
    for (int c = 0; c <= 40; c++) prctl(PR_CAPBSET_DROP, c, 0, 0, 0);
    prctl(PR_SET_SECUREBITS, 0, 0, 0, 0);
    return syscall(SYS_capset, &hdr, data) == 0 ? 0 : -1;
}

/* ---- Landlock ---- */

#ifdef HAVE_LANDLOCK
static int ll_create(struct landlock_ruleset_attr *a, size_t n) { return (int)syscall(SYS_landlock_create_ruleset, a, n, 0U); }
static int ll_add(int fd, enum landlock_rule_type t, const void *attr) { return (int)syscall(SYS_landlock_add_rule, fd, t, attr, 0U); }
static int ll_enforce(int fd) { return (int)syscall(SYS_landlock_restrict_self, fd, 0U); }
/* The kernel's Landlock ABI. LORD_SANDBOX_MAX_ABI (tests only) can lower it, never raise it: the
 * only effect is that restricted apps refuse to start. */
static int ll_abi(void) {
    int abi = (int)syscall(SYS_landlock_create_ruleset, NULL, 0U, LANDLOCK_CREATE_RULESET_VERSION);
    const char *cap = getenv("LORD_SANDBOX_MAX_ABI");
    if (cap && *cap >= '0' && *cap <= '9' && atoi(cap) < abi) abi = atoi(cap);
    return abi;
}

static int ll_path(int rs, const char *path, uint64_t allow) {
    struct landlock_path_beneath_attr pb = { .allowed_access = allow };
    pb.parent_fd = open(path, O_PATH | O_CLOEXEC);
    if (pb.parent_fd < 0) return -1;
    /* a single file (resolv.conf, ld.so.cache): only the rights a file can have, or the kernel refuses the rule
     * (EINVAL) and the file stays unreadable */
    struct stat st;
    if (!fstat(pb.parent_fd, &st) && !S_ISDIR(st.st_mode)) {
        uint64_t file = LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_READ_FILE;
#ifdef LANDLOCK_ACCESS_FS_TRUNCATE
        file |= LANDLOCK_ACCESS_FS_TRUNCATE;
#endif
#ifdef LANDLOCK_ACCESS_FS_IOCTL_DEV
        file |= LANDLOCK_ACCESS_FS_IOCTL_DEV;
#endif
        pb.allowed_access &= file;
    }
    int r = ll_add(rs, LANDLOCK_RULE_PATH_BENEATH, &pb);
    close(pb.parent_fd);
    return r;
}

/* Rule on a folder that's already open (an fd from lord-server). */
static int ll_fd(int rs, int fd, uint64_t allow) {
    struct landlock_path_beneath_attr pb = { .allowed_access = allow, .parent_fd = fd };
    return ll_add(rs, LANDLOCK_RULE_PATH_BENEATH, &pb);
}
#endif


/* ro_fds / rw_fds: already open folders (helpers); NULL for apps. */
static int apply_landlock(const SandboxConfig *cfg, const int *ro_fds, const int *rw_fds, int *fs_ok, int *net_ok) {
    *fs_ok = *net_ok = 0;
#ifdef HAVE_LANDLOCK
    int abi = ll_abi();
    if (abi < 1) { fprintf(stderr, "sandbox: no Landlock (ABI %d); seccomp only\n", abi); return -1; }

    uint64_t ro = LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR | LANDLOCK_ACCESS_FS_EXECUTE;
    uint64_t rw = ro | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_MAKE_DIR | LANDLOCK_ACCESS_FS_MAKE_REG |
                  LANDLOCK_ACCESS_FS_REMOVE_FILE | LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_MAKE_SYM |
                  LANDLOCK_ACCESS_FS_TRUNCATE;
    uint64_t fs_handled = ro | rw;
    /* accesses an old ABI doesn't know: removed from "handled" so creating the set doesn't fail */
    if (abi < 2) fs_handled &= ~(uint64_t)LANDLOCK_ACCESS_FS_REFER;
    if (abi < 3) fs_handled &= ~(uint64_t)LANDLOCK_ACCESS_FS_TRUNCATE;
#ifdef LANDLOCK_ACCESS_FS_IOCTL_DEV
    if (abi >= 5) fs_handled |= LANDLOCK_ACCESS_FS_IOCTL_DEV;
#endif
    rw &= fs_handled; ro &= fs_handled;
    /* helpers' rw folders: write, create and delete files, but NOT truncate */
    uint64_t rwfd = (ro | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_MAKE_DIR | LANDLOCK_ACCESS_FS_MAKE_REG |
                     LANDLOCK_ACCESS_FS_MAKE_SYM | LANDLOCK_ACCESS_FS_REMOVE_FILE) & fs_handled;

    struct landlock_ruleset_attr attr;
    memset(&attr, 0, sizeof attr);
    attr.handled_access_fs = fs_handled;
#ifdef LANDLOCK_ACCESS_NET_CONNECT_TCP
    uint64_t net_handled = (abi >= 4) ? (LANDLOCK_ACCESS_NET_BIND_TCP | LANDLOCK_ACCESS_NET_CONNECT_TCP) : 0;
    attr.handled_access_net = net_handled;
#endif
#ifdef LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET
    if (abi >= 6) attr.scoped = LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET | LANDLOCK_SCOPE_SIGNAL;
#endif
    int rs = ll_create(&attr, sizeof attr);
    if (rs < 0) { fprintf(stderr, "sandbox: could not create Landlock ruleset: %s\n", strerror(errno)); return -1; }

    /* read-only: runtime (fonts, assets) and the package folder */
    if (cfg->pkg_dir) ll_path(rs, cfg->pkg_dir, ro);
    for (const char *const *p = cfg->ro_extra; p && *p; p++) ll_path(rs, *p, ro);
    uint64_t dev = (LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE) & fs_handled;
#ifdef LANDLOCK_ACCESS_FS_IOCTL_DEV
    if (abi >= 5) dev |= LANDLOCK_ACCESS_FS_IOCTL_DEV;
#endif
    for (const char *const *p = cfg->dev_files; p && *p; p++) ll_path(rs, *p, dev);
    /* listing only: the names in the folder, none of its files */
    for (const char *const *p = cfg->list_dirs; p && *p; p++) ll_path(rs, *p, LANDLOCK_ACCESS_FS_READ_DIR & fs_handled);
    /* read and write: only the app's data folder */
    if (cfg->data_dir) ll_path(rs, cfg->data_dir, rw);
    /* folders passed as already open fds (helpers) */
    for (const int *p = ro_fds; p && *p >= 0; p++) ll_fd(rs, *p, ro);
    for (const int *p = rw_fds; p && *p >= 0; p++) ll_fd(rs, *p, rwfd);
    /* the Wayland socket and the broker's live in XDG_RUNTIME_DIR: read (connection via an already open fd) */
    if (cfg->runtime_dir) ll_path(rs, cfg->runtime_dir, LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR);
    /* /dev/null, /dev/urandom and the system libraries: read and execute only */
    ll_path(rs, "/dev/null", LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE);
    ll_path(rs, "/dev/urandom", LANDLOCK_ACCESS_FS_READ_FILE);
    ll_path(rs, "/usr/lib", ro);
    ll_path(rs, "/lib", ro);

    *fs_ok = 1;
    /* network: if the app does NOT have the permission, no network rule is added → all TCP stays
     * forbidden. If it has it, bind and connect to any port are allowed. */
#ifdef LANDLOCK_ACCESS_NET_CONNECT_TCP
    if (net_handled) {
        if (cfg->network) {
            struct landlock_net_port_attr np = { .allowed_access = LANDLOCK_ACCESS_NET_CONNECT_TCP | LANDLOCK_ACCESS_NET_BIND_TCP };
            for (int port = 0; port <= 65535; port++) { np.port = (uint64_t)port; ll_add(rs, LANDLOCK_RULE_NET_PORT, &np); }
        }
        *net_ok = 1;
    }
#endif
    if (apply_nopriv()) { close(rs); return -1; }     /* Landlock requires no_new_privs */
    int r = ll_enforce(rs);
    close(rs);
    if (r) { fprintf(stderr, "sandbox: could not apply Landlock: %s\n", strerror(errno)); *fs_ok = *net_ok = 0; return -1; }
    return 0;
#else
    (void)cfg; (void)ro_fds; (void)rw_fds;
    fprintf(stderr, "sandbox: built without Landlock\n");
    return -1;
#endif
}

/* ---- "no files" for Linux apps (sandbox.h) ---- */

/* The "Open with" grant, opened again without following any symlink, and only if it is still the
 * inode the launcher checked: a running instance of the app may have swapped a component of the
 * path for a symlink to somewhere else since. -1: the grant is dropped (fail closed). */
static int open_opened(const SandboxFilesCfg *cfg) {
#if defined(HAVE_OPENAT2) && defined(SYS_openat2)
    struct open_how how;
    memset(&how, 0, sizeof how);
    how.flags = O_PATH | O_CLOEXEC;
    how.resolve = RESOLVE_NO_SYMLINKS | RESOLVE_NO_MAGICLINKS;
    int fd = (int)syscall(SYS_openat2, AT_FDCWD, cfg->opened, &how, sizeof how);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) || (unsigned long long)st.st_dev != cfg->opened_dev || (unsigned long long)st.st_ino != cfg->opened_ino ||
        !(S_ISDIR(st.st_mode) || S_ISREG(st.st_mode))) { close(fd); return -1; }
    return fd;
#else
    (void)cfg;
    return -1;
#endif
}

static int is_opened(const SandboxFilesCfg *cfg, const char *path) { return cfg->opened && !strcmp(cfg->opened, path); }

int sandbox_landlock_abi(void) {
#ifdef HAVE_LANDLOCK
    int abi = ll_abi();
    return abi > 0 ? abi : 0;
#else
    return 0;
#endif
}

int sandbox_apply_files(const SandboxFilesCfg *cfg) {
#if defined(HAVE_LANDLOCK) && defined(LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET)
    int abi = ll_abi();
    if (abi < 6) return -1;             /* fail closed: abstract unix sockets must be scoped too */
    uint64_t ro = LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR | LANDLOCK_ACCESS_FS_EXECUTE;
    uint64_t rw = ro | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_MAKE_DIR | LANDLOCK_ACCESS_FS_MAKE_REG |
                  LANDLOCK_ACCESS_FS_REMOVE_FILE | LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_MAKE_SYM |
                  LANDLOCK_ACCESS_FS_MAKE_SOCK | LANDLOCK_ACCESS_FS_MAKE_FIFO | LANDLOCK_ACCESS_FS_MAKE_CHAR |
                  LANDLOCK_ACCESS_FS_MAKE_BLOCK;
    uint64_t handled = rw;
    /* REFER (ABI 2): handled and granted in the writable folders. Leaving it unhandled would make
     * every rename between folders fail, which breaks browsers and editors. */
    if (abi >= 2) { handled |= LANDLOCK_ACCESS_FS_REFER; rw |= LANDLOCK_ACCESS_FS_REFER; }
    if (abi >= 3) { handled |= LANDLOCK_ACCESS_FS_TRUNCATE; rw |= LANDLOCK_ACCESS_FS_TRUNCATE; }
    /* IOCTL_DEV (ABI 5) is not handled: GPU and sound ioctls stay as they are */
    uint64_t file_rw = (LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE |
                        (abi >= 3 ? LANDLOCK_ACCESS_FS_TRUNCATE : 0)) & handled;
    struct landlock_ruleset_attr attr;
    memset(&attr, 0, sizeof attr);
    attr.handled_access_fs = handled;
    /* abstract unix sockets of programs outside the app (ABI 6): refused too */
    attr.scoped = LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET;
    int rs = ll_create(&attr, sizeof attr);
    if (rs < 0) return -1;
    /* not "/run" or "/var" as a whole: /run/media/<user> and /var/mail are the user's */
    static const char *const sys_ro[] = { "/usr", "/bin", "/sbin", "/lib", "/lib32", "/lib64", "/libx32", "/etc", "/opt",
                                          "/var/lib", "/var/cache", "/sys", "/run/dbus", "/run/systemd", "/run/udev",
                                          "/run/resolvconf", "/run/NetworkManager", "/run/cups", "/run/avahi-daemon",
                                          "/run/lock", NULL };
    static const char *const sys_rw[] = { "/tmp", "/var/tmp", "/dev", "/proc", NULL };
    for (int i = 0; sys_ro[i]; i++) ll_path(rs, sys_ro[i], ro);
    for (int i = 0; sys_rw[i]; i++) ll_path(rs, sys_rw[i], rw);
    if (cfg->runtime_dir) ll_path(rs, cfg->runtime_dir, rw);
    for (int pass = 0; pass < 2; pass++) {
        const char *const *list = pass ? cfg->rw : cfg->ro;
        for (int i = 0; i < SANDBOX_FILES_MAX && list[i]; i++) {
            struct stat st;
            if (is_opened(cfg, list[i])) {
                int fd = open_opened(cfg);
                if (fd < 0) continue;
                if (!fstat(fd, &st))
                    ll_fd(rs, fd, S_ISDIR(st.st_mode) ? (pass ? rw : ro) : (pass ? file_rw : (LANDLOCK_ACCESS_FS_READ_FILE & handled)));
                close(fd);
                continue;
            }
            if (stat(list[i], &st)) continue;
            ll_path(rs, list[i], S_ISDIR(st.st_mode) ? (pass ? rw : ro) : (pass ? file_rw : (LANDLOCK_ACCESS_FS_READ_FILE & handled)));
        }
    }
    if (apply_nopriv()) { close(rs); return -1; }
    int r = ll_enforce(rs);
    close(rs);
    return r ? -1 : 0;
#else
    (void)cfg;
    return -1;
#endif
}

int sandbox_apply_scope(void) {
#if defined(HAVE_LANDLOCK) && defined(LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET) && defined(LANDLOCK_SCOPE_SIGNAL)
    int abi = ll_abi();
    if (abi < 6) {                      /* fail closed: the session's abstract sockets would stay reachable */
        static const char m[] = "sandbox: Landlock ABI < 6 (abstract unix sockets can't be scoped): not launched\n";
        if (write(2, m, sizeof m - 1) < 0) {}
        return -1;
    }
    if (apply_nopriv()) return -1;
    struct landlock_ruleset_attr attr;
    memset(&attr, 0, sizeof attr);
    attr.scoped = LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET | LANDLOCK_SCOPE_SIGNAL;
    int rs = ll_create(&attr, sizeof attr);
    if (rs < 0) return -1;
    int r = ll_enforce(rs);
    close(rs);
    return r ? -1 : 0;
#else
    static const char m[] = "sandbox: built without Landlock scoping: not launched\n";
    if (write(2, m, sizeof m - 1) < 0) {}
    return -1;
#endif
}

/* ---- the app's own view: user + mount + PID namespace (sandbox.h) ---- */

#ifndef OPEN_TREE_CLONE
#define OPEN_TREE_CLONE 1
#endif
#ifndef MOVE_MOUNT_F_EMPTY_PATH
#define MOVE_MOUNT_F_EMPTY_PATH 0x00000004
#endif

static int write_file(const char *path, const char *text) {
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    size_t n = strlen(text);
    int r = write(fd, text, n) == (ssize_t)n ? 0 : -1;
    close(fd);
    return r;
}

/* mkdir -p of the parents of path (inside a tmpfs we just mounted) */
static void mk_parents(const char *path) {
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s", path);
    for (char *q = p + 1; *q; q++) {
        if (*q != '/') continue;
        *q = 0;
        mkdir(p, 0700);
        *q = '/';
    }
}

/* Binds an open_tree clone on path: creates an empty dir or file of the same kind first. */
static int bind_clone(int tree, const char *path, int is_dir) {
    mk_parents(path);
    if (is_dir) mkdir(path, 0700);
    else { int fd = open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0600); if (fd >= 0) close(fd); }
    return (int)syscall(SYS_move_mount, tree, "", AT_FDCWD, path, MOVE_MOUNT_F_EMPTY_PATH);
}

int sandbox_x11_path_ok(const char *path) {
    static const char pre[] = "/tmp/.X11-unix/X";
    if (!path || strncmp(path, pre, sizeof pre - 1)) return 0;
    const char *d = path + sizeof pre - 1;
    size_t n = strlen(d);
    if (!n || n > 4) return 0;
    for (size_t i = 0; i < n; i++) if (d[i] < '0' || d[i] > '9') return 0;
    return 1;
}

static int is_under(const char *path, const char *dir) {
    size_t n = strlen(dir);
    return !strncmp(path, dir, n) && (path[n] == '/' || !path[n]);
}

/* every mount below dir (not dir itself) read-only, from /proc/self/mountinfo; -1 when one can't be */
static int remount_ro_under(const char *dir) {
    FILE *f = fopen("/proc/self/mountinfo", "re");
    if (!f) return -1;
    char line[4096], mp[PATH_MAX];
    size_t n = strlen(dir);
    int bad = 0;
    while (!bad && fgets(line, sizeof line, f)) {
        /* "id parent major:minor root mountpoint ..." (the mount point has \040-style escapes) */
        char *q = line;
        for (int k = 0; k < 4 && q; k++) { q = strchr(q, ' '); if (q) q++; }
        if (!q) continue;
        size_t o = 0;
        for (; *q && *q != ' ' && o + 1 < sizeof mp; q++) {
            if (*q == '\\' && q[1] >= '0' && q[1] <= '3' && q[2] >= '0' && q[2] <= '7' && q[3] >= '0' && q[3] <= '7') {
                mp[o++] = (char)((q[1] - '0') * 64 + (q[2] - '0') * 8 + (q[3] - '0')); q += 3;
            } else mp[o++] = *q;
        }
        mp[o] = 0;
        if (strncmp(mp, dir, n) || mp[n] != '/') continue;
        if (!mount(NULL, mp, NULL, MS_REMOUNT | MS_BIND | MS_RDONLY | MS_NOSUID | MS_NODEV, NULL)) continue;
        /* a mount the view can't reach by its path (covered by a later mount on a folder above it, or its folder gone)
         * isn't the one at that path and the app can't reach it either: nothing to make read-only. Seen with a session
         * whose home is mounted over a folder that had a cloud drive mounted under it (2026-11-20) */
        if (errno == ENOENT || errno == ENOTDIR || errno == EACCES) continue;
        fprintf(stderr, "sandbox: %s, mounted under the home, can't be made read-only (%s)\n", mp, strerror(errno));
        bad = 1;
    }
    fclose(f);
    return bad ? -1 : 0;
}

/* the app's end of the pipe to the view's PID 1 (sandbox_files_isolate), until sandbox_view_helper */
static int view_ctl = -1;

/* Whether the view's PID 1 has a child other than `except`: its children in this PID namespace's own procfs. 1 when
 * it can't tell (the list unreadable or too long), so PID 1 then waits for them, as for any child. */
int sandbox_view_others_in(const char *list, pid_t except) {
    if (!list) return 1;
    for (const char *p = list; *p;) {
        while (*p == ' ' || *p == '\n') p++;
        if (!*p) break;
        char *end;
        long v = strtol(p, &end, 10);
        if (end == p) return 1;
        if (v != (long)except) return 1;
        p = end;
    }
    return 0;
}

static int view_others(pid_t except) {
    char buf[4096];
    int fd = open("/proc/1/task/1/children", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 1;
    ssize_t n = read(fd, buf, sizeof buf - 1);
    close(fd);
    if (n < 0 || n == (ssize_t)sizeof buf - 1) return 1;
    buf[n] = 0;
    return sandbox_view_others_in(buf, except);
}

/* ---- lending a chosen file into the view (sandbox.h, SbLendMsg; fplend.c is lord-server's side) ---- */

#ifndef AT_RECURSIVE
#define AT_RECURSIVE 0x8000
#endif

int sandbox_lend_name_ok(const char *name) {
    if (!name || !name[0] || strlen(name) > SB_LEND_NAME_MAX || !strcmp(name, ".") || !strcmp(name, "..")) return 0;
    return !strchr(name, '/');
}

/* path (absolute) or a name below dirfd, opened O_PATH without following any link; beneath: never above dirfd */
static int open_nolink(int dirfd, const char *path, int dir, int beneath) {
#if defined(HAVE_OPENAT2) && defined(SYS_openat2)
    struct open_how how;
    memset(&how, 0, sizeof how);
    how.flags = O_PATH | O_CLOEXEC | (dir ? O_DIRECTORY : 0);
    how.resolve = RESOLVE_NO_SYMLINKS | RESOLVE_NO_MAGICLINKS | (beneath ? RESOLVE_BENEATH : 0);
    return (int)syscall(SYS_openat2, dirfd, path, &how, sizeof how);
#else
    (void)dirfd; (void)path; (void)dir; (void)beneath;
    errno = ENOSYS;
    return -1;
#endif
}

static int same_file(int fd, uint64_t dev, uint64_t ino, int dir) {
    struct stat st;
    return !fstat(fd, &st) && (uint64_t)st.st_dev == dev && (uint64_t)st.st_ino == ino &&
           (dir ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode));
}

/* a detached copy of what fd names, with its flags: nosuid and nodev always, read-only unless rw */
static int lend_tree(int fd, int dir, int rw) {
    int t = (int)syscall(SYS_open_tree, fd, "", OPEN_TREE_CLONE | O_CLOEXEC | AT_EMPTY_PATH | (dir ? AT_RECURSIVE : 0));
    if (t < 0) return -1;
    struct mount_attr a;
    memset(&a, 0, sizeof a);
    a.attr_set = MOUNT_ATTR_NOSUID | MOUNT_ATTR_NODEV | (rw ? 0 : MOUNT_ATTR_RDONLY);
    a.attr_clr = rw ? MOUNT_ATTR_RDONLY : 0;
    if (syscall(SYS_mount_setattr, t, "", AT_EMPTY_PATH | AT_RECURSIVE, &a, sizeof a)) { int e = errno; close(t); errno = e; return -1; }
    return t;
}

/* One grant, done by PID 1 in its own mount namespace: the path opened again here, never through a link and only when it
 * is written the canonical way (the same string lord-server checked its policy on), only if it is the object lord-server
 * checked (device and inode); a copy of its mount at docfd/<grant>/<name>. A save is its target file alone, writable,
 * exactly as a file: never its folder. 0 (grant set) or an errno. */
static int lend_one(int docfd, const SbLendMsg *q, char *grant) {
    if (q->kind < SB_LEND_FILE || q->kind > SB_LEND_SAVE || !path_canonical(q->path) || !sandbox_lend_name_ok(q->name)) return EINVAL;
    const char *base = strrchr(q->path, '/') + 1;
    if (strcmp(base, q->name)) return EINVAL;           /* the app sees the chosen name, never another */
    int dir = q->kind == SB_LEND_DIR;
    int src = open_nolink(AT_FDCWD, q->path, dir, 0);
    if (src < 0) return errno ? errno : ENOENT;
    if (!same_file(src, q->dev, q->ino, dir)) { close(src); return ESTALE; }
    int tree = lend_tree(src, dir, q->kind == SB_LEND_SAVE ? 1 : !!q->rw);
    int e = errno;
    close(src);
    if (tree < 0) return e ? e : EPERM;
    unsigned char rnd[16];
    if (getrandom(rnd, sizeof rnd, 0) != (ssize_t)sizeof rnd) { close(tree); return EIO; }
    for (int i = 0; i < 16; i++) snprintf(grant + 2 * i, 3, "%02x", rnd[i]);
    if (mkdirat(docfd, grant, 0700)) { e = errno; close(tree); return e; }
    int g = openat(docfd, grant, O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (g < 0) { e = errno; close(tree); return e; }
    int r = 0;
    /* the grant's folder is on PID 1's tmpfs, read-only to the app: it holds the one name and nothing else */
    if (dir) {
        if (mkdirat(g, q->name, 0700)) r = errno;
    } else {
        int f = openat(g, q->name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (f < 0) r = errno; else close(f);
    }
    if (!r && syscall(SYS_move_mount, tree, "", g, q->name, MOVE_MOUNT_F_EMPTY_PATH)) r = errno;
    close(g);
    close(tree);
    return r;
}

/* What lord-server asked, answered; -1 when the socket is gone */
static int lend_serve(int sock, int docfd, int *count) {
    SbLendMsg *q = malloc(sizeof *q);
    if (!q) return 0;
    ssize_t n = recv(sock, q, sizeof *q, MSG_DONTWAIT);
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) { free(q); return -1; }
    if (n != (ssize_t)sizeof *q || q->magic != SB_LEND_MAGIC || q->type != SB_LEND_LEND) { free(q); return 0; }
    q->path[sizeof q->path - 1] = 0;
    q->name[sizeof q->name - 1] = 0;
    char grant[33] = "";
    int st = *count >= SB_LEND_MAX ? ENOSPC : docfd < 0 ? ENOTSUP : lend_one(docfd, q, grant);
    if (!st) (*count)++;
    uint32_t seq = q->seq;
    memset(q, 0, sizeof *q);
    q->magic = SB_LEND_MAGIC;
    q->type = SB_LEND_DONE;
    q->seq = seq;
    q->status = st;
    if (!st) memcpy(q->grant, grant, sizeof q->grant);
    if (send(sock, q, sizeof *q, MSG_NOSIGNAL | MSG_DONTWAIT) < 0) {}
    free(q);
    return 0;
}

static void lend_hello(int sock) {
    SbLendMsg *m = calloc(1, sizeof *m);
    int pfd = (int)syscall(SYS_pidfd_open, getpid(), 0);
    if (!m || pfd < 0) { free(m); if (pfd >= 0) close(pfd); return; }
    m->magic = SB_LEND_MAGIC;
    m->type = SB_LEND_HELLO;
    union { struct cmsghdr c; char b[CMSG_SPACE(sizeof(int))]; } u;
    memset(&u, 0, sizeof u);
    struct iovec iov = { m, sizeof *m };
    struct msghdr mh = { .msg_iov = &iov, .msg_iovlen = 1, .msg_control = u.b, .msg_controllen = sizeof u.b };
    struct cmsghdr *c = CMSG_FIRSTHDR(&mh);
    c->cmsg_level = SOL_SOCKET; c->cmsg_type = SCM_RIGHTS; c->cmsg_len = CMSG_LEN(sizeof(int));
    memcpy(CMSG_DATA(c), &pfd, sizeof pfd);
    if (sendmsg(sock, &mh, MSG_NOSIGNAL | MSG_DONTWAIT) < 0) {}
    close(pfd);
    free(m);
}

int sandbox_files_isolate(const SandboxFilesCfg *cfg) {
    if (!cfg->home || cfg->home[0] != '/' || !strcmp(cfg->home, "/")) return -1;
    char map[64];
    unsigned uid = (unsigned)getuid(), gid = (unsigned)getgid();
    if (unshare(CLONE_NEWUSER | CLONE_NEWNS | CLONE_NEWPID | CLONE_NEWIPC)) return -1;
    if (write_file("/proc/self/setgroups", "deny")) return -1;
    snprintf(map, sizeof map, "%u %u 1", uid, uid);
    if (write_file("/proc/self/uid_map", map)) return -1;
    snprintf(map, sizeof map, "%u %u 1", gid, gid);
    if (write_file("/proc/self/gid_map", map)) return -1;
    if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL)) return -1;

    /* the PID namespace starts with the next child: it is PID 1 */
    int sync[2];
    if (pipe2(sync, O_CLOEXEC)) return -1;
    pid_t init = fork();
    if (init < 0) return -1;
    if (init > 0) {
        /* tell the caller (through the exit status of nothing: we're an orphan) — wait until PID 1
         * says whether the view could be built, so a failure is logged before we go */
        char ok = 0;
        close(sync[1]);
        if (read(sync[0], &ok, 1) != 1) ok = 0;
        if (!ok) { static const char m[] = "sandbox: could not build the app's view (namespaces); not launched\n"; if (write(2, m, sizeof m - 1) < 0) {} }
        _exit(0);
    }
    close(sync[0]);

    /* PID 1: clones of everything that stays visible, taken before the tmpfs hide the originals */
    struct { int fd, dir; const char *path; int ro; } keep[2 * SANDBOX_FILES_MAX + 16];
    int nk = 0;
    for (int pass = 0; pass < 2; pass++) {
        const char *const *list = pass ? cfg->ro : cfg->rw;
        /* a keep_home view binds only ro[]: paths of the real home made read-only (a Flatpak app's shell startup
         * files, docs/FLATPAK.md); rw[] means nothing there, the home is already the real one */
        for (int i = 0; (!cfg->keep_home || pass || cfg->home_ro) && i < SANDBOX_FILES_MAX && list[i]; i++) {
            if (!is_under(list[i], cfg->home) || !strcmp(list[i], cfg->home)) continue;   /* outside home: Landlock alone */
            struct stat st;
            int t;
            if (is_opened(cfg, list[i])) {
                int fd = open_opened(cfg);
                if (fd < 0 || fstat(fd, &st)) { if (fd >= 0) close(fd); continue; }
                t = (int)syscall(SYS_open_tree, fd, "", OPEN_TREE_CLONE | O_CLOEXEC | AT_EMPTY_PATH);
                close(fd);
            } else {
                if (lstat(list[i], &st) || !(S_ISDIR(st.st_mode) || S_ISREG(st.st_mode))) continue;
                t = (int)syscall(SYS_open_tree, AT_FDCWD, list[i], OPEN_TREE_CLONE | O_CLOEXEC | AT_SYMLINK_NOFOLLOW);
            }
            if (t < 0) continue;
            keep[nk].fd = t; keep[nk].dir = S_ISDIR(st.st_mode); keep[nk].path = list[i]; keep[nk].ro = pass; nk++;
        }
    }
    /* a Flatpak app's shared runtime folders (share_src: the launcher's, under runtime_dir/lordos/fpshare; no link) */
    static char sharepath[2][PATH_MAX], sharebase[PATH_MAX];
    if (cfg->runtime_dir) snprintf(sharebase, sizeof sharebase, "%s/lordos/fpshare", cfg->runtime_dir);
    for (int i = 0; cfg->runtime_dir && i < 2; i++) {
        const char *src = cfg->share_src[i], *dst = cfg->share_dst[i];
        if (!src || !dst || !is_under(src, sharebase) || !strcmp(src, sharebase) || strstr(src, "/..") || dst[0] == '/' ||
            strstr(dst, "..") || snprintf(sharepath[i], PATH_MAX, "%s/%s", cfg->runtime_dir, dst) >= PATH_MAX) continue;
        int fd = open_nolink(AT_FDCWD, src, 1, 0);
        struct stat st;
        if (fd < 0) continue;
        int t = !fstat(fd, &st) && st.st_uid == getuid() && !(st.st_mode & 077)
                    ? (int)syscall(SYS_open_tree, fd, "", OPEN_TREE_CLONE | O_CLOEXEC | AT_EMPTY_PATH) : -1;
        close(fd);
        if (t < 0) continue;
        keep[nk].fd = t; keep[nk].dir = 1; keep[nk].path = sharepath[i]; keep[nk].ro = 0; nk++;
    }
    char sockpath[8][PATH_MAX];
    int nsock = 0;
    for (int i = 0; cfg->runtime_dir && i < 8 && cfg->sockets[i]; i++) {
        snprintf(sockpath[nsock], PATH_MAX, "%s/%s", cfg->runtime_dir, cfg->sockets[i]);
        struct stat st;
        if (lstat(sockpath[nsock], &st) || !S_ISSOCK(st.st_mode)) continue;
        int t = (int)syscall(SYS_open_tree, AT_FDCWD, sockpath[nsock], OPEN_TREE_CLONE | O_CLOEXEC);
        if (t < 0) continue;
        keep[nk].fd = t; keep[nk].dir = 0; keep[nk].path = sockpath[nsock]; keep[nk].ro = 0; nk++;
        nsock++;
    }
    /* an unrestricted Flatpak app's X display: the socket (into the private /tmp) and the cookie (read-only) */
    static char xauthpath[PATH_MAX];
    if (cfg->x11 && sandbox_x11_path_ok(cfg->x11)) {
        struct stat st;
        int t = !lstat(cfg->x11, &st) && S_ISSOCK(st.st_mode) ? (int)syscall(SYS_open_tree, AT_FDCWD, cfg->x11, OPEN_TREE_CLONE | O_CLOEXEC) : -1;
        if (t >= 0) { keep[nk].fd = t; keep[nk].dir = 0; keep[nk].path = cfg->x11; keep[nk].ro = 0; nk++; }
    }
    if (cfg->xauth && cfg->runtime_dir && cfg->xauth[0] && cfg->xauth[0] != '.' && !strchr(cfg->xauth, '/') &&
        snprintf(xauthpath, sizeof xauthpath, "%s/%s", cfg->runtime_dir, cfg->xauth) < (int)sizeof xauthpath) {
        struct stat st;
        int t = !lstat(xauthpath, &st) && S_ISREG(st.st_mode) && st.st_uid == getuid()
                    ? (int)syscall(SYS_open_tree, AT_FDCWD, xauthpath, OPEN_TREE_CLONE | O_CLOEXEC | AT_SYMLINK_NOFOLLOW) : -1;
        if (t >= 0) { keep[nk].fd = t; keep[nk].dir = 0; keep[nk].path = xauthpath; keep[nk].ro = 1; nk++; }
    }
    int bad = 0;
    const char *opts = "mode=0700,size=64m";
    if (!cfg->keep_home) bad |= mount("tmpfs", cfg->home, "tmpfs", MS_NOSUID | MS_NODEV, opts);
    if (cfg->runtime_dir) bad |= mount("tmpfs", cfg->runtime_dir, "tmpfs", MS_NOSUID | MS_NODEV, "mode=0700,size=8m");
    bad |= mount("tmpfs", "/tmp", "tmpfs", MS_NOSUID | MS_NODEV, "mode=1777");
    struct stat vt;
    if (!stat("/var/tmp", &vt)) bad |= mount("tmpfs", "/var/tmp", "tmpfs", MS_NOSUID | MS_NODEV, "mode=1777");
    bad |= mount("proc", "/proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL);
    /* /dev stays (GPU, sound, camera: lord-netperm decides those), but not the session's shared
     * memory nor its terminals (keystrokes of a sudo password, TIOCSTI) */
    if (!stat("/dev/shm", &vt)) bad |= mount("tmpfs", "/dev/shm", "tmpfs", MS_NOSUID | MS_NODEV, "mode=1777");
    bad |= mount("devpts", "/dev/pts", "devpts", MS_NOSUID | MS_NOEXEC, "newinstance,ptmxmode=0666,mode=0620");
    if (!bad) bad |= mount("/dev/pts/ptmx", "/dev/ptmx", NULL, MS_BIND, NULL);
    /* the real home, read-only, under the writable folders bound next. Recursive: a mount under it (a cloud drive's
     * FUSE mount, a disk mounted in a folder) is locked in this user namespace, and the kernel refuses a plain bind
     * that would leave it behind (EINVAL: no app started on a computer with one, 2026-11-20); each of those is made
     * read-only too */
    if (!bad && cfg->keep_home && cfg->home_ro)
        bad |= mount(cfg->home, cfg->home, NULL, MS_BIND | MS_REC, NULL) ||
               mount(NULL, cfg->home, NULL, MS_REMOUNT | MS_BIND | MS_RDONLY | MS_NOSUID | MS_NODEV, NULL) ||
               remount_ro_under(cfg->home);
    for (int i = 0; i < nk && !bad; i++) {
        if (bind_clone(keep[i].fd, keep[i].path, keep[i].dir)) { bad = 1; break; }
        if (keep[i].ro && mount(NULL, keep[i].path, NULL, MS_REMOUNT | MS_BIND | MS_RDONLY | MS_NOSUID | MS_NODEV, NULL)) { bad = 1; break; }
    }
    for (int i = 0; i < nk; i++) close(keep[i].fd);
    /* lending (fplend.h): a tmpfs only PID 1 writes, shared, and its read-only bind at lend_dir, which bubblewrap gets
     * as a slave inside the app's /run/user/<uid>; anything that fails here leaves the app without lending, never
     * without its view */
    int lend = cfg->lend_sock > 0 ? cfg->lend_sock : -1, docfd = -1;
    if (!bad && lend >= 0) {
        char stage[PATH_MAX], dst[PATH_MAX];
        const char *ld = cfg->lend_dir;
        int ok = cfg->runtime_dir && ld && ld[0] && ld[0] != '/' && !strstr(ld, "..") &&
                 snprintf(stage, sizeof stage, "%s/.lordos-lend", cfg->runtime_dir) < (int)sizeof stage &&
                 snprintf(dst, sizeof dst, "%s/%s", cfg->runtime_dir, ld) < (int)sizeof dst;
        if (ok) { mkdir(stage, 0700); mk_parents(dst); mkdir(dst, 0700); }
        ok = ok && !mount("tmpfs", stage, "tmpfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "mode=0755,size=1m,nr_inodes=4096") &&
             !mount(NULL, stage, NULL, MS_SHARED, NULL) && !mount(stage, dst, NULL, MS_BIND, NULL) &&
             !mount(NULL, dst, NULL, MS_REMOUNT | MS_BIND | MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL) &&
             (docfd = open(stage, O_PATH | O_DIRECTORY | O_CLOEXEC)) >= 0;
        if (!ok) {
            static const char m[] = "sandbox: no lending in this view (its folder could not be made)\n";
            if (write(2, m, sizeof m - 1) < 0) {}
            if (docfd >= 0) close(docfd);
            docfd = -1;
        }
    }
    /* folders the app doesn't see: one of the view's own, that can't be opened, over each. After everything bound before */
    for (int i = 0; !bad && i < SANDBOX_HIDE_MAX && cfg->hide[i]; i++) {
        const char *h = cfg->hide[i];
        struct stat hs;
        if (h[0] != '/' || strstr(h, "/../") || !strcmp(h, cfg->home)) { bad = 1; break; }
        if (lstat(h, &hs)) { bad = errno != ENOENT; continue; }        /* its disk isn't here */
        bad = !S_ISDIR(hs.st_mode) || mount("tmpfs", h, "tmpfs", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, "mode=0000,size=4k");
    }
    /* the working directory again, inside the view: the one inherited still points into the real
     * folders under the tmpfs (relative connect() to the session bus, sockets in the home) */
    if (!bad && (!cfg->cwd || chdir(cfg->cwd)) && chdir(cfg->home)) bad = 1;
    char ok = !bad;
    if (write(sync[1], &ok, 1) < 0) {}
    close(sync[1]);
    if (bad) _exit(1);

    /* the app's side tells PID 1 the pid of a helper it forks (sandbox_view_helper) */
    int ctl[2];
    if (pipe2(ctl, O_CLOEXEC | O_NONBLOCK)) _exit(1);
    pid_t app = fork();
    if (app < 0) _exit(1);
    if (app == 0) {                                 /* the app: Landlock, then execve */
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        close(ctl[0]);
        if (lend >= 0) close(lend);                 /* lord-server's socket is PID 1's alone */
        if (docfd >= 0) close(docfd);
        view_ctl = ctl[1];
        return 0;
    }
    close(ctl[1]);
    /* PID 1 only reaps. It stays while anything the app started is still running, as bubblewrap's PID 1 does:
     * a program that starts its real process and leaves (VS Code's `code` runs cli.js, which starts Electron detached)
     * kept nothing before, because PID 1 leaving ends the namespace and the kernel kills everything in it. Once the
     * app is gone and only its Spawn helper is left (or nothing), the helper is ended and PID 1 leaves with the app's
     * status. SIGTERM/SIGINT/SIGHUP go to the app (once it has left after one, PID 1 leaves too and the kernel ends the
 * rest, as before), or once it is gone to everything left in the view. */
    sigset_t all;
    sigfillset(&all);
    sigprocmask(SIG_BLOCK, &all, NULL);
    /* signals through a signalfd, so PID 1 also hears lord-server's lending requests while it waits */
    int sfd = signalfd(-1, &all, SFD_CLOEXEC | SFD_NONBLOCK);
    if (lend >= 0) lend_hello(lend);
    pid_t helper = 0;
    int app_done = 0, status = 0, stopping = 0, lent = 0;
    for (;;) {
        int sig = 0;
        if (sfd >= 0) {
            struct pollfd pf[2] = { { sfd, POLLIN, 0 }, { lend, POLLIN, 0 } };
            poll(pf, lend >= 0 ? 2 : 1, 1000);
            struct signalfd_siginfo si;
            for (ssize_t r; (r = read(sfd, &si, sizeof si)) == (ssize_t)sizeof si;) {
                int s1 = (int)si.ssi_signo;
                if (s1 == SIGTERM || s1 == SIGINT || s1 == SIGHUP) sig = s1;
            }
            if (lend >= 0 && (pf[1].revents & (POLLIN | POLLHUP | POLLERR)) && lend_serve(lend, docfd, &lent) < 0) {
                close(lend);
                lend = -1;
            }
        } else {
            struct timespec tick = { 1, 0 };
            siginfo_t si;
            sig = sigtimedwait(&all, &si, &tick);
        }
        if (sig == SIGTERM || sig == SIGINT || sig == SIGHUP) {
            if (!app_done) stopping = 1;
            kill(app_done ? -1 : app, sig);
        }
        if (!helper) {
            pid_t h = 0;
            if (read(ctl[0], &h, sizeof h) == (ssize_t)sizeof h && h > 1 && h != app) helper = h;
        }
        int st;
        pid_t w;
        while ((w = waitpid(-1, &st, WNOHANG)) > 0) {
            if (w == app) { app_done = 1; status = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0); }
            if (w == helper) helper = -1;
        }
        if (w < 0 && errno == ECHILD) _exit(app_done ? status : 0);
        /* asked to stop (the app's own end, a logout): as before, what is left goes with PID 1 */
        if (app_done && (stopping || !view_others(helper))) {
            if (helper > 1) kill(helper, SIGKILL);
            _exit(status);
        }
    }
}

void sandbox_view_helper(pid_t pid) {
    if (view_ctl < 0) return;
    if (pid > 1 && write(view_ctl, &pid, sizeof pid) < 0) {}
    close(view_ctl);
    view_ctl = -1;
}

/* ---- seccomp-bpf: allowlist ---- */

#if defined(__x86_64__)
#  define SB_AUDIT_ARCH AUDIT_ARCH_X86_64
#elif defined(__aarch64__)
#  define SB_AUDIT_ARCH AUDIT_ARCH_AARCH64
#else
#  define SB_AUDIT_ARCH 0
#endif

#define NR(x) (int)(x)

/* Syscalls common to apps and helpers. Everything not here (nor in the lists
 * below) returns EPERM. The dangerous ones (ptrace, mount, kexec, bpf, perf_event_open, keyctl,
 * add_key, init_module, execve…) are left out by definition. */
static const int allow[] = {
    NR(SYS_read), NR(SYS_write), NR(SYS_readv), NR(SYS_writev), NR(SYS_pread64), NR(SYS_pwrite64),
    NR(SYS_close), NR(SYS_lseek), NR(SYS_fstat),
#ifdef SYS_stat
    NR(SYS_stat), NR(SYS_lstat),
#endif
    NR(SYS_newfstatat), NR(SYS_statx), NR(SYS_fstatfs), NR(SYS_statfs),
    NR(SYS_openat), NR(SYS_openat2), NR(SYS_getdents64), NR(SYS_readlinkat), NR(SYS_faccessat),
#ifdef SYS_access
    NR(SYS_access), NR(SYS_readlink), NR(SYS_open),          /* x86-64 only */
#endif
    NR(SYS_faccessat2), NR(SYS_fcntl), NR(SYS_dup), NR(SYS_dup3),
#ifdef SYS_dup2
    NR(SYS_dup2), NR(SYS_pipe), NR(SYS_poll), NR(SYS_epoll_create), NR(SYS_eventfd),    /* x86-64 only */
#endif
    NR(SYS_pipe2), NR(SYS_ppoll), NR(SYS_pselect6), NR(SYS_epoll_create1), NR(SYS_epoll_ctl), NR(SYS_epoll_pwait), NR(SYS_eventfd2),
    NR(SYS_mmap), NR(SYS_munmap), NR(SYS_mremap), NR(SYS_mprotect), NR(SYS_madvise), NR(SYS_brk),
    NR(SYS_rt_sigaction), NR(SYS_rt_sigprocmask), NR(SYS_rt_sigreturn), NR(SYS_sigaltstack),
    NR(SYS_nanosleep), NR(SYS_clock_nanosleep), NR(SYS_clock_gettime), NR(SYS_clock_getres), NR(SYS_gettimeofday),
    NR(SYS_getpid), NR(SYS_gettid), NR(SYS_getppid), NR(SYS_getuid), NR(SYS_geteuid), NR(SYS_getgid), NR(SYS_getegid),
    NR(SYS_getrandom), NR(SYS_getrusage), NR(SYS_sysinfo), NR(SYS_uname), NR(SYS_sched_getaffinity), NR(SYS_sched_yield),
    NR(SYS_futex),
#ifdef SYS_futex_time64
    NR(SYS_futex_time64),
#endif
    NR(SYS_set_robust_list), NR(SYS_get_robust_list), NR(SYS_set_tid_address), NR(SYS_rseq),
    NR(SYS_exit), NR(SYS_exit_group), NR(SYS_tgkill), NR(SYS_restart_syscall),
    NR(SYS_memfd_create), NR(SYS_ftruncate), NR(SYS_fsync), NR(SYS_fdatasync),
    NR(SYS_mkdirat), NR(SYS_unlinkat), NR(SYS_renameat2), NR(SYS_renameat), NR(SYS_fchmod), NR(SYS_fchmodat), NR(SYS_utimensat),
    NR(SYS_symlinkat), NR(SYS_linkat), NR(SYS_getcwd), NR(SYS_umask),
#ifdef SYS_fadvise64
    NR(SYS_fadvise64),
#endif
    NR(SYS_recvmsg), NR(SYS_sendmsg), NR(SYS_recvfrom), NR(SYS_sendto), NR(SYS_shutdown),
    NR(SYS_getsockopt), NR(SYS_setsockopt), NR(SYS_getsockname), NR(SYS_getpeername),
    NR(SYS_prctl), NR(SYS_prlimit64), NR(SYS_getrlimit),
    NR(SYS_rt_sigtimedwait), NR(SYS_wait4), NR(SYS_setpriority), NR(SYS_getpriority),
#ifdef SYS_epoll_wait
    NR(SYS_epoll_wait),      /* x86-64: exists; aarch64 only has epoll_pwait (already above) */
#endif
};

/* Only for apps (not for helpers): connect/bind (network sockets with the permission),
 * and unrestricted clone/clone3. Never socketpair. */
static const int allow_app[] = { NR(SYS_bind), NR(SYS_connect), NR(SYS_clone), NR(SYS_clone3) };

/* helper = 1: hardened helper profile. self = getpid() (for kcmp). trap = 1 (lord-nvgpu only, SandboxHelperCfg's
 * trap_denied): the refused ioctl types and the final "everything else" return TRAP instead of EPERM, for the helper's
 * SIGSYS handler to record and answer EPERM itself. */
static int build_filter(struct sock_filter *f, int cap, int net, const int *extra, int ioctl_classes, int helper, unsigned self, int trap) {
    int n = 0;
    const unsigned denied = trap ? SECCOMP_RET_TRAP : SECCOMP_RET_ERRNO | (EPERM & SECCOMP_RET_DATA);
#define EMIT(stmt) do { if (n < cap) f[n] = (struct sock_filter)stmt; n++; } while (0)
#define RELOAD_NR() EMIT(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)))
    /* correct architecture or the process is killed */
    EMIT(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, arch)));
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SB_AUDIT_ARCH, 1, 0));
    EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS));
    RELOAD_NR();
    /* ioctl(2): only for decoding helpers, and only by device class
     * (type byte _IOC_TYPE = (request >> 8) & 0xff). Never a generic ioctl nor TIOCSTI. */
    if (ioctl_classes & SANDBOX_IOCTL_OTPKEY) {          /* two whole numbers: [0]jeq nr [1]ld request [2]jeq set [3]jeq get [4]EPERM [5]ALLOW */
        EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_ioctl), 0, 5));
        EMIT(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, args[1])));   /* (low 32 bits: the kernel takes no more) */
        EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)HIDIOCSFEATURE(9), 2, 0));
        EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)HIDIOCGFEATURE(9), 1, 0));
        EMIT(BPF_STMT(BPF_RET | BPF_K, denied));
        EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
        RELOAD_NR();
    } else if (ioctl_classes) {
        int types[5], nt = 0;
        if (ioctl_classes & SANDBOX_IOCTL_DRM) types[nt++] = 'd';      /* DRM / VA-API */
        if (ioctl_classes & SANDBOX_IOCTL_V4L2) types[nt++] = 'V';     /* V4L2 (Pi 5) */
        if (ioctl_classes & SANDBOX_IOCTL_DMABUF) types[nt++] = 'b';   /* DMA-BUF sync */
        if (ioctl_classes & SANDBOX_IOCTL_MEDIA) types[nt++] = '|';    /* media controller requests (Pi 5) */
        if (ioctl_classes & SANDBOX_IOCTL_NVIDIA) types[nt++] = 'F';   /* NV_IOCTL_MAGIC: lord-nvgpu only */
        EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_ioctl), 0, (unsigned char)(nt + 4)));
        EMIT(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, args[1])));   /* request (low 32 bits) */
        EMIT(BPF_STMT(BPF_ALU | BPF_AND | BPF_K, 0x0000ff00u));                             /* _IOC_TYPE << 8 */
        for (int i = 0; i < nt; i++)
            EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)(types[i] << 8), (unsigned char)(nt - i), 0));
        EMIT(BPF_STMT(BPF_RET | BPF_K, denied));                                            /* type not allowed */
        EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));                                 /* type allowed */
        RELOAD_NR();
    }
    if (helper) {
        /* clone: threads only ([0]ld flags [1]and [2]jeq [3]EPERM [4]ALLOW) */
        EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_clone), 0, 5));
        EMIT(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, args[0])));
        EMIT(BPF_STMT(BPF_ALU | BPF_AND | BPF_K, (unsigned)CLONE_THREAD));
        EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)CLONE_THREAD, 1, 0));
        EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (EPERM & SECCOMP_RET_DATA)));
        EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
        RELOAD_NR();
        /* clone3: ENOSYS, so glibc falls back to clone (which can be filtered by flags) */
        EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_clone3), 0, 1));
        EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (ENOSYS & SECCOMP_RET_DATA)));
#ifdef SYS_kcmp
        /* kcmp: only if the helper asks for it, and only on itself (pid1 == pid2 == getpid()).
         * Mesa uses it (os_same_file_description) to tell whether two DRM fds are the same. */
        int want_kcmp = 0;
        for (const int *e = extra; e && *e >= 0; e++) if (*e == NR(SYS_kcmp)) want_kcmp = 1;
        if (want_kcmp) {
            EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_kcmp), 0, 6));
            EMIT(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, args[0])));
            EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, self, 0, 2));
            EMIT(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, args[1])));
            EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, self, 1, 0));
            EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (EPERM & SECCOMP_RET_DATA)));
            EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
            RELOAD_NR();
        }
#endif
        /* socket, socketpair, connect, bind, listen, accept, execve and execveat: none is in
         * the lists, so they fall into EPERM. A network helper (lord-stream): socket only for AF_INET/AF_INET6
         * ([0]jeq nr [1]ld domain [2]jeq inet [3]jeq inet6 [4]EACCES [5]ALLOW); connect and bind below. */
        if (net) {
            EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_socket), 0, 5));
            EMIT(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, args[0])));
            EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AF_INET, 2, 0));
            EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AF_INET6, 1, 0));
            EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (EACCES & SECCOMP_RET_DATA)));
            EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
            RELOAD_NR();
            EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_connect), 0, 1));
            EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
            EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_bind), 0, 1));      /* UDP: RTP ports, multicast */
            EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
            EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_sendmmsg), 0, 1));  /* glibc's resolver: A and AAAA at once */
            EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
            EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_recvmmsg), 0, 1));
            EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
        }
    } else {
        /* apps' socket(2): network only (with the permission). Not AF_UNIX either: Wayland and the broker
         * are already connected before the sandbox, and a new unix socket could reach the
         * session bus or other named sockets (Landlock ≤ 6 doesn't filter unix connect).
         * [0]ld domain [1]jeq inet [2]jeq inet6 [3]EACCES [4]ALLOW */
        EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_socket), 0, 5));
        EMIT(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, args[0])));
        EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AF_INET, net ? 2 : 1, 0));
        EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AF_INET6, net ? 1 : 0, 0));
        EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (EACCES & SECCOMP_RET_DATA)));
        EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
        RELOAD_NR();
    }
    /* allowlist */
    for (size_t i = 0; i < sizeof allow / sizeof allow[0]; i++) {
        EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)allow[i], 0, 1));
        EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
    }
    if (!helper) for (size_t i = 0; i < sizeof allow_app / sizeof allow_app[0]; i++) {
        EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)allow_app[i], 0, 1));
        EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
    }
    for (const int *e = extra; e && *e >= 0; e++) {
#ifdef SYS_kcmp
        if (helper && *e == NR(SYS_kcmp)) continue;      /* already filtered above */
#endif
        /* the ones the profile forbids are never added this way */
        if (helper && (*e == NR(SYS_clone) || *e == NR(SYS_clone3) || *e == NR(SYS_socket) || *e == NR(SYS_connect) ||
                       *e == NR(SYS_bind) || *e == NR(SYS_execve) || *e == NR(SYS_execveat) || *e == NR(SYS_ioctl))) continue;
        EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)*e, 0, 1));
        EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
    }
    /* the rest: EPERM (doesn't kill, so a libc probing a new syscall doesn't die) */
    EMIT(BPF_STMT(BPF_RET | BPF_K, denied));
#undef RELOAD_NR
#undef EMIT
    return n;
}

/* Applies the filter to all threads (TSYNC). Returns 0 on success. */
static int apply_seccomp_extra(int net, const int *extra, int ioctl_classes, int helper, int trap) {
    if (!SB_AUDIT_ARCH) { fprintf(stderr, "sandbox: seccomp not supported on this architecture\n"); return -1; }
    static struct sock_filter filt[1024];
    int n = build_filter(filt, (int)(sizeof filt / sizeof filt[0]), net, extra, ioctl_classes, helper, (unsigned)getpid(), trap);
    if (n > (int)(sizeof filt / sizeof filt[0])) { fprintf(stderr, "sandbox: seccomp filter too large (%d)\n", n); return -1; }
    struct sock_fprog prog = { .len = (unsigned short)n, .filter = filt };
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0)) return -1;
    long r = syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, SECCOMP_FILTER_FLAG_TSYNC, &prog);
    if (r == 0) return 0;
    fprintf(stderr, "sandbox: seccomp with TSYNC failed (%s)\n", r > 0 ? "a thread could not be synchronized" : strerror(errno));
    if (helper) return -1;                     /* the helper fails closed (see sandbox_apply_helper) */
    /* app: when applied it still has a single thread; retried without TSYNC */
    if (syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, 0, &prog)) { fprintf(stderr, "sandbox: could not apply seccomp: %s\n", strerror(errno)); return -1; }
    return 0;
}

int sandbox_apply(const SandboxConfig *cfg) {
    int mask = 0;
    char scope[80];
    sandbox_scope_name(cfg->id, scope, sizeof scope);
    CgroupLimits lim = { .mem_high_mb = 192, .mem_max_mb = 512, .cpu_percent = 100 };
    if (!cgroup_enter(scope, &lim)) mask |= SB_CGROUP;

    /* no_new_privs and dropping capabilities before seccomp (capset is not on the allowlist) */
    if (!apply_nopriv()) mask |= SB_NOPRIV;
    if (!drop_caps()) mask |= SB_NOCAPS;

    int fs_ok = 0, net_ok = 0;
    if (!apply_landlock(cfg, NULL, NULL, &fs_ok, &net_ok)) { if (fs_ok) mask |= SB_LANDLOCK_FS; if (net_ok) mask |= SB_LANDLOCK_NET; }

    /* seccomp last: once in place, no more folders are opened for Landlock */
    if (!apply_seccomp_extra(cfg->network, NULL, 0, 0, 0)) mask |= SB_SECCOMP;

    fprintf(stderr, "sandbox[%s]: cgroup=%d landlock-fs=%d landlock-net=%d seccomp=%d nopriv=%d nocaps=%d net=%s\n",
            cfg->id, !!(mask & SB_CGROUP), !!(mask & SB_LANDLOCK_FS), !!(mask & SB_LANDLOCK_NET),
            !!(mask & SB_SECCOMP), !!(mask & SB_NOPRIV), !!(mask & SB_NOCAPS), cfg->network ? "yes" : "no");
    return mask;
}

void sandbox_exec_child(int network) {
    static const char *const ro[] = { "/usr/bin", "/usr/sbin", "/usr/share", "/etc", "/run/systemd/resolve", NULL };
    SandboxConfig c = { .id = "exec", .ro_extra = ro, .network = network };
    int fs_ok = 0, net_ok = 0;
    if (apply_landlock(&c, NULL, NULL, &fs_ok, &net_ok)) apply_nopriv();   /* a kernel with no Landlock: the scope still holds */
}

/* ---- a packaged app's companion (sandbox.h) ---- */

#ifdef HAVE_LANDLOCK
/* A rule on an open folder or file: Landlock refuses folder rights on a file. All or nothing for the caller. */
static int ll_any(int rs, int fd, uint64_t allow) {
    struct stat st;
    if (fstat(fd, &st)) return -1;
    if (!S_ISDIR(st.st_mode))
        allow &= LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_TRUNCATE;
    return ll_fd(rs, fd, allow);
}
#endif

#ifdef HAVE_LANDLOCK
#define COMPANION_HOME_RULES 4096    /* past this the rest of the home stays out: less access, never more */

/* D10: the home's visible entries, one rule each, read when the companion starts. A rule on the home itself would reach every
 * hidden folder under it, since a rule covers its whole hierarchy. So the home has no rule at all: no file of it opens unless a
 * visible entry leads there, an entry made later waits for the next start, links are skipped (Landlock judges where they end), and
 * the home is listed only through the descriptor inherited on fd 5. */
static int home_rules(int rs, const char *home, uint64_t rd) {
    DIR *d = opendir(home);
    if (!d) return -1;
    int n = 0, bad = 0;
    for (struct dirent *e; !bad && n < COMPANION_HOME_RULES && (e = readdir(d)); ) {
        if (e->d_name[0] == '.') continue;
        int fd = openat(dirfd(d), e->d_name, O_PATH | O_NOFOLLOW | O_CLOEXEC);
        if (fd < 0) continue;
        struct stat st;
        if (!fstat(fd, &st) && (S_ISDIR(st.st_mode) || S_ISREG(st.st_mode))) { bad = ll_any(rs, fd, rd); n++; }
        close(fd);
    }
    closedir(d);
    return bad;
}
#endif

static int companion_landlock(const SandboxCompanionCfg *cfg) {
#ifdef HAVE_LANDLOCK
    int abi = ll_abi();
    if (abi < 3) { fprintf(stderr, "sandbox-companion: Landlock ABI %d, 3 is needed (truncate): not started\n", abi); return -1; }
    const uint64_t rd = LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR;
    const uint64_t wr = rd | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_MAKE_REG | LANDLOCK_ACCESS_FS_MAKE_DIR |
                        LANDLOCK_ACCESS_FS_REMOVE_FILE | LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_TRUNCATE | LANDLOCK_ACCESS_FS_REFER;
    struct landlock_ruleset_attr attr;
    memset(&attr, 0, sizeof attr);
    attr.handled_access_fs = wr | LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_MAKE_CHAR | LANDLOCK_ACCESS_FS_MAKE_SOCK |
                             LANDLOCK_ACCESS_FS_MAKE_FIFO | LANDLOCK_ACCESS_FS_MAKE_BLOCK | LANDLOCK_ACCESS_FS_MAKE_SYM;
#ifdef LANDLOCK_ACCESS_FS_IOCTL_DEV
    if (abi >= 5) attr.handled_access_fs |= LANDLOCK_ACCESS_FS_IOCTL_DEV;
#endif
#if defined(LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET) && defined(LANDLOCK_SCOPE_SIGNAL)
    if (abi >= 6) attr.scoped = LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET | LANDLOCK_SCOPE_SIGNAL;
#endif
    int rs = ll_create(&attr, sizeof attr);
    if (rs < 0) return -1;
    int bad = home_rules(rs, cfg->home, rd) || ll_any(rs, cfg->downloads_fd, wr) || ll_any(rs, cfg->data_fd, wr) ||
              ll_any(rs, cfg->app_fd, rd) || ll_any(rs, cfg->bin_fd, LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_READ_FILE);
    /* what a name lookup and TLS read; a system without one of them just doesn't have it */
    static const char *const net_ro[] = { "/etc/ssl", "/etc/resolv.conf", "/run/systemd/resolve", NULL };
    for (int i = 0; cfg->network && net_ro[i] && !bad; i++) {
        int fd = open(net_ro[i], O_PATH | O_CLOEXEC);
        if (fd < 0) continue;
        bad = ll_any(rs, fd, rd);
        close(fd);
    }
    if (bad || apply_nopriv() || ll_enforce(rs)) { close(rs); return -1; }
    close(rs);
    return 0;
#else
    (void)cfg;
    return -1;
#endif
}

/* A static Go program's syscalls. fcntl has its own block in the filter. Left out on purpose: socketpair, listen, accept, ioctl, memfd_create, execve, chmod and
 * chown in every form, utimensat, symlink and link, setxattr, kill, ptrace, prctl, mount, unshare, setns, seccomp, bpf. */
static const int allow_companion[] = {
    NR(SYS_read), NR(SYS_write), NR(SYS_readv), NR(SYS_writev), NR(SYS_pread64), NR(SYS_pwrite64),
    NR(SYS_close), NR(SYS_lseek), NR(SYS_fstat), NR(SYS_newfstatat), NR(SYS_statx), NR(SYS_fstatfs), NR(SYS_statfs),
    NR(SYS_openat), NR(SYS_getdents64), NR(SYS_readlinkat), NR(SYS_faccessat), NR(SYS_faccessat2), NR(SYS_flock),
    NR(SYS_dup), NR(SYS_dup3), NR(SYS_pipe2), NR(SYS_ppoll), NR(SYS_pselect6),
    NR(SYS_epoll_create1), NR(SYS_epoll_ctl), NR(SYS_epoll_pwait), NR(SYS_eventfd2),
    NR(SYS_mmap), NR(SYS_munmap), NR(SYS_mremap), NR(SYS_mprotect), NR(SYS_madvise), NR(SYS_brk),
    NR(SYS_rt_sigaction), NR(SYS_rt_sigprocmask), NR(SYS_rt_sigreturn), NR(SYS_rt_sigtimedwait), NR(SYS_sigaltstack),
    NR(SYS_nanosleep), NR(SYS_clock_nanosleep), NR(SYS_clock_gettime), NR(SYS_clock_getres), NR(SYS_gettimeofday),
    NR(SYS_getpid), NR(SYS_gettid), NR(SYS_getppid), NR(SYS_getuid), NR(SYS_geteuid), NR(SYS_getgid), NR(SYS_getegid),
    NR(SYS_getrandom), NR(SYS_getrusage), NR(SYS_sysinfo), NR(SYS_uname), NR(SYS_sched_getaffinity), NR(SYS_sched_yield),
    NR(SYS_futex), NR(SYS_set_robust_list), NR(SYS_get_robust_list), NR(SYS_set_tid_address), NR(SYS_rseq),
    NR(SYS_exit), NR(SYS_exit_group), NR(SYS_restart_syscall),
    NR(SYS_ftruncate), NR(SYS_truncate), NR(SYS_fallocate), NR(SYS_fsync), NR(SYS_fdatasync), NR(SYS_mkdirat), NR(SYS_unlinkat),
    NR(SYS_renameat2), NR(SYS_renameat), NR(SYS_getcwd), NR(SYS_umask), NR(SYS_sendfile), NR(SYS_splice), NR(SYS_copy_file_range),
#ifdef SYS_fadvise64
    NR(SYS_fadvise64),
#endif
    NR(SYS_recvmsg), NR(SYS_sendmsg), NR(SYS_recvmmsg), NR(SYS_sendmmsg), NR(SYS_recvfrom), NR(SYS_sendto), NR(SYS_shutdown),
    NR(SYS_getsockopt), NR(SYS_setsockopt), NR(SYS_getsockname), NR(SYS_getpeername), NR(SYS_bind), NR(SYS_connect),
#ifdef SYS_arch_prctl
    NR(SYS_arch_prctl),
#endif
#ifdef SYS_stat
    NR(SYS_stat), NR(SYS_lstat), NR(SYS_access), NR(SYS_readlink), NR(SYS_open), NR(SYS_getdents), NR(SYS_dup2), NR(SYS_pipe), NR(SYS_poll),
    NR(SYS_epoll_create), NR(SYS_epoll_wait), NR(SYS_eventfd), NR(SYS_getrlimit), NR(SYS_mkdir), NR(SYS_unlink), NR(SYS_rmdir), NR(SYS_rename),
#endif
};

/* Each block: a jeq on the number that skips the whole block, or its answer falls through to the wrong syscall. Every
 * forbidden thing below is tried from inside by tests/companion_e2e.sh. */
static int companion_filter(struct sock_filter *f, int cap, const SandboxCompanionCfg *cfg, unsigned self) {
    int n = 0;
#define EMIT(stmt) do { if (n < cap) f[n] = (struct sock_filter)stmt; n++; } while (0)
#define LD_NR() EMIT(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)))
#define LD_ARG(i) EMIT(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, args[i])))
#define RET_ERR(e) EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | ((e) & SECCOMP_RET_DATA)))
#define RET_OK() EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW))
    EMIT(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, arch)));
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SB_AUDIT_ARCH, 1, 0));
    EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS));
    LD_NR();
    /* socket: [0]jeq nr [1]ld domain [2]jeq inet [3]jeq inet6 [4]jeq netlink [5]ld protocol [6]jeq route [7]EACCES [8]ALLOW */
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_socket), 0, 8));
    LD_ARG(0);
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AF_INET, cfg->network ? 5 : 4, 0));
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AF_INET6, cfg->network ? 4 : 3, 0));
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AF_NETLINK, 0, 2));
    LD_ARG(2);
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, 0 /* NETLINK_ROUTE */, cfg->network ? 1 : 0, 0));
    RET_ERR(EACCES);
    RET_OK();
    LD_NR();
    /* the one exec: this descriptor, by descriptor. Landlock decides what it may be */
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_execveat), 0, 6));
    LD_ARG(0);
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)cfg->bin_fd, 0, 2));
    LD_ARG(4);
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AT_EMPTY_PATH, 1, 0));
    RET_ERR(EPERM);
    RET_OK();
    LD_NR();
    /* fcntl: what the Go runtime uses. F_SETOWN and its kin, F_SETSIG, F_SETLEASE, F_NOTIFY and O_ASYNC would have the kernel send signals for it.
     * [0]jeq nr [1]ld cmd [2..5]jeq allowed [6]jeq setfl [7]ld flags [8]jset async [9]ALLOW [10]EPERM */
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_fcntl), 0, 10));
    LD_ARG(1);
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, F_GETFD, 6, 0));
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, F_SETFD, 5, 0));
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, F_GETFL, 4, 0));
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, F_DUPFD_CLOEXEC, 3, 0));
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, F_SETFL, 0, 3));
    LD_ARG(2);
    EMIT(BPF_JUMP(BPF_JMP | BPF_JSET | BPF_K, O_ASYNC, 1, 0));
    RET_OK();
    RET_ERR(EPERM);
    LD_NR();
    /* threads only */
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_clone), 0, 4));
    LD_ARG(0);
    EMIT(BPF_JUMP(BPF_JMP | BPF_JSET | BPF_K, (unsigned)CLONE_THREAD, 1, 0));
    RET_ERR(EPERM);
    RET_OK();
    LD_NR();
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_clone3), 0, 1));
    RET_ERR(ENOSYS);
    /* a signal to itself; a limit on itself */
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_tgkill), 0, 4));
    LD_ARG(0);
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, self, 1, 0));
    RET_ERR(EPERM);
    RET_OK();
    LD_NR();
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_prlimit64), 0, 5));
    LD_ARG(0);
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, 0, 2, 0));
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, self, 1, 0));
    RET_ERR(EPERM);
    RET_OK();
    LD_NR();
    for (size_t i = 0; i < sizeof allow_companion / sizeof allow_companion[0]; i++) {
        EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)allow_companion[i], 0, 1));
        RET_OK();
    }
    RET_ERR(EPERM);
#undef RET_OK
#undef RET_ERR
#undef LD_ARG
#undef LD_NR
#undef EMIT
    return n;
}

int sandbox_exec_companion(const SandboxCompanionCfg *cfg) {
    if (!SB_AUDIT_ARCH || !cfg->home || cfg->home[0] != '/' || !cfg->home[1] || cfg->downloads_fd < 0 || cfg->data_fd < 0 || cfg->app_fd < 0 || cfg->bin_fd < 0) return -1;
    if (apply_nopriv() || drop_caps()) return -1;
    if (companion_landlock(cfg)) return -1;
    static struct sock_filter filt[512];
    int n = companion_filter(filt, (int)(sizeof filt / sizeof filt[0]), cfg, (unsigned)getpid());
    if (n > (int)(sizeof filt / sizeof filt[0])) return -1;
    struct sock_fprog prog = { .len = (unsigned short)n, .filter = filt };
    if (syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, SECCOMP_FILTER_FLAG_TSYNC, &prog)) return -1;
    return 0;
}

#if defined(__SANITIZE_ADDRESS__)
#define SB_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define SB_ASAN 1
#endif
#endif
#define SB_DATA_SLACK_MB 256
static void helper_data_limit(long mb) {
#ifdef SB_ASAN
    (void)mb;
#else
    struct rlimit cur;
    rlim_t want = (rlim_t)(mb + SB_DATA_SLACK_MB) << 20;
    if (getrlimit(RLIMIT_DATA, &cur)) return;
    if (cur.rlim_cur != RLIM_INFINITY && cur.rlim_cur <= want) return;
    struct rlimit nl = { want, cur.rlim_max != RLIM_INFINITY && cur.rlim_max < want ? cur.rlim_max : want };
    if (setrlimit(RLIMIT_DATA, &nl)) fprintf(stderr, "sandbox-helper: RLIMIT_DATA: %s\n", strerror(errno));
#endif
}

int sandbox_apply_helper(const SandboxHelperCfg *cfg) {
    int mask = 0;
    if (cfg->name) {
        char scope[96];
        snprintf(scope, sizeof scope, "%.80s.scope", cfg->name);
        CgroupLimits lim = { .mem_high_mb = cfg->mem_max_mb ? cfg->mem_max_mb * 3 / 4 : 0, .mem_max_mb = cfg->mem_max_mb, .cpu_percent = 0 };
        if (!cgroup_enter(scope, &lim)) mask |= SB_CGROUP;
    }
    /* no cgroup (outside a session, or lord-sessiond refused the scope): the cap as RLIMIT_DATA instead, a fallback against
     * a runaway parse. Its own slack (the limit counts thread stacks and other private writable mappings the cgroup's
     * resident count doesn't); never raised, and not under AddressSanitizer, whose shadow memory counts too */
    if (!(mask & SB_CGROUP) && cfg->mem_max_mb > 0) helper_data_limit(cfg->mem_max_mb);
    if (!apply_nopriv()) mask |= SB_NOPRIV;
    if (!drop_caps()) mask |= SB_NOCAPS;
    /* no network; read-only access to the declared folders, plus the folders that arrive as fds */
    SandboxConfig ro = { .id = cfg->name ? cfg->name : "helper", .pkg_dir = NULL, .data_dir = NULL,
                         .runtime_dir = NULL, .ro_extra = cfg->ro_paths, .dev_files = cfg->dev_files,
                         .list_dirs = cfg->list_dirs, .network = cfg->network ? 1 : 0 };
    int fs_ok = 0, net_ok = 0;
    if (!apply_landlock(&ro, cfg->ro_dir_fds, cfg->rw_dir_fds, &fs_ok, &net_ok)) { if (fs_ok) mask |= SB_LANDLOCK_FS; if (net_ok) mask |= SB_LANDLOCK_NET; }
    if (apply_seccomp_extra(cfg->network ? 1 : 0, cfg->extra_syscalls, cfg->allow_ioctl_classes, 1, cfg->trap_denied ? 1 : 0)) {
        /* fails closed: a helper decoding foreign data doesn't run without seccomp */
        fprintf(stderr, "sandbox-helper[%s]: no seccomp; the helper exits\n", ro.id);
        _exit(70);
    }
    mask |= SB_SECCOMP;
    /* in one write: stdio cuts a line of an unbuffered stderr at 128 bytes, and lord-server's own lines (the same pipe)
     * got into the middle of this one */
    char line[512];
    int n = snprintf(line, sizeof line, "sandbox-helper[%s]: cgroup=%d landlock-fs=%d seccomp=1(tsync) nopriv=%d nocaps=%d (%s, no exec, threads only)\n",
                     ro.id, !!(mask & SB_CGROUP), !!(mask & SB_LANDLOCK_FS), !!(mask & SB_NOPRIV), !!(mask & SB_NOCAPS),
                     cfg->network ? "internet sockets only, no unix or netlink" : "no network or new sockets");
    if (n > 0 && write(2, line, (size_t)n < sizeof line ? (size_t)n : sizeof line - 1) < 0) { /* no log */ }
    return mask;
}

/* ---- a file-system tool that parses the volume it changes (sandbox.h, Disks' resize and rename) ---- */

#include <grp.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <linux/fs.h>
#include <linux/hdreg.h>
#include <linux/fd.h>

#ifndef BLKGETSIZE64
#define BLKGETSIZE64 _IOR(0x12, 114, size_t)
#endif

/* The tool's syscalls (strace of ntfsresize --info/--no-action/-s, e2fsck -f -p/-n, resize2fs -P/<size>, e2label,
 * ntfslabel, fatlabel, exfatlabel). ioctl, fcntl, prctl, prlimit64, tgkill, clone and execveat have blocks of their
 * own. Left out on purpose: every socket call, ptrace, mount, unshare, setns, any process creation, chmod/chown,
 * ftruncate/truncate, rename, unlink, mkdir, link, symlink, kill, setxattr, memfd_create, bpf, keyctl. */
static const int allow_fstool[] = {
    NR(SYS_read), NR(SYS_write), NR(SYS_readv), NR(SYS_writev), NR(SYS_pread64), NR(SYS_pwrite64),
    NR(SYS_preadv), NR(SYS_pwritev),
    NR(SYS_close), NR(SYS_lseek), NR(SYS_fstat), NR(SYS_newfstatat), NR(SYS_statx), NR(SYS_fstatfs), NR(SYS_statfs),
    NR(SYS_openat), NR(SYS_getdents64), NR(SYS_readlinkat), NR(SYS_faccessat), NR(SYS_faccessat2), NR(SYS_flock),
    NR(SYS_dup), NR(SYS_dup3), NR(SYS_getcwd),
    NR(SYS_mmap), NR(SYS_munmap), NR(SYS_mremap), NR(SYS_mprotect), NR(SYS_madvise), NR(SYS_brk),
    NR(SYS_rt_sigaction), NR(SYS_rt_sigprocmask), NR(SYS_rt_sigreturn), NR(SYS_sigaltstack),
    NR(SYS_nanosleep), NR(SYS_clock_nanosleep), NR(SYS_clock_gettime), NR(SYS_clock_getres), NR(SYS_gettimeofday),
    NR(SYS_getpid), NR(SYS_gettid), NR(SYS_getppid), NR(SYS_getuid), NR(SYS_geteuid), NR(SYS_getgid), NR(SYS_getegid),
    NR(SYS_getgroups), NR(SYS_getresuid), NR(SYS_getresgid),
    NR(SYS_getrandom), NR(SYS_getrusage), NR(SYS_sysinfo), NR(SYS_uname), NR(SYS_sched_getaffinity), NR(SYS_sched_yield),
    NR(SYS_futex), NR(SYS_set_robust_list), NR(SYS_get_robust_list), NR(SYS_set_tid_address), NR(SYS_rseq),
    NR(SYS_exit), NR(SYS_exit_group), NR(SYS_restart_syscall),
    NR(SYS_fsync), NR(SYS_fdatasync), NR(SYS_sync), NR(SYS_syncfs), NR(SYS_sync_file_range), NR(SYS_fallocate),
#ifdef SYS_fadvise64
    NR(SYS_fadvise64),
#endif
#ifdef SYS_arch_prctl
    NR(SYS_arch_prctl),
#endif
#ifdef SYS_stat
    NR(SYS_stat), NR(SYS_lstat), NR(SYS_access), NR(SYS_readlink), NR(SYS_open), NR(SYS_getdents), NR(SYS_dup2),
    NR(SYS_getrlimit), NR(SYS_time),
#endif
};

/* The block-device questions the tools ask, and BLKBSZSET (ntfsresize sets the soft block size of the device it
 * holds). Nothing that discards, re-reads the table, changes read-only or reaches a driver. */
static const unsigned long fstool_ioctls[] = {
    BLKGETSIZE64, BLKGETSIZE, BLKSSZGET, BLKPBSZGET, BLKBSZGET, BLKBSZSET, BLKROGET, BLKIOMIN, BLKIOOPT,
    BLKALIGNOFF, BLKDISCARDZEROES, HDIO_GETGEO, FDGETPRM, TCGETS, TIOCGWINSZ,
};

static const int fstool_makes[] = {
    NR(SYS_mkdirat),
#ifdef SYS_mkdir
    NR(SYS_mkdir),
#endif
};
static const int fstool_noops[] = {
    NR(SYS_fchmod), NR(SYS_fchmodat), NR(SYS_fchown), NR(SYS_fchownat), NR(SYS_utimensat),
#ifdef SYS_fchmodat2
    NR(SYS_fchmodat2),
#endif
#ifdef SYS_chmod
    NR(SYS_chmod), NR(SYS_chown), NR(SYS_lchown), NR(SYS_utime), NR(SYS_utimes), NR(SYS_futimesat),
#endif
};

static int fstool_filter(struct sock_filter *f, int cap, int bin_fd, unsigned self, int out) {
    int n = 0;
#define EMIT(stmt) do { if (n < cap) f[n] = (struct sock_filter)stmt; n++; } while (0)
#define LD_NR() EMIT(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)))
#define LD_ARG(i) EMIT(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, args[i])))
#define RET_ERR(e) EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | ((e) & SECCOMP_RET_DATA)))
#define RET_OK() EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW))
    EMIT(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, arch)));
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SB_AUDIT_ARCH, 1, 0));
    EMIT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS));
    LD_NR();
    /* the one exec: the program root opened, by descriptor. Landlock lets nothing else run */
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_execveat), 0, 6));
    LD_ARG(0);
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)bin_fd, 0, 2));
    LD_ARG(4);
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AT_EMPTY_PATH, 1, 0));
    RET_ERR(EPERM);
    RET_OK();
    LD_NR();
    /* ioctl: only the numbers above. [0]jeq nr [1]ld cmd [2..k+1]jeq each → ALLOW [k+2]EPERM [k+3]ALLOW */
    {
        unsigned k = (unsigned)(sizeof fstool_ioctls / sizeof fstool_ioctls[0]);
        EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_ioctl), 0, k + 3));
        LD_ARG(1);
        for (unsigned i = 0; i < k; i++) EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)fstool_ioctls[i], k - i, 0));
        RET_ERR(EPERM);
        RET_OK();
    }
    LD_NR();
    /* fcntl: duplicating, flags without O_ASYNC, and record locks (ntfsresize locks the device). No F_SETOWN,
     * F_SETSIG, F_SETLEASE or F_NOTIFY. */
    {
        static const unsigned cmds[] = { F_GETFD, F_SETFD, F_GETFL, F_DUPFD, F_DUPFD_CLOEXEC, F_GETLK, F_SETLK, F_SETLKW,
                                         36 /* F_OFD_GETLK */, 37 /* F_OFD_SETLK */, 38 /* F_OFD_SETLKW */ };
        unsigned k = (unsigned)(sizeof cmds / sizeof cmds[0]);
        /* [0]jeq nr [1]ld cmd [2..k+1]jeq → ALLOW(k+5) [k+2]jeq setfl [k+3]ld flags [k+4]jset async [k+5]ALLOW [k+6]EPERM */
        EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_fcntl), 0, k + 6));
        LD_ARG(1);
        for (unsigned i = 0; i < k; i++) EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, cmds[i], k - i + 2, 0));
        EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, F_SETFL, 0, 3));
        LD_ARG(2);
        EMIT(BPF_JUMP(BPF_JMP | BPF_JSET | BPF_K, O_ASYNC, 1, 0));
        RET_OK();
        RET_ERR(EPERM);
    }
    LD_NR();
    /* prctl: e2fsprogs asks PR_GET_DUMPABLE (its safe getenv); nothing else */
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_prctl), 0, 4));
    LD_ARG(0);
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, PR_GET_DUMPABLE, 1, 0));
    RET_ERR(EPERM);
    RET_OK();
    LD_NR();
    /* threads only */
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_clone), 0, 4));
    LD_ARG(0);
    EMIT(BPF_JUMP(BPF_JMP | BPF_JSET | BPF_K, (unsigned)CLONE_THREAD, 1, 0));
    RET_ERR(EPERM);
    RET_OK();
    LD_NR();
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_clone3), 0, 1));
    RET_ERR(ENOSYS);
    /* a signal to itself (abort); a limit of itself */
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_tgkill), 0, 4));
    LD_ARG(0);
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, self, 1, 0));
    RET_ERR(EPERM);
    RET_OK();
    LD_NR();
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NR(SYS_prlimit64), 0, 5));
    LD_ARG(0);
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, 0, 2, 0));
    EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, self, 1, 0));
    RET_ERR(EPERM);
    RET_OK();
    LD_NR();
    /* nothing with a setuid or setgid bit: umask has no say in those, and the ones that change permissions are below */
    static const struct { int nr, arg; } modes[] = { { NR(SYS_openat), 3 },
#ifdef SYS_open
                                                     { NR(SYS_open), 2 },
#endif
    };
    for (size_t i = 0; out && i < sizeof modes / sizeof modes[0]; i++) {
        EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)modes[i].nr, 0, 4));
        LD_ARG(modes[i].arg);
        EMIT(BPF_JUMP(BPF_JMP | BPF_JSET | BPF_K, S_ISUID | S_ISGID, 0, 1));
        RET_ERR(EPERM);
        LD_NR();
    }
    for (size_t i = 0; out && i < sizeof fstool_makes / sizeof fstool_makes[0]; i++) {
        EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)fstool_makes[i], 0, 1));
        RET_OK();
    }
    for (size_t i = 0; out && i < sizeof fstool_noops / sizeof fstool_noops[0]; i++) {
        EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)fstool_noops[i], 0, 1));
        RET_ERR(0);
    }
    for (size_t i = 0; i < sizeof allow_fstool / sizeof allow_fstool[0]; i++) {
        EMIT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)allow_fstool[i], 0, 1));
        RET_OK();
    }
    RET_ERR(EPERM);
#undef RET_OK
#undef RET_ERR
#undef LD_ARG
#undef LD_NR
#undef EMIT
    return n;
}

#if defined(__x86_64__)
#define FSTOOL_INTERP "/lib64/ld-linux-x86-64.so.2"
#elif defined(__aarch64__)
#define FSTOOL_INTERP "/lib/ld-linux-aarch64.so.1"
#else
#define FSTOOL_INTERP ""
#endif

static int fstool_landlock(const SandboxFsToolCfg *cfg) {
#ifdef HAVE_LANDLOCK
    int abi = ll_abi();
    if (abi < 1) { fprintf(stderr, "sandbox-fstool: no Landlock: not started\n"); return -1; }
    const uint64_t rd = LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR;
    struct landlock_ruleset_attr attr;
    memset(&attr, 0, sizeof attr);
    attr.handled_access_fs = LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_READ_FILE |
                             LANDLOCK_ACCESS_FS_READ_DIR | LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_REMOVE_FILE |
                             LANDLOCK_ACCESS_FS_MAKE_CHAR | LANDLOCK_ACCESS_FS_MAKE_DIR | LANDLOCK_ACCESS_FS_MAKE_REG |
                             LANDLOCK_ACCESS_FS_MAKE_SOCK | LANDLOCK_ACCESS_FS_MAKE_FIFO | LANDLOCK_ACCESS_FS_MAKE_BLOCK |
                             LANDLOCK_ACCESS_FS_MAKE_SYM;
    uint64_t dev_rw = LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE;
#ifdef LANDLOCK_ACCESS_FS_REFER
    if (abi >= 2) attr.handled_access_fs |= LANDLOCK_ACCESS_FS_REFER;
#endif
#ifdef LANDLOCK_ACCESS_FS_TRUNCATE
    if (abi >= 3) attr.handled_access_fs |= LANDLOCK_ACCESS_FS_TRUNCATE;
#endif
#ifdef LANDLOCK_ACCESS_FS_IOCTL_DEV
    if (abi >= 5) { attr.handled_access_fs |= LANDLOCK_ACCESS_FS_IOCTL_DEV; dev_rw |= LANDLOCK_ACCESS_FS_IOCTL_DEV; }
#endif
#ifdef LANDLOCK_ACCESS_NET_CONNECT_TCP
    if (abi >= 4) attr.handled_access_net = LANDLOCK_ACCESS_NET_BIND_TCP | LANDLOCK_ACCESS_NET_CONNECT_TCP;
#endif
#if defined(LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET) && defined(LANDLOCK_SCOPE_SIGNAL)
    if (abi >= 6) attr.scoped = LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET | LANDLOCK_SCOPE_SIGNAL;
#endif
    size_t asz = sizeof attr;
    /* older ABIs don't know the later fields: give the kernel only what it understands */
#if defined(LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET)
    if (abi < 6) asz = offsetof(struct landlock_ruleset_attr, scoped);
#endif
#ifdef LANDLOCK_ACCESS_NET_CONNECT_TCP
    if (abi < 4) asz = offsetof(struct landlock_ruleset_attr, handled_access_net);
#endif
    uint64_t out_rw = LANDLOCK_ACCESS_FS_MAKE_DIR | LANDLOCK_ACCESS_FS_MAKE_REG | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_READ_DIR;
#ifdef LANDLOCK_ACCESS_FS_TRUNCATE
    out_rw |= LANDLOCK_ACCESS_FS_TRUNCATE;
#endif
    if (cfg->out_uid > 0) {
        if (abi < 3) { fprintf(stderr, "sandbox-fstool: this Landlock doesn't cover truncating: not started\n"); return -1; }
        dev_rw &= ~(uint64_t)LANDLOCK_ACCESS_FS_WRITE_FILE;
    }
    int rs = ll_create(&attr, asz);
    if (rs < 0) return -1;
    int bad = 0;
    /* libraries, locale and messages; the loader's configuration and e2fsprogs' own; the kernel's sizes */
    static const char *const ro[] = { "/usr", "/etc", "/sys", "/proc/swaps", NULL };
    for (int i = 0; ro[i] && !bad; i++) if (!access(ro[i], F_OK)) bad = ll_path(rs, ro[i], rd);
    /* /proc/self is this process's own folder (the pid stays across exec): /proc/self/fd/3 and mounts */
    if (!bad) {
        char self[32];
        snprintf(self, sizeof self, "/proc/%d", (int)getpid());
        bad = ll_path(rs, self, rd);
    }
    /* the program and its loader may run (Landlock checks the interpreter's open too); nothing else */
    if (!bad) bad = ll_fd(rs, cfg->bin_fd, LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_READ_FILE);
    if (!bad && FSTOOL_INTERP[0]) bad = ll_path(rs, FSTOOL_INTERP, LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_READ_FILE);
    /* read and write: the one partition the action validated; and /dev/null (e2fsck opens it to make sure 0-2 exist) */
    if (!bad) bad = ll_fd(rs, cfg->dev_fd, dev_rw);
    if (!bad && cfg->out_uid > 0) bad = ll_fd(rs, cfg->out_fd, out_rw);
    if (!bad) bad = ll_path(rs, "/dev/null", LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE);
    if (bad || ll_enforce(rs)) { close(rs); return -1; }
    close(rs);
    return 0;
#else
    (void)cfg;
    return -1;
#endif
}

int sandbox_exec_fs_tool(const SandboxFsToolCfg *cfg, char *const argv[]) {
    if (!SB_AUDIT_ARCH || !cfg || cfg->bin_fd < 0 || cfg->dev_fd < 0 || !cfg->disk_gid || !argv || !argv[0]) return -1;
    /* fd 3 must be the partition dev_fd names */
    struct stat a, b;
    if (fstat(3, &a) || fstat(cfg->dev_fd, &b) || !S_ISBLK(a.st_mode) || !S_ISBLK(b.st_mode) || a.st_rdev != b.st_rdev) return -1;
    struct rlimit zero = { 0, 0 };
    setrlimit(RLIMIT_CORE, &zero);
    /* while still root: the bounding set and the ambient set go; then root itself goes */
    for (int c = 0; c <= 63; c++) prctl(PR_CAPBSET_DROP, c, 0, 0, 0);
    prctl(PR_CAP_AMBIENT, PR_CAP_AMBIENT_CLEAR_ALL, 0, 0, 0);
    gid_t g = cfg->disk_gid;
    const uid_t to = cfg->out_uid > 0 ? cfg->out_uid : 65534;
    if (setgroups(1, &g) || setresgid(g, g, g) || setresuid(to, to, to)) return -1;
    uid_t ru, eu, su;
    if (getresuid(&ru, &eu, &su) || ru != to || eu != to || su != to) return -1;
    if (cfg->out_uid > 0 && (prctl(PR_SET_PDEATHSIG, SIGKILL, 0, 0, 0) || getppid() != cfg->parent)) return -1;
    if (apply_nopriv() || drop_caps()) return -1;
    /* every capability really gone (setresuid to non-root clears them; checked, not assumed) */
    struct __user_cap_header_struct hdr = { 0x20080522, 0 };
    struct __user_cap_data_struct data[2];
    if (syscall(SYS_capget, &hdr, data) || data[0].effective || data[0].permitted || data[0].inheritable ||
        data[1].effective || data[1].permitted || data[1].inheritable) return -1;
    if (prctl(PR_CAPBSET_READ, CAP_SYS_ADMIN, 0, 0, 0) != 0) return -1;
    if (fstool_landlock(cfg)) return -1;
    static struct sock_filter filt[512];
    int n = fstool_filter(filt, (int)(sizeof filt / sizeof filt[0]), cfg->bin_fd, (unsigned)getpid(), cfg->out_uid > 0);
    if (n > (int)(sizeof filt / sizeof filt[0])) return -1;
    struct sock_fprog prog = { .len = (unsigned short)n, .filter = filt };
    if (syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, SECCOMP_FILTER_FLAG_TSYNC, &prog)) return -1;
    static char *const env[] = { "PATH=/usr/sbin:/usr/bin", "LANG=C", "LC_ALL=C", NULL };
    syscall(SYS_execveat, cfg->bin_fd, "", argv, env, AT_EMPTY_PATH);
    return -1;
}
