/* bkset.h — the key set of encrypted backups, keys-<n>.json (docs/BACKUP-KEYS.md; AGENTS.md "The same for Passwords and Backups", U4).
 * It is what a password, security keys, both together or the recovery key open, and what it holds inside are the keys that open the backups.
 * This file knows no path, no disk and no security key: bytes come in and bytes go out. bkways.c asks for the secrets, lord-server writes.
 *
 *   SK       32 random bytes, new in every number of the set. Each way wraps it; it seals what is inside
 *   pwk      = Argon2id(password as typed, salt, kib, passes, lanes), 32 bytes: once for the whole set
 *   rec      = BLAKE2b-256(key vf_recovery_secret(what was typed), "LordOS backup keys 1 recovery\0")
 *   hs       what a security key answers (hmac-secret), as in both.h; the recovery key's `rec` is used in its place
 *   pk, a    the two halves of hs (both_halves), a public one and a secret one. Here neither is in the open
 *   locked   = both_lock(pk, a, E, x), 76 bytes. x: pwk when both are needed; 32 zeros for a security key alone and for the recovery key
 *   material = pwk for a password alone; else BLAKE2b-256("LordOS backup keys 1 mix\0" || locked)
 *   KEK      = BLAKE2b-256(key material, "LordOS backup keys 1 wrap\0" || set || n || kdf || way)
 *   wrap     = XChaCha20-Poly1305(KEK, nonce of zeros, SK): mac (16) || text (32). A KEK is used once: its salt or its E is new each time
 *   sealed   = nonce (24) || mac (16) || XChaCha20-Poly1305(SK, nonce, inside), with "LordOS backup keys 1 sealed\0" || set || n || public
 *
 *   set 16 bytes; n 4; kdf = kib (4) || passes (4) || lanes (1) || salt (16), or 25 zeros; way = kind || pin || check || E || salt (32 each) ||
 *   length of the credential (2) || credential, with zeros for what a kind doesn't have. Numbers have the highest byte first.
 *   check    = BLAKE2b-256(key hs, "LordOS backup keys 1 check\0"): a security key's other answer, or another recovery key, is told from a wrong password
 *
 * Without the security key nothing in the file says whether a password is right: locked has 256 bits nobody else has.
 *
 * Each way's two halves are only inside. With them a new number of the set can be made for a spare key without having it (bkways.c KEEP_ABSENT: off, each one is
 * touched or left out; the recovery key does stay by them); and because they aren't in the open, who has the disk and no way in can't make another set that the person's own key or recovery key would open, with other computers in it that may sign
 * backups: on a new computer, where there is nothing to compare with, that would be a restore of what they wrote. Who could open the set once, can.
 * Inside there is also a hash of every way as it was written: one that doesn't match (`odd`) isn't kept, isn't counted, and is told. */
#ifndef LORD_VAULT_BKSET_H
#define LORD_VAULT_BKSET_H

#include "both.h"
#include "vfile.h"
#include "vjson.h"

#include <stddef.h>
#include <stdint.h>

#define BKS_KEYS     8                      /* security keys */
#define BKS_WAYS     (BKS_KEYS + 2)         /* and a password or none, and the recovery key */
#define BKS_FILE_MAX (64u << 10)            /* bytes of the file */
#define BKS_PAIRS    256                    /* keys of backups, today's and the earlier ones */
#define BKS_NAME     64                     /* characters of a security key's name */
#define BKS_SIGNERS  16                     /* computers that may sign backups */
#define BKS_PASS_MAX 1024
#define BKS_N_MAX    0x7fffffffu
#define BKS_WRAP     48
/* what a file may ask of this computer to try a password: lord-vault may take 1 GiB in all (vault.c) */
#define BKS_KIB_MIN  8192u
#define BKS_KIB_MAX  (512u << 10)
#define BKS_PASSES_MAX 24u
#define BKS_WORK_MAX (4ull << 20)           /* kib * passes */

enum { BKW_PASSWORD = 1, BKW_KEY, BKW_BOTH, BKW_RECOVERY };      /* the first three are also a set's mode */
enum {
    BKS_OK = 0,
    BKS_EBAD = -1,         /* not a key set, or one that was changed: nothing of it is used */
    BKS_ENEWER = -2,       /* of a later LordOS */
    BKS_EWRONG = -3,       /* the password or the recovery key isn't right */
    BKS_EANSWER = -4,      /* the security key's answer isn't this way's (both.h BOTH_EANSWER) */
    BKS_ENOMEM = -5,
    BKS_ERANDOM = -6,
    BKS_EINVAL = -7,
    BKS_EFULL = -8,        /* no room for one more key of backups: none is ever dropped */
};

