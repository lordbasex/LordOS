/* engine.h — the backup engine (Backups app, docs/SYSTEM.md).
 *
 * Our own code, no rsync: a snapshot is a complete tree of the home folder in
 *   <dest>/LordOS-Backups/<host>-<user>/<YYYY-MM-DD-HHMMSS>/
 * Files that did not change (same size, modification time and mode as in the previous snapshot)
 * are hard links to the previous one: every snapshot looks complete but only takes the space of
 * what changed. While copying, the tree lives in .inprogress-<stamp>; it is renamed at the end
 * (atomic). An interrupted run is resumed: the next one uses that partial tree as another link
 * source and then deletes it.
 *
 * Machines (docs/VIRTUALIZATION.md 6.14): a folder named "*.lordvm" holding a machine.json is a
 * virtual machine. Its temporary files (lock, run.json, operation.json, log/, "*.part", dot files in
 * disks/) are left out; with "backup": false in machine.json the whole folder is. While it is copied
 * the engine holds a shared flock on its "lock" file, so lord-vm (which takes it exclusively) cannot
 * start it half way through. If the lock is already taken the machine is running or busy: its disks/
 * cannot be copied consistently, so the previous snapshot's copy is carried over (hard links) and
 * the machine is reported in vm_busy / vm_busy_names.
 *
 * Holes stay holes, in the copy and on restore (an encrypted destination's copy has none: crypt.h). On a destination that
 * shares blocks between files (Btrfs, XFS) a changed file of 1 MiB or more takes only the blocks that changed.
 *
 * Safes (docs/ENCRYPTED-DISKS.md section 9): an open one is a disk in use, so it isn't copied; one opened while it is being
 * copied counts as open. Its last copy is carried over (a hard link), so that it is in every snapshot, and safes[] says
 * since when. Restoring never replaces an open one's file: the copy goes next to it.
 *
 * This file knows nothing about threads or JS (backup.c uses it, tests/backup_test.c tests it). It keeps nothing between two
 * calls, so several runs can go at once, each to a <machine> folder of its own. */
#ifndef LORD_BACKUP_ENGINE_H
#define LORD_BACKUP_ENGINE_H

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include <time.h>

#define BK_DIRNAME "LordOS-Backups"
#define BK_MAX_EXCL 72                  /* the 56 of a job (jobs.h BKJ_EXCLUDES) and LordOS's own (backup.c default_excl) */
#define BK_MAX_SNAPS 4096
#define BK_ID_LEN 18                    /* "2026-10-17-235959" + 0 */
#define BK_VM_NAMES 8                   /* busy machines named in the status */
#define BK_VM_NAME 64                   /* bytes of a machine's name, with the 0 */
#define BK_VM_JSON_MAX (1u << 20)       /* a larger machine.json is not read (backed up, named after its folder) */

#define BK_MISSING 8                    /* missing `incl` entries named */
#define BK_SAFES 8                      /* open safes named in the status (SAFE_OPEN_MAX can be open at once) */
#define BK_SAFE_MIN (1 << 20)           /* no safe's file is smaller (safedm.h safedm_range_ok): smaller ones aren't asked for */

/* Outside sources (docs/BACKUP-JOBS.md 17, AGENTS.md "Backups with jobs"): folders and files that aren't in the home. Each one is
 * .lordos-places/<n>/ in the backup, one more name at the top of the home, where it sorts. With marks (incl), theirs are
 * ".lordos-places/<n>" and what is under it. The home's own .lordos-places is never copied. */
#define BK_PLACES_DIR ".lordos-places"
#define BK_PLACES 64                    /* jobs.h BKJ_SOURCES */
typedef struct {
    int n;                              /* 1 and up, each once; never another folder's (jobs.h BkjSource) */
    int fd;                             /* what was opened and checked (place.h BkpOpen), O_PATH: only it is read. Not used with carry */
    int carry;                          /* it isn't there, or can't be used now: its last copy goes on in this backup */
    int empty;                          /* the person said that it is right for it to be empty */
    dev_t dev;                          /* the walk stays in it */
    const char *file;                   /* the source is a file, fd is it, and this is its name. NULL: a folder */
    const char *name, *path;            /* for whoever reads places.json; and a folder NAME.lordvm is a machine */
} BkSrc;
enum { BKS_OUT, BKS_COPIED, BKS_KEPT, BKS_PART, BKS_LEFT, BKS_NONE };   /* not for this destination; read to its end; its last copy; what an interrupted run
                                         * had of it, never whole; its last copy is in an earlier backup (no links here); there is no copy of it */
