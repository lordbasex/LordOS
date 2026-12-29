/* fsops.h — file operations for lord.fs (Files): background copy/move,
 * Trash (freedesktop), information, bounded searches and mounted volumes (see fsops.c). */
#ifndef LORD_FSOPS_H
#define LORD_FSOPS_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

/* Allowed roots: the home folder and the user's mounts (/media/$USER, /run/media/$USER). */
void fsops_init(const char *home, const char *user);
int  fsops_allowed(const char *real);          /* already resolved path (realpath) inside a root */
/* Network shares (see fsops.c): a kernel file system name of a share, and whether a path lies on a
 * share that doesn't answer. Doesn't touch the path itself; lord-server's own thread waits FSFAR_UI_MS at the most. */
int fsops_share_fs(const char *fstype);
int fsops_share_down(const char *path);

/* ---- file systems on another computer, which may be asleep (fsops.c; GitHub #698) ----
 * lord-server's own thread never calls the system on a path that may be on one (realpath, stat, open, close…): it uses these,
 * or a worker (fsasync.h). A path is on one when its mount is, links on the way included; nothing of it is touched to know. */
#define FSFAR_UI_MS   400               /* the most lord-server's own thread waits */
#define FSFAR_CHANGE_MS 1500            /* for a change on one that has just answered: given up on, it may still be made */
#define FSFAR_DEAD_MS 4000              /* asked, and no answer in this long: it is down */
void fsfar_ui_thread(void);             /* called by lord-server's own thread, once. Without it every thread waits as a worker */
uint64_t fsfar_mount(const char *path, char *mnt, size_t n);   /* the mount's id and where it is; 0: path is on this computer. mnt may be NULL */
int  fsfar_down(const char *path);      /* it is known not to answer. Never waits */
/* fn(arg), here when path is on this computer, or else on a thread. 0: done. -1 (EHOSTDOWN): it didn't answer in time, or is
 * known not to; arg isn't the caller's any more: late(arg) frees it, now or when the call ends, on whatever thread. */
int  fsfar_call(const char *path, void (*fn)(void *arg), void *arg, void (*late)(void *arg));
int  fsfar_call_ms(const char *path, double ms, void (*fn)(void *arg), void *arg, void (*late)(void *arg));   /* the same; lord-server's own thread waits ms */
/* For lord-server's own thread when it waits for a worker instead (fsasync_claim). fsfar_refused: not even that, it already waited
 * in vain or the mount is down. fsfar_gave_up: it has just done so */
int  fsfar_refused(const char *path);
void fsfar_gave_up(const char *path);
/* A call that was given up on goes on in its thread, and must change nothing any more: whoever waited was told that it wasn't done.
 * So whatever makes, empties, renames or deletes asks this right before, and stops there: 1, errno ECANCELED. (What the kernel had
 * already been asked for can't be called back.) fsfar_stop_on: another flag to look at in this thread too; NULL: none */
int  fsfar_given_up(void);
void fsfar_stop_on(const int *flag);
int  fsfar_ask(const char *path, int (*fn)(const char *path), int unknown);    /* fn(path), a yes or no; with no answer, unknown */
int  fsfar_nothing_there(void);         /* errno, right after a call that failed: it says that there is nothing by that name. Anything else isn't an answer */
void fsfar_end(void);                   /* before lord-server ends: nothing that waits for a server keeps it alive */
/* as the calls they are named after; no answer is EHOSTDOWN */
struct stat;
char *fsfar_realpath(const char *path, char *out);             /* out: PATH_MAX bytes, never NULL */
int  fsfar_stat(const char *path, struct stat *st);
int  fsfar_lstat(const char *path, struct stat *st);
int  fsfar_mkdir(const char *path, mode_t mode);
int  fsfar_access(const char *path, int how);
int  fsfar_open(const char *path, int flags, ...);
int  fsfar_fstat(int fd, struct stat *st);
int  fsfar_file(const char *path, int flags, char *real, struct stat *st);   /* realpath, open and fstat in one go: the descriptor, or -1. real (PATH_MAX) and st may be NULL */
ssize_t fsfar_pread(int fd, void *b, size_t n, off_t at);      /* 1 MB at most in one go when it is on another computer */
void fsfar_close(int fd);               /* of any file; doesn't wait when it is on another computer */
int  fsops_vault(const char *real);            /* is it the Passwords vault (its family, another name of it, or in the folder of the ones LordOS keeps)? */
int  fsops_vault_holds(const char *real);      /* a folder that holds it, at any depth */
int  fsops_vault_file_in(const char *real);    /* real is, or holds, the vault's own file where the person keeps it (or the one from before) */
/* The folders an app that may read the whole home mustn't see (the launcher's view of a Flatpak app): the one that holds the
 * vault's file and the one that holds the one from before. The folder, whatever else is in it: each save puts another file in
 * the place of the vault, and nothing put over a file lasts longer than that; nor is there a list of names to fill. How many;
 * -1: one of them can't be closed, and the app isn't started. */
