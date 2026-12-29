/* wpmany.h — the answers of several lord-vaults (vault/webfill.h) made into one, for the browser or for LordOS's question
 * (docs/PASSWORDS-BROWSER.md "Several vaults"). Pure: text in, text out; fuzzed (tests/webpw_test.c).
 *
 * A lord-vault may have open a file made to do harm. So nothing of an answer is passed on: it is read whole (sec/json.h), only the
 * members named here are taken, each within its bounds, and the text is written again. Which vault it is of is never read from it,
 * and what one that isn't the first says was allowed counts only if the person said yes to it here. */
#ifndef LORD_WEBPW_MANY_H
#define LORD_WEBPW_MANY_H

#include <stddef.h>

#define WV_MAX 8                            /* as many as can be open (vclient.h) */
#define WV_WITH 16                          /* vaults a browser may use, besides the first */
#define WV_ROWS 100                         /* logins of each */
#define WV_LONG 262144                      /* the longest answer that is read */
#define WV_IDS 2048
#define WV_OF 256                           /* of one vault: with more, its own oldest is forgotten and not another's */
#define WV_YES 256

typedef struct { unsigned no, gen; char *rep; size_t len; } WvPart;      /* gen: which opening of it (0 for the first); rep NULL: no answer */

/* An item's number for the browser and for the question: 32 hex digits at random, the same while this remembers it. It says neither
 * the vault nor the item's own number, and only one given out means something */
typedef struct {
    struct { char tok[33], eid[33]; unsigned no, gen, at; } id[WV_IDS];
    struct { char br[17], eid[33], origin[272]; unsigned no, gen; } yes[WV_YES];
    unsigned given;
    int nid, nyes;                          /* nyes: given in all; the oldest is the one forgotten */
} WvMem;
const char *wv_tok(WvMem *m, unsigned no, unsigned gen, const char *eid);                       /* NULL: none could be made */
int  wv_item(const WvMem *m, const char *tok, unsigned *no, unsigned *gen, char eid[33]);       /* 0, or -1 */
/* the person said yes to that item there, for that browser (br: its id). eid NULL: to any */
void wv_yes(WvMem *m, const char *br, unsigned no, unsigned gen, const char *eid, const char *origin);
int  wv_said(const WvMem *m, const char *br, unsigned no, unsigned gen, const char *eid, const char *origin);

/* web-hello: 'r' ready, 'l' locked, 'n' none, 'f' off, 'p' not linked; 0 not an answer. id: the browser's in the first vault;
 * apart: linked there, and that vault isn't for it */
int  wv_hello(const WvPart *p, char id[17], int *apart);
int  wv_with(const WvPart *p, char mark[WV_WITH][33]);    /* the other vaults it may use, by the first one's word: their marks (vault/vlist.h). How many */
/* an error's code, of those that can be told, or "failed" */
const char *wv_error(const WvPart *p);
int  wv_ok(const WvPart *p);

/* each writes in out and gives its length, 0 when it doesn't fit */
size_t wv_site(const WvMem *m, const WvPart *p, int n, const char *br, const char *origin, char *out, size_t cap);
size_t wv_logins(WvMem *m, const WvPart *p, int n, const char *br, const char *origin, char *out, size_t cap);
size_t wv_check(const WvMem *m, const WvPart *p, int n, const char *br, const char *origin, char *out, size_t cap);
size_t wv_one(WvMem *m, const WvPart *p, const char *eid, char *out, size_t cap);               /* web-allow: {"login":{…}} */
int    wv_id(const WvPart *p, char eid[33]);                                                    /* web-save: the item's number */
/* LordOS's question: "logins":[…] and "near", or "status" and "matches":[…], with no braces around. empty: there is nothing to say
 * yes to. code: it is for a code. seen: the bit of each part that has something in it */
size_t wv_offer(WvMem *m, const WvPart *p, int n, int code, char *out, size_t cap, int *empty, unsigned *seen);
size_t wv_look(WvMem *m, const WvPart *p, int n, char *out, size_t cap, int *empty, unsigned *seen);

/* text as it can be shown and sent: well-formed UTF-8, with no control or direction-changing letter, cut at cap. 1 if it is the same */
int  wv_text(const char *s, char *out, size_t cap);

#endif