enum { BKY_NO, BKY_AWAY, BKY_LOST, BKY_EMPTY };         /* why it isn't BKS_COPIED: carry; it went away while it was read; it has nothing, and its last copy had */
typedef struct {
    int state, why;
    time_t copied;                      /* when what this backup (or, BKS_LEFT, an earlier one) has of it was read from it. 0: never whole, or it isn't known */
    uint64_t files, bytes, errors;      /* errors: what of it couldn't be read. Its last copy is kept, if there is one */
} BkPlace;

typedef struct BkRun BkRun;
/* getting ready; counting what there is; copying; deleting old backups and what was left of others; the disk is saving it, which nobody can cut short */
enum { BKP_START, BKP_COUNT, BKP_COPY, BKP_CLEAN, BKP_SAVE };
typedef struct BkSealed BkSealed;       /* store.h: the new kind of encrypted backup */
struct BkRun {
    /* input */
    const char *home;                   /* source folder (already resolved with realpath) */
    const char *machine;                /* <dest>/LordOS-Backups/<host>-<user> (created if missing) */
    const char *excl[BK_MAX_EXCL];      /* prefixes relative to home ("Videos/large", ".cache") */
    int nexcl;
    const char *skip_real;              /* real path that is never copied (the destination, if inside home) */
    /* A path (relative to home) the caller holds back this run, != 0 to skip it and all below it: a running
     * machine's disks (backup.c, docs/VIRTUALIZATION.md 6.14). Counted in `skipped`. May be NULL. */
    int  (*hold)(BkRun *r, const char *rel);
    /* Is this file, by its device and inode, an open safe? Asked before a file is copied, once a second while it is, and
     * when it is done. May be NULL. */
    int  (*in_use)(BkRun *r, dev_t dev, ino_t ino);
    volatile int *cancel;               /* != 0: stop as soon as possible (left to resume) */
    /* Called at each file, also of what is counted or deleted, every ~1 MB of a big one, and when `phase` changes: may block (pause);
     * returns != 0 to stop. From then on it is always asked the same, and it has to answer the same */
    int  (*checkpoint)(BkRun *r);
    void (*progress)(BkRun *r, const char *rel);   /* when moving to a new file (relative to home) */
    void *ud;
    uint64_t min_free;                  /* free bytes to keep on the destination (0: 512 MiB) */
    /* 32-byte key if the destination is encrypted (crypt.h), or NULL. bk_snapshot asks the destination itself before it
     * writes anything: without the key of its encryption.json, or when that can't be read, it doesn't run */
    const uint8_t *key;
    /* The new kind of encrypted backup (store.h), or NULL. Then `machine` is its folder, and key and wrong aren't used. all_again: what the last backup had isn't
     * known, and everything would be copied once more: != 0, not now (backup.openFirst). NULL: it is copied */
    const BkSealed *sealed;
    int (*all_again)(BkRun *r);
    /* 1: that file of a backup (device, inode) isn't encrypted as it should be (bk_check): never linked again, the home's is
     * copied instead. NULL: none is known */
    int (*wrong)(dev_t dev, ino_t ino);
    /* Reads a machine.json (text, len bytes): *backup = 0 for "backup": false, name (n bytes) its
     * "name". Returns 0, or -1 if it is not a valid machine.json (the machine is then backed up).
     * NULL: every machine is backed up and named after its folder (backup.c passes bk_vm_meta). */
    int (*vm_meta)(const char *text, size_t len, int *backup, char *name, size_t n);
    /* Backup jobs (docs/BACKUP-JOBS.md 16.5). A mark's path is never opened by itself: the walk starts at the top and only leaves
     * out, so one behind a link or on another disk isn't there. One that is a link is copied as a link. What another rule leaves
     * out (excl, hold, skips, a machine's temporary files) stays out, and isn't told as missing. When nothing is left to copy,
     * -1 with backup.sourceMissing, and nothing is written. Not a bk_rel_valid path: -1, backup.badPath */
    const char *const *incl;            /* rels: only these, what is under them and the folders that lead to them; NULL or nincl 0: all */
    int nincl;
    const char *const *skips;           /* more real paths never entered, besides skip_real */
    int nskips;
    const char *const *keep;            /* as bk_thin's: for the backups deleted to make room */
    int nkeep;
    const char *keep_id;
    int thin_later;                     /* the old backups aren't thinned out at the end: bk_thin is the caller's to call, with bk_places_keep's in keep */
    const BkSrc *srcs;                  /* the outside sources; at most BK_PLACES */
    int nsrcs;
    /* Is srcs[i] still what was opened, its disk there? Asked after it was read, and before anything is taken for gone: a disk that was pulled out may
     * say that a folder is empty. May be NULL: then only its descriptor is asked */
    int (*src_there)(BkRun *r, int i);
    /* output */
    int phase;                          /* what it is doing now: BKP_… */
    uint64_t total_files, total_bytes;  /* from the initial count */
    uint64_t files, bytes;              /* processed */
    uint64_t copied, linked, copied_bytes, errors, skipped;
    uint64_t vm_busy, vm_left_out;      /* machines running (disks carried over) / with "backup": false */
    int vm_nnames;                      /* names kept in vm_busy_names (at most BK_VM_NAMES) */
    uint64_t vm_started;                /* outside machines without a lock that were started while they were copied: their earlier copy goes on, as a running
                                         * one's (not in vm_busy), and each is one of errors: the next run copies it, or finds it running */
    char vm_started_names[BK_VM_NAMES][BK_VM_NAME];
    char vm_busy_names[BK_VM_NAMES][BK_VM_NAME];   /* UTF-8, no control characters */
    uint64_t safes_open;                /* open safes that had changed: not copied, their last copy carried over */
    struct { char name[BK_VM_NAME]; time_t copied; } safes[BK_SAFES];      /* copied: when that copy was made; 0: there is none */
    uint64_t missing;                   /* incl entries that aren't there: not an error */
    char missing_names[BK_MISSING][256];/* the first ones */
    BkPlace places[BK_PLACES];          /* one for each of srcs. Also when nothing was read, and there is no backup: -1, backup.placeAway */
    char id[BK_ID_LEN];                 /* snapshot created */
    char error[256];
};

