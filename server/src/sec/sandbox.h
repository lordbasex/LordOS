/* sandbox.h — our own sandbox for native .lpk apps (see sandbox.c and docs/PRIVACY.md).
 *
 * Our own code: no bubblewrap, flatpak or firejail. Uses kernel 6.12 features directly:
 *   - Landlock (ABI up to 6): read-only access to the package folder, the runtime and the fonts;
 *     read and write of ~/.local/share/lordos/appdata/<id>; nothing else from $HOME. TCP
 *     rules and abstract unix socket scoping.
 *   - seccomp-bpf: a syscall allowlist; no ptrace, mount, kexec, bpf, perf, keyctl or
 *     module loading. Without the `network` permission, it also blocks network sockets.
 *   - no_new_privs and all capabilities dropped.
 *   - its own cgroup v2 (cgroup.c) with bounded memory and CPU.
 * If something is missing in the kernel, it warns in the log and goes on without that part (it doesn't keep the app from
 * starting). Applied in the app process (lord-server --app <id>), after dropping
 * privileges and before loading the app's code. */
#ifndef LORD_SEC_SANDBOX_H
#define LORD_SEC_SANDBOX_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

typedef struct {
    const char *id;             /* package id (already validated) */
    const char *pkg_dir;        /* ~/.local/share/lordos/apps/<id>  (read-only) */
    const char *data_dir;       /* ~/.local/share/lordos/appdata/<id> (read and write) */
    const char *runtime_dir;    /* XDG_RUNTIME_DIR (for the Wayland socket; just what's needed) */
    const char *const *ro_extra;/* extra read-only folders (fonts, assets); NULL-terminated */
    const char *const *dev_files;/* exact device files opened for read and write; NULL-terminated */
    const char *const *list_dirs;/* folders that can be listed, nothing in them opened (Landlock READ_DIR); NULL-terminated */
    int network;                /* 1 if the app declared and has the `network` permission */
} SandboxConfig;

/* Applies everything possible. Returns a mask of what ended up active (SB_*). Never fails in
 * a way that prevents startup: whatever couldn't be done is skipped with a warning. */
enum { SB_CGROUP = 1, SB_LANDLOCK_FS = 2, SB_LANDLOCK_NET = 4, SB_SECCOMP = 8, SB_NOPRIV = 16, SB_NOCAPS = 32 };
int sandbox_apply(const SandboxConfig *cfg);

/* cgroup scope name of a .lpk app: "app-lordos-lpk-<id>.scope". */
void sandbox_scope_name(const char *id, char *out, size_t n);

/* ---- variant for decoding helpers (lord-media, lord-doc) ----
 * A helper that decodes untrusted data (video, PDF, archives)
 * needs neither network nor filesystem access: it gets fds already open and writes to
 * another fd. This variant applies: no network, no files except the read-only folders
 * passed to it (fonts, the libraries the lib loads at startup), the syscall allowlist
 * plus the ones the helper declares, a memory cap, no_new_privs and no capabilities. Same
 * sandbox as .lpk apps, without forks. */
/* ioctl classes a helper may need for hardware decoding. Filtered by the
 * type byte of the ioctl number (_IOC_TYPE): only those types; never a generic ioctl nor
 * TIOCSTI. The helper can NOT open /dev (Landlock): it gets the device fds already
 * opened by lord-server. */
/* SANDBOX_IOCTL_NVIDIA: only lord-nvgpu (approved 2026-11-24), the type 'F' (0x46) of NVIDIA's driver
 * (NV_IOCTL_MAGIC in the open kernel modules' nv-ioctl-numbers.h), with Landlock's IOCTL_DEV limiting it to the
 * /dev/nvidia* files it was given. */
/* SANDBOX_IOCTL_OTPKEY: only lord-vault (approved 2026-12-29), and not a class: exactly two requests, HIDIOCSFEATURE(9) and HIDIOCGFEATURE(9), a YubiKey's feature
 * report of 8 bytes and its number (src/vault/otpkey.h). Every other ioctl is refused, the other sizes of those two and the rest of the type 'H' too. It goes with
 * no other class. tests/otpkey_box_test.c goes through them all. */