int  fsops_vault_cover(const char *home, char (*out)[4096]);          /* out: FSOPS_VAULTS of them */
void fsops_vault_open(int dirfd);              /* the folder lord-vault is about to get; -1: none */
int  fsops_secret(const char *real);           /* lord-server's own secrets, refused for both read and copy: vault, Hands' state, the IME's learned words */
int  fsops_readable(const char *real);         /* (0.8.5) read-only: the whole tree but /proc, /sys, /dev, /run */
int  fsops_protected(const char *real);        /* folders JS does not write to (launcher, apps, settings) */
int  fsops_protected_below(const char *real);  /* a protected path lies strictly below real (rule tables) */
/* Files protected with their family (the file, and "<file>." followed by anything: .tmp-…, .1 … .5, .bak), set at
 * run time: the Terminal's configuration may be anywhere the user chose (termconf.h). "" clears a slot.
 * FSOPS_PF_XAUTH (xwayland.c): the X cookie's files, $XDG_RUNTIME_DIR/lord-xauth.<n>; lord.fs neither writes nor
 * reads them (fsops_readable), wherever the runtime folder is.
 * FSOPS_PF_VAULT, FSOPS_PF_VAULT_OLD (vault/vplace.c; AGENTS.md "Passwords on a .kdbx", K3): the Passwords vault where the
 * person keeps it, and the one from before a conversion. Out of every root (fsops_allowed): no app of LordOS's reads,
 * changes, moves or deletes it, and no folder that holds it is renamed or lent (fsops_protected_below, _resolved). Other
 * processes that use these rules (lordos-machines, lord-clean) read the place by themselves (fsops_init). */
enum { FSOPS_PF_TERMINAL, FSOPS_PF_TERMINAL_CUSTOM, FSOPS_PF_SETTINGS, FSOPS_PF_XAUTH, FSOPS_PF_VAULT, FSOPS_PF_VAULT_OLD, FSOPS_PF_VAULT_MORE, FSOPS_PF_COUNT = FSOPS_PF_VAULT_MORE + 15 };
/* FSOPS_PF_VAULT_MORE and the 14 after it: the other vaults of the list, one each (docs/PASSWORDS-VAULTS.md; 16 in all, vault/vlist.h).
 * Only fsops_protect_vault writes them: which one is whose is known here and nowhere else, by the vault's number. */
#define FSOPS_VAULTS (FSOPS_PF_COUNT - FSOPS_PF_VAULT)
void fsops_protect_file(int slot, const char *real);
/* The file of that vault of the list (1 and on), from now on; "" when it is out of the list. -1: there is no room for one more, and
 * nothing changed */
int fsops_protect_vault(unsigned no, const char *real);
/* Out of the protection, those that aren't any of these */
void fsops_protect_vaults_only(const unsigned *no, int n);
/* real is, lies under or holds a protected path, each protected path resolved first (links followed): for folders
 * handed to something outside lord.fs (a machine's writable share) */
int  fsops_protected_resolved(const char *real);
const char *fsops_home(void);                  /* the resolved home folder given to fsops_init */
/* Hands' action log folder as realpath gives it (hands/handslog.h): neither read nor written through lord.fs wherever
 * a link on its way leads. "" or NULL clears it */
void fsops_protect_hands(const char *real);

/* Files in use that lord.fs doesn't move, rename or put in the Trash, nor a folder with one of them: 1 for such a real path
 * (an open safe's file, safe/safelist.h; NULL: none) */
void fsops_set_in_use(int (*fn)(const char *real));
/* Folders that stay where they are for now: not renamed, moved, put in the Trash or deleted (EBUSY), what is in them is as
 * free as ever (the folders a running Android's apps save in, ui/js_droidsys.c; NULL: none) */
