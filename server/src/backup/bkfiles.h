/* bkfiles.h — the key set's files, keys-<n>.json, on this computer and on each disk (docs/BACKUP-KEYS.md 4 and 5): reading the part that is open to anybody,
 * and writing a new number so that a cut at any moment, or a disk that fails, leaves a whole one. What is sealed in them is lord-vault's (vault/bkset.h).
 *
 * This computer's copy is a folder of its own for each set:
 *   ~/.local/share/lordos/backup/<set>/keys-<n>.json   the same file as on the disks
 *                                      sign            32 bytes: this computer's signing key for that set
 *                                      known.json      what a set doesn't say without opening it: which computers may sign, the keys' names, and the files this
 *                                                      computer had before, which are the only ones it ever deletes from a disk
 * Backups are sealed to the public key of this copy, never to one that a disk brings. */
#ifndef LORD_BACKUP_BKFILES_H
#define LORD_BACKUP_BKFILES_H

#include <stddef.h>
#include <stdint.h>

#define BKF_MAX     (64u << 10)         /* bytes of a file (vault/bkset.h BKS_FILE_MAX) */
#define BKF_WAYS    10
#define BKF_FILES   8                   /* read in one folder: more than one is a change that was cut, or another computer's */
#define BKF_SIGNERS 16
#define BKF_NAME    260                 /* bytes of a name */
#define BKF_HAD     512                 /* files remembered, the last ones */
#define BKF_APART   16

enum { BKF_PASSWORD = 1, BKF_KEY, BKF_BOTH, BKF_RECOVERY };
typedef struct { int kind, pin; char id[33]; } BkfWay;     /* id: which security key, by a hash of its credential (vault/bkways.h `way`); "" for the others */
/* A file's open part. Nobody signed it: it says what to ask for, and nothing is trusted because of it */
typedef struct {
    uint8_t set[16], pub[32], sha[32];  /* sha: of the whole text */
    uint32_t n;
    int mode, nw;                       /* mode: of the ways that aren't the recovery key */
    BkfWay w[BKF_WAYS];
    char name[32];                      /* the file's */
    char *text; size_t len;
} BkfSet;
int  bkf_peek(const char *text, size_t len, BkfSet *s);     /* 0 (its own copy of the text), or -1 */
void bkf_free(BkfSet *s);
void bkf_hex(const uint8_t set[16], char out[33]);
int  bkf_unhex(const char *s, uint8_t set[16]);             /* 0; -1 it isn't one */

/* The sets in a folder, the highest number first; the ones that aren't whole are left out. How many, -1: it can't be read */
int  bkf_list(int dir, BkfSet *out, int max);

typedef int (*BkfKnows)(void *ud, const uint8_t sha[32]);
/* Puts s in a disk's folder and, once it is there and was read back, deletes the ones that `knows` says this computer had before. Another set of the same id
 * that isn't known was changed on another computer: it stays, whatever its number, and *others counts them. One of another id: nothing is written, -2.
 * 0 s is there and nothing is in doubt; BKF_LATER: it is there, and beside it a set of the same number or a higher one that this computer doesn't know. Another
 * computer of the person's may have made it, or anybody who can write on that disk: only opening it tells (bkopen.h), and until then it is nobody's; -1 errno */
#define BKF_LATER 1
int  bkf_put(int dir, const BkfSet *s, BkfKnows knows, void *ud, int *others);

/* ---- this computer's copy ---- */
typedef struct { uint8_t pub[32]; char name[BKF_NAME]; long long added; } BkfSigner;
typedef struct { char name[BKF_NAME]; long long added; } BkfName;       /* added -1: a way that isn't as it was written, which somebody changed or put there */
typedef struct {
    BkfSet s;                           /* the file of now */
    uint8_t seed[32];
    int nsigners, nnames, nhad;         /* names: one for each way, in the file's order; 0: they aren't known */
    long long made;                     /* when the set was made; 0: not known */
    BkfSigner signer[BKF_SIGNERS];
    BkfName name[BKF_WAYS];
    int ngone;                          /* security keys that were in the set and somebody took off its file: their names */
    char gone[BKF_WAYS][BKF_NAME];
    uint8_t (*had)[32];
    int partial;                        /* some of what it had isn't known any more (known.json was damaged or lost): a file with a lower number may be one of them */
    int napart;                         /* files of this set that were opened and don't have what opens these backups: another computer took something off by its side */
    uint8_t apart[BKF_APART][32];
} BkfMine;
void bkf_mine_free(BkfMine *m);
/* top: ~/.local/share/lordos/backup, open. 0; -1: there is none that can be used; BKF_UNREAD: it couldn't be read now (the disk, the memory), nothing was written,
 * and nothing is known of it. It finishes what a cut left. A known.json that is damaged stays beside it as known.json.damaged */
#define BKF_UNREAD (-2)
int  bkf_mine_load(int top, const char *hex, BkfMine *m);
/* The first time it makes the folder, with the signing key before anything else. m->s is the file to have from now on. 0; -1 errno: the one before is
 * the one that counts, also after a restart. (When that can't be, because the disk lets nothing be put back, it is 0: the new one is there, whole, and counts.
 * -2 errno: the disk doesn't say which of them counts) */
int  bkf_mine_save(int top, BkfMine *m);
/* What is left in a folder that can't be used, for who begins it again: its signing key and the files it had, into m. 0; 1: there is no such folder; -1: the signing
 * key isn't whole; BKF_UNREAD. And that folder put aside, with another name */
int  bkf_mine_rest(int top, const char *hex, BkfMine *m);
int  bkf_mine_aside(int top, const char *hex, const char *aside);
/* the file with that hash is one of those (m, here and on this computer's disk). 0 */
int  bkf_mine_apart(int top, BkfMine *m, const uint8_t sha[32]);
int  bkf_apart(const BkfMine *m, const uint8_t sha[32]);
int  bkf_had(void *mine, const uint8_t sha[32]);            /* a BkfKnows: one it had, or has */

#ifdef BKF_TEST
extern int (*bkf_step)(const char *what);                   /* before each thing that changes a disk: the errno it fails with, or 0 */
#endif
#endif