/* Our own folders on a destination, <dest>/LordOS-Backups/<machine>, by descriptor: one that is a link leads to whatever it says (the
 * home itself, somebody else's files), and is refused, never followed: -1 with errno ELOOP (backup.folderIsLink). make: the two
 * are made when they aren't there, never what is above. at: a path of that descriptor (/proc/self/fd/N), for as long as it is open:
 * the functions below take it as `machine` too, and then a name that is changed meanwhile leads nowhere else. Given another
 * path, each of them opens it like this by itself. Files in it are opened without following links as well */
#define BK_AT 32
int  bk_open(const char *machine, int make, char at[BK_AT]);
/* Only one LordOS at a time writes there: an advisory lock (flock) on that descriptor, which goes when it is closed or its process
 * ends, however it ends. 0; -1: another one has it. Where the file system has no locks: 0, as it always was */
int  bk_lock(int fd);

/* 0: done; 1: interrupted; -1: error (r->error). What was interrupted stays in .inprogress-…, and the next run goes on in that same folder: it
 * leaves what is still so, puts right the rest, and takes away what isn't in the home any more. So a backup that is stopped many times is one
 * folder, never several to delete. Whatever else was left there only gets another name (.deleting-…), and goes after the copy, never before it. */
int  bk_snapshot(BkRun *r, time_t now);

/* What a backup says of its outside sources (.lordos-places/places.json): for a person to read, and nothing else. It is the disk's word: never
 * where to write. state: BKS_COPIED, KEPT, PART, LEFT or NONE; copied as in BkPlace (BKS_COPIED: the backup's own time), 0 for one after it. A name or a
 * path with control characters isn't taken, nor is a text that isn't all as it should be. How many; 0: none, or it can't be read. key: of an encrypted
 * destination, or NULL. view: of the new kind, open (what is signed; while it is closed there is store.h bst_places_hint), and then machine and key aren't used */