enum { SANDBOX_IOCTL_DRM = 1, SANDBOX_IOCTL_V4L2 = 2, SANDBOX_IOCTL_DMABUF = 4, SANDBOX_IOCTL_MEDIA = 8, SANDBOX_IOCTL_NVIDIA = 16, SANDBOX_IOCTL_OTPKEY = 32 };

typedef struct {
    const char *name;               /* cgroup scope name (e.g. "lord-media") */
    const char *const *ro_paths;    /* read-only folders (fonts, /usr/lib…); NULL-terminated */
    const int *extra_syscalls;      /* extra allowed syscalls; -1-terminated */
    int  allow_ioctl_classes;       /* OR of SANDBOX_IOCTL_* (hardware decoding) */
    long mem_max_mb;                /* memory cap (0 = no cap) */
    /* folders already opened by lord-server (directory fds), -1-terminated; NULL = none.
     * ro: read; rw: read + write/create files, folders and symlinks and delete
     * files (no truncation). That way the helper needs no path at all. */
    const int *ro_dir_fds;
    const int *rw_dir_fds;
    /* exact device files a decoder library opens by path itself: the Pi 5's HEVC decoder, lord-tts's render node */
    const char *const *dev_files;
    /* folders listed but not opened: lord-tts's /dev/dri, which libdrm lists to find the render node */
    const char *const *list_dirs;
    /* 1: internet sockets (AF_INET/AF_INET6 socket, connect, bind) and no Landlock TCP limit; never AF_UNIX,
     * netlink or socketpair. Only lord-stream (0.8.8.10, maintainer's approval 2026-11-16: cameras and IPTV), which
     * runs in its own firewall scope lordos-net-streams.scope. 0 for every other helper. */
    int network;
    /* 1: what the filter refuses with EPERM (a syscall off the lists, an ioctl of a type not allowed) returns
     * SECCOMP_RET_TRAP instead, and the helper's own SIGSYS handler records the number and returns -EPERM itself, so
     * the program sees exactly the same EPERM. The kernel never runs a refused call either way: TRAP allows nothing
     * ERRNO doesn't. The caller must install that handler before (SA_SIGINFO) and keep SIGSYS unblocked in every
     * thread, or the kernel kills the process with SIGSYS. Only lord-nvgpu (0.8.9.6.1, so a tester's report names
     * what NVML needed; docs/MONITOR.md "NVIDIA"); 0 for every other helper. */
    int trap_denied;
} SandboxHelperCfg;

/* Callers can detect the ro_dir_fds/rw_dir_fds fields. */
#define SANDBOX_HELPER_DIR_FDS 1

/* Hardened compared to apps: no socket/socketpair/connect/bind/listen/accept (the channel
 * is inherited; sendmsg/recvmsg still work), clone only with CLONE_THREAD, clone3 → ENOSYS (glibc
 * falls back to clone), no execve/execveat, and the filter applies to ALL threads (TSYNC). If seccomp
 * can't be applied, the process exits (fails closed). kcmp, if requested in extra_syscalls,
 * only works for comparing fds of the process itself (pid1 == pid2 == getpid()). */
int sandbox_apply_helper(const SandboxHelperCfg *cfg);

/* In a child right before execve of a system program that reads a server's bytes or a secret: only the system's folders,
 * read-only, nothing to write but /dev/null; network 0 also means no TCP. Best effort on a kernel with no Landlock. */
void sandbox_exec_child(int network);

/* ---- a file-system tool that parses the volume it changes (Disks; approved by the maintainer 2026-12-06) ----
 * ntfsresize, resize2fs, e2fsck and the *label programs read and write a volume's metadata: they never run with root's
 * powers. In a child forked by the root helper, right before the exec, with the partition on fd 3 (opened by root
 * O_RDWR, never O_EXCL, so the tool's own O_EXCL reopen of /proc/self/fd/3 becomes the lock): the bounding and ambient
 * capability sets dropped, groups = {disk}, uid and gid 65534/disk, every capability checked gone, no_new_privs,
 * no core dump; Landlock: read /usr, /etc, /sys, /proc/swaps and this process's own /proc/<pid>; execute only the
 * program (bin_fd) and its loader; read and write (and, ABI 5, ioctl) only the partition dev_fd names; nothing created,
 * removed or renamed; no TCP; abstract sockets and signals scoped. seccomp: an allowlist, ioctl only for the block
 * size questions (fstool_ioctls in sandbox.c), no socket, mount, ptrace, process creation, chmod, truncate or unlink.
 * Fails closed: -1 (and nothing ran) when any step fails, Landlock included. Never returns on success. */