void fsops_set_pinned(int (*fn)(const char *real));
/* a path nothing is written to for now (a safe whose disk is full, safe/safewait.h): fsops_resolve_target answers -3 */
void fsops_set_waiting(int (*fn)(const char *real));
int  fsops_waiting(const char *real);                   /* 1 its disk is full; 2 it is a safe that grows, only for the main thread */
/* a safe whose file grows as it is filled (safe/safegrow.h). more: what it can still grow by, added to what its disk says is free and in all (fsops_more);
 * room: before a large file is written there: waits until there is place for it, or there can't be */
void   fsops_set_growing(double (*more)(const char *real), void (*room)(const char *real, uint64_t bytes, int (*stop)(const void *), const void *ud));
double fsops_more(const char *real);
void   fsops_room(const char *real, uint64_t bytes);         /* (room, for a file that is about to be written: on a thread that may wait) */
/* the disk that holds that safe has errors: what is copied there fails for that, and not for want of space */
void   fsops_set_broken(int (*fn)(const char *real));
int  fsops_in_use(const char *real);

/* rename for lord.fs: refuses a protected path, a parent of one (as source or destination) and an existing target */
int  fsops_rename(const char *from, const char *to, char *err, size_t errlen);
/* the same for names in open folders; real_*: where they are, as fsops_target_at says */
int  fsops_rename_at(int fromfd, const char *from, const char *real_from, int tofd, const char *to, const char *real_to, char *err, size_t errlen);

/* ---- copy / move in a thread ---- */
#define FSJOB_MAX 8
typedef struct {
    int id, used, move, done, failed, cancel;
    int left_out;                     /* a secret (fsops_secret: X cookie, vault, Hands' state, IME words) was in what was copied, and wasn't (fs.protectedLeftOut) */
    int try_rename;                 /* a move on a slow mount: the rename is tried on the job's thread, not the caller's */
    int check;                      /* on a slow mount: the source's and the destination's lstat on the job's thread too */
    char src[4096], dst[4096];
    volatile uint64_t bytes, total, files;      /* bytes, total: what is written, so a sparse file's holes don't count where they stay holes */
    int src_remote, dst_remote;     /* on a Cloud account or a network share */
    /* the disk it goes to, looked at on the job's thread: it keeps holes; it is FAT32; it is a plugged-in one (its writes
     * are kept close behind, fsops.c SLOW_AHEAD); its room can be checked; and that check was passed */
    int holes, fat32, slow, room, counted;
    int cloud;                      /* through rclone's cache, on the home folder's disk: that is the one filled and looked at */
    int fuse;                       /* a FUSE file system on a local disk */
    int flushing;                   /* a move: all is copied, and it waits for the disk to have it before it deletes the original */
    int made;                       /* it made something at dst: only then is a half copy removed */
    dev_t dev;
    uint64_t loose;
    char error[1024];
} FsJob;
int  fsjob_start(const char *src, const char *dst, int move, char *err, size_t errlen);   /* id > 0 */
const FsJob *fsjob_get(int i);                 /* i = 0..FSJOB_MAX-1, for listing */
void fsjob_cancel(int id);
void fsjob_forget(int id);                      /* result already read: frees the slot */

/* ---- Trash ---- */
int  fstrash_put(const char *real, char *err, size_t errlen);          /* moves to the matching trash */
/* The same, for a name in an open folder (dirfd; real only names it). dest gets the item's id. */
int  fstrash_put_at(int dirfd, const char *name, const char *real, char *dest, size_t destn, char *err, size_t errlen);
/* List: calls fn for each item (id = real path inside .../files), at most FSTRASH_LIST_MAX per trash. Returns 1 when a
 * trash held more (the list is cut), else 0. */
#define FSTRASH_LIST_MAX 5000
typedef void (*FsTrashFn)(void *ud, const char *id, const char *name, const char *orig, const char *date, int dir, double size);
int  fstrash_list(FsTrashFn fn, void *ud);
int  fstrash_any(void);                  /* 1: some trash holds something (no sizes; thread-safe) */
int  fstrash_restore(const char *id, char *err, size_t errlen);
int  fstrash_remove(const char *id, char *err, size_t errlen);          /* delete permanently */
int  fstrash_empty(void);                /* what is there now; how many went */
/* the same for what was there at asked (fstrash_now's clock), for an emptying that waits for its turn */
int  fstrash_empty_asked(double asked);
double fstrash_now(void);
void fstrash_sweep(void);                /* what a process that ended while it deleted something left */
/* from takes to's name and what had it goes to the Trash; to back at its place if that fails. The names as in fsops_rename_at */
int  fsops_replace_at(int fromfd, const char *from, const char *real_from, int tofd, const char *to, const char *real_to, char *err, size_t errlen);
/* deletes a folder of LordOS's own with what is in it, where the writable roots are; never through a link. 0 gone */
int  fsops_drop(const char *real);

