/* seckeep.h — a password kept for a little while in lord-server, for the code that needs it more than once
 * (docs/TEXT-INPUT-SECRET.md "A password used more than once"; approved by the maintainer on 2026-12-03).
 *
 * A secret field is used once and wiped. Some passwords are needed again: the one typed to list a server's shares
 * mounts the share a moment later; a remote desktop that drops is signed in again; a database password is written to
 * the keyring only after the server took it; a typed password is offered to Passwords. JavaScript kept the string for
 * all of that. Here the field's text is moved to a page of its own instead (lord.secret.keep), under a TOKEN: a number
 * that is never reused in a session and says nothing. JavaScript can hand the token back to a native of the family
 * it was kept for, ask for it to be stored (the keyring, a Passwords entry: built in C) or drop it. No native returns
 * the text.
 *
 *   - The page: as a field's (hw/pkfield.c): locked in memory, out of core dumps, not inherited by a child.
 *   - A tag: the one family of natives that may use the token ("lan", "rdesk", "sql", "stream", "offer"…). A token
 *     given to another family's native is not a kept password to it.
 *   - A target: what it was typed FOR (a server's address, a favourite's id). The native that uses it names the target
 *     from where the password is really going (the address it connects to, the favourite in its request), never from a
 *     word of JavaScript's: a password kept for one server is not a kept password for another, whatever a form does.
 *   - Wiped and gone: when dropped, SECKEEP_MS after it was kept (or never by time, for one that lives as long as the
 *     thing it signs in: its owner drops it), when the screen locks, the user is switched or the session leaves the
 *     monitor, and when the shell's JavaScript goes away (seckeep_wipe_all, beside secfield_wipe_all).
 *   - At most SECKEEP_MAX at once. */
#ifndef LORD_SECRET_SECKEEP_H
#define LORD_SECRET_SECKEEP_H

#include <stddef.h>

#define SECKEEP_MAX 8
#define SECKEEP_MS (10 * 60 * 1000)
#define SECKEEP_TAG 16
#define SECKEEP_TARGET 256

void seckeep_init(double (*now_ms)(void));
/* keeps text (bytes > 0, at most a field's) for the natives of `tag` ([a-z]{1,15}) and for `target` (1 to 255 bytes, no
 * control character): its token (> 0), or -1 (no room, no locked page, not a tag, no target, nothing to keep).
 * forever: no time limit (its owner drops it) */
int  seckeep_put(const char *tag, const char *target, const char *text, size_t bytes, int forever);
/* use(text, bytes) with what token holds, for a native of `tag` whose password goes to `target`; it stays kept. 0 used,
 * -1 not a kept password of that tag for that target (or its time is up) */
int  seckeep_use(int token, const char *tag, const char *target, void (*use)(const char *text, size_t bytes, void *ctx), void *ctx);
int  seckeep_is(int token, const char *tag, const char *target);    /* 1 when it is a kept password of that tag for that target */
int  seckeep_drop(int token);                   /* wiped and gone: 0, or -1 not one */
void seckeep_wipe_all(void);
void seckeep_tick(void);                        /* the time limit */
int  seckeep_count(void);
/* tests: the bytes held now, and whether every page is all zeros */
size_t seckeep_test_bytes(void);
int  seckeep_test_clean(void);

#endif
