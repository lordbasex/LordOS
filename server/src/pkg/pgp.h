/* pgp.h — what's needed from OpenPGP (RFC 4880) to verify a repository's InRelease:
 * binary or armored keyrings (.gpg/.pgp/.asc), v4 RSA or EdDSA (Ed25519) signatures with SHA-256 or
 * SHA-512, cleartext-signed messages and detached signatures (the makers' checksum lists Machines downloads). Our own code (no gpgv or sqv). */
#ifndef LORD_PKG_PGP_H
#define LORD_PKG_PGP_H

#include <stddef.h>
#include <stdint.h>
#include <time.h>

enum { PGP_RSA = 1, PGP_ECDH = 18, PGP_EDDSA = 22 };

typedef struct {
    uint8_t fpr[20];                    /* v4 fingerprint (SHA-1 of the key packet) */
    int alg;
    const uint8_t *n, *e;               /* RSA, point into the keyring buffer */
    size_t nlen, elen;
    uint8_t ed[32];                     /* EdDSA */
    uint8_t cv[32];                     /* ECDH on Curve25519 (legacy OID): the X25519 public key */
    uint8_t kdf_hash, kdf_cipher;       /* ECDH: its KDF parameters (RFC 6637) */
    int can_encrypt;                    /* key flags 0x04/0x08 from a verified self-signature or binding (untrusted keyrings);
                                         * RSA (1, 2) and Curve25519 ECDH keys only */
    int64_t created, expires;           /* expires 0: never */
    int revoked, can_sign, primary;
    int bound;                          /* a self-signature (primary) or binding (subkey) was read; verified if untrusted */
    /* (untrusted keyrings only) the addresses of the user IDs with a verified certification and no verified
     * revocation, lower case; a subkey gets its primary key's */
    char emails[4][128];
    int nemails;
} PgpKey;

typedef struct {
    PgpKey *keys;
    int n, cap;
    uint8_t **bufs;                     /* data of each loaded keyring */
    int nbufs;
} PgpKeyring;

int  pgp_keyring_add_file(PgpKeyring *kr, const char *path);      /* 0 ok */
int  pgp_keyring_add_mem(PgpKeyring *kr, const char *data, size_t len);   /* binary or armored, trusted (root's keyrings) */
/* Key material nobody vouched for (pasted, from a file, from an imported profile): every self-signature, subkey binding
 * (0x18) and signing subkey's back-signature (0x19) is verified (SHA-256/512, RSA or Ed25519) and only verified ones
 * give flags, expiry and revocation; a primary key with no verified self-signature and a subkey with no verified
 * binding are dropped; a subkey may sign only with key flag 0x02 and a valid back-signature. 0 ok. */
int  pgp_keyring_add_untrusted(PgpKeyring *kr, const char *data, size_t len, int64_t now);
void pgp_keyring_free(PgpKeyring *kr);

/* Verifies a cleartext-signed message (InRelease). Returns the number of valid signatures from
 * keyring keys (> 0 = ok; 0 or less = bad, with the reason in err). An invalid signature from
 * a known key makes everything fail. *body receives the signed text (with \n, malloc). */
int  pgp_verify_clearsigned(const PgpKeyring *kr, const char *msg, size_t len, int64_t now,
                            char **body, size_t *body_len, char *err, size_t errlen);

/* Verifies a detached signature (armored or binary packets) over data: v4, binary (0x00) or text (0x01), the same
 * algorithms and checks as above. Returns the same way (> 0 = ok). */
int  pgp_verify_detached(const PgpKeyring *kr, const char *data, size_t len, const char *sig, size_t siglen, int64_t now,
                         char *err, size_t errlen);

/* The same two, also giving the fingerprint (40 hex digits) of the first key whose signature verified in who[41]
 * ("" when none did): Mail's signature badges (mail/mailsig.c). */
int  pgp_verify_clearsigned_who(const PgpKeyring *kr, const char *msg, size_t len, int64_t now,
                                char **body, size_t *body_len, char *err, size_t errlen, char *who);
int  pgp_verify_detached_who(const PgpKeyring *kr, const char *data, size_t len, const char *sig, size_t siglen, int64_t now,
                             char *err, size_t errlen, char *who);

/* A detached signature that is only signature packets, consumed to the last byte (armored: nothing but blank space
 * after its END line); 1 or 0. */
int  pgp_sigs_only(const char *sig, size_t len);

/* The key with this fingerprint (40 hex digits, any case), or NULL. */
const PgpKey *pgp_keyring_find(const PgpKeyring *kr, const char *fpr_hex);

/* Keeps only the primary keys whose fingerprint (40 hex digits, any case) is one of fprs, with their subkeys; returns
 * how many primary keys are left. The other keys can't verify anything afterwards. */
int  pgp_keyring_pin(PgpKeyring *kr, const char *const *fprs, int nfprs);

/* An armored block ("-----BEGIN …") as binary packets in *out (malloc); returns its length or -1. */
long pgp_dearmor(const char *in, size_t len, uint8_t **out);

/* Base64 of the armor; returns bytes written or -1. */
long pgp_base64_decode(const char *in, size_t len, uint8_t *out, size_t cap);

#endif