/* ---- bounded walks ---- */
typedef struct { double size; long files, dirs; int complete; } FsDu;
void fs_du(const char *real, double max_ms, FsDu *out);
typedef void (*FsHitFn)(void *ud, const char *path, int dir, double size, double mtime);
int  fs_search(const char *real, const char *needle, int limit, int depth, FsHitFn fn, void *ud);
/* the same walk in steps (lord.fs.searchAsync: fssearch.c, on fsasync.c's workers). open never fails but for memory
 * (an empty or too long text, or a folder that can't be read, gives a walk that ends at once). step looks at no more
 * than max_entries entries and reports no more than max_hits hits, then answers FS_SEARCH_MORE, or why the walk ended:
 * DONE (all of it, within depth), LIMIT (limit hits: more may be there), ENTRIES (FS_SEARCH_VISIT_MAX looked at). Not
 * thread-safe: one thread at a time per walk. */
#define FS_SEARCH_DEPTH_MAX 16          /* lord.fs.search's depth option, at most */
#define FS_SEARCH_NEEDLE_MAX 255        /* a name's length (NAME_MAX): a longer text matches nothing */
#define FS_SEARCH_VISIT_MAX 100000
enum { FS_SEARCH_MORE = 0, FS_SEARCH_DONE, FS_SEARCH_LIMIT, FS_SEARCH_ENTRIES };
typedef struct FsSearchWalk FsSearchWalk;
FsSearchWalk *fs_search_open(const char *real, const char *needle, int limit, int depth);
int  fs_search_step(FsSearchWalk *w, int max_entries, int max_hits, FsHitFn fn, void *ud);
int  fs_search_hits(const FsSearchWalk *w);
int  fs_search_visited(const FsSearchWalk *w);
void fs_search_close(FsSearchWalk *w);
/* real is on a cloud, network or other FUSE mount (fuse.*, cifs, smb3, nfs*, 9p…), from the mount table: the interface's
 * thread mustn't walk it (lord.fs.du and search answer at once there) */
int  fsops_remote_path(const char *real);
int  fsops_remote_type(const char *ty);        /* that test on a mount type ("fuse.rclone", "cifs", "nfs4"…) */
int  fsops_stat_protected(int r, const char *target);   /* lord.fs.stat's `protected` (r: fsops_resolve_stat's) */
/* the type of the mount that holds real ("ext4", "fuse.rclone"…): the longest mount point over it in that mounts file
 * (/proc/self/mounts; a file for the tests). 0, or -1 with "" if the file can't be read or nothing holds it */
int  fsops_mount_type_in(const char *mounts, const char *real, char *ty, size_t n);
/* a Cloud account's mount (rclone's FUSE mount, "fuse.rclone"): Backup refuses it as a destination (#208) */
int  fsops_cloud_type(const char *ty);
int  fsops_cloud_path(const char *real);
/* every mount point and whether it is one of those (the same test), from the mount table only */
typedef void (*FsMountFn)(void *ud, const char *path, int remote);
void fs_mounts(FsMountFn fn, void *ud);
int  fs_recent(int limit, int days, FsHitFn fn, void *ud);
typedef void (*FsVolFn)(void *ud, const char *path, const char *fstype, double total, double avail);
void fs_volumes(FsVolFn fn, void *ud);

/* ---- what lord.fs.list / stat / trash resolve and read (interface's thread and fsasync.c's workers alike) ----
 * path: absolute or relative to the home folder, as JS gives it. down (optional) is set when the path was refused
 * because the share it lies on doesn't answer (fsops_share_down). */
int fsops_resolve_readable(const char *path, char *out, int *down);    /* 0; -1 refused or missing; -2 exists but not read */
/* A destination inside the writable roots, even if it doesn't exist yet: the parent resolved, the last name kept.
 * 0; -1 outside the roots, out and dir empty; -2 protected (fsops_protected), both filled as with 0; -3 fsops_waiting (-4 because it grows, main thread only), the
 * same. dir (optional) gets the resolved parent. */
