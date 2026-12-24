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
 * It is read before anything is authenticated: strict, bounded, no allocation. When the file opens, KDBX's own HMAC has
 * covered it. */
#ifndef LORD_VAULT_KWAYS_H
#define LORD_VAULT_KWAYS_H

#include <stddef.h>
#include <stdint.h>

#define KWAYS_ITEM "LordOS_Slots"
#define KWAYS_MAX 16
#define KWAYS_BYTES (1 + 16 + 72 + 1 + KWAYS_MAX * (1 + 1 + 32 + 1 + 255 + 72))

enum { KW_FIDO2 = 1, KW_RECOVERY = 2, KW_KEYFILE = 3 };
typedef struct { uint8_t type, flags, salt[32], cred[255], ncred, nonce[24], ct[32], mac[16]; } KWay;     /* flags 1: the key's PIN was used */
typedef struct { uint8_t id[16], nonce[24], ct[32], mac[16]; KWay w[KWAYS_MAX]; int n; } KWays;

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
typedef struct { int type, flags; uint8_t salt[32], cred[255], ncred, secret[32]; } KWKeep;
int    kways_rotate(KWays *k, uint8_t ring[32], const uint8_t comp[32], const KWKeep *keep, int n);
int    kways_open(const KWays *k, int i, const uint8_t secret[32], uint8_t ring[32]);      /* 0: the ring key */
int    kways_file_key(const KWays *k, const uint8_t ring[32], uint8_t comp[32]);           /* 0: what opened the file when it was last wrapped */

#endif
