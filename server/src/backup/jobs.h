/* jobs.h — the settings of Backups' jobs: ~/.config/lordos/backup-jobs.json (docs/BACKUP-JOBS.md 16.2, 16.5).
 *
 * Pure text and memory: no thread, no JavaScript, no disk (but the two of samedisk.c, at the end), nothing static. backup.c reads
 * and writes the files. Whatever a function refuses is said with a code of errors.json; which one for what is in 16.5.
 * It needs engine.c for bk_rel_valid. */
#ifndef LORD_BACKUP_JOBS_H
#define LORD_BACKUP_JOBS_H

#include <limits.h>
#include <stddef.h>
#include <time.h>

#define BKJ_VERSION   1
#define BKJ_FIRST     "00000000"        /* the first job's id: the one made from backup.json */
#define BKJ_ID        9                 /* 8 lowercase hex digits + 0 */
#define BKJ_JOBS      16
#define BKJ_DESTS     8                 /* in a job */
#define BKJ_SOURCES   64                /* in a job */
#define BKJ_MARKS     256               /* "include" of a destination */
#define BKJ_EXCLUDES  56                /* in a job: with LordOS's own they fit in engine.h BK_MAX_EXCL */
#define BKJ_NAME      64                /* characters, not bytes */
#define BKJ_FOLDER    160               /* bytes of "<host>-<user>[~<id>][.v2]" */
#define BKJ_V2        ".v2"             /* the end of the name of a folder whose backups open with a key set (store.h) */
#define BKJ_FOUND     16                /* folders of other backups told of one disk */
#define BKJ_TEXT      (512u << 10)      /* bytes of the file, and of what configure is given */

/* What a job copies. In the home, a text in the file: rel ("" is all of it), n 0 and the rest NULL. Outside of it, an object
 * (17.1): rel NULL, n its number in the job and in .lordos-places/<n>/, drawn by lord-server and never another one's; path, uuid and sub as place.h's
 * BkpPlace; file: it is one, and not a folder; empty: the person said that it is right for it to have nothing. uuid NULL: just
 * chosen in the window, and nobody has looked at it yet (bkj_fill) */
typedef struct { char *rel; int n, empty, file; char *path, *uuid, *sub; int st; } BkjSource;
enum { BKJ_SRC, BKJ_SRC_LEAVING, BKJ_SRC_NEW };    /* st, only backup.c's: see its "an edit of the sources" */
typedef struct {
    char id[BKJ_ID], path[PATH_MAX];    /* id "": it has none yet (bkj_ids) */
    char uuid[64], sub[PATH_MAX];       /* its file system's and the path in it, as place.h's BkpPlace: only of one outside of /media and /run/media (17.1). "" both: there, or
                                         * just chosen and not looked at yet (bkj_fill) */
    char **incl;                        /* rels of the backup's tree, so also inside a place; NULL: everything of the job */
    int nincl, interval, at, encrypt;   /* interval in seconds, 0 by hand; at: minutes of the day, or -1 */
    char folder[BKJ_FOLDER];            /* the folder of LordOS-Backups it goes on with; "": its job's own (bkj_folder) */
    char keys[33];                      /* the key set its backups open with (docs/BACKUP-KEYS.md), 32 hex; "": none, they aren't of that kind. encrypt goes with it */
    char from[18];                      /* the last backup that was in it when it was chosen: never thinned out (engine.h BK_ID_LEN) */
    int sealed;                         /* its backups were seen encrypted, or were set up so: it only goes to 1, and encrypt stays with it.
                                         * Never worked out from what the disk holds now, which whoever has the disk decides */
    int only;                           /* "restoreOnly": backups that were on the disk already, to be restored. LordOS never writes in that folder, takes nothing out
                                         * of it, nor makes a backup on it, whoever asks; and it stays so: new backups go in another folder. It has a folder, and is by hand */
    char **want;                        /* only backup.c's ("an edit of the sources"): incl when the sources are answered */
    int nwant, edit;
} BkjDest;
typedef struct {
    char id[BKJ_ID], name[260], icon[12];
    BkjSource *src;
    char **excl;                        /* rels of the backup's tree */
    int nsrc, nexcl, ndests;
    int refused;                        /* only backup.c's: one of its sources being checked was refused */
    BkjDest d[BKJ_DESTS];
} BkjJob;
typedef struct { int version, rev, battery, off, njobs; BkjJob *j; } BkjSet;

