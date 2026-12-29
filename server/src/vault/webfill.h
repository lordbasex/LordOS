/* webfill.h — lord-vault's side of the browser connector (docs/PASSWORDS-BROWSER.md): the browsers the person allowed, the
 * sites allowed since the vault was opened, and the login of one site.
 *
 * A browser uses one vault (docs/PASSWORDS-BROWSER.md "One browser, one vault"; AGENTS.md V2): this process answers only for those linked to
 * its own, and knows of no other. Every web-* verb but the last four is only for lord-server's own C code (own: VW_SREQ, webpw/), never for
 * JavaScript nor an app. Each of those carries h, the browser's: the SHA-256 of its key, 64 hex digits, never the key; and of, the numbers
 * (the first 16 digits) of all the browsers that lord-server's file still links to this vault: the others go from the list kept here before
 * anything is answered. origin: as the browser writes it (webmatch.h).
 *
 *   web-hello   h                              state: ready, locked, none, off, pair
 *   web-link    h                              from here on it is one of this vault's browsers
 *   web-of                                     has: the numbers in the list; whole: that list was read and checked, or written, by this process
 *   web-site    h origin                       state: allowed or ask; never
 *   web-logins  h origin                       logins allowed there (id, title, user, host, kind, code), or state: ask
 *   web-offer   h origin                       for LordOS's own prompt: each, logins that match; near: {title, host} of
 *                                              one whose address this one was made to look like, when none matches
 *   web-allow   h origin id [always]           the person picked it: allowed there until the vault locks
 *   web-fill    h origin id what user host     + a descriptor: {"user","password"} or {"code","left"} is written in it, one message.
 *                                              what: login or code; user, host: what the browser showed of it
 *   web-copy    h origin id user host          password, seconds: for the session's clipboard, never for the browser
 *   web-lock    h                              locks the vault; the same answer when it was locked
 *   web-check   h origin user password         status: same, changed, never or ask (nothing allowed there with that user)
 *   web-look    h origin user password         for LordOS's prompt: status new, same or changed; the logins it could change, each with its
 *                                              category (cat); cats: the person's own ones {id, name, icon, color, parent}
 *   web-save    h origin user password [id rev | cat]   that one's new password, or a new login in that category ("internet" if it has none like it)
 *   web-never   h origin on                    don't offer to save there
 *   web-refused h                              the person said no: three in a row turn the browser off
 *   web-make    h                              password: a new one
 * and for Passwords' own page (they show no secret and only take away, or ask for more questions):
 *   web-list · web-set id [off] [each] · web-forget [id] [origin] · web-close
 * What a browser is called, since when, and unlinking it are lord-server's (webpw/wplinks.h): they work with the vault locked.
 *
 * Kept: v-<id>/browsers (or "browsers", for an .lvault) in our folder, sealed with a key made from the vault's own: it isn't
 * in the vault and isn't copied with it. A new password set here for a .kdbx seals it again (webfill_rekey); one set in another program
 * leaves every browser out. The sites allowed, and what was done in them, are only in memory. */
#ifndef LORD_VAULT_WEBFILL_H
#define LORD_VAULT_WEBFILL_H

#include "vault_int.h"

#define WF_BROWSERS 16
#define WF_NEVER 200
#define WF_ALLOWED 256
#define WF_LOG 20                       /* the last things done, for that page */
#define WF_REFUSED 3                    /* refusals in a row that turn a browser off */
#define WF_CATS 200                     /* the person's own categories in one question */
#define WF_PER_MIN 30                   /* fills, codes, copies, saves and new passwords for one browser */
#define WF_CHECKS 10                    /* web-check, for one login where it is allowed: apart from the others, a page can cause them */

int  webfill_handle(Chan *c, uint32_t id, const char *op, const Vj *j, VMsg *m, int own);    /* 1 if it handled op */
void webfill_forget(void);              /* the main vault closes: everything of this in memory goes */
void webfill_rekey(int before);         /* another password for the vault that is open: called before its new key takes the place of the old one, and after */
void webfill_suffixes(int fd);          /* the public suffix list (webmatch.h), from lord-server */

#endif
