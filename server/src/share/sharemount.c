/* sharemount.c — lord-sharemount: brings the shared folders into folder sharing's service (GitHub #528,
 * docs/FOLDER-SHARING.md section 5.1; the exception is in AGENTS.md, "Folder sharing").
 *
 *   lord-sharemount up      mounts each folder of /etc/lordos/fileshare/shares under /run/lordos-fileshare/s/<n>
 *   lord-sharemount down    takes those mounts off
 *
 * Root, libc only, started by lordos-fileshare.service's "+" lines and by nothing else. It runs no program and opens no
 * socket to anyone. Each folder is opened as its owner without following a link and checked (shfolder.c); what is mounted
 * is that descriptor, not recursively, with an id map that turns the owner into lordos-share and nobody else into
 * anybody: nosuid, nodev, noexec, private, and read only when nobody may write.
 *
 * The mount namespace: systemd gives a unit's "+" lines a namespace of their own too, where a mount would vanish with the
 * process. So, before reading anything, it enters PID 1's, where the service's own namespace is copied from. From there
 * on every name (the list, the homes, the folders) is looked up, checked, opened and mounted in that one namespace. */
#include "shconf.h"
#include "shfile.h"
#include "shfolder.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/mount.h>
#include <linux/nsfs.h>
#include <pwd.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

/* <sys/mount.h> and <linux/mount.h> don't go together in every glibc */
extern int umount2(const char *target, int flags);
#define LSM_DETACH   2                          /* MNT_DETACH */
#define LSM_NOFOLLOW 8                          /* UMOUNT_NOFOLLOW */
#define LSM_PRIVATE  (1 << 18)                  /* MS_PRIVATE */

/* tests (tests/fileshare_mount_e2e.sh) run it in a user namespace of their own, with their folders: only then */
#ifdef SHAREMOUNT_TEST
static const char *env(const char *n, const char *d) { const char *v = getenv(n); return v && *v ? v : d; }
#define P_SHARES env("SM_SHARES", SH_SHARES)
#define P_PENDING env("SM_PENDING", SH_PENDING)
#define P_RUN    env("SM_RUN", SH_RUN)
#define P_NS     env("SM_NS", "/proc/1/ns/mnt")
#else
#define P_SHARES SH_SHARES
#define P_PENDING SH_PENDING
#define P_RUN    SH_RUN
#define P_NS     "/proc/1/ns/mnt"
#endif

#define SAY(...) fprintf(stderr, "lord-sharemount: " __VA_ARGS__)

