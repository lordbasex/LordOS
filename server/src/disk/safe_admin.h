/* safe_admin.h — the root actions of a safe (safe_admin.c, safe_room.c; docs/ENCRYPTED-DISKS.md 16.12; AGENTS.md "2026-12-23, Safes"
 * S1, S2 and S4, and "five more steps"). Nothing else about safes runs as root. */
#ifndef LORD_DISK_SAFE_ADMIN_H
#define LORD_DISK_SAFE_ADMIN_H

#include "../admin.h"
#include "safe_end.h"
#include "safedm.h"

#include <stdint.h>

void safe_act_open(const AdminReq *r, const char *arg, size_t len);
void safe_act_close(const AdminReq *r, const char *arg, size_t len);
void safe_act_grow(const AdminReq *r, const char *arg, size_t len);              /* safe_grow.c */

/* safe_room.c: the disk below is about to fill. safe-freeze answers "LOG frozen" once it is, and its OK only when it is thawed again */
void safe_act_freeze(const AdminReq *r, const char *arg, size_t len);
void safe_act_thaw(const AdminReq *r, const char *arg, size_t len);

/* Any session user: the file has to be theirs, and only what safe-open made for that same user is closed, made larger, frozen or thawed */
#define SAFE_ADMIN_ACTIONS \
    { "safe-open", safe_act_open, A_FORK | A_ANYONE }, \
    { "safe-close", safe_act_close, A_FORK | A_ANYONE }, \
    { "safe-grow", safe_act_grow, A_FORK | A_ANYONE }, \
    { "safe-freeze", safe_act_freeze, A_FORK | A_ANYONE }, \
    { "safe-thaw", safe_act_thaw, A_FORK | A_ANYONE },

/* What opening asks of the system, one call each (closing: safe_end.h): the unit tests (tests/safe_admin_test.c) put a pretend kernel
 * behind it, make each one fail and kill the helper after each one. Every int answers 0 (or a descriptor) or -errno. */
typedef struct {
    int (*open_file)(const AdminReq *r, const char *path, int ro);            /* as the user, never following a last link */
    int (*stat_file)(int fd, unsigned *maj, unsigned *min, uint64_t *ino, uint64_t *size, unsigned *uid, int *regular);
    int (*local_fs)(int fd);                                                  /* 1 a local file system we know */
    int (*in_safe)(unsigned maj, unsigned min);                               /* 1 the file is inside an open safe */
    int (*loop_attach)(int fd, uint64_t off, uint64_t len, int ro, unsigned *maj, unsigned *min);      /* fd of the loop device. len 0: up to the end */
    int (*dm_create)(const char *name, const char *uuid, unsigned *maj, unsigned *min);
    int (*dm_load_in)(const char *name, uint64_t len, uint64_t max, unsigned lmaj, unsigned lmin, int ro);      /* the inner one: linear, then error */
    int (*dm_load)(const char *name, uint64_t sectors, const char *params, int ro);   /* one crypt target; params say no key */
    int (*dm_open)(unsigned minor, int inner);                                /* fd of /dev/dm-<minor> */
    int (*given_up)(int dev);                                                 /* 1 an earlier check couldn't repair it and said so in it; 2 the same mark, and the kernel counted errors too */
    int (*fs_bytes)(int dev, uint64_t *n);                                    /* what its ext4 says it takes; -ENOENT there is none */
    int (*read_key)(uint8_t key[64]);                                         /* from the pipe lord-server made: all or nothing */
    long (*key_add)(const char *desc, const uint8_t key[64]);
    void (*key_drop)(long id);
    int (*tool)(const char *prog, const char *const args[], const char *dev); /* fstool_run: the exit code, < 0 not run */
    int (*mkpoint)(const AdminReq *r, const char *leaf, char *dir, size_t n); /* /media/<user>/<leaf>, empty, root's */
    int (*mount)(const char *dev, const char *dir, int ro);                   /* ro 2: its journal isn't replayed either */
    int (*less_waiting)(unsigned maj, unsigned min);                          /* the kernel keeps little of what is written to that mapping waiting */
    int (*own)(const char *dir);                                              /* a new safe's top folder: only its owner enters */
    void (*close)(int fd);
    int (*orphan)(void);                                                      /* 1: who asked is gone */
} SafeSys;
extern const SafeSys *safe_sys;

/* and what growing asks (safe_grow.c) */
typedef struct {
    int (*loop)(unsigned minor, const SafeId *id, uint64_t *off);             /* the loop device below, of that very file: fd; -EOPNOTSUPP it doesn't grow */
    int (*file)(unsigned minor, const SafeId *id, uint64_t *size);
    int (*capacity)(int loop);
    int (*loop_size)(int loop, uint64_t *bytes);
    int (*numbers)(int loop, unsigned *maj, unsigned *min);
    int (*inner)(const char *name, uint64_t *sectors);
    int (*load_inner)(const char *name, uint64_t len, uint64_t max, unsigned lmaj, unsigned lmin, int ro);
    int (*resize)(int top, uint64_t blocks);
    int (*inside)(int top, uint64_t *avail, uint64_t *free_);                 /* bytes: what the person can still write; and all that is free */
    int (*holes)(unsigned minor, const SafeId *id);                           /* what a longer file costs on the disk below: safedm.h SAFE_HOLES… */
    int (*longer)(const SafeId *id);                                          /* 1 it is being made longer now */
} SafeGrowSys;
extern const SafeGrowSys *safe_grow_sys;
int safe_load_inner(const char *name, uint64_t len, uint64_t max, unsigned lmaj, unsigned lmin, int ro);
int safe_given_up(int dev);
/* Mounting a damaged safe to read it is OFF: root refuses the word. It has the kernel's ext4 driver read, as root, an image that is known to be corrupt and may be somebody else's.
 * Reading its files without mounting it is being decided (docs/ENCRYPTED-DISKS.md 6.3). The unit test turns it on to try it */
#ifndef SAFE_RESCUE_MOUNT
#define SAFE_RESCUE_MOUNT 0
#endif
#define SAFE_WAITING_MAX (16u << 20)       /* bytes: what the freeze of a safe that grows has to write down first */
int safe_super(int dev, uint64_t *bytes, uint64_t *free_);     /* ext4's superblock: how large, how much is free; -ENOENT there is none */
/* the loop device under a safe, straight or through its inner mapping (*in: that one's minor + 1, or 0) */
int safe_loop_of(unsigned minor, char *loop, size_t n, unsigned *in);

/* and what the keeper asks (safe_room.c) */
typedef struct {
    int (*below)(unsigned minor, const SafeId *id);                           /* the safe's own file, by name: fd */
    int (*room)(int below, uint64_t *left, uint64_t *limit);
    int (*stuck)(void);                                                       /* 1 the desktop itself waits for a disk */
    int (*orphan)(void);
    int (*wait)(int ms);                                                      /* 1 asked to stop */
    void (*signals)(void);
} SafeRoomSys;
extern const SafeRoomSys *safe_room_sys;

/* How long root waits for the whole key, from the first byte asked for to the end of the pipe (lord-vault has written it all before
 * root is asked) */
#ifndef SAFE_KEY_MS
#define SAFE_KEY_MS 5000
#endif

#ifdef SAFE_TEST
extern const SafeSys safe_kernel;
extern const SafeGrowSys safe_grow_kernel;
#endif

#endif
