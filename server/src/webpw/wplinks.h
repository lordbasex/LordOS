/* wplinks.h — which vault each browser uses (docs/PASSWORDS-BROWSER.md "One browser, one vault"; AGENTS.md V2, approved by the
 * maintainer 2026-12-29): the small file `links` in ~/.local/share/lordos/vaults. That folder is lord-server's alone: it says which vault
 * a browser gets its logins from, so no vault's process may write it. lord-vault's sandbox doesn't have it, and fsops.h protects it
 * from everything else (fsprotect.h VAULTS_DIR). What is read there is checked all the same. It isn't encrypted, so that LordOS knows a
 * browser's vault with every vault locked, and so that one can be unlinked then. By itself it gives nothing: a browser is answered only if it is also in the sealed list of that vault (vault/webfill.h).
 *
 *   lordos-browsers 2
 *   main <mark> <whose>                       the first vault's mark, and which vault it was made for ("- -": not known yet)
 *   link <hash> <mark> <seconds> <program> <name>
 *   end
 *
 * hash: SHA-256 of the browser's key, never the key. mark: the vault's (vault/vlist.h), or "gone", "other", "removed": no longer linked,
 * and why, until the person has been told. program: which browser it is, by wpext.h's word (wppeer.h saw it), whatever the person calls
 * it; "-": one linked before that was written ("lordos-browsers 1", with no program in its lines, is still read), until it asks again.
 *
 * It is read whole or not at all, every time it is needed: what is on the disk is what counts. */
#ifndef LORD_WEBPW_LINKS_H
#define LORD_WEBPW_LINKS_H

#include <stddef.h>

#define WL_MAX 64
#define WL_NAME 64
#define WL_TEXT (WL_MAX * 256 + 256)

typedef struct {
    char hash[65], mark[33], name[WL_NAME];     /* its number is the first 16 digits of hash */
    const char *prog;                           /* "chromium", "google-chrome", "firefox-esr"; "": not known */
    long long at;
    const char *end;                            /* no longer linked: one of the three words. NULL: it is */
} WLink;
typedef struct { int n; char main[33], whose[33]; WLink l[WL_MAX]; } WLinks;

int  wl_parse(WLinks *w, const char *text, size_t n);       /* 0, or -1 and w is empty */
int  wl_text(const WLinks *w, char *out, size_t cap);       /* its length, or -1 */
int  wl_read(WLinks *w);                                    /* 0 (none: empty); -1: there is one and it can't be read. Nobody is linked then */
int  wl_write(const WLinks *w);                             /* 0, or -1 and the one there was stays */

WLink *wl_find(WLinks *w, const char *hash);                /* by its hash, or by its number; NULL also when it is no longer linked */
WLink *wl_line(WLinks *w, const char *id);                  /* by its number, linked or not */
void   wl_drop(WLinks *w, WLink *l);
void   wl_gone(WLink *l);                                   /* its vault opened, and hasn't it in its own list */
void   wl_name(const WLinks *w, const char *browser, char out[WL_NAME]);       /* "Chrome", or "Chrome 2" when there is one */
const char *wl_prog(const char *browser);                   /* the program of a browser named as wppeer_browser does; "" for no such */
void   wl_hash(const char *key, char out[65]);
int    wl_mark(char out[33]);                               /* a new one, at random */
/* the first vault is that of whose now ("" : not known yet, and nothing changes): with another one, its mark is new and the browsers
 * of the one before end. marks: the other vaults in Passwords' list; those of one that isn't there end too. 1 if something changed */
int    wl_settle(WLinks *w, const char *whose, char (*marks)[33], int n);

#endif
