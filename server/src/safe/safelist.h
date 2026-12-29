/* safelist.h — the safes that are open, as the kernel says it: read from /sys and /proc without root, so a session finds the
 * ones another one left open (docs/ENCRYPTED-DISKS.md 16.12). Thread-safe. */
#ifndef LORD_SAFE_SAFELIST_H
#define LORD_SAFE_SAFELIST_H

#include "../disk/safedm.h"

#include <limits.h>
#include <sys/statvfs.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

typedef struct {
    SafeId id;
    unsigned maj, min;                  /* the mapping's: what stat gives for every file inside */
    int grows, readonly;                /* its file is only as long as it needs (disk/safe_grow.c); opened only to be read: a rescue, or to be compared */
    uint64_t off, max;                  /* one that grows: where its data starts in the file, and how large it may get, in bytes */
    char file[PATH_MAX];                /* the safe's file, "" when the kernel doesn't say */
    char mount[PATH_MAX];               /* "" : unmounted, and something still holds it */
} SafeOpen;

int  safelist(SafeOpen *o, int max);              /* this user's, at most SAFE_OPEN_MAX matter: how many */
int  safelist_find(const SafeId *id, SafeOpen *o);     /* 1 found */
int  safelist_gone(const SafeId *id);          /* 1 the disk its file is on isn't there any more (disk/safedm.h) */
/* how much was read from and written to it since it opened, in sectors: whether it is being used */
int  safelist_io(const SafeOpen *o, uint64_t *n);
/* what is free where an open safe is mounted; 0. Any program of the person's can put something of its own over that folder, and then it is that program that answers, or
 * never does: with one there -1, and it isn't asked. The folder is held by its name alone (O_PATH), which asks nobody, and it is that one that is looked at and then asked:
 * what is put over it in between isn't */
int  safelist_room(const char *mount, struct statvfs *v);

/* What is inside a safe isn't written down outside it (section 7, sdk/insafe.js). There is no list of names: once a safe has been
 * open in the session, a path is written only if it is known to be outside.
 *   will_open  before root is asked: from here on, for the whole session (also told to the process that writes the log)
 *   was_open   it was
 *   outside    path (absolute, or "~/…") is there now, on a local disk, and not in a safe, by any way: every link is followed and
 *              every folder on the way is looked at. Nothing on a network or FUSE mount is touched: not known
 *   dev        a file's device is an open safe's
 *   mount_of   the folder of the open safe a path is in, by any way (links followed): 1 */
/*
 * refresh: after one opens or closes, for inside, which makes no system call */
void safelist_will_open(void);
int  safelist_was_open(void);
int  safelist_outside(const char *path);
int  safelist_dev(dev_t dev);
int  safelist_mount_of(const char *path, char *out, size_t n);
/* The folder, in the safe an archive is in, for what is looked at inside it: <the safe>/.lordos-archives/<name>, made if it isn't there. What is
 * given is the folder that was opened, each step without following a link and still on that safe's own disk, so that nothing left there beforehand (a
 * safe made by somebody else, another program) can take it outside. name: 1 to 8 hexadecimal digits. fd, or -errno and no path.
 * clear: empties it, when a safe opens; whatever else has that name goes. 0 */
#define SAFELIST_SEEN ".lordos-archives"
int  safelist_seen_dir(const char *archive, const char *name, char *out, size_t n);
int  safelist_seen_clear(const char *mount);
void safelist_refresh(void);
int  safelist_inside(const char *real);
extern int (*safelist_remote)(const char *path);         /* fsops_remote_path, set by safe.c: the mount table alone says */
/* whether a real path is an open safe's file, or a folder with one below it: it isn't moved, renamed or trashed (fsops.h
 * fsops_set_in_use). By its path now, and by its number */
int  safelist_holds(const char *real);

/* Who is using it, of this user's programs: the program's name and one file each, at most max. A program with its own view of
 * the disks that only holds the mount has no file. The names are other programs' text */
typedef struct { char app[64]; char file[256]; } SafeUser;
int  safelist_users(const SafeOpen *o, SafeUser *u, int max);

/* tests: other folders for /sys and /proc */
extern const char *safelist_sys, *safelist_proc;

#endif