/* Does the rest of lord-server know what to do with an outside source? Until backup.c does and sets it to 1, bkj_parse refuses one, backup.sourceOutside, in the file
 * too: a backup without it would be told as whole */
extern int bkj_outside;
/* An outside source's n, in the file, is from BKJ_PLACE up, and at most BKJ_PLACE_MAX (engine.h's). Below it are the window's own, for one that it brings */
#define BKJ_PLACE     1000000
#define BKJ_PLACE_MAX 99999999

/* 0; -1: not valid (err: the code); -2: a version this LordOS doesn't know. out is empty after a failure, and bkj_free is for
 * whoever got a 0.
 * Every field of 16.2 must be there, but for icon, "folder", "from" and "sealed". wire: from the window, so a job's or a destination's "id" may be missing (not
 * empty) and "version" too, a job's "pending" is more sources, and what the file may have and only does nothing is refused: a job
 * without sources, a new destination with an empty "include" (whether another had it is backup.c's to say), a mark under no source (backup.badPath), a folder of a disk twice in a job (backup.destTwice).
 * Of an outside source, wire takes n, path and empty: the rest is for bkj_fill */
int    bkj_parse(const char *text, size_t n, int wire, BkjSet *out, char *err, size_t en);
/* What only lord-server knows, after a wire bkj_parse and before anything else is done with s. old: as for bkj_ids. What was there already (a source by its n, a
 * destination by its id and its path) gets path, uuid, sub and file from old, whatever the window said of them. A source with an n under BKJ_PLACE is a new one: it
 * gets its number here, also in the marks and exclusions of its job that name it. At random, so that one that was ever used isn't given again, also when these settings
 * were lost and the backups weren't: a file is linked with the one before by its path. Another n that old doesn't have is refused (backup.badConfig), and s is only to
 * be freed then. Also without memory */
int    bkj_fill(BkjSet *s, const BkjSet *old, char *err, size_t en);
/* a new source was looked at (place.h bkp_choose). -1: no memory, or the file can't have it (a control character): backup.badPath, and it is as it was */
int    bkj_place_set(BkjSource *s, const char *path, const char *uuid, const char *sub, int file);
/* has the job that folder already, by whatever path? Its place in src, or -1 */
int    bkj_place_find(const BkjJob *j, const char *uuid, const char *sub);
/* where a source is in the backup's tree: rel, or ".lordos-places/<n>" in b. Never NULL */
const char *bkj_at(const BkjSource *s, char b[32]);
/* is rel of that source? "" is the home, and no place is in it */
int    bkj_covers(const BkjSource *s, const char *rel);
/* new memory. NULL without it, and also when bkj_parse wouldn't take the text as the file: an id is missing, a path that realpath
 * gave has a control character, it is over BKJ_TEXT. Nothing is to be written then (backup.saveFailed) */
char  *bkj_text(const BkjSet *s);
void   bkj_free(BkjSet *s);                                     /* what is in it, and it is empty then */
/* gives the missing ids. -1, and s as it was: one that isn't in old, or a destination that isn't of the same job there
 * (backup.noSuchJob). old: with what is being checked too; NULL: nothing */
int    bkj_ids(BkjSet *s, const BkjSet *old);
/* backup.json as the first job, with its ids and rev 0. -1: it can't be read. "{}" is a new LordOS's: no destination */
int    bkj_from_old(const char *backup_json, size_t n, BkjSet *out);
/* backup.json for an older LordOS; new memory. It has a dest only if that LordOS can go on with it: all of the home, everything of
 * the job, a place it takes and today's format. Otherwise there is no "dest" at all: those versions refuse a file with "dest": ""
 * whole. When Backups is off, interval is "manual", and "off" and "every" (which only bkj_from_old reads) say it. Not for the window: backup_config_json has its own text */
char  *bkj_old_text(const BkjSet *s);
/* What an older LordOS changed in backup.json: only the values that aren't what bkj_old_text(s) writes. 1: s has them now, with ids,
 * and rev is as it was; 0: there is nothing; -1: it can't be read, and s is as it was. Doing it again gives 0. What it doesn't take:
 * encrypt from true to false in the same destination; from a file without a destination, what is as in a new LordOS (those
 * versions forget the rest then), and the end of the one it had is only "by hand" */
int    bkj_adopt(BkjSet *s, const char *backup_json, size_t n);

