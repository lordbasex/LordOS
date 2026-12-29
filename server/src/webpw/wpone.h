/* wpone.h — a lord-vault's answer (vault/webfill.h) as the browser gets it, or LordOS's question (docs/PASSWORDS-BROWSER.md "One browser,
 * one vault"). Pure: text in, text out; fuzzed (tests/webpw_test.c).
 *
 * A lord-vault may have open a file made to do harm. So nothing of an answer is passed on: it is read whole (sec/json.h), only the
 * members named here are taken, each within its bounds, and the text is written again. What it says was allowed counts only if the
 * person said yes to it here. */
#ifndef LORD_WEBPW_ONE_H
#define LORD_WEBPW_ONE_H

#include <stddef.h>

#define WV_ROWS 100                         /* logins */
#define WV_CATS 200                         /* the person's own categories in one question */
#define WV_LONG 262144                      /* the longest answer that is read */
#define WV_HAS 16                           /* browsers in a vault's own list (vault/webfill.h WF_BROWSERS) */
#define WV_YES 256

typedef struct { const char *rep; size_t len; } WvRep;      /* rep NULL: no answer */

/* the yeses since each vault was opened: br: the browser's number; gen: which opening */
typedef struct {
    struct { char br[17], eid[33], origin[272]; unsigned no, gen; } yes[WV_YES];
    int nyes;                               /* given in all; the oldest is the one forgotten */
} WvMem;
void wv_yes(WvMem *m, const char *br, unsigned no, unsigned gen, const char *eid, const char *origin);
int  wv_said(const WvMem *m, const char *br, unsigned no, unsigned gen, const char *eid, const char *origin);      /* eid NULL: to any */

/* web-hello: 'r' ready, 'l' locked, 'n' none, 'f' off, 'p' not in its list; 0 not an answer */
int  wv_hello(const WvRep *p);
/* web-of: the browsers in its own list, by their numbers. How many; -1: it couldn't read that list, and says nothing of them */
int  wv_has(const WvRep *p, char id[WV_HAS][17]);
/* an error's code, of those that can be told, or "failed" */
const char *wv_error(const WvRep *p);
int  wv_ok(const WvRep *p);

/* the answers for the browser: each writes in out and gives its length, 0 when it doesn't fit. said: the person said yes to something
 * there. logins: with none, "ask" */
typedef struct { const WvMem *m; const char *br, *origin; unsigned no, gen; } WvWho;
size_t wv_site(const WvRep *p, const WvWho *w, char *out, size_t cap);
size_t wv_logins(const WvRep *p, const WvWho *w, char *out, size_t cap);
size_t wv_check(const WvRep *p, const WvWho *w, char *out, size_t cap);
size_t wv_one(const WvRep *p, const char *eid, char *out, size_t cap);              /* web-allow: {"login":{…}} */
int    wv_id(const WvRep *p, char eid[33]);                                         /* web-save: the item's number */
/* LordOS's question: "each", "logins":[…] and "near", or "status", "matches":[…] and "cats":[…], with no braces around. empty: there is
 * nothing to say yes to. code: it is for a code */
size_t wv_offer(const WvRep *p, int code, char *out, size_t cap, int *empty);
size_t wv_look(const WvRep *p, char *out, size_t cap, int *empty);

/* text as it can be shown and sent: well-formed UTF-8, with no control or direction-changing letter, cut at cap. 1 if it is the same */
int  wv_text(const char *s, char *out, size_t cap);

#endif