typedef struct {
    int bin_fd;             /* the program, opened by root (fixed path, root-owned) */
    int dev_fd;             /* /dev/<partition>, O_PATH: the same device as fd 3 */
    gid_t disk_gid;         /* the "disk" group */
    /* debugfs copying the files out of a damaged safe (Safes; approved by the maintainer 2026-12-24), out_uid > 0: it runs as that person and not as 65534, still in
     * the group "disk" only, so that none of their programs may trace it. The partition can only be read; files and folders can be made, and written, only inside out_fd
     * (an O_PATH descriptor of a new folder): no link, no device, no socket. Changing owners, permissions or dates does nothing and says it did: Landlock has no say in
     * those, and a damaged image may hold names like ../../x */
    uid_t out_uid;
    int out_fd;
    pid_t parent;           /* and it dies with this one: set after the change of user, which clears it */
} SandboxFsToolCfg;
int sandbox_exec_fs_tool(const SandboxFsToolCfg *cfg, char *const argv[]);

/* ---- a packaged app's companion (app/companion.c, docs/GO-LINK.md 3.3) ----
 * Right before execveat of the verified binary, in a process with one thread. Go can't apply this from inside, so it
 * goes on before exec and stays on. Files: read in the home folder, write in ~/Downloads, execute only that binary,
 * nothing else; with network, read the few system files that needs. Syscalls: its own allowlist. No new AF_UNIX
 * socket, ever: Landlock doesn't filter connect on named sockets, and with one it could reach the session bus. No
 * child processes, threads only. No ioctl, no chmod, chown or utimes (Landlock doesn't cover those, and they would
 * reach the whole home folder). The exec left in the filter names this descriptor, and Landlock lets nothing else
 * run; with no memfd_create there is no file outside Landlock's reach to run. Unlike every other sandbox here,
 * this one fails closed as a whole: -1 means don't exec. */
typedef struct {
    const char *home;
    int downloads_fd;       /* ~/Downloads, O_PATH, opened with no link followed */
    int data_fd;            /* its own folder under appdata, opened with no link followed */
    int app_fd;             /* the package's folder */
    int bin_fd;             /* the binary: the descriptor that was hashed */
    int network;            /* AF_INET, AF_INET6, AF_NETLINK's route family: the manifest's `network`, allowed */
} SandboxCompanionCfg;
int sandbox_exec_companion(const SandboxCompanionCfg *cfg);

/* ---- "no access to your files" for Linux apps (the launcher, apps.c) ----
 * Landlock only: no seccomp, no capability changes, no network or scoping rules, so a normal
 * GTK/Qt app or browser keeps working; device ioctls are not handled (the device restrictions are
 * lord-netperm's). What the app may touch:
 *   read and execute: the system (/usr, /etc, /opt, /var/lib, /var/cache, /sys, a few service
 *   folders of /run), plus ro[];
 *   read and write: /tmp, /var/tmp, /dev, /proc, the runtime dir, plus rw[] (its own config, cache and
 *   data dirs, and the file or folder the user opened it with);
 * everything else under the home folder and the user's mounts is denied. Applied in the
 * launcher's child, after it entered its scope and right before execve; it also sets
 * no_new_privs (Landlock requires it), so setuid programs started by the app don't gain
 * privileges. Doesn't allocate (safe after fork). 0 applied, -1 not (kernel without Landlock:
 * the caller decides). */