static int enter_host(void) {
    int fd = open(P_NS, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    int r = ioctl(fd, NS_GET_NSTYPE) == CLONE_NEWNS && !setns(fd, CLONE_NEWNS) ? 0 : -1;
    close(fd);
    return r;
}

/* /run/lordos-fileshare (systemd made it: root's) and s in it, which only lordos-share may enter: through a mount, a
 * folder is reachable without passing by its home, so everybody else must stop here. The descriptor of s, or -1 */
static int mounts_dir(gid_t gid) {
    struct stat st;
    int run = open(P_RUN, O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC), s = -1;
    if (run < 0) return -1;
    if (!fstat(run, &st) && st.st_uid == geteuid() && !(st.st_mode & 022)) {
        if (mkdirat(run, "s", 0700) && errno != EEXIST) { close(run); return -1; }
        s = openat(run, "s", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (s >= 0 && (fstat(s, &st) || st.st_uid != geteuid() || fchown(s, (uid_t)-1, gid) || fchmod(s, 0750))) { close(s); s = -1; }
    }
    close(run);
    return s;
}

/* whatever is mounted at s/<n>, as many times as it is */
static int take_off(int n) {
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s/s/%d", P_RUN, n);
    int left = 0;
    for (int i = 0; i < 16; i++) {
        if (!umount2(p, LSM_NOFOLLOW)) continue;
        if (errno == EBUSY) { if (!umount2(p, LSM_NOFOLLOW | LSM_DETACH)) continue; left = 1; }
        break;
    }
    /* never anything but an empty folder: a folder with something in it may be somebody's, and stays */
    if (!left && rmdir(p) && errno != ENOENT) left = 1;
    return left;
}

static int down(void) {
    char p[PATH_MAX];
    struct stat st;
    snprintf(p, sizeof p, "%s/s", P_RUN);
    if (lstat(p, &st)) return 0;
    if (!S_ISDIR(st.st_mode) || st.st_uid != geteuid()) return 1;
    int left = 0;
    for (int n = 1; n <= SH_MAX; n++) if (take_off(n)) { SAY("%d is still mounted\n", n); left = 1; }
    if (!left) rmdir(p);
    return left;
}

static int write_map(pid_t p, const char *what, unsigned from, unsigned to) {
    char path[48], line[48];
    snprintf(path, sizeof path, "/proc/%d/%s", (int)p, what);
    int n = snprintf(line, sizeof line, "%u %u 1\n", from, to), fd = open(path, O_WRONLY | O_CLOEXEC);
    int ok = fd >= 0 && write(fd, line, (size_t)n) == n;
    if (fd >= 0) close(fd);
    return ok ? 0 : -1;
}

/* a user namespace whose only use is to carry the id map: uid (gid) on the disk ↔ to_uid (to_gid) through the mount */
static int id_map(uid_t uid, gid_t gid, uid_t to_uid, gid_t to_gid) {
    int up[2], dn[2], fd = -1;
    char b = 0;
    if (pipe2(up, O_CLOEXEC)) return -1;
    if (pipe2(dn, O_CLOEXEC)) { close(up[0]); close(up[1]); return -1; }
    pid_t p = fork();
    if (!p) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        close(dn[1]);
        b = unshare(CLONE_NEWUSER) ? 'n' : 'y';
        if (write(up[1], &b, 1) == 1 && read(dn[0], &b, 1) < 0) _exit(1);
        _exit(0);
    }
    close(up[1]);
    close(dn[0]);
    if (p > 0) {
        char ns[48];
        snprintf(ns, sizeof ns, "/proc/%d/ns/user", (int)p);
        if (read(up[0], &b, 1) == 1 && b == 'y' && !write_map(p, "uid_map", uid, to_uid) && !write_map(p, "gid_map", gid, to_gid))
            fd = open(ns, O_RDONLY | O_CLOEXEC);
    }
    close(up[0]);
    close(dn[1]);
    if (p > 0) while (waitpid(p, NULL, 0) < 0 && errno == EINTR) {}
    return fd;
}

static int anyone_writes(const ShShare *s) {
    int w = s->rw;
    for (int i = 0; i < s->npeople; i++) w |= s->people[i].rw;
    return w && !s->guests;
}

static ShFolder mount_one(int dir, const ShShare *s, const struct passwd *to) {
    struct passwd *pw = getpwnam(s->user);
    if (!pw || pw->pw_uid != s->uid || !pw->pw_dir) return SHF_OWNER;
    uid_t uid = pw->pw_uid;
    gid_t gid = pw->pw_gid;
    char home[PATH_MAX], n[8];
    if (snprintf(home, sizeof home, "%s", pw->pw_dir) >= (int)sizeof home) return SHF_HOME;
    int src;
    uint64_t ino;
    ShFolder r = shf_open(s->path, home, s->user, uid, gid, &src, &ino);
    if (r != SHF_OK) return r;
    if (ino != s->ino) { close(src); return SHF_MOVED; }
    /* without AT_RECURSIVE: a disk mounted inside is an empty folder here */
    int t = (int)syscall(SYS_open_tree, src, "", OPEN_TREE_CLONE | OPEN_TREE_CLOEXEC | AT_EMPTY_PATH);
    close(src);
    int ns = t >= 0 ? id_map(uid, gid, to->pw_uid, to->pw_gid) : -1, at = -1;
    r = SHF_FAILED;
    if (ns >= 0) {
        struct mount_attr a = {
            .attr_set = MOUNT_ATTR_IDMAP | MOUNT_ATTR_NOSUID | MOUNT_ATTR_NODEV | MOUNT_ATTR_NOEXEC | (anyone_writes(s) ? 0 : MOUNT_ATTR_RDONLY),
            .propagation = LSM_PRIVATE,         /* the clone would otherwise receive what is mounted later in the folder */
            .userns_fd = (uint64_t)ns,
        };
        snprintf(n, sizeof n, "%d", s->n);
        if (syscall(SYS_mount_setattr, t, "", AT_EMPTY_PATH, &a, sizeof a)) r = errno == EINVAL ? SHF_FS : SHF_FAILED;
        else if (!mkdirat(dir, n, 0700) || errno == EEXIST) {
            at = openat(dir, n, O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            if (at >= 0 && !syscall(SYS_move_mount, t, "", at, "", MOVE_MOUNT_F_EMPTY_PATH | MOVE_MOUNT_T_EMPTY_PATH)) r = SHF_OK;
            else unlinkat(dir, n, AT_REMOVEDIR);
        }
    }
    if (at >= 0) close(at);
    if (ns >= 0) close(ns);
    if (t >= 0) close(t);
    return r;
}

static int up(void) {
    static ShList l;
    struct stat st;
    /* a change of the shares is halfway (fileshare_admin.c): the unit's condition was already asked when it began */
    if (!lstat(P_PENDING, &st) || errno != ENOENT) { SAY("a change is halfway: not now\n"); return 1; }
    struct passwd *pw = getpwnam(SH_USER), to;
    if (!pw || !pw->pw_uid || !pw->pw_gid) { SAY("there is no account " SH_USER "\n"); return 1; }
    to = *pw;                                   /* only its numbers are used: getpwnam's memory is reused below */
    if (shfile_load(P_SHARES, &l)) { SAY("%s is not a list this can trust\n", P_SHARES); return 1; }
    int dir = mounts_dir(to.pw_gid);
    if (dir < 0) { SAY("%s: %s\n", P_RUN, strerror(errno)); return 1; }
    /* a share that can't be brought in is skipped: the others go on, and Settings shows which and why */
    for (int i = 0; i < l.count; i++) {
        ShFolder r = mount_one(dir, &l.s[i], &to);
        if (r != SHF_OK) SAY("share %d is left out: %s\n", l.s[i].n, shf_word(r));
    }
    close(dir);
    return 0;
}

int main(int argc, char **argv) {
    int is_up = argc == 2 && !strcmp(argv[1], "up");
    if (!is_up && (argc != 2 || strcmp(argv[1], "down"))) { SAY("up or down; started by lordos-fileshare.service\n"); return 2; }
    if (geteuid() != 0) { SAY("must run as root\n"); return 1; }
    umask(077);
    if (enter_host()) { SAY("can't enter the system's mount namespace: %s\n", strerror(errno)); return 1; }
    int left = down();                          /* also before up: what a crash left */
    return is_up ? up() : left;
}
