/* jobs.h — the settings of Backups' jobs: ~/.config/lordos/backup-jobs.json (docs/BACKUP-JOBS.md 16.2, 16.5).
 *
 * Pure text and memory: no thread, no JavaScript, no disk (but the two of samedisk.c, at the end), nothing static. backup.c reads
 * and writes the files. Whatever a function refuses is said with a code of errors.json; which one for what is in 16.5.
 *
 * NOT WRITTEN YET (piece B of 16.6): every function answers what its line below says for a failure. */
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
#define BKJ_TEXT      (512u << 10)      /* bytes of the file, and of what configure is given */

/* What a job copies. In the home, a text in the file: rel ("" is all of it), n 0 and the rest NULL. Outside of it, an object
 * (17.1): rel NULL, n its number in the job and in .lordos-places/<n>/, and its four fields. Stage 1 refuses an object
 * (backup.sourceOutside), so there n is always 0 */
typedef struct { char *rel; int n, empty; char *path, *uuid, *sub; } BkjSource;
typedef struct {
    char id[BKJ_ID], path[PATH_MAX];    /* id "": it has none yet (bkj_ids) */
    char uuid[64];                      /* its file system's, only outside of /media and /run/media (17.1); "" in stage 1 */
    char **incl;                        /* rels of the backup's tree, so also inside a place; NULL: everything of the job */
    int nincl, interval, at, encrypt;   /* interval in seconds, 0 by hand; at: minutes of the day, or -1 */
} BkjDest;
typedef struct {
    char id[BKJ_ID], name[260], icon[12];
    BkjSource *src;
    char **excl;                        /* rels of the backup's tree */
    int nsrc, nexcl, ndests, places;    /* places: the last n given to an outside source (17.1); 0 in stage 1 */
    BkjDest d[BKJ_DESTS];
} BkjJob;
typedef struct { int version, rev, battery, off, njobs; BkjJob *j; } BkjSet;

/* 0; -1: not valid (err: the code); -2: a version this LordOS doesn't know. wire: from the window, so ids may be missing. out
 * is empty after a failure, and bkj_free is for whoever got a 0 */
int    bkj_parse(const char *text, size_t n, int wire, BkjSet *out, char *err, size_t en);
char  *bkj_text(const BkjSet *s);                               /* new memory; NULL without it */
void   bkj_free(BkjSet *s);                                     /* what is in it, and it is empty then */
int    bkj_ids(BkjSet *s, const BkjSet *old);                   /* gives the missing ids. -1: one that isn't in old (backup.noSuchJob) */
int    bkj_from_old(const char *backup_json, size_t n, BkjSet *out);    /* backup.json as the first job. -1: it can't be read */
/* backup.json for an older LordOS; new memory. Its dest is "" unless that LordOS can go on with it: all of the home, everything of
 * the job, a place it takes and today's format */
char  *bkj_old_text(const BkjSet *s);
/* What an older LordOS changed in backup.json: only the values that aren't what bkj_old_text(s) writes. 1: s has them now; 0: there
 * is nothing; -1: it can't be read */
int    bkj_adopt(BkjSet *s, const char *backup_json, size_t n);
int    bkj_folder(const BkjJob *j, const char *host, const char *user, char *out, size_t n);    /* "<host>-<user>[~<id>]"; -1: no room */
/* what the engine gets (BkRun incl): *incl is new memory with pointers into j and d, NULL with *n 0 for all of the home. -1:
 * nothing is left to copy, or no memory */
int    bkj_effective(const BkjJob *j, const BkjDest *d, const char ***incl, int *n);
/* when it is due (0: never by itself). failed: the last try did; nodest: its disk wasn't there; started: the session */
time_t bkj_due(int interval, int at, time_t last_ok, time_t last_try, int failed, int nodest, time_t started, time_t now);

/* samedisk.c. These wait for a disk: never on lord-server's own thread, nor with backup.c's mutex held.
 * bkj_same_disk: are two folders on the same physical disk (3.3)? 1, 0, -1 it can't be told.
 * bkj_source_check: can the engine's walk of the home get to rel? 0, or -1 with the code: backup.sourceOutside when it is on another
 * disk mounted there, or behind a link; backup.sourceMissing when it isn't there */
int    bkj_same_disk(const char *a, const char *b);
int    bkj_source_check(const char *home, const char *rel, char *err, size_t en);

#endif
