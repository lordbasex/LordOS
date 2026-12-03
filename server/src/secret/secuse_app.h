/* secuse_app.h — what an isolated system app may do with its secret fields (docs/TEXT-INPUT-SECRET.md "Isolated
 * apps"; approved by the maintainer on 2026-12-03): a CLOSED table of verbs. A verb names the one app that may use it,
 * the request it becomes, which field becomes which member of that request, and which plain members the app may add
 * beside them (each with a kind and a size; anything else refuses the whole request). The app never builds the request:
 * it names a verb, its fields and the plain members, and lord-server puts the request together here from the fields'
 * buffers. A new verb, a new member or another app is a change to AGENTS.md's "Secret fields".
 * Pure: no I/O, no state (tests/secuse_test.c). Nothing here adds a NUL; each builder returns the length written, or
 * -1 (it does not fit, or a part is not what the verb allows). */
#ifndef LORD_SECRET_SECUSE_APP_H
#define LORD_SECRET_SECUSE_APP_H

#include <stddef.h>
#include <stdint.h>

#define SUA_FIELDS 4            /* fields of one request (a password, its repeat, the old one, a PIN) */
#define SUA_PLAIN  8            /* plain members of one request */
#define SUA_STR    256          /* a plain member's text, bytes with its NUL */
#define SUA_REQ_MAX 8192        /* a request built here */
#define SUA_ARGS_MAX 2048       /* the app's plain members, as JSON */

enum { SUA_VAULT = 1, SUA_MAIL_AUTH, SUA_MAIL_REAUTH };
/* a plain member's kind: a word ([a-z0-9-], at most 64), a text (no control character, at most its max), yes or no */
enum { SUA_WORD = 'w', SUA_TEXT = 't', SUA_BOOL = 'b' };

typedef struct { const char *name; char kind; int max; } SuaPlain;
typedef struct {
    const char *name;           /* the member the field becomes; NULL ends the list */
    const char *repeat_of;      /* not a member: it must hold the same text as that field (a password typed twice) */
    int may_be_empty;           /* the member is sent as "" when the field is not given */
} SuaSecret;
typedef struct {
    const char *verb, *app;     /* the one app (its verified id) that may use it */
    int dest;                   /* SUA_VAULT: lord-vault, as that app's own request; SUA_MAIL_*: the keyring and lord-maild */
    const char *op;             /* SUA_VAULT: the request's "op" */
    SuaSecret secret[SUA_FIELDS + 1];
    SuaPlain plain[SUA_PLAIN + 1];
    int fds;                    /* files the request may carry (the key file, the file to import) */
    const char *extra;          /* fixed members added as they are (",\"k\":…"), or NULL */
} SuaVerb;

/* the verb of that name for that app, or NULL: not in the table, or another app's */
const SuaVerb *sua_find(const char *verb, const char *app);
int sua_count(void);
const SuaVerb *sua_at(int i);

/* the fields the app named: "name=handle,name=handle" (decimal handles > 0, each name one of the verb's and once, at
 * most SUA_FIELDS). 0 and h[i] set for the verb's secret i (0: not given); -1 anything else */
int sua_handles(const SuaVerb *v, const char *spec, int h[SUA_FIELDS]);

typedef struct { int n; struct { const SuaPlain *p; char str[SUA_STR]; int yes; } m[SUA_PLAIN]; } SuaArgs;
/* the plain members the app sent (a JSON object, at most SUA_ARGS_MAX bytes): every one must be the verb's, of its
 * kind and size, and once. 0 ok, -1 otherwise (nothing is to be used) */
int sua_args(const SuaVerb *v, const char *json, size_t len, SuaArgs *out);
const char *sua_arg(const SuaArgs *a, const char *name);        /* a member's text, or NULL */

/* A SUA_VAULT verb's request: {"op":…, the plain members, each field given as its member, the fixed ones}. text[i] and
 * bytes[i] are the verb's secret i (NULL and 0: not given); a repeat is not a member (the caller compared it). At least
 * one field must hold text. */
int sua_vault_request(const SuaVerb *v, const SuaArgs *a, const char *const *text, const size_t *bytes, char *out, size_t cap);
/* lord-vault's control message for it: {"op":"app-req","tag":…,"rid":…,"req":"<the request, as a JSON string>"} */
int sua_vault_ctl(char *out, size_t cap, unsigned tag, uint32_t rid, const char *req, size_t req_n);
/* lord-maild's {"op":"auth","acct":…,"password":…} */
int sua_mail_auth(char *out, size_t cap, const char *acct, const char *pass, size_t pass_n);
/* a password with its ASCII spaces taken out (a provider's app password shown in groups: "strip":"spaces"), into out
 * (cap bytes; not NUL-terminated). → its length, -1 it does not fit */
int sua_strip_spaces(char *out, size_t cap, const char *pass, size_t pass_n);

#endif
