/* termfill.h — Passwords in the Terminal (docs/TERMINAL.md, docs/PASSWORDS.md): when a program asks for a
 * password (term_asks_secret), the Terminal offers the Passwords entries; the one the user picks goes
 * from lord-vault to here on the private channel (vc_request_private: the reply never reaches JS) and is
 * written to that session's pty with Enter, then wiped. Nothing else reads it: not JS, not the screen,
 * not the session log (the program has echo off). */
#ifndef LORD_TERM_TERMFILL_H
#define LORD_TERM_TERMFILL_H

#include <stddef.h>
#include <stdint.h>

/* Asks lord-vault for an entry's field (vault "main" or "login", entry id, field key such as "password",
 * the field's index among those with that key) to write in session sid. Refused (-1) when the session
 * isn't asking for a password right now, an argument isn't valid or too many fills are pending. */
int termfill_start(int sid, const char *vault, const char *entry, const char *field, int index);
/* The same from one of the person's vaults, by its number (vault/vfill.h): it goes to that vault or nowhere. open: which opening of it the
 * person's list was of. One that isn't in the list, is locked or was locked since is told with the "fill" event ("locked"); so is one that can't
 * be used because somebody else sees the screen ("watched"), when it is asked or by the time it answers. */
int termfill_start_in(int sid, unsigned no, unsigned open, const char *entry, const char *field, int index);
/* A private reply from lord-vault (brokerkr_tick passes on the ones that aren't its own): 1 if it was a
 * fill's. The reply is the caller's to wipe and free. */
int termfill_reply(uint32_t id, const char *rep, size_t len);
/* Saves the typed password a "Save to Passwords?" offer is about (its token, tcapture.c) in lord-vault, on the
 * private channel; the value is wiped here either way. -1 if there is no such offer any more. The "saved"
 * event says how it ended, and of which offer. An offer is one item with one id: saving it again in the same vault writes over it. */
int termfill_save(int sid, unsigned token);
/* The same in the vault the person chose, by its number. The value stays here until that vault says it is saved, so that it isn't lost if
 * the vault locks meanwhile and another can be chosen: within the offer's own minute, and wiped as any (tcap_drop). While there is no answer it isn't sent to another; after FILL_WAIT_MS
 * the "saved" event says "late" (it may be saved), it may be sent again, and the answer, when it comes, is told all the same. */
int termfill_save_in(int sid, unsigned token, unsigned no, unsigned open);
/* The screen locks: a typed password that waits here is wiped, and its offer ends */
void termfill_lock(void);
int  termfill_wait(void);                /* ms until termfill_tick has something to tell or to give up, or -1 */
void termfill_tick(void);               /* tells the ones without an answer (sec/brokerkr.c brokerkr_tick) */
int termfill_pending(void);             /* fills (and saves) waiting for lord-vault */

#endif
