/* kways.h — other ways to open a .kdbx: a FIDO2 security key, the recovery key, a key file (docs/PASSWORDS-KDBX.md,
 * section 4; AGENTS.md "Passwords on a .kdbx", K4, approved by the maintainer on 2026-12-23).
 *
 * KDBX has one key, made from the password and the key file. Each way here opens the ring key, 32 random bytes, and the
 * ring key opens the file's key (kdbx_composite's 32 bytes, before the KDF). The block that holds them is an item of the
 * file's public custom data (KWAYS_ITEM): KeePass programs ignore it and keep it, and the password alone opens the file as
 * always. Never in it: the password, a PIN, or any key that isn't wrapped (XChaCha20-Poly1305, under a key derived with
 * BLAKE2b from the hmac-secret answer, the 200 bits of the recovery key or the key file).
 *
 *   u8 version 1 | id[16] | nonce[24] file key[32] mac[16]          wrapped by the ring key; bound to id
 *   u8 count (0..16), each: u8 type | u8 flags | salt[32] | u8 n, credential[n] | nonce[24] ring key[32] mac[16]
 *                                                                   bound to id, type, flags, salt and credential
 *
 * Version 2 is for a vault that needs its password AND one of its security keys (both.h; AGENTS.md "The same for Passwords and Backups", U2;
 * docs/PASSWORDS-KDBX.md 4.4). It has ways of that kind and no other, so there is nothing in it, and there must never be, that says whether a password
 * is right without a key:
 *   u8 version 2 | id[16] | nonce[24] file key[32] mac[16] | u64 change | u32 KiB | u8 passes | u8 lanes | salt[32]
 *   u8 count (1..16), each: u16 n, token[n] (both_write) | nonce[24] ring key[32] mac[16]      bound to the id, the password's cost and salt, and the token
 *   the password's key  = Argon2id(password, that salt, that cost), 32 bytes: one for the whole block, however many keys there are
 *   what a way is locked with = both_lock's answer with the password's key in the place of a password, under a label of its own
 *   the token's check   : for a volume key, BLAKE2b-512(key ring key, "LordOS vault both 1 check\0"); for an id, "kdbx" + the block's in hexadecimal;
 *                         slot 0; and that salt. A way's place changes when another is taken out: what tells an old token from today's is the ring
 *                         key, which is new each time a way is taken out or replaced, the password changes or the mode does
 *   the relying party   is Passwords' own (FIDO_RP_ID, vault.c) in version 1 of the token, for good. It isn't in the token
 * A LordOS from before this doesn't read version 2: it says that the ways have to be added again, and the recovery key opens the file.
 *
 * It is read before anything is authenticated: strict, bounded, no allocation. When the file opens, KDBX's own HMAC has
 * covered it. */
#ifndef LORD_VAULT_KWAYS_H
#define LORD_VAULT_KWAYS_H

#include <stddef.h>
#include <stdint.h>

#define KWAYS_ITEM "LordOS_Slots"
#define KWAYS_MAX 16
#define KWAYS_BYTES (1 + 16 + 72 + 46 + 1 + KWAYS_MAX * (2 + 138 + 255 + 72))      /* the longer of the two: version 2 */

enum { KW_FIDO2 = 1, KW_RECOVERY = 2, KW_KEYFILE = 3, KW_BOTH = 4 };
typedef struct {
    uint8_t type, flags, salt[32], cred[255], ncred, nonce[24], ct[32], mac[16];             /* flags 1: the key's PIN was used */
    uint8_t pk[32], eph[32], check[32]; uint64_t change;                                     /* KW_BOTH (both.h) */
} KWay;
typedef struct { uint32_t kib; uint8_t passes, lanes, salt[32]; } KWPw;                      /* the password's Argon2id (KW_BOTH) */
typedef struct { uint8_t id[16], nonce[24], ct[32], mac[16]; KWay w[KWAYS_MAX]; int n; KWPw pw; uint64_t change; } KWays;

int    kways_new(KWays *k, uint8_t ring[32], const uint8_t comp[32]);      /* no ways yet; ring: the new ring key */
int    kways_parse(KWays *k, const uint8_t *p, size_t n);                  /* 0, or -1: not one of ours */
size_t kways_write(const KWays *k, uint8_t out[KWAYS_BYTES]);
/* secret: 32 bytes — the hmac-secret answer to salt, the recovery key's bytes, or a key file's BLAKE2b. salt NULL: random.
 * → the way's place, or -1 (full) */
int    kways_add(KWays *k, const uint8_t ring[32], int type, int flags, const uint8_t *salt, const uint8_t *cred, size_t ncred, const uint8_t secret[32]);
/* Takes a way out of the list and nothing else: IT DOESN'T REVOKE IT. Whoever has that key and a copy of the file from before
 * has the ring key, which goes on opening what is saved later. To take a key away from somebody: kways_rotate. */
void   kways_del(KWays *k, int i);
/* A new ring key, the file's key wrapped again, and only these ways: what the person proved a moment ago (a touch of each
 * security key they keep, a key file) and a new recovery key. Nothing kept from before leads to what is saved from now on,
 * except the file's own key, which only changes with the password. ring: the new one. 0, or -1 with k as it was.
 *   There is no way to wrap another file's key with the ring key there is: whoever has an earlier copy of the file and its
 * password has that ring key, and would get the new one (review of 2026-12-24). A new password always means this. */
typedef struct { int type, flags; uint8_t salt[32], cred[255], ncred, secret[32]; } KWKeep;      /* KW_BOTH: secret is the public half (pk) */
int    kways_rotate(KWays *k, uint8_t ring[32], const uint8_t comp[32], const KWKeep *keep, int n);
int    kways_open(const KWays *k, int i, const uint8_t secret[32], uint8_t ring[32]);      /* 0: the ring key */
int    kways_file_key(const KWays *k, const uint8_t ring[32], uint8_t comp[32]);           /* 0: what opened the file when it was last wrapped */

/* A password and a security key (version 2). pwkey: the password's key, in the secrets arena. */
#define KW_KIB_MAX (1u << 20)                /* what a file may ask for, before anything in it is authenticated */
#define KW_PASSES_MAX 16
int    kways_is_both(const KWays *k);                                                      /* 1: a block of version 2 */
int    kways_pw_new(KWPw *pw, uint32_t kib, uint32_t passes, uint32_t lanes);              /* that cost, and a new salt */
int    kways_pw_key(const KWPw *pw, const char *password, uint8_t pwkey[32]);              /* slow. -1: no password, a cost out of bounds, no memory */
int    kways_answers(const KWays *k, const uint8_t hs[32]);                                /* the way of the key that answered hs, or -1: known before anything slow, and never a wrong password */
int    kways_open_both(const KWays *k, int i, const uint8_t hs[32], const uint8_t pwkey[32], uint8_t ring[32]);
int    kways_public(const uint8_t hs[32], uint8_t pk[32]);                                 /* for a key that is here */
int    kways_keep(const KWays *k, int i, const uint8_t ring[32], KWKeep *g);               /* for one that isn't. -1: who made the token didn't have the ring key, so it is never locked again */
int    kways_add_both(KWays *k, const uint8_t ring[32], const KWKeep *g, const uint8_t pwkey[32]);         /* one more, in a block that has them. → its place, or -1 */
/* A new ring key and only these ways, all KW_BOTH, at least one: a new password (pw with a new salt), one taken away, or the beginning */
int    kways_rotate_both(KWays *k, uint8_t ring[32], const uint8_t comp[32], const KWKeep *keep, int n, const KWPw *pw, const uint8_t pwkey[32]);

#endif
