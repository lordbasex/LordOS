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
/* Microsoft Graph (Mail roadmap stage 5, approved by the maintainer on 2026-11-30): calendars, contacts, To Do, the mailbox
 * settings (automatic replies), server rules and server-side scheduled send, for an account with "graph": true. The
 * person consents to both resources in one sign-in (the authorize address asks for both); the code is redeemed for the
 * mail scopes, and Graph's access token comes from the same refresh token with these scopes (graph.c). */
#define OAUTH_MS_GRAPH_HOST   "graph.microsoft.com"
#define OAUTH_MS_GRAPH_RES    "https://graph.microsoft.com/Calendars.ReadWrite https://graph.microsoft.com/Contacts.ReadWrite " \
                              "https://graph.microsoft.com/Tasks.ReadWrite https://graph.microsoft.com/MailboxSettings.ReadWrite " \
                              "https://graph.microsoft.com/Mail.ReadWrite https://graph.microsoft.com/Mail.Send"
#define OAUTH_MS_GRAPH_SCOPES OAUTH_MS_GRAPH_RES " offline_access"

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
/* the same for Graph's access token (OAUTH_MS_GRAPH_SCOPES) */
char *oauth_form_refresh_graph(const char *refresh, size_t *olen);
/* percent-encodes s (RFC 3986 unreserved kept) at the end of out (cap bytes in all); -1 if it doesn't fit */
int   oauth_pct(char *out, size_t cap, const char *s);

/* ---- where the token may go (docs/MAIL.md "OAuth", "Where the token goes") ----
 * A Microsoft access token is a bearer token: whoever receives it can read the mailbox. It only goes to Microsoft's
 * own mail servers, the ones Mail's setup writes (sdk/mail.js, sdk/mailoauthmodel.js), over TLS with the system's
 * certificate check (no certificate trusted by hand):
 *   IMAP  outlook.office365.com:993, implicit TLS (personal and work or school accounts)
 *   SMTP  smtp-mail.outlook.com:587 (personal) or smtp.office365.com:587 (work or school), STARTTLS
 * lord-server refuses to save an accounts file that points a sign-in account anywhere else (mailc.c), lord-maild
 * refuses to apply one (maild.c), and IMAP and SMTP check again right before XOAUTH2 (imap.c, smtp.c). */
enum { OAUTH_TLS_NONE = 0, OAUTH_TLS_SSL, OAUTH_TLS_STARTTLS };
/* smtp: 0 IMAP, 1 SMTP. tls: OAUTH_TLS_*. 1 the token may go there. */
int   oauth_ms_server_ok(int smtp, const char *host, int port, int tls);
/* "security" of an accounts-file server ("ssl" when absent, as lord-maild reads it) → OAUTH_TLS_* */
int   oauth_tls_of(const char *security);
struct JVal;
/* One account of the accounts file: 1 when it does not sign in with OAuth (auth isn't "oauth2"), or when it is a
 * Microsoft sign-in mail account (kind "mail", oauth "microsoft") whose IMAP and SMTP servers pass oauth_ms_server_ok
 * and that trusts no certificate by hand ("trust"); 0 otherwise. */
int   oauth_account_ok(const struct JVal *acct);
/* What the refresh token is bound to: "<user>\n<imap host>:<port>:<tls>\n<smtp host>:<port>:<tls>" (the same defaults
 * as lord-maild: 993/465, ssl). A change of any of these needs a new sign-in (mailc.c, mailoauth.c). -1 doesn't fit. */
int   oauth_binding(const struct JVal *acct, char *out, size_t cap);

#endif
