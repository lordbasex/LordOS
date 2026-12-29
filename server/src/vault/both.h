/* both.h — one way in that needs a password AND a security key (docs/ENCRYPTED-DISKS.md, 5.4). A piece of its own: it reads no file, asks no key
 * and knows nothing of LUKS2 but the safe's id and the slot's number, which it only signs.
 *
 *   hs     what the security key answers (hmac-secret, 32 bytes) to the way's credential and salt. It never leaves the secrets arena
 *   sk     = BLAKE2b-256(key hs, "LordOS safe both 1 x25519\0"), an X25519 private key;  pk, its public half, is in the way's token
 *   e, E   an X25519 pair made for each time the way is locked. E is in the token and e is forgotten at once
 *   S      = X25519(e, pk) = X25519(sk, E). All zeros: refused
 *   K      = BLAKE2b-256(key S, "LordOS safe both 1\0" || E || pk)
 *   what the slot is locked with = base64(K), always 44 characters, followed by the password as it was typed
 *
 * The slot's own Argon2id, with its own salt, does the slow part. Without the key, K is 256 bits nobody has: the file doesn't say whether a
 * password is right. Without the password, whoever has had one answer of the key can try passwords against the slot, at Argon2id's cost.
 *
 * K is bound to E and to pk and to nothing else; what ties a way to its safe and its slot is the check, below. Each way has its own E, its own salt and
 * so its own Argon2id: opening costs one, and changing the password one for each key.
 *
 * Because pk is public, the way can be locked again for a new password while its key isn't there. A token proves nothing by itself, so
 * pk is only used if the token's check is good:
 *   check  = BLAKE2b-256(key: BLAKE2b-256(key vk, "LordOS safe both 1 check\0"), id || slot || the slot's KDF salt || the token without its check)
 * vk is the safe's volume key: only who has opened the safe can make one. The salt is new each time a slot is made, so an old token doesn't go with a new
 * slot of the same number, nor with a slot that was locked again with a password alone (cryptsetup luksChangeKey). A token moved to another slot or
 * another safe has a wrong check, and so does every token after `cryptsetup luksUUID` gives the safe another id: each way still opens, and its key has to
 * be brought for the next change. What a check can't tell: a whole old slot put back, with its area, its salt and its token.
 *
 * change: the number of the change of ways that made it, the same in all the ways made with one password in one go, and under the check like the rest: the
 * header's sequence number when it began, plus one, so a later change has a higher one. If a cut leaves the ways of before and the new ones together, it
 * says which go with the one that has just opened, also for a key that isn't there. It doesn't prove that they have the same password: only opening does.
 * It says nothing that the header's own number and a look at two copies of the file don't. 0: of no such change.
 *
 * The relying party of the credential isn't in the token: it is BOTH_RP in version 1, for good.
 *
 * pk and E are both in the file. X25519 doesn't stand up to a large quantum computer: with one, S could be had from the file, and the password and its
 * Argon2id would be all that is left. A way of a key alone, or of a password alone, doesn't rest on X25519. */
#ifndef LORD_VAULT_BOTH_H
#define LORD_VAULT_BOTH_H

#include <stddef.h>
#include <stdint.h>

#define BOTH_PRE      44                       /* base64(K) */
#define BOTH_PASS_MAX (1024 - BOTH_PRE)        /* the longest password: together they are what LUKS2 takes, L2_PASS_MAX */
#define BOTH_CRED_MAX 1024
#define BOTH_RP       "io.systemd.cryptsetup"  /* the same as L2_FIDO_RP today, and it stays so if that one ever changes */
#define BOTH_ID       36                       /* a LUKS2 id: 8-4-4-4-12 hexadecimal digits */
#define BOTH_HEAD     138                      /* what goes before the credential */
#define BOTH_BLOB_MIN (BOTH_HEAD + 1)                      /* a token of a credential of one byte */
#define BOTH_BLOB_MAX (BOTH_HEAD + BOTH_CRED_MAX)

enum {
    BOTH_OK = 0,
    BOTH_ERANDOM = -1,
    BOTH_EANSWER = -2,         /* the key's answer isn't the one this way was made with: another key, or the same one asked with its PIN instead of without */
    BOTH_EPOINT  = -3,         /* the token's public halves give no secret at all: nobody honest made it */
    BOTH_EINVAL  = -4,
    BOTH_ENOMEM  = -5,
};

/* What the token keeps. Nothing in it is secret. */
typedef struct {
    int pin;                                   /* 1: the key was asked with its PIN, and has to be again; 0: with a touch alone */
    uint64_t change;
    uint8_t pk[32], eph[32], check[32], salt[32];      /* salt: what the key is asked with. The slot's own is another one, and isn't here */
    uint8_t cred[BOTH_CRED_MAX]; size_t cred_len;
} Both;

/* the public half of a key's answer */
int both_public(const uint8_t hs[32], uint8_t pk[32]);
/* Locks for a password, with t->pk and a new E, which it leaves in t (so the token has to be signed again). out: BOTH_PRE + n bytes of the secrets
 * arena, what the slot is locked with. The key isn't needed */
int both_lock(Both *t, const void *pw, size_t n, uint8_t *out);
/* The same bytes again, from the key's answer. BOTH_EANSWER is known before anything slow is done, and is never a wrong password */
int both_unlock(const Both *t, const uint8_t hs[32], const void *pw, size_t n, uint8_t *out);

/* kdf_salt: the salt of the slot's Argon2id */
void both_sign(Both *t, const uint8_t vk[64], const char id[BOTH_ID], int slot, const uint8_t kdf_salt[32]);
int  both_signed(const Both *t, const uint8_t vk[64], const char id[BOTH_ID], int slot, const uint8_t kdf_salt[32]);     /* 1 if who made it had the volume key */

/* The token's bytes: 1 (the version), pin, change (8 bytes, the highest first), pk, eph, check, salt, and the credential up to the end. Read whole or not at all */
size_t both_write(const Both *t, uint8_t out[BOTH_BLOB_MAX]);                  /* 0: no credential, or too long a one */
int  both_read(Both *t, const uint8_t *p, size_t n);

/* for the test vectors: with a given e */
int both_lock_with(Both *t, const uint8_t e[32], const void *pw, size_t n, uint8_t *out);
#endif