typedef struct {
    uint8_t kind, pin, check[32], eph[32], salt[32], wrap[BKS_WRAP];
    uint16_t ncred;
    uint8_t cred[BOTH_CRED_MAX];
} BksWay;
typedef struct {
    uint8_t id[16], pub[32];                /* pub: what new backups are sealed to */
    uint32_t n;
    VKdf kdf;                               /* m_kib 0: there is no password in it */
    uint8_t salt[16];
    BksWay w[BKS_WAYS];
    int nw;
    uint8_t *sealed; size_t nsealed;        /* in smem */
} BkSet;

/* What is inside. In the secrets arena, always (bks_inside_new) */
enum { BKP_X25519 = 1, BKP_LBK1 };          /* a pair of ours, by its private half; the key of backups made before with a passphrase (crypt.h) */
typedef struct { uint8_t kind, key[32]; int64_t made; } BksPair;
typedef struct { uint8_t pub[32]; char name[BKS_NAME * 4 + 1]; int64_t added; } BksSigner;      /* EdDSA; the name of the computer */
typedef struct {
    int mode;
    int64_t made;
    struct { uint8_t hash[32], half[64]; char name[BKS_NAME * 4 + 1]; int64_t added; } w[BKS_WAYS];     /* in the order of the file when it was written */
    int nw;
    BksPair p[BKS_PAIRS];                   /* the oldest first; the last BKP_X25519 is today's */
    int np;
    BksSigner s[BKS_SIGNERS];
    int ns;
    /* found when it was opened; bit i: way i of the file */
    signed char at[BKS_WAYS];               /* the place here of way i of the file, or -1 */
    uint32_t odd;                           /* isn't one that was written with this */
    int missing;                            /* how many that were written aren't in the file */
} BksInside;

BksInside *bks_inside_new(void);            /* sm_free */

void bks_free(BkSet *s);                    /* its sealed part, not s */
/* Read whole or not at all: only a file that bks_write would write byte by byte (so nothing twice, nothing unknown, nothing after it) */
int  bks_parse(BkSet *s, const char *text, size_t len);
int  bks_write(const BkSet *s, VjB *out);
int  bks_mode(const BkSet *s);              /* by the ways it has: BKW_PASSWORD, BKW_KEY, BKW_BOTH; 0 the recovery key only */

/* pwk, the slow part. The password is taken as it was typed */
int  bks_password(const BkSet *s, const void *pw, size_t n, uint8_t pwk[32]);
/* the secret a typed recovery key stands for; BKS_EWRONG: it isn't one */
int  bks_recovery(const char *typed, uint8_t rec[32]);
/* SK by way i. pwk: for a password and for both; hs: the security key's answer, or rec. BKS_EANSWER is known before pwk matters, and is never a wrong password */
int  bks_open(const BkSet *s, int i, const uint8_t *pwk, const uint8_t *hs, uint8_t sk[32]);
int  bks_inside(const BkSet *s, const uint8_t sk[32], BksInside *in);
int  bks_answers(const BkSet *s, int i, const uint8_t hs[32]);      /* 1: hs is what the security key of way i answers */

/* A new number of a set (or its first). Every way of it is in `w`; nothing is taken from anywhere else. */
typedef struct {
    int kind, pin;                          /* BKW_KEY or BKW_BOTH as the set's mode, or BKW_RECOVERY */
    uint8_t half[64], check[32], salt[32];  /* check: of a key that stays, from the file; not looked at when hs is given */
    const uint8_t *cred; size_t ncred;
    const char *name; int64_t added;
    const uint8_t *hs;                      /* its answer, when there is one (always for one just added): then it is opened with it before anything is returned */
} BksNewWay;
typedef struct {
    uint8_t id[16]; uint32_t n;
    int mode;
    const void *pw; size_t npw;             /* for BKW_PASSWORD and BKW_BOTH */
    VKdf kdf;
    const BksNewWay *w; int nw;             /* the security keys and exactly one recovery key */
    const BksPair *p; int np;               /* the keys of backups there were */
    const BksSigner *s; int ns;
    int fresh;                              /* a new pair for the backups from now on: whenever something was taken off */
    int64_t now;
} BksPlan;
/* BKS_OK: *s and *in are what was made, and it opens with the password and with every hs given. Else nothing is in them */
int  bks_make(const BksPlan *p, BkSet *s, BksInside *in);

/* a key's two halves, pk and a (the recovery key's too, from its rec). A secret, for a is */
int  bks_halves(const uint8_t hs[32], uint8_t half[64]);
/* 1 if this is a set of whoever made the backups sealed to pub: it has that private half. What
 * tells a later number of the set, written by another computer, from one made by somebody who could open an earlier one and no more */
int  bks_ours(const BksInside *in, const uint8_t pub[32]);

/* for the test vectors: what is random otherwise, one after the other */
extern int (*bks_random)(void *buf, size_t n);
#endif
