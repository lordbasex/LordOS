/* safe_admin.h — the two root actions of a safe (safe_admin.c; docs/ENCRYPTED-DISKS.md 16.12; AGENTS.md "2026-12-23, Safes"
 * S1, S2 and S4). Nothing else about safes runs as root. */
#ifndef LORD_DISK_SAFE_ADMIN_H
#define LORD_DISK_SAFE_ADMIN_H

#include "../admin.h"
#include "safedm.h"

#include <stdint.h>

void safe_act_open(const AdminReq *r, const char *arg, size_t len);
void safe_act_close(const AdminReq *r, const char *arg, size_t len);

/* Any session user: the file has to be theirs, and only what safe-open made for that same user is closed */
#define SAFE_ADMIN_ACTIONS \
    { "safe-open", safe_act_open, A_FORK | A_ANYONE }, \
    { "safe-close", safe_act_close, A_FORK | A_ANYONE },

/* What the two actions ask of the system, one call each: the unit tests (tests/safe_admin_test.c) put a pretend kernel
 * behind it, make each one fail and kill the helper after each one. Every int answers 0 (or a descriptor) or -errno. */
typedef struct {
    int (*open_file)(const AdminReq *r, const char *path);                    /* as the user, never following a last link */
    int (*stat_file)(int fd, unsigned *maj, unsigned *min, uint64_t *ino, uint64_t *size, unsigned *uid, int *regular);
    int (*local_fs)(int fd);                                                  /* 1 a local file system we know */
    int (*in_safe)(unsigned maj, unsigned min);                               /* 1 the file is inside an open safe */
    int (*lock)(unsigned uid);                                                /* one safe-open of that person sets up at a time: fd */
    int (*list)(unsigned uid, SafeId *ids, int max);                          /* that user's safes in the kernel: how many */
    int (*loop_attach)(int fd, uint64_t off, uint64_t len, unsigned *maj, unsigned *min);      /* fd of the loop device */
    int (*dm_create)(const char *name, const char *uuid, unsigned *minor);
    int (*dm_load)(const char *name, uint64_t sectors, const char *params);   /* one crypt target; params say no key */
    int (*dm_open)(unsigned minor);                                           /* fd of /dev/dm-<minor> */
    int (*dm_remove)(const char *name, int deferred);
    int (*dm_resume)(const char *name);
    int (*dm_status)(const char *name, char *uuid, size_t n, unsigned *minor, int *opened);    /* -ENXIO: not there */
    int (*read_key)(uint8_t key[64]);                                         /* from the pipe lord-server made: all or nothing */
    long (*key_add)(const char *desc, const uint8_t key[64]);
    void (*key_drop)(long id);
    int (*tool)(const char *prog, const char *const args[], const char *dev); /* fstool_run: the exit code, < 0 not run */
    int (*mkpoint)(const AdminReq *r, const char *leaf, char *dir, size_t n); /* /media/<user>/<leaf>, empty, root's */
    int (*mount)(const char *dev, const char *dir);
    int (*own)(const char *dir);                                              /* a new safe's top folder: only its owner enters */
    int (*mounts)(unsigned minor, const char *user, char *dirs, size_t n);    /* where it is mounted under /media/<user>, one a line */
    int (*umount)(const char *dir);
    void (*rmpoint)(const char *dir);
    void (*close)(int fd);
    void (*nap)(int ms);
    int (*orphan)(void);                                                      /* 1: who asked is gone */
} SafeSys;
extern const SafeSys *safe_sys;

/* How long root waits: for the whole key, from the first byte asked for to the end of the pipe (lord-vault has written it all
 * before root is asked), and for another safe-open or safe-close of the same person to be done setting up */
#ifndef SAFE_KEY_MS
#define SAFE_KEY_MS 5000
#endif
#ifndef SAFE_LOCK_MS
#define SAFE_LOCK_MS 10000
#endif
#ifndef SAFE_LOCK_DIR
#define SAFE_LOCK_DIR "/run/lordos"
#endif

#ifdef SAFE_TEST
/* tests only: called after each step with its number (docs/ENCRYPTED-DISKS.md 16.12), so the helper can be killed there */
extern void (*safe_test_step)(int step);
extern const SafeSys safe_kernel;
#endif

#endif
