/* safe_end.h — closing a safe, shared by the root helper (safe_admin.c, safe_room.c) and lord-sessiond (remote/sess.c), which links
 * this file and not the ones that open: it can't open a safe and never has a key (docs/ENCRYPTED-DISKS.md 17.2 and 17.3; AGENTS.md
 * "2026-12-23, Safes: five more steps"). */
#ifndef LORD_DISK_SAFE_END_H
#define LORD_DISK_SAFE_END_H

#include "safedm.h"

#include <stddef.h>
#include <stdint.h>

enum { SAFE_EMPTY, SAFE_LIVE, SAFE_DEAD };      /* no table yet; the cipher's; only `error`: its key is gone, a program still has a file */
typedef struct { SafeId id; int gen, state, opened; unsigned minor; uint64_t sectors; char name[96]; } SafeMap;
#define SAFE_MAPS_MAX (SAFE_OPEN_MAX * (SAFE_GEN_MAX + 1) * 2)

/* What closing asks of the system, one call each (tests/safe_admin_test.c puts a pretend kernel behind it). 0 or -errno */
typedef struct {
    int (*lock)(unsigned uid);                                          /* one safe-open or safe-close of that person sets up at a time: fd */
    int (*list)(unsigned uid, SafeMap *m, int max);                     /* that user's mappings: how many, or -errno */
    void (*sweep_in)(unsigned uid);                                     /* that user's inner mappings nobody holds go (safe_grow.c) */
    int (*dm_status)(const char *name);                                 /* 0 there, -ENXIO not */
    int (*dm_remove)(const char *name, int deferred);
    int (*dm_load_error)(const char *name, uint64_t sectors);           /* the `error` target alone: no key, no data */
    int (*dm_resume)(const char *name, int quick);                      /* puts the loaded table to work. quick: without waiting for the file system */
    int (*mounts)(unsigned minor, const char *user, char *dirs, size_t n);    /* where it is mounted under /media/<user>, one a line */
    int (*umount)(const char *dir);
    int (*detach)(const char *dir);                                     /* the lazy one */
    void (*rmpoint)(const char *dir);
    int (*top)(const char *dir, unsigned minor);                        /* fd of that mapping's own top folder; -EBUSY: something else is mounted over it */
    int (*trim)(int top, int ms);
    int (*sync)(int top, int ms);
    int (*hold)(const char *name, int ms, int *frozen);                 /* who may freeze or thaw it: fd. frozen: whose, 0 not. ms: how long to wait for a keeper to let go */
    void (*mark)(int hold, int frozen);
    int (*freeze)(int top, int on);
    void (*let_go)(int hold, const char *name, int gone);
    void (*close)(int fd);
    void (*nap)(int ms);
} SafeEndSys;
extern const SafeEndSys *safe_end_sys;

/* how: PLAIN a plain unmount, with a file open it stays open; CERTAIN (sign-out only) also then: syncfs, the table replaced by `error`, a
 * lazy unmount. NULL closed, or why not: "missing", "busy", "held" (unmounted, a program with a view of its own has it), "failed" */
enum { SAFE_PLAIN, SAFE_CERTAIN };
const char *safe_end(unsigned uid, const char *user, const SafeId *id, int how);
/* The same, and the free space at the end of a file that grows is cut off, down to *cut bytes of its data; *cut comes back 0 when it wasn't. Whoever
 * links safe_grow.c has the two steps (lord-sessiond doesn't, and never cuts): before the unmount, a descriptor of the mapping or -1; after it, 1 cut */
const char *safe_end_to(unsigned uid, const char *user, const SafeId *id, int how, uint64_t *cut);
typedef struct { int (*before)(const SafeMap *m, int top, uint64_t cut); int (*after)(const SafeMap *m, int dev, uint64_t cut); } SafeCut;
extern const SafeCut *safe_cut;
/* every safe of that user: how many are still open */
int  safe_end_all(unsigned uid, const char *user, int how);
/* thaws it if it was left frozen and nobody keeps it so. ask: a keeper that is there is told to let go. 0 it isn't frozen now; -ENXIO that
 * person has no such safe open */
int  safe_thaw(unsigned uid, const char *user, const SafeId *id, int ask);

/* from /sys, without the device mapper (opening it would load it on a computer without safes): the users with an open one */
int  safe_users(unsigned *uids, int max);
/* the ones left marked as frozen: calls fn(uid, id) */
void safe_frozen_left(void (*fn)(unsigned uid, const SafeId *id));

/* That person's leftovers that nobody holds go. How many are open; when id is given, whether it is one of them (*is) and the first
 * free number for another mapping of the same file (*gen, -1 none): what a certain close left dead can still be held. With the lock */
int  safe_sweep(unsigned uid, const SafeId *id, int *is, int *gen);
int  safe_wait_gone(const char *name, int ms);
/* the open one of that id, 0 */
int  safe_live(unsigned uid, const SafeId *id, SafeMap *m);

/* shared with safe_admin.c: one device-mapper ioctl; buf begins with struct dm_ioctl */
int  safe_dm_call(unsigned long req, const char *name, const char *uuid, uint32_t flags, void *buf, size_t n);
int  safe_dm_load(const char *name, uint64_t sectors, const char *type, const char *params, uint32_t flags);
int  safe_in_safe(unsigned maj, unsigned min);
int  safe_sysline(const char *path, char *out, size_t n);
int  safe_mono_ms(void);
int  safe_left_ms(int t0, int ms);
void safe_failed(const char *step, int e);

#ifndef SAFE_LOCK_MS
#define SAFE_LOCK_MS 10000              /* for another safe-open or safe-close of the same person to be done setting up */
#endif
#ifndef SAFE_LOCK_DIR
#define SAFE_LOCK_DIR "/run/lordos"
#endif
#define SAFE_TRIM_MS 1500               /* for giving space back: the computer waits 4 seconds at most to sleep */
#define SAFE_HOLD_MS 8000               /* for a keeper: it may be in FIFREEZE, writing what is pending */
#define SAFE_SYNC_MS 10000

#ifdef SAFE_TEST
extern void (*safe_test_step)(int step);
extern const SafeEndSys safe_end_kernel;
#define SAFE_STEP(n) do { if (safe_test_step) safe_test_step(n); } while (0)
#else
#define SAFE_STEP(n) do { } while (0)
#endif

#endif
