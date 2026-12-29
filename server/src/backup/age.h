/* age.h — files in the public "age" format, version 1 (age-encryption.org; https://c2sp.org/age), for new encrypted backups (docs/BACKUP-JOBS.md 6.4;
 * AGENTS.md, J4). Written from its specification: our own code over Monocypher (X25519, ChaCha20-Poly1305) and pkg/crypto.c (SHA-256).
 *
 * Only what backups need: X25519 recipients, binary. Another kind of recipient is skipped when reading, as the specification says. Whoever has the
 * public half can make one of these, so opening one says nothing of who made it: that is the signature of the backup (docs/BACKUP-KEYS.md).
 *
 * Nothing is given to a sink before it has been verified. A file that was cut gives what there was of it whole, and AGE_EBAD: the caller keeps nothing. */
#ifndef LORD_BACKUP_AGE_H
#define LORD_BACKUP_AGE_H

#include <stddef.h>
#include <stdint.h>

#define AGE_CHUNK 65536u
#define AGE_HEAD  168u                  /* bytes of a header of ours: one recipient */
#define AGE_HEAD_MAX (64u << 10)        /* the longest header read */

enum {
    AGE_OK = 0,
    AGE_EBAD = -1,                      /* not one, or it was changed or cut */
    AGE_ENOKEY = -2,                    /* it is well made, and none of these keys opens it */
    AGE_EIO = -3,                       /* the source or the sink failed (or memory, or the random numbers) */
};

/* up to n bytes; fewer only at the end; < 0 fails */
typedef long (*AgeSource)(void *ud, uint8_t *p, size_t n);
/* 0, or anything else to stop: AGE_EIO */
typedef int (*AgeSink)(void *ud, const uint8_t *p, size_t n);

/* how long one of ours is with that many bytes inside; and back: -1 if none can be that long */
uint64_t age_size(uint64_t plain);
int  age_plain_size(uint64_t size, uint64_t *plain);
int  age_seal(const uint8_t pub[32], AgeSource from, void *fud, AgeSink to, void *tud);
/* keys: private halves, n of them, 32 bytes each */
int  age_open(const uint8_t (*keys)[32], int n, AgeSource from, void *fud, AgeSink to, void *tud);

void age_public(const uint8_t key[32], uint8_t pub[32]);
/* "AGE-SECRET-KEY-1…", as the age program takes it, for whoever wants to open their backups without LordOS */
#define AGE_KEY_TEXT 75
void age_key_text(const uint8_t key[32], char out[AGE_KEY_TEXT]);

/* tests: what is random otherwise */
extern int (*age_random)(void *p, size_t n);
#endif