#define SANDBOX_FILES_MAX 48
#define SANDBOX_HIDE_MAX 17                       /* the folders of the person's Passwords vaults (fsops.h FSOPS_VAULTS) */
typedef struct {
    const char *home;
    const char *runtime_dir;
    const char *rw[SANDBOX_FILES_MAX + 1];     /* NULL-terminated */
    const char *ro[SANDBOX_FILES_MAX + 1];
    const char *sockets[8];                    /* names inside runtime_dir kept visible (wayland-0...), NULL-terminated */
    const char *cwd;                           /* the .desktop's Path= (or NULL: the home folder), entered inside the view */
    /* the file or folder the app was opened with ("Open with"; also in rw[] or ro[]): opened
     * again without following any symlink and only if it is still the same inode the launcher checked */
    const char *opened;
    unsigned long long opened_dev, opened_ino;
    /* 1: the view without the home restriction (no-mic, no-camera, no-usb, no-bluetooth): the home
     * folder stays as it is and rw[] is unused; ro[] (paths in the home) are bound over themselves read-only, so
     * nothing in the app can write them (a mount point can't be renamed or removed either); everything else (runtime dir with only
     * sockets[], private /tmp, /var/tmp, /dev/shm, devpts, /proc, PID and IPC namespaces) is the
     * same. Then sandbox_apply_scope instead of sandbox_apply_files. */
    int keep_home;
    /* with keep_home: the home folder is bound read-only (its top mount; mounts below it are untouched) and only rw[]
     * (and the opened path) are bound over it writable. A Flatpak app's view (docs/FLATPAK.md): nothing it does can
     * create, rename or change a file of the home outside those folders, whatever Flatpak grants it. */
    int home_ro;
    /* an unrestricted Flatpak app's X display (docs/FLATPAK.md, "X11"): x11 is the session's X socket
     * (/tmp/.X11-unix/X<n>), bound into the private /tmp; xauth a plain file name in runtime_dir (the session's X
     * cookie), bound read-only. NULL: none (every other view). */
    const char *x11;
    const char *xauth;
    /* A Flatpak app's runtime folders, shared by every view of the same app with the same restrictions (docs/FLATPAK.md,
     * "Shared runtime folders"; approved by the maintainer 2026-11-22): share_src[i], a folder the launcher made under
     * $XDG_RUNTIME_DIR/lordos/fpshare/ (owned by the user, mode 0700, no link on the way), is bound at
     * runtime_dir/share_dst[i] (".flatpak/<id>", "app/<id>"), so Flatpak's per-app /tmp and $XDG_RUNTIME_DIR/app/<id>
     * are the same folders in a second launch. NULL: none (every other view). */
    const char *share_src[2], *share_dst[2];
    /* Lending a file the person chose in LordOS's file dialog to a Flatpak app (fplend.h; approved by the maintainer
     * 2026-11-22). lend_sock > 0: lord-server's socket at that number, kept by the view's PID 1 alone (closed in the app);
     * lend_dir, relative to runtime_dir ("app/<id>/doc", inside a share_dst folder), is where the lent files appear,
     * read-only to the app. 0 / NULL: nothing is lent. */
    int lend_sock;
    const char *lend_dir;
    /* Folders the app doesn't see: where the Passwords vault is, for a Flatpak app, which may ask for the whole home or every disk
     * (docs/PASSWORDS-KDBX.md 6.4). Absolute paths, NULL-terminated. In its place there is one that can't be opened (EACCES),
     * not an empty one: a program that synchronizes it must not take it for a folder that was emptied. */
    const char *hide[SANDBOX_HIDE_MAX + 1];
} SandboxFilesCfg;

/* ---- lending a chosen file into a running Flatpak app's view (lord-server ↔ the view's PID 1) ----
 * The view's PID 1 owns a small tmpfs, runtime_dir/.lordos-lend (shared propagation), bound read-only at lend_dir;
 * bubblewrap binds runtime_dir/app/<id> into the app (Flatpak 1.16: at /run/flatpak/app/<id>) with what is mounted under
 * it, as a slave, so a grant mounted later in the tmpfs shows up in the running app at
 * /run/flatpak/app/<id>/doc/<grant>/<name>. PID 1 opens the
 * path itself, in the view, never following a link, and only lends it if it is the very file lord-server checked
 * (device and inode). Revoked with the view: when the app's last process leaves, the mounts go with it.
 *   view → lord-server  HELLO + PID 1's pidfd (lord-server learns which view the socket serves)
 *   lord-server → view  LEND  (kind, rw, path, name, dev/ino)
 *   view → lord-server  DONE  (status 0 and the grant's name, or the errno that stopped it) */