struct BkView;
typedef struct { int n, state; time_t copied; char name[256], path[PATH_MAX]; } BkSaid;
int  bk_places_said(const char *machine, const char *id, const uint8_t *key, struct BkView *view, BkSaid *out, int max);
int  bk_places_parse(const char *text, size_t len, time_t at, BkSaid *out, int max);     /* at: the backup's time */
/* the same text again (new memory; NULL: no memory): what bk_places_said reads. Names and paths are cleaned of what isn't text */
char *bk_places_text(const BkSaid *v, int n);
/* ".lordos-places/<n>": of a mark, of what is restored */
void bk_place_rel(int n, char out[32]);
/* the ones whose last copy isn't in the backup just made: for bk_thin's keep, which then has to be called with them. How many of out */
int  bk_places_keep(const BkRun *r, char (*out)[32], int max);

/* Complete snapshots of this machine, oldest first. Returns the count. */
int  bk_list(const char *machine, char (*ids)[BK_ID_LEN], int max);
int  bk_id_valid(const char *id);
time_t bk_id_time(const char *id);      /* local time encoded in the name, or -1 */
void bk_id_make(time_t t, char out[BK_ID_LEN]);
int  bk_id_after(const char *last, char out[BK_ID_LEN]);       /* the name of one made right after that one; -1: there is none */

/* Retention (pure function): sets keep[i] for the snapshots that stay. t[] is oldest first.
 * Everything from the last 24 h; the newest of each day up to 30 days; the newest of each week
 * after that. The newest snapshot always stays. tz_off: seconds to add for local time. */
void bk_retention(const time_t *t, int n, time_t now, long tz_off, int *keep);
/* Applies retention and, if space is short (need bytes), deletes the oldest (never the newest). */
int  bk_prune(const char *machine, time_t now, uint64_t need);
/* The same, but for the last one that has each of those rels as a file or a folder of its own: it stays, whatever its age and
 * however little room there is (a source that is a link now: nothing newer has what was in it). id: that backup stays too (the last
 * one of a computer that was: what is copied after it is of another home). NULL: none */
int  bk_thin(const char *machine, time_t now, uint64_t need, const char *const *keep, int nkeep, const char *id);
/* What rel is in the newest backup that has it: 1 a folder or a file, 2 a link, 0 in none. No link is followed */
int  bk_last_as(const char *machine, const char *rel);
int  bk_delete(const char *machine, const char *id);
/* Deletes what interrupted runs left (never a backup): before the folder is encrypted. 0; -1: something of it is still there */
int  bk_drop_partial(const char *machine);

/* Where an outside source is now, by this computer's settings and never by what a disk says: base (it is there), or base/as, made if
 * it isn't. file: the source is a file; only that one is restored, to base/file. A place that isn't given is never restored */
typedef struct { int n; const char *base, *as, *file; dev_t dev; ino_t ino; } BkPlaceTo;    /* ino != 0: base is still that folder, or nothing is written */

#define BK_NAMED 16                     /* files named in a restore's answer */
/* Restores rel ("" = everything) from a snapshot into base/rel (base: normally home).
 * replace = 0: if the target exists and differs, the restored copy goes next to it as
 * "name<suffix>" (suffix comes from the UI, no '/'); replace = 1: it is replaced. Never writes
 * where lord.fs refuses to (fsops_protected) nor outside its roots (fsops_allowed). */
typedef struct {
    uint64_t files, bytes, kept_both, replaced, skipped, errors;
    uint64_t empty;                     /* NOT restored (in errors too): only the empty key opens them (crypt.h), so anybody could
                                         * have written them. bk_recover can put them apart, if the person asks */
    uint64_t links;                     /* NOT restored: links of an encrypted backup. They aren't encrypted, so nothing says who made them */
    char links_file[PATH_MAX];          /* the list of them all, a text file in the home; "" when there are none */
    struct BkLinks *list;               /* bk_restore_list's: one list for all the items */
    char names[BK_NAMED][256];          /* the first of the empty ones, relative to what was restored */
    volatile int *cancel;
    const uint8_t *key;                 /* to decrypt (encrypted destination), or NULL */
    const BkPlaceTo *to;                /* for .lordos-places/<n>/…, which isn't of base. That one alone and not in to: -1, backup.placeAway */
    int nto;
    int left[BK_PLACES], nleft;         /* restoring everything: the places that this backup has and to doesn't, or that couldn't be opened */
    struct BkView *view;                /* a backup of the new kind, open (store.h): machine isn't used, and its links are restored, for they are signed. Or NULL */
    char error[256];
} BkRestore;
/* The files that only the empty key opens, among rels, into a new folder of their own (folder: its path): <home>/LordOS-Recovered-<id>-<random>,
 * 0700, made for this. Never at their places: files are 0600, links and everything else are left out, and the names say nothing to
 * anybody: a leading dot becomes "_." and what LordOS opens or lists by itself (.desktop, .lordvm…) ends in ".recovered".
 * Files that the real key opens aren't here: those are bk_restore's. */
