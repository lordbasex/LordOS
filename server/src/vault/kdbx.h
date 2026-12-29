/* kdbx.h — own reader for KeePass 2.x / KeePassXC databases (.kdbx), for importing (see
 * vimport.h and docs/PASSWORDS.md, "Import and export").
 *
 * Versions: KDBX 4.0/4.1 (header with SHA-256 and HMAC, HMAC-SHA256 blocks, inner header
 * with the attachments) and KDBX 3.1 (SHA-256 blocks, attachments in Meta/Binaries). KDF: Argon2d,
 * Argon2id (version 0x13, Monocypher) and AES-KDF; ciphers: AES-256-CBC, ChaCha20 and
 * Twofish (twofish.h); inner stream for protected values: ChaCha20 (4.x) and Salsa20 (3.1).
 * Composite key: password and/or key file (XML 1.0/2.0, 32 bytes, 64 hex or SHA-256 of the
 * file). Errors go in ImpList.err, as in imp_parse. */
#ifndef LORD_VAULT_KDBX_H
#define LORD_VAULT_KDBX_H

#include <stddef.h>
#include <stdint.h>
#include "vimport.h"
#include "xmlmini.h"

int kdbx_is(const uint8_t *d, size_t len);          /* 1 if it starts with the KDBX 2.x+ signature */
/* password "" with a key file: no password, or an empty one, whichever opens it. */
int kdbx_parse(const uint8_t *d, size_t len, const char *password, const uint8_t *keyfile, size_t kflen, ImpList *l);
/* 32-byte key from a KeePass key file. 0 ok, -1 if it is an invalid key XML
 * (with a mismatching Hash). */
int kdbx_keyfile_key(const uint8_t *kf, size_t n, uint8_t out[32]);

/* Limits against files requesting an excessive KDF (refused with "kdf-memory", or "too-big" when it is the work).
 * Default: 500 million AES-KDF rounds and 2 GiB of memory for Argon2. */
extern uint64_t kdbx_max_aes_rounds;
extern uint64_t kdbx_max_argon_kib, kdbx_max_argon_work;
/* What a file's contents may come to once inflated, and, apart, what is copied out of them when importing: attachments
 * compressed on their own (3.1), one attachment named by many entries, the path of every group. 512 MiB ("too-big"). */
extern size_t kdbx_max_payload;

/* AES-KDF (transforming the composite key): AES-NI if the CPU has it, otherwise T-tables.
 * kdbx_aes_kdf_mode = 1 forces the tables; kdbx_aes_kdf_ref uses the bytewise AES from vcrypto.c
 * (to compare in tests). */
extern int kdbx_aes_kdf_mode;
int kdbx_aes_kdf(const uint8_t comp[32], const uint8_t seed[32], uint64_t rounds, uint8_t out[32]);
int kdbx_aes_kdf_ref(const uint8_t comp[32], const uint8_t seed[32], uint64_t rounds, uint8_t out[32]);

/* ---- for the writer (kdbxw.h) ---- */

/* The keystream that hides protected values. id: 2 Salsa20, 3 ChaCha20, 0 none; -1 for any other. */
typedef struct { int kind; uint8_t key[32], nonce[12], buf[64]; int pos; uint64_t ctr; } KdbxStream;
int  kdbx_stream_init(KdbxStream *s, uint32_t id, const uint8_t *key, size_t klen);
void kdbx_stream_xor(KdbxStream *s, uint8_t *p, size_t n);

#define KDBX_MAX_FIELDS 1024            /* header fields kept in outer, and in inner: more is "too-big" */
enum { KDBX_AES256 = 0, KDBX_CHACHA20 = 1, KDBX_TWOFISH = 2 };
typedef struct { uint8_t flags; uint8_t *data; size_t len; uint8_t loose; } KdbxBin;    /* loose: it came with no entry using it */
typedef struct { uint8_t id; uint8_t *v; size_t len; } KdbxFld;

/* A file decrypted and otherwise left as it is, all in smem: the XML tree with its protected values in the clear (each
 * node keeps its Protected attribute, and every byte of the value, a NUL included), the attachments of a 4.x file (a 3.1
 * file has them in its XML) and the header fields the reader doesn't interpret. */
typedef struct {
    int major, minor, cipher, gzip;
    uint8_t *kdf; size_t kdflen;        /* 4.x: the KDF's VariantDictionary */
    uint64_t rounds;                    /* 3.1: AES-KDF rounds */
    KdbxFld *outer; int nouter;         /* 4.x: public custom data (12) and unknown ids above it */
    KdbxFld *inner; int ninner;
    KdbxBin *bins; int nbins;
    XNode *root;
    uint8_t tk[32];                     /* what the KDF gave */
} KdbxRaw;

/* The composite key: what the password and the key file come to, before the KDF (32 bytes). An empty password is one, NULL is none:
 * with the same key file they open different files. err as in kdbx_parse. */
int  kdbx_composite(const char *password, const uint8_t *keyfile, size_t kflen, uint8_t comp[32], char *err, size_t errn);
/* With the answer of a YubiKey (otpkey.h), as KeePassXC makes it: in 4.x it is one more part of the composite key, after the key file; in 3.1 the composite
 * key hasn't it, and it goes in the last step (mix). password and keyfile NULL: the key alone. Read in kdbxweb's sources (MIT) and written again here. */
int  kdbx_composite_key(const char *password, const uint8_t *keyfile, size_t kflen, const uint8_t *answer, uint8_t comp[32], char *err, size_t errn);
void kdbx_answer_part(const uint8_t answer[20], uint8_t mix[32]);
/* What the key of that file is asked: the salt of its derivation (4.x), its master seed (3.1). NULL: it isn't 32 bytes, and it isn't asked anything. */
const uint8_t *kdbx_challenge(const uint8_t *d, size_t len);
/* Whether comp (and mix, 3.1) is the key of the file, by its header's code alone (4.x) or its first bytes (3.1): NOTHING of what is inside is looked at.
 * 0, and tk is what the derivation gave; -1, "bad-password" when it isn't. d: the whole file, or of a 4.x one its header and 64 bytes more. */
int  kdbx_key_fits(const uint8_t *d, size_t len, const uint8_t comp[32], const uint8_t *mix, uint8_t tk[32], char *err, size_t errn);
/* around each one, on (1) and off (0), when set: lord-vault waits for its turn there (vault.c kdf_turn) */
extern void (*kdbx_turn)(int on);
extern _Atomic int kdbx_hurry;          /* the vault is being closed: a derivation made ahead (kdbxw_ready), the only one there can be then, isn't begun */
int  kdbx_transform(const uint8_t *kdf, size_t kdflen, const uint8_t comp[32], uint8_t out[32], char *err, size_t errn);
/* known: what the KDF gives for this very file, when the caller has it (a file it has just written); NULL runs the KDF. */
/* mix: 3.1 with a key's answer (kdbx_answer_part), or NULL */
int  kdbx_read_raw(const uint8_t *d, size_t len, const uint8_t comp[32], const uint8_t *known, const uint8_t *mix, KdbxRaw *r, char *err, size_t errn);
void kdbx_raw_free(KdbxRaw *r);

#endif
