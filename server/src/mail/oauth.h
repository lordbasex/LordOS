/* oauth.h — OAuth 2.0 for Mail (Microsoft sign-in; docs/MAIL.md, "OAuth"). Pure code, no network and no OpenSSL:
 * lord-maild, lord-server and the tests use it.
 *
 *   - the provider's fixed constants (endpoints, client id, scopes): nothing here comes from JS;
 *   - the SASL XOAUTH2 string ("user=<addr>^Aauth=Bearer <token>^A^A", base64) built in one place;
 *   - the IMAP (AUTHENTICATE XOAUTH2, with SASL-IR or a continuation) and SMTP (AUTH XOAUTH2) exchanges over a small
 *     line I/O interface, including the server's error continuation (base64 JSON: answered with an empty line, then
 *     the failure is read);
 *   - the token endpoint's JSON (access_token, refresh_token, expires_in, error) and the form bodies sent to it;
 *   - PKCE S256 (RFC 7636) and the authorize address are in oauthpkce.h (lord-server only: they need SHA-256).
 * Tokens, codes and verifiers are never logged; buffers that held one are wiped. */
#ifndef LORD_MAIL_OAUTH_H
#define LORD_MAIL_OAUTH_H

#include <stddef.h>

/* Microsoft (personal accounts and Microsoft 365 work or school accounts whose administrator approved the app):
 * the "common" tenant. A public client: no secret. */
#define OAUTH_MS_HOST       "login.microsoftonline.com"
#define OAUTH_MS_AUTH_PATH  "/common/oauth2/v2.0/authorize"
#define OAUTH_MS_TOKEN_PATH "/common/oauth2/v2.0/token"
#define OAUTH_MS_CLIENT_ID  "c90dd6e7-89e0-4a7d-b87b-f9dd2cd7c157"
#define OAUTH_MS_SCOPES     "https://outlook.office.com/IMAP.AccessAsUser.All https://outlook.office.com/SMTP.Send offline_access"

#define OAUTH_TOKEN_MAX  16384           /* an access or refresh token, bytes */
#define OAUTH_CODE_MAX   4096            /* an authorization code */

/* base64 (standard alphabet, padded) of n bytes; malloc'd, NUL-terminated, *olen its length. NULL on no memory. */
char *oauth_b64(const unsigned char *in, size_t n, size_t *olen);
/* decodes base64 (standard or url alphabet, padding optional) into out (at most cap-1 bytes, NUL-terminated);
 * the decoded length, or -1 if it isn't base64 or doesn't fit */
long  oauth_unb64(const char *in, size_t n, char *out, size_t cap);

/* The XOAUTH2 initial response, base64: "user=" user "\x01auth=Bearer " token "\x01\x01". NULL if the user or the
 * token is empty, too long or holds a control character or a space (a token never has one). Wipe and free it. */
char *xoauth2_blob(const char *user, const char *token, size_t *olen);

/* The line I/O of one connection. send: 0 ok. line: one whole response line (an IMAP response, an SMTP reply line),
 * malloc'd and NUL-terminated, CRLF included or not; NULL on an I/O error. */
typedef struct {
    void *u;
    int  (*send)(void *u, const char *s, size_t n);
    char *(*line)(void *u, size_t *n);
} XoIo;

/* IMAP: "<tag> AUTHENTICATE XOAUTH2 <blob>" (sasl_ir) or the command, the "+" continuation and the blob. A "+" after
 * the blob is the server's error (base64 JSON, copied decoded into errjson): we answer an empty line and read the
 * tagged NO. 0 OK, 1 NO/BAD, -1 I/O. text: the tagged line without the tag (for [CAPABILITY …] and the message). */
int xo_imap(XoIo *io, const char *tag, int sasl_ir, const char *blob, char *text, size_t tcap, char *errjson, size_t ecap);
/* SMTP: "AUTH XOAUTH2 <blob>"; 235 → 0; a 334 is the error continuation (an empty line, then the 5xx) → 1; any other
 * reply → 1; -1 I/O. text: the last reply's text. */
int xo_smtp(XoIo *io, const char *blob, char *text, size_t tcap, char *errjson, size_t ecap);

/* The token endpoint's answer (RFC 6749 5.1/5.2). */
typedef struct {
    char *access, *refresh;          /* malloc'd or NULL; refresh is optional (the old one stays valid) */
    long expires_in;                 /* seconds (3600 when absent or unreadable) */
    char error[64];                  /* "invalid_grant", "consent_required"… ("" on success) */
    char aadsts[16];                 /* "AADSTS65001" when the description or error_codes name one */
} OauthTok;
/* 0 tokens (an access token at least), 1 an error answer (error filled), -1 not JSON / no token / a token with a
 * character a token can't hold. */
int  oauth_parse_token(const char *json, size_t len, OauthTok *t);
void oauth_tok_free(OauthTok *t);    /* wipes */
/* What an error means for the person: "signin" (sign in again: invalid_grant, an expired or revoked grant),
 * "admin" (the organization's administrator must approve the app: AADSTS65001, 90094, 90095, consent_required,
 * admin_consent_required), "denied" (the person said no: access_denied), "error" otherwise. */
const char *oauth_error_kind(const char *error, const char *aadsts);

/* The form bodies for the token endpoint (application/x-www-form-urlencoded), malloc'd; wipe and free them. */
char *oauth_form_code(const char *code, const char *verifier, const char *redirect, size_t *olen);
char *oauth_form_refresh(const char *refresh, size_t *olen);
/* percent-encodes s (RFC 3986 unreserved kept) at the end of out (cap bytes in all); -1 if it doesn't fit */
int   oauth_pct(char *out, size_t cap, const char *s);

#endif