int  bk_recover(const char *machine, const char *id, const char *const *rels, int n, const char *home, BkRestore *out,
                char *folder, size_t fn);
int  bk_restore(const char *machine, const char *id, const char *rel, const char *base,
                int replace, const char *suffix, BkRestore *out);

/* Looks at every file of an encrypted destination's backups (crypt.h bkc_probe_fd), each inode once however many backups share
 * it, and changes nothing. `after`: backups up to that name are known to be right ("" : none). Interrupted runs are looked at
 * too, for the next one links from them. 0 done, 1 cancelled, -1 no memory. between: called for every file; != 0 stops */
typedef struct { char id[BK_ID_LEN]; uint64_t clear, empty, unknown; } BkCheckOne;
typedef struct {
    const char *machine, *after;
    const uint8_t *key;
    int (*between)(void);
    /* output */
    uint64_t files, clear, empty, unknown, errors;      /* files, each counted once; errors: couldn't be read */
    BkCheckOne *backups;                                /* the ones with something wrong, oldest first */
    int nbackups;
    struct { dev_t dev; ino_t ino; } *wrong;            /* sorted: bk_check_wrong */
    size_t nwrong;
    char through[BK_ID_LEN];                            /* the newest backup looked at */
} BkCheck;
int  bk_check(BkCheck *c);
int  bk_check_wrong(const BkCheck *c, dev_t dev, ino_t ino);
void bk_check_free(BkCheck *c);

/* Safe rel: relative, no "..", ".", "//" or control characters. "" is valid. */
int  bk_rel_valid(const char *rel);

/* 1 when a destination (a real path) is the home folder itself or a folder inside it on the home's own filesystem:
 * what is backed up, so the copy would sit on the disk it protects (backup.destInHome). A disk mounted inside the
 * home is another filesystem, which the walk never enters: 0. Paths that can't be checked count as inside. */
int  bk_dest_in_source(const char *dest_real, const char *home_real);
/* 1: other computers have the folder of the backups open, what holds it, or one inside it (Settings → Sharing). Backups
 * aren't encrypted unless the person asks, and a restore trusts what is there: asked before every copy and every restore */
int  bk_dest_shared(const char *dest_real);

/* Several files and folders at once (GitHub #231): each item is restored by bk_restore, one after the other, with every
 * check it does for one (the same validation, nothing outside the snapshot, nothing where lord.fs may not write). The
 * list is checked whole before anything is restored: 1 to BK_RESTORE_MAX items, each a bk_rel_valid path; "" (the
 * whole snapshot) only alone. An item inside another listed folder (or listed twice) comes back with that folder and is
 * not restored twice (items[i].r = BK_ITEM_COVERED). out has the totals; items[i] (n entries) each item's own: r (0
 * done, -1 refused or failed, 1 not reached: cancelled), its counts and its error code. step(ud, i) runs before item i.
 * Returns -1 for a bad list (out->error says why, nothing restored), 1 when cancelled, else 0 (items may have failed). */
#define BK_RESTORE_MAX 64
#define BK_ITEM_COVERED 2
typedef struct { int r; uint64_t files, kept_both, replaced, skipped, errors; char error[256]; } BkItem;
int  bk_restore_list_valid(const char *const *rels, int n);
int  bk_restore_list(const char *machine, const char *id, const char *const *rels, int n, const char *base, int replace,
                     const char *suffix, BkRestore *out, BkItem *items, void (*step)(void *ud, int i), void *ud);

#endif
