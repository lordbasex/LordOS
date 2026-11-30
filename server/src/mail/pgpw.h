/* pgpw.h — the OpenPGP that signs, encrypts and decrypts Mail's messages (docs/MAIL-SIGN-ENCRYPT.md), over OpenSSL's
 * primitives (Ed25519, X25519, RSA, AES, SHA). Linked only into lord-mailpriv (mail/mailpriv.c) and its tests: it is the
 * only code that ever holds a private key, so no other program links it.
 *
 * What it writes is RFC 9580 v4, as GnuPG and every OpenPGP mail client reads it: EdDSA (Ed25519, legacy OID) primary
 * keys that certify and sign, an ECDH Curve25519 subkey that encrypts (KDF SHA-256 / AES-128), detached signatures over
 * PGP/MIME's canonical CRLF text (RFC 3156), messages as PKESK v3 + SEIPD v1 with AES-256 and the MDC, and secret keys
 * either bare (what the vault keeps) or protected for a backup with iterated-and-salted S2K (SHA-256, AES-256, usage
 * 254), the form GnuPG imports. It reads secret keys protected that way (AES-128/192/256 with SHA-1/256/512, the form
 * `gpg --export-secret-keys` writes), RSA keys too, and messages with compression (ZIP, ZLIB) and inline signatures. */
#ifndef LORD_MAIL_PGPW_H
#define LORD_MAIL_PGPW_H

#include "../pkg/pgp.h"

#include <stddef.h>
#include <stdint.h>

typedef struct { uint8_t *p; size_t n, cap; int oom; } PwBuf;
void pwb_add(PwBuf *b, const void *p, size_t n);
void pwb_free(PwBuf *b);        /* wipes it */

/* one key of a secret key (primary or subkey) */
typedef struct {
    int alg;                    /* PGP_EDDSA, PGP_ECDH, PGP_RSA (1 or 2 in the packet) */
    int pkt_alg;                /* the algorithm number as written */
    uint8_t fpr[20];
    int64_t created;
    uint8_t pub[32];            /* Ed25519 / X25519 public */
    uint8_t sec[32];            /* Ed25519 seed / X25519 private (native byte order) */
    uint8_t *secmpi;            /* the bare secret MPIs as written in a secret key packet (malloc'd, wiped) */
    size_t secmpilen;
    uint8_t kdf_hash, kdf_cipher;
    void *rsa;                  /* EVP_PKEY with the private key (RSA) */
    uint8_t *pubpkt;            /* the public key packet body */
    size_t pubpktlen;
    int has_secret, flags;      /* key flags from its self-signature / binding (0x02 sign, 0x0C encrypt) */
} PwKey;

typedef struct {
    PwKey primary;
    PwKey sub[4];
    int nsub;
    char email[128];            /* the first user ID's address */
    int64_t expires;            /* absolute (0: never), from the primary's newest self-signature */
    PwBuf bare;                 /* the whole key again with bare secret packets (what the vault keeps) */
    PwBuf pub;                  /* the public key (binary) */
} PwSecret;

/* A new key: Ed25519 primary (certify + sign) + Curve25519 subkey (encrypt), one user ID "name <email>" (or "<email>"),
 * expiring expires_s seconds after now (0 never). 0 ok; *k filled like pw_secret_read's. */
int  pw_generate(const char *name, const char *email, int64_t now, int64_t expires_s, PwSecret *k);

/* A transferable secret key (armored or binary), its secret packets bare or protected with pass (usage 254/255, S2K
 * 1/3). 0 ok; -1 with err: "malformed", "unsupported", "need-pass", "bad-pass". Keeps the first key in the data. */
int  pw_secret_read(const uint8_t *in, size_t n, const char *pass, size_t passlen, PwSecret *k, char *err, size_t ecap);
void pw_secret_free(PwSecret *k);

/* the secret key protected with pass (S2K 3, SHA-256, AES-256, usage 254, SHA-1 check), binary; 0 ok */
int  pw_secret_protect(const PwSecret *k, const char *pass, size_t passlen, PwBuf *out);
/* the public key with a key revocation signature (reason 0, "no reason specified"), binary; 0 ok */
int  pw_revoke(const PwSecret *k, int64_t now, PwBuf *out);

/* a detached signature (type 0x00) by the primary key over data, binary; 0 ok */
int  pw_sign_detached(const PwSecret *k, const uint8_t *data, size_t n, int64_t now, PwBuf *out);

/* data encrypted to every key in rcpt (encryption-capable, verified: pgp.h can_encrypt) and to self's encryption subkey
 * (self may be NULL), binary; 0 ok, -1 with err */
int  pw_encrypt(const PgpKey *const *rcpt, const int *hidden, int nr, const PwSecret *self, const uint8_t *data, size_t n, int64_t now,
                PwBuf *out, char *err, size_t ecap);
/* hidden[i] (may be NULL): that recipient's PKESK names no key (the wildcard key ID 0, RFC 9580 5.1): Bcc recipients, so the
 * others can't see which keys the message was also encrypted to */

/* a message encrypted to one of k's keys (binary or armored). *out the literal data (malloc'd, ≤ max). sigst: 0 no inline
 * signature, 1 valid (by a key in kr, who = its fingerprint), 2 unknown key, 3 invalid. 0 ok; -1 with err: "malformed",
 * "not-for-me", "no-mdc", "bad-mdc", "unsupported", "too-large". */
int  pw_decrypt(const PwSecret *k, const uint8_t *in, size_t n, const PgpKeyring *kr, int64_t now, size_t max,
                uint8_t **out, size_t *olen, int *sigst, char who[41], char *err, size_t ecap);

/* ASCII armor: type "MESSAGE", "SIGNATURE", "PUBLIC KEY BLOCK", "PRIVATE KEY BLOCK"; parts are concatenated */
int  pw_armor(const char *type, const uint8_t *const *parts, const size_t *lens, int nparts, PwBuf *out);
/* the fingerprint as 40 lower-case hex digits */
void pw_fpr_hex(const uint8_t fpr[20], char out[41]);

#endif