/* What to do at the start (16.2's table) with the two files' texts. NULL: there is no such file, by ENOENT and nothing else; one
 * that can't be read is "" (and is kept). -1: no memory. Otherwise out has the settings to go on with, *settings what the status
 * says of them, and the answer is what to do, in this order:
 * BKJ_KEEP_*: rename that file to <it>.bad (or .bad-2…); BKJ_WRITE_JOBS: write bkj_text(out); BKJ_WRITE_OLD: write bkj_old_text(out).
 * Cut anywhere, the next start gets to the same. (BKJ_NEWER: 0, and neither file is ever written while it lasts.) */
enum { BKJ_OK, BKJ_DAMAGED, BKJ_NEWER };
enum { BKJ_WRITE_JOBS = 1, BKJ_WRITE_OLD = 2, BKJ_KEEP_JOBS = 4, BKJ_KEEP_OLD = 8 };
int    bkj_start(const char *jobs, size_t jn, const char *old, size_t on, BkjSet *out, int *settings);

/* "<host>-<user>[~<id>]", from bkcli_host_part and bkcli_user_part. -1: no room, or a job without an id. Of a destination with a key set, BKJ_V2 goes after it */
int    bkj_folder(const BkjJob *j, const char *host, const char *user, char *out, size_t n);
/* are they the same place of a disk, in one job, also by two paths? A folder that isn't named is each kind's own, so old backups and new ones can be beside each other */
int    bkj_same(const BkjDest *a, const BkjDest *b);
int    bkj_is_v2(const char *folder);
/* can that be such a folder's name, of any computer? Nothing else is ever opened by a name that a disk or a file gives */
int    bkj_folder_ok(const char *s);
/* what the engine gets (BkRun incl): *incl is new memory (free: only it) with pointers into j and d, NULL with *n 0 for all of the home and every place. -1:
 * nothing is left to copy, or no memory: no backup is made then (nincl 0 would be all of the home) */
int    bkj_effective(const BkjJob *j, const BkjDest *d, const char ***incl, int *n);
/* when it is due (0: never by itself). last_ok: the last good backup, 0 for none; failed: the last try did; nodest: its disk wasn't
 * there; started: the session. at is of localtime_r's clock. A time after now is of a clock that was wrong, and isn't waited for */
time_t bkj_due(int interval, int at, time_t last_ok, time_t last_try, int failed, int nodest, time_t started, time_t now);

/* samedisk.c. These wait for a disk: never on lord-server's own thread, nor with backup.c's mutex held.
 * bkj_same_disk: are two folders on the same physical disk (3.3)? 1, 0, -1 it can't be told.
 * bkj_source_check: can the engine's walk of the home get to rel? 0, or -1 with the code: backup.sourceOutside when it is on another
 * disk mounted there, is a link or is behind one; backup.sourceMissing when it isn't there; backup.sourceUnreadable when that can't be
 * told; backup.badPath
 * bkj_found: the folders with backups that are in <dest>/LordOS-Backups, of any job, user or computer, the ones with the newest first; at
 * most max. What is read there is somebody else's word: the name comes from job.json, which counts only when its id is the
 * folder's, and is "" when there is none. No link is followed. bkj_found_in: the same of one, 0; -1: there is no backup in it, with
 * errno (ELOOP: a link) */
/* last: the newest backup; enc: it isn't in the clear, or can't be told. set: the key set that opens them (of a BKJ_V2 folder), the highest number that is
 * whole there, "" when there is none; nobody signed what a disk says of it: it only tells what to ask for. (ways: bkfiles.h's kinds) */
#define BKJ_WAYS 10
typedef struct {
    char folder[BKJ_FOLDER], name[260], last[18];
    int n, enc, mode, nw;
    unsigned kn;
    char set[33];
    struct { int kind, pin; } w[BKJ_WAYS];
} BkjFound;
int    bkj_set_in(const char *dest, const char *folder, char set[33]);      /* that folder's, also without a backup in it. 1; 0 it has none; -1 it isn't there */
int    bkj_found(const char *dest, BkjFound *out, int max);
int    bkj_key_folders(const char *dest, char (*out)[PATH_MAX], int max);    /* whole paths, of the ones with a key set. How many */
int    bkj_disks(int (*ok)(const char *path), char (*out)[PATH_MAX], int max);      /* where the disks that are in are mounted, of those that ok lets */
int    bkj_found_in(const char *dest, const char *folder, BkjFound *out);
int    bkj_same_disk(const char *a, const char *b);
int    bkj_source_check(const char *home, const char *rel, char *err, size_t en);
extern const char *bkj_sys, *bkj_mounts;                         /* "/sys", "/proc/self/mountinfo"; the tests have their own */

#endif
