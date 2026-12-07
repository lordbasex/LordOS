/* mailsigp.h — Mail's signature checks, the shared pure part (docs/MAIL.md "Signatures"): the request line lord-server
 * writes to lord-mailsig, the one answer line it writes back, and how lord-server reads that line strictly before
 * anything of it reaches lord-maild or Mail. Used by lord-mailsig (mailsig.c), lord-server (mailsigc.c) and the tests.
 *
 * Request (fd 0):  "<kind> <mode> <unix time> <from>\n"   kind pgp | smime, mode detached | clear | opaque; from: the
 *                  message's From address (lower case, plain characters) or "-"
 * Answer (fd 1):   "valid <kind> <id> <email>\n"   the signature verifies with a key the person has (pgp) or a
 *                                                  certificate that chains to the system's authorities (smime)
 *                  "unknown <kind> <id> <email>\n" it is intact, but the key is not in the person's keyring (pgp) or
 *                                                  the certificate does not chain to a trusted authority (smime)
 *                  "invalid <reason>\n"            it does not verify (changed, or made with another key)
 *                  "error <reason>\n"              it could not be checked (malformed, too large, unsupported)
 * <id> is the signing key's 40-hex-digit OpenPGP fingerprint, or the SHA-256 of the signer's certificate (64 hex
 * digits), or "-"; <email> an address the key vouches for (an OpenPGP user ID with a verified self-certification and no
 * verified revocation, or one of the certificate's addresses): the From address when it is one of them, else the first,
 * else "-"; <reason> a short code [a-z-]. Mail shows "valid" only when <email> is the From address. */
#ifndef LORD_MAIL_MAILSIGP_H
#define LORD_MAIL_MAILSIGP_H

#include <stddef.h>
#include <stdint.h>

#define MAILSIG_DATA_MAX (32u << 20)
#define MAILSIG_SIG_MAX  (512u << 10)
#define MAILSIG_KEYS_MAX (2u << 20)
#define MAILSIG_CA_MAX   (2u << 20)
#define MAILSIG_OUT_MAX  (32u << 20)        /* the content of an opaque S/MIME message */
#define MAILSIG_LINE_MAX 400

enum { MAILSIG_VALID = 1, MAILSIG_UNKNOWN, MAILSIG_INVALID, MAILSIG_ERROR };
enum { MAILSIG_PGP = 1, MAILSIG_SMIME };
enum { MAILSIG_DETACHED = 1, MAILSIG_CLEAR, MAILSIG_OPAQUE };

typedef struct {
    int status, kind;
    char id[65];        /* hex, lower case, or "" */
    char email[256];    /* or "" */
    char reason[32];    /* invalid / error */
} MailSigAnswer;

/* the request line; 0 ok */
int  mailsig_request_parse(const char *line, int *kind, int *mode, int64_t *now, char *from, size_t fcap);
void mailsig_request_line(int kind, int mode, int64_t now, const char *from, char *out, size_t cap);
/* a plain address (letters, digits, . _ % + - and one @), lower-cased into out; 0 when it isn't one */
int  mailsig_email_norm(const char *in, char *out, size_t cap);
/* the answer line (written by the helper) */
void mailsig_answer_line(const MailSigAnswer *a, char *out, size_t cap);
/* read strictly: 0 ok; -1 anything else (unknown words, characters outside the allowed sets, wrong lengths, junk) */
int  mailsig_answer_parse(const char *line, size_t n, MailSigAnswer *a);
/* the answer as JSON for Mail: {"status":"valid","kind":"pgp","id":"…","email":"…","reason":"…"} (into out) */
void mailsig_answer_json(const MailSigAnswer *a, char *out, size_t cap);
/* a copy of data with every lone LF made CRLF (what a MIME signature covers, RFC 1847 / 3156 / 8551); malloc */
char *mailsig_crlf(const char *data, size_t len, size_t *olen);

#endif
