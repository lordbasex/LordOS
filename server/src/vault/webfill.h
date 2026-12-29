/* webfill.h — lord-vault's side of the browser connector (docs/PASSWORDS-BROWSER.md): the browsers the person allowed, the
 * sites allowed since the vault was opened, and the login of one site.
 *
 * Every web-* verb but the last five is only for lord-server's own C code (own: VW_SREQ, webpw/), never for JavaScript nor
 * an app; all are about the main vault. key: the browser's, 64 hex digits, given once by web-pair; here only its hash is
 * kept. origin: as the browser writes it (webmatch.h).
 *
 *   web-hello   [key]                          state: ready, locked, none, off, pair
 *   web-pair    name                           key, id: another browser
 *   web-site    key origin                     state: allowed or ask; never
 *   web-logins  key origin                     logins allowed there (id, title, user, host, kind, code), or state: ask
 *   web-offer   key origin                     for LordOS's own prompt: browser, each, logins that match; near: {title, host} of
 *                                              one whose address this one was made to look like, when none matches
 *   web-allow   key origin id [always]         the person picked it: allowed there until the vault locks
 *   web-fill    key origin id what user host   + a descriptor: {"user","password"} or {"code","left"} is written in it, one message.
 *                                              what: login or code; user, host: what the browser showed of it
 *   web-copy    key origin id user host        password, seconds: for the session's clipboard, never for the browser
 *   web-lock    key                            locks the vault; the same answer when it was locked
 *   web-check   key origin user password       status: same, changed, never or ask (nothing allowed there with that user)
 *   web-look    key origin user password       for LordOS's prompt: status new, same or changed; the logins it could change, each with its
 *                                              category (cat); cats: the person's own ones {id, name, icon, color, parent}
 *   web-save    key origin user password [id rev | cat]   that one's new password, or a new login in that category ("internet" if it has none like it)
 *   web-never   key origin on                  don't offer to save there
 *   web-refused key                            the person said no: three in a row turn the browser off
 *   web-make    key                            password: a new one
 * and for Passwords' own page (they show no secret and only take away, or ask for more questions):
 *   web-list · web-remove id · web-set id [off] [each] · web-forget [origin] · web-close
 *
 * Kept: v-<id>/browsers (or "browsers", for an .lvault) in our folder, sealed with a key made from the vault's own: it isn't
 * in the vault, isn't copied with it, and a new password for a .kdbx leaves every browser out. The sites allowed, and
 * what was done in them, are only in memory. */
#ifndef LORD_VAULT_WEBFILL_H
#define LORD_VAULT_WEBFILL_H

#include "vault_int.h"

#define WF_BROWSERS 16
#define WF_NEVER 200
#define WF_ALLOWED 256
#define WF_LOG 20                       /* the last things done, for that page */
#define WF_REFUSED 3                    /* refusals in a row that turn a browser off */
#define WF_CATS 200                     /* the person's own categories in one question */
#define WF_PER_MIN 30                   /* fills, codes and copies for one browser */

int  webfill_handle(Chan *c, uint32_t id, const char *op, const Vj *j, VMsg *m, int own);    /* 1 if it handled op */
void webfill_forget(void);              /* the main vault closes: everything of this in memory goes */
void webfill_suffixes(int fd);          /* the public suffix list (webmatch.h), from lord-server */

#endif
