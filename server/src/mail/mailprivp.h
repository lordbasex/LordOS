/* mailprivp.h — lord-mailpriv's request and answer lines (docs/MAIL-SIGN-ENCRYPT.md), shared by the helper
 * (mailpriv.c), lord-server (mailprivc.c) and the tests. lord-server reads the answer strictly before anything of it
 * goes on.
 *
 * Request (fd 0): "<job> <unix time>\n"
 *   gen-pgp        fd 8: "name\nemail\nexpiry days\n"                → fd 5 the bare secret key, fd 9 the public key (armored)
 *   import-pgp     fd 4: an .asc / .gpg secret key, fd 6 its passphrase   → fd 5, fd 9 as gen-pgp
 *   import-smime   fd 4: a .p12 / .pfx, fd 6 its passphrase                → fd 5 the key + chain (PEM), fd 9 the certificate (PEM)
 *   sign-pgp       fd 3 key, fd 4 the MIME entity (CRLF)                   → fd 5 an armored detached signature
 *   sign-smime     fd 3 key, fd 4 the MIME entity (CRLF)                   → fd 5 a detached CMS signature (DER)
 *   encrypt-pgp    fd 3 key (for the sender's own copy), fd 4 the entity, fd 7 the person's public keys, fd 8 the
 *                  recipients' addresses, one per line                    → fd 5 an armored message
 *   encrypt-smime  fd 3 key, fd 4 the entity, fd 7 the person's certificates (PEM), fd 8 the addresses → fd 5 CMS (DER)
 *   decrypt-pgp    fd 3 key, fd 4 the message (armored or binary), fd 7 public keys (inline signatures), fd 8 the message's
 *                  From address (or nothing)                                → fd 5 the text
 *   decrypt-smime  fd 3 key, fd 4 the CMS enveloped data (DER)             → fd 5 the content
 *   backup-pgp     fd 3 key, fd 6 the new passphrase                       → fd 5 the protected secret key (armored)
 *   backup-smime   fd 3 key, fd 6 the new passphrase                       → fd 5 a PKCS #12 (AES-256, PBKDF2)
 *   revoke-pgp     fd 3 key                                                → fd 5 the public key with its revocation (armored)
 *   lookup-pgp     fd 7 public keys, fd 8 addresses                        → nothing (the answer says)
 *   lookup-smime   fd 7 certificates, fd 8 addresses                       → nothing
 * Answer (fd 1), one line:
 *   "key <pgp|smime> <id> <created> <expires> <email>\n"   gen / import: id 40 hex (fingerprint) or 64 hex (SHA-256 of
 *                                                         the certificate), times in unix seconds (0 never), email or "-"
 *   "ok\n"                                                 sign, encrypt, backup, revoke
 *   "dec <none|valid|unknown|invalid> <fingerprint|-> <email|->\n"   decrypt: the inline signature inside, if any; email: an
 *                                                         address the signing key vouches for (a user ID with a verified
 *                                                         self-certification and no verified revocation): the From address
 *                                                         when it is one of them, else the first, else "-" (Mail shows
 *                                                         "valid" only when it is the From address)
 *   "has <0|1…>\n"                                         lookup: one digit per address, in order (at most 64)
 *   "error <reason>\n"                                     reason [a-z-], at most 31 characters */
#ifndef LORD_MAIL_MAILPRIVP_H
#define LORD_MAIL_MAILPRIVP_H

#include <stddef.h>
#include <stdint.h>

#define MAILPRIV_IN_MAX    (48u << 20)          /* a message (35 MB of MIME) armored */
#define MAILPRIV_OUT_MAX   (64u << 20)
#define MAILPRIV_KEY_MAX   (256u << 10)
#define MAILPRIV_KEYS_MAX  (2u << 20)
#define MAILPRIV_PASS_MAX  1024
#define MAILPRIV_ARGS_MAX  (16u << 10)
#define MAILPRIV_FILE_MAX  (256u << 10)         /* a key file to import */
#define MAILPRIV_LINE_MAX  400
#define MAILPRIV_ADDRS_MAX 64

enum {
    MP_GEN_PGP = 1, MP_IMPORT_PGP, MP_IMPORT_SMIME, MP_SIGN_PGP, MP_SIGN_SMIME, MP_ENCRYPT_PGP, MP_ENCRYPT_SMIME,
    MP_DECRYPT_PGP, MP_DECRYPT_SMIME, MP_BACKUP_PGP, MP_BACKUP_SMIME, MP_REVOKE_PGP, MP_LOOKUP_PGP, MP_LOOKUP_SMIME, MP_JOBS
};
enum { MPA_KEY = 1, MPA_OK, MPA_DEC, MPA_HAS, MPA_ERROR };
enum { MPS_NONE = 0, MPS_VALID, MPS_UNKNOWN, MPS_INVALID };

typedef struct {
    int type;
    int smime;              /* key: 0 pgp, 1 smime */
    char id[65];
    int64_t created, expires;
    char email[256];
    int sig;                /* dec: MPS_* */
    char who[41];           /* dec: fingerprint or "" */
    char has[MAILPRIV_ADDRS_MAX + 1];
    char reason[32];
} MailPrivAnswer;

const char *mailpriv_job_name(int job);          /* "sign-pgp"…, NULL for an unknown one */
int  mailpriv_job_of(const char *name);          /* 0 when unknown */
/* which jobs use a private key (fd 3): every one but gen, import and lookup */
int  mailpriv_job_needs_key(int job);
int  mailpriv_job_smime(int job);
void mailpriv_request_line(int job, int64_t now, char *out, size_t cap);
int  mailpriv_request_parse(const char *line, int *job, int64_t *now);       /* 0 ok */
void mailpriv_answer_line(const MailPrivAnswer *a, char *out, size_t cap);
int  mailpriv_answer_parse(const char *line, size_t n, MailPrivAnswer *a);   /* 0 ok, -1 anything else */
/* the answer as JSON for lord-maild / the vault / Mail */
void mailpriv_answer_json(const MailPrivAnswer *a, char *out, size_t cap);

#endif
