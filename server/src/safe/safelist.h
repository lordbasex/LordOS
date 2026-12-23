/* safelist.h — the safes that are open, as the kernel says it: read from /sys and /proc without root, so a session finds the
 * ones another one left open (docs/ENCRYPTED-DISKS.md 16.12). Thread-safe. */
#ifndef LORD_SAFE_SAFELIST_H
#define LORD_SAFE_SAFELIST_H

#include "../disk/safedm.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    SafeId id;
    unsigned maj, min;                  /* the mapping's: what stat gives for every file inside */
    char file[PATH_MAX];                /* the safe's file, "" when the kernel doesn't say */
    char mount[PATH_MAX];               /* "" : unmounted, and something still holds it */
} SafeOpen;

int  safelist(SafeOpen *o, int max);              /* this user's, at most SAFE_OPEN_MAX matter: how many */
int  safelist_find(const SafeId *id, SafeOpen *o);     /* 1 found */
/* how much was read from and written to it since it opened, in sectors: whether it is being used */
int  safelist_io(const SafeOpen *o, uint64_t *n);

/* What is inside a safe isn't written down outside it (section 7). refresh: after one opens or closes. inside: whether a real
 * path is in an open safe, by the folders of the last refresh (no system call: every thumbnail and log line asks) */
void safelist_refresh(void);
/* every folder a safe of this session has opened on, closed or not (at most 64, the oldest goes first): fn(path, open now) */
/* whether a path (absolute, or "~/…"), or what would be there, leads into one of those folders: by itself, by links (followed
 * here one by one, so a link to a safe that has closed still says where it led), or by another mount of an open one. The way it
 * took is then one of the folders too. Nothing on a network or FUSE mount is touched: a safe is never there */
int  safelist_leads(const char *path);
extern int (*safelist_remote)(const char *path);         /* fsops_remote_path, set by safe.c: the mount table alone says */
void safelist_folders(void (*fn)(const char *path, int open, void *ctx), void *ctx);
int  safelist_inside(const char *real);
/* whether a real path is an open safe's file, or a folder with one below it: it isn't moved, renamed or trashed (fsops.h
 * fsops_set_in_use) */
int  safelist_holds(const char *real);

/* Who is using it, of this user's programs: the program's name and one file each, at most max. A program with its own view of
 * the disks that only holds the mount has no file. The names are other programs' text */
typedef struct { char app[64]; char file[256]; } SafeUser;
int  safelist_users(const SafeOpen *o, SafeUser *u, int max);

/* tests: other folders for /sys and /proc */
extern const char *safelist_sys, *safelist_proc;

#endif
