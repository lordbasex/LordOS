/* bkopen.h — the key sets of encrypted backups in lord-server: this computer's copies of them, what opens the backups while somebody looks or restores, and
 * the questions to lord-vault (vault/bkways.h). AGENTS.md: U4 for the ways, J5 for the signing key, J6 for what is kept open.
 *
 *   - To make a backup nothing is asked: the public key and this computer's signing key are here, and neither opens anything.
 *   - What opens them comes from lord-vault through a pipe, straight into locked memory. It stays while something uses it and 10 minutes more, and is wiped where it
 *     is, whoever is using it, by Lock, the screen's lock, sleep and the end of the session. It is in no answer, no log and no swap, and never in JavaScript.
 *   - A change of how they open is made whole by lord-vault, in memory. A new recovery key is shown before anything is written, and only bko_noted writes: until
 *     then nothing changed.
 *
 * One question at a time; it has threads of its own, because a security key and Argon2 take their time. `news` is
 * called from any of them, with nothing of ours held. */
#ifndef LORD_BACKUP_BKOPEN_H
#define LORD_BACKUP_BKOPEN_H

#include "bkfiles.h"
#include "store.h"

#define BKO_SETS 8
#ifndef BKO_OPEN_S
#define BKO_OPEN_S 600.0                /* open that long after its last use */
#endif

#ifdef BKO_TEST
extern double bko_told_s;               /* the tests shorten it where they look at it, and only there: a loaded machine takes its time */
#define BKO_TOLD_S bko_told_s
#endif
#ifndef BKO_TOLD_S
#define BKO_TOLD_S 15.0                 /* opened from a terminal, and the person can't be told: they close by themselves */
#endif

void  bko_start(const char *home, const char *computer, void (*news)(void));
void  bko_lock(void);                   /* everything that is open, and a question that is going on */
/* [{ "id", "n", "mode", "made", "mine", "outside", "ways": [{ "kind", "pin", "name", "added" }], "computers": [{ "name", "added", "this" }], "open": seconds left or 0 }]; new memory */
char *bko_sets_json(void);
int   bko_is(const char *hex);          /* 1: this computer can make backups with that set; 0 */
int   bko_is_open(const char *hex);
/* 1: this computer has it and isn't among the ones that may sign with it: another one changed it without knowing of this one. bko_use answers EKEYREJECTED to BKO_TO_MAKE */
int   bko_outside(const char *hex);
/* 1: this computer's copy of that set couldn't be read, nor now: the disk or the memory failed. It isn't known what it has, so nothing is made with it nor over it */
int   bko_unread(const char *hex);

/* For one run, one restore or one look: in locked memory of its own but for what opens them, which is the set's and is wiped under it by bko_lock: then *stop
 * is 1. job and state: as store.h, and they have to last. NULL: errno EIO bko_unread, ENOENT this computer has no such set, EACCES it isn't open and BKO_OPENED was asked,
 * EKEYREJECTED for BKO_TO_MAKE: this computer isn't among those that may sign, so nobody would list what it makes. Opening them puts it there again */
/* BKO_TO_LOOK: as BKO_OPENED, for what nobody asked for: they don't stay open longer for it */
enum { BKO_TO_MAKE = 0, BKO_OPENED, BKO_TO_LIST, BKO_TO_LOOK };
typedef struct BkoUse { BkSealed k; volatile int *stop; } BkoUse;
BkoUse *bko_use(const char *hex, const char *job, const char *state, int open);
void    bko_done(BkoUse *u);
/* the set's file onto a disk's folder: bkf_put, with its answers; whoever calls has its lock */
int     bko_put(const char *hex, int dir, int *others);
/* what a disk's folder has (bkf_list), against this computer's: 1 bko_put has something to do there. *later: the place in v of one that was changed on another
 * computer and that this one doesn't know, or -1. *doubt: that of one from before what it has, when this computer lost part of its record of which ones it had
 * itself, or -1: it may be one that was replaced here, whose keys would open what was made until then */
int     bko_look(const char *hex, const BkfSet *v, int n, int *later, int *doubt);
/* a set that this computer hasn't: which of a disk's files (bkf_list, the highest first; n > 0) it would go on with. When its own copy was lost or damaged, what is
 * left of it says which ones it replaced: they aren't taken. *replaced: there is no other one, and it is v[0]. -1: what is here can't be read now */
int     bko_pick(const char *hex, const BkfSet *v, int n, int *replaced);
int     bko_sha(const char *hex, uint8_t sha[32]);      /* of the file of now: what was put. 0 */

/* ---- questions ---- */
enum { BKO_MAKE = 1, BKO_CHANGE, BKO_OPEN, BKO_JOIN };
typedef struct {
    int what;
    const char *change;                 /* CHANGE: add, remove, password, mode, recovery */
    const char *mode, *proof;           /* password, key, both; proof: also recovery */
    const char *set;                    /* CHANGE and OPEN: which one. JOIN: "" */
    const char *folder;                 /* a folder of a disk whose key files are looked at too, or NULL. JOIN: that one's */
    int with_key;                       /* MODE: with one more security key */
    int replaced;                       /* JOIN: the person said yes to one that was replaced on this computer (the answer "replaced") */
    int lost;                           /* JOIN: this computer was making backups there, so it had a copy of the set, and it is gone */
    int terminal;                       /* OPEN: asked for from one. Only with a password or the recovery key, and nothing is open until bko_accept */
    const char *key_name;
    /* CHANGE. way: REMOVE's. out: the ones that are left out, that were lost or stolen, with commas; the others go on. Each by its BkfWay.id, never by its place. seen: the
     * SHA-256, in hexadecimal, of the file that the person was looking at (bko_sets_json "sha"): with another one here now it is "changed" and nothing is made. way and out need it */
    const char *way, *out, *seen;
    const char *proof_password, *proof_pin, *proof_recovery, *password, *pin;       /* what was typed, or NULL. Copied to locked memory at once */
} BkoAsk;
int   bko_ask(const BkoAsk *a);         /* its number, > 0; -1: errno EBUSY one is going on, EINVAL, ENOENT there is no such set, EIO no lord-vault. From lord-server's main thread */
int   bko_noted(int id);                /* the new recovery key is written down: now it is saved. 0 */
void  bko_cancel(int id);               /* nothing changes; one that is being saved goes on */
/* One from a terminal whose st is "confirm": what it found opens the backups from now on, and bko_from_terminal is one more, both at once, so that the person is
 * always told. -1: it was stopped or everything was locked meanwhile, and nothing is open. From lord-server's main thread, which has just looked at who is here */
int      bko_accept(int id);
unsigned bko_from_terminal(void);
void     bko_told(unsigned n);          /* the person was told up to that one */
/* { "id", "st", "left", "way", "code", "recovery", "set", "where" } or "null"; new memory, to be wiped by who frees it. st: work, insert, touch (left: how many more after this
 * one), recovery (shown, nothing written yet), confirm (bko_accept), saving, done, error (code; way: which one "key-out" speaks of, by its id, or ""; where: with "changed", the
 * folder of a disk with what another computer changed, or "") */
char *bko_op_json(void);
int   bko_where(const char *folder);    /* 1 if it was the last `where`: that one may be opened */
/* every folder with encrypted backups of the disks that are in, for a change to look at; from a question's thread */
#define BKO_PLACES 64
void  bko_places(int (*fn)(char (*out)[4096], int max));

#endif