int fsops_resolve_target(const char *path, char *out, size_t n, char *dir, size_t dn, int *down);
/* The same checks on an open folder, so that nothing comes between them and the use: what follows goes through the descriptor.
 * fsops_open_dir: a folder as fsops_resolve_target gave it, only to work below it (O_PATH): the mount it is on can't go away
 * unnoticed meanwhile. -1 (errno). fsops_target_at: the rules on where that folder is now; out: the file in it. As
 * fsops_resolve_target's answers (0, -1, -2, -3, -4), and -5 when the folder is gone. */
int fsops_open_dir(const char *dir);
int fsops_target_at(int dirfd, const char *name, char *out, size_t n);
/* A file written whole next to it and renamed over it: a regular file or a new one, its permissions kept. sync: with the name
 * itself, on the disk before this returns. 0, or -1 with a code line. */
int fsops_write_at(int dirfd, const char *name, const void *data, size_t len, int sync, char *err, size_t errlen);
#ifdef FSOPS_TEST_WRITE
extern void (*fsops_test_write)(const char *step);     /* tests: "open", "write", "sync", "rename", on the thread that writes */
#endif
/* The number of the mount a path as given lies on, from the mount table and without touching the path; 0 not known. And the one
 * an open folder is on. */
uint64_t fsops_mount_id(const char *path);
uint64_t fsops_mount_id_at(int dirfd);
/* 1 when the last name of path is longer than a file system takes (255 bytes, NAME_MAX): fsops_resolve_target refuses it
 * with -1, and lord.fs says the name is too long instead of "outside your home folder" (GitHub #102) */
int fsops_name_too_long(const char *path);
/* lord.fs.stat's: 0 in the writable roots, 1 read-only elsewhere where reading is allowed, -1 refused, -2 protected (target is
 * filled: the name, the size and the dates of a protected thing are told, the Passwords vault's too, since Files shows the
 * folder it is in; its contents never are) */
int fsops_resolve_stat(const char *path, char *target, size_t n, int *down);
/* lord.fs.copy's source: 0 in the writable roots, -2 protected there (a copy still reads it), -3 the
 * Passwords vault (it doesn't; out is empty), 1 a regular file read-only
 * elsewhere where reading is allowed (no folder, no link), -1 refused (GitHub #188) */
int fsops_resolve_copy_source(const char *path, char *out, size_t n, int *down);
typedef struct {
    const char *name;
    int link, dir, locked;
    double size, mtime, atime, ctime;
    double disk;                    /* what it takes on its disk: less than its size when it has holes. The kernel's st_blocks */
    unsigned mode;
    uid_t uid;
    gid_t gid;
} FsEntry;
typedef void (*FsListFn)(void *ud, const FsEntry *e);
/* entries given (at most max), or -1 (errno); a caller that must know whether the folder had more asks for max + 1 */
int fsops_list(const char *dir, int max, FsListFn fn, void *ud);
typedef struct {
    char name[256], path[4096], target[4096], user[64], group[64];
    int dir, link, has_target, has_btime, writable;
    unsigned mode;
    double size, mtime, atime, ctime, btime;
    double disk;                    /* as FsEntry's */
    /* a file a Machines guest sent (docs/VIRTUALIZATION.md 6.21): user.lordos.quarantine is set; from: the machine's name
     * (user.lordos.from, plain text only, "" when missing or not plain) */
    int quarantine;
    char from[128];
} FsStat;
/* the marks of a file from a Machines guest (user.lordos.*, user.xdg.origin.url) copied from in to out; 0 none or copied */
int fsops_copy_marks(int in, int out);
/* The same marks taken from an archive and put on what comes out of it, by descriptors, so that it is what was opened that has them.
 * read: 1 it is marked, 0 it isn't, -1 it can't be known. set: the folder and all that is in it, on its own disk and never through a link; -1 when
 * one thing couldn't be marked, and then nothing of it may be opened. one: that file or folder only */
#define FS_MARKS 4
typedef struct { char v[FS_MARKS][256]; ssize_t n[FS_MARKS]; int on; } FsMarks;
int fsops_marks_read(int fd, FsMarks *m);
int fsops_marks_set(int dir, const FsMarks *m);
int fsops_marks_one(int fd, const FsMarks *m);
int fsops_stat(const char *target, int writable_root, FsStat *o);  /* 0, or -1 (errno) */
void fsops_user_name(uid_t u, char *out, size_t n);                /* "?" when unknown (thread-safe) */
void fsops_group_name(gid_t g, char *out, size_t n);

#endif
