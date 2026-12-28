/* place.h — the folders outside the home that a backup reads, and the disks it is written on (docs/BACKUP-JOBS.md 17.3, J1 and
 * J2; AGENTS.md "Backups with jobs", which sets the limits). No thread, no JavaScript, no root. It reads disks and /sys: never
 * on the main thread. Thread-safe once bkp_person has been called.
 *
 * Everything is asked of the folder that was opened, never of a path that was looked at before: what bkp_open gives is a
 * descriptor, and what is read or written afterwards goes through it (/proc/self/fd/<n>). */
#ifndef LORD_BACKUP_PLACE_H
#define LORD_BACKUP_PLACE_H

#include "workers.h"

#include <limits.h>
#include <stddef.h>
#include <sys/types.h>

typedef struct {
    int n, empty, file;                 /* file: a file and not a folder */
    char path[PATH_MAX];                /* where it was when it was chosen, without links */
    char uuid[64];                      /* its file system's, as /dev/disk/by-uuid has it */
    char sub[PATH_MAX];                 /* the path inside that file system, from its top (Btrfs: with the subvolume); "" is all of it */
} BkpPlace;
typedef struct {
    int fd;                             /* O_PATH; the caller closes it. -1 when it isn't BKP_OK */
    dev_t dev;                          /* st_dev: what the walk stays in */
    dev_t disk;                         /* its block device, for bkp_group. Not the same as dev in Btrfs */
    char real[PATH_MAX];                /* where it is now */
} BkpOpen;
enum { BKP_OK, BKP_AWAY, BKP_REFUSED };

/* The person: their home, which is never a place, and their name, for /run/media/<user>. Once, before the rest. Until then
 * nothing is opened. 0, or -1 with a home that isn't there */
int  bkp_person(const char *home, const char *user);

/* What the person has just picked: checked, and the place filled in (n and empty stay as they were). dest: it is for a
 * destination. BKP_OK, or another one and the code in err */
int  bkp_choose(const char *path, int dest, BkpPlace *out, char *err, size_t en);
/* A place of the settings, before each run: where it was, or wherever its disk is mounted now, and checked again.
 * BKP_AWAY: its disk isn't there, or the folder isn't in it. BKP_REFUSED: it is, and it can't be used; err says why */
int  bkp_open(const BkpPlace *p, int dest, BkpOpen *out, char *err, size_t en);
/* <a destination that bkp_open gave>/LordOS-Backups/<name>, made if make: a descriptor to read it (the caller's), or -1. Nothing else is
 * ever made there. Refused if either isn't a folder of the person's where nobody else may write, on that same mount */
int  bkp_dest_folder(const BkpOpen *d, const char *name, int make, char *err, size_t en);
/* The physical disks of a block device (BkpOpen.disk): through partitions, LUKS, LVM, RAID, a loop's file and Btrfs of
 * several. 1: unknown (out->unknown), with those that could be told */
int  bkp_group(dev_t disk, BkGroup *out);

/* tests: their own */
extern const char *bkp_sys, *bkp_mounts, *bkp_uuids;

#endif