#define SB_LEND_MAGIC 0x4c454e44u
enum { SB_LEND_HELLO = 1, SB_LEND_LEND, SB_LEND_DONE };
/* FILE: that file; DIR: that folder (and what is in it); SAVE: path is the target file (made by lord-server beforehand),
 * lent writable and alone, as a FILE is: its folder is never lent (Claude Security F5, 2026-11-22), so the write is
 * limited to that name and nothing next to it is seen. path is always canonical (sec/pathcanon.h). */
enum { SB_LEND_FILE = 1, SB_LEND_DIR, SB_LEND_SAVE };
#define SB_LEND_NAME_MAX 255
#define SB_LEND_MAX 256                 /* grants per view */
typedef struct SbLendMsg {
    uint32_t magic, type, seq, kind, rw;
    int32_t status;
    uint64_t dev, ino;                  /* path's */
    uint64_t tdev, tino;                /* the same as dev/ino (kept so the message's layout doesn't change) */
    char path[4096];
    char name[SB_LEND_NAME_MAX + 1];
    char grant[33];                     /* DONE: the folder under lend_dir */
} SbLendMsg;
/* A name lend_dir may hold: one path element, 1 to SB_LEND_NAME_MAX bytes, not "." or "..", no '/'. 1 yes. */
int sandbox_lend_name_ok(const char *name);

/* "/tmp/.X11-unix/X<digits>" (1 to 4 digits): an X socket path the view may keep. */
int sandbox_x11_path_ok(const char *path);

/* Before sandbox_apply_files: the app's own view of the system, so no unix socket of the session
 * can be reached (Landlock in kernel 6.12 doesn't cover connect() on unix sockets, and the session
 * bus or a terminal multiplexer would run anything outside the restriction). In a new user, mount
 * and PID namespace (unprivileged; uid and gid map to themselves):
 *   - the home folder is an empty tmpfs with only rw[] and ro[] bound into it (ro[] read-only);
 *   - the runtime dir is an empty tmpfs with only sockets[] bound into it: no session bus, no
 *     systemd user manager, no agents, no LordOS sockets;
 *   - /tmp, /var/tmp and /dev/shm are private tmpfs (no other program's sockets or shared memory),
 *     with its own IPC namespace, and /dev/pts is a new devpts instance (not the session's terminals);
 *   - the working directory is entered again inside the view (cwd, else the home folder): a
 *     directory opened before the tmpfs went on would still reach what they hide;
 *   - /proc is a new procfs of the new PID namespace (no /proc/<pid>/root of the session's
 *     processes back into the real one).
 * The calling process forks: the parent _exits (the caller already is an orphan), the child is
 * PID 1 of the new namespace and only reaps; its child returns 0 and goes on to Landlock and
 * execve. -1 (and nothing launched) if the kernel refuses any step: the caller doesn't start the
 * app. Doesn't allocate. */
int sandbox_files_isolate(const SandboxFilesCfg *cfg);
/* In the app's process after sandbox_files_isolate: the pid of a helper it forked (a Flatpak app's Spawn helper), so
 * PID 1 ends it once nothing else is left in the view; 0 when there is none. Once only. PID 1 otherwise stays while
 * any process of the view runs (a launcher that starts its real process and leaves), as bubblewrap's PID 1 does. */
void sandbox_view_helper(pid_t pid);
/* 1 if a children list ("12 34 ") names a pid other than `except` (PID 1's test; exported for its unit test) */
int sandbox_view_others_in(const char *list, pid_t except);
int sandbox_apply_files(const SandboxFilesCfg *cfg);
/* For keep_home views: Landlock with no filesystem rules, only its scoping (ABI 6): no abstract
 * unix socket and no signal outside the app (the view has no network namespace, so abstract
 * sockets are shared with the session). Sets no_new_privs. 0 applied (or a kernel without ABI 6:
 * logged, nothing else to do), -1 failed. */
int sandbox_apply_scope(void);
/* Landlock ABI of the running kernel (0 = none). */
int sandbox_landlock_abi(void);

#endif
