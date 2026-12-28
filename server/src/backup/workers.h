/* workers.h — which backup, restore or delete goes next (docs/BACKUP-JOBS.md 17.6, J7). Pure: no thread, no lock, no disk, no
 * clock, no memory of its own. AGENTS.md "Backups with jobs" sets its limits: at most three at once, and never two on one
 * destination, disk or account. */
#ifndef LORD_BACKUP_WORKERS_H
#define LORD_BACKUP_WORKERS_H

#include <sys/types.h>
#include <time.h>

/* What a destination takes for itself while it works: the physical disks it is on (backup/place.h bkp_group), or an account */
#define BKG_DISKS 16
typedef struct {
    int unknown;                        /* its disks, or some of them, can't be told */
    int n;
    dev_t disk[BKG_DISKS];
    char account[64];                   /* "" : not one */
} BkGroup;

/* 1: they can't work at once: a disk or an account in common, or both unknown. NULL is unknown. One that is unknown and one
 * that isn't can (17.6: "only one of those works at a time") */
int bkg_clash(const BkGroup *a, const BkGroup *b);

#define BKW_MAX 3                       /* workers at once, whatever the limit that is asked for */
#define BKW_ITEMS 512                   /* 16 jobs of 8 destinations have 128, and as many restores and deletes fit. With more, nothing is started */
enum { BKW_BACKUP, BKW_RESTORE, BKW_DELETE };
enum { BKW_PAUSED = 1, BKW_SILENT = 2 };        /* held: paused by the person or the battery; its disk doesn't answer */

typedef struct {
    int kind, dest;                     /* dest: the caller's number for the destination, the same in all that is about it */
    int asked;                          /* asked for by the person: 1 and up, in the order it was; 0: it is only due */
    int busy;                           /* 0: it waits. Working: 1 and up, in the order they started */
    int told;                           /* working, and told to stop or to step aside: it hasn't ended yet */
    int held;                           /* working: BKW_PAUSED | BKW_SILENT */
    time_t due;                         /* a backup that nobody asked for: since when it waits. 0 with asked 0: nothing to do now */
    const BkGroup *g;
} BkwItem;

/* The one that goes next, or -1. *aside -1: start it now. Otherwise it can't start yet: tell the worker *aside to step aside
 * for it, and mark it told. After either, call again until it says -1 (a restore on two disks may need two to step aside), and
 * then each time something changes. A backup that stepped aside is given again as one that waits, with the same asked and due.
 *
 *   order   restores, deletes, what was asked for in that order, and what is due, the one that waits longest first
 *   aside   only a backup does, and only for a restore: the one with its disk; or, with no place free, the last to start
 *           among those whose disk answers. A restore waits for another restore or a delete, never for a backup that answers
 *   turns   one that waits for a disk keeps the rest of its disks from those after it, so that it isn't passed over for ever.
 *           Not when what it waits for is paused or silent: a disk that never answers holds its own destinations and no other */
int bkw_next(const BkwItem *v, int n, int limit, int *aside);

#endif
