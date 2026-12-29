/* bkways.h — how encrypted backups are opened and how that is changed, inside lord-vault (docs/BACKUP-KEYS.md; AGENTS.md "The same for Passwords and Backups",
 * U4, and J6). bkset.h is the key set itself; here are the secrets that were typed and the security key.
 *
 * lord-server's own C code asks (VW_SREQ on the system channel, never JavaScript and never an app). `file` is the text of keys-<n>.json; no path and no
 * descriptor of a backup ever comes here, and lord-server is the one that writes the file that is answered:
 *   backup-keys-open    file, proof; a pipe     → what the set is, and keys: how many private halves went into the pipe, 32 bytes each, the newest first. They are
 *                                                 never in the answer. Without any, or if it failed, the pipe is only closed
 *   backup-keys-make    mode: password | key | both, password, pin, keyName, signer, signerName     → file, recovery, and what it is
 *   backup-keys-change  file, proof, what:
 *       add        pin, keyName                         one more security key
 *       remove     way (its number in `ways`)           never the last one
 *       password   password                             a new password
 *       mode       mode, password, pin, keyName, key    key: with one more security key. It makes a new recovery key too
 *       recovery                                        a new recovery key
 *       signer     signer, signerName                   one more computer that may sign backups
 *     and with any of them, others and keep<way>: what is done with each security key that stays. Every change makes a new file, and a key has to be touched to go on
 *     in it: a letter for each way, in order, "k" it is touched now (keep<way>: its PIN), "l" it is left out, "-" nothing was said. The one that proves who asks
 *     is already touched. One of which nothing was said: "keys-away", and nothing is made. (KEEP_ABSENT would keep that one without it: not approved)
 *       → file, recovery when there is a new one, and what it is. Whenever something is taken off, the backups made from then on are sealed to a new pair
 * proof: password | key | both | recovery, with proofPassword, proofPin or proofRecovery. A set with a password can only be written again by whoever has it: proved
 * with the recovery key, a new `password` is asked for ("password-needed").
 * What it is: set, n, public, mode, ways [{ kind, pin, name, added, odd }], signers [{ key, name, added }], missing.
 *
 * The new file is opened with what it was made for before it is answered. A new security key is asked twice more after it is made, and both answers have to be the
 * same. rid: the caller's name for the request in the events, only for lord-server: {"ev":"backup-keys","rid":N,"st":"device","want":W} asks for a security key ("way": of one that stays)
 * (answered with the control message backup-keys-device, with its descriptor and its maker's name, or without them), "touch" (with "left", how many more after this one) and "work".
 * backup-keys-cancel stops waiting. One request at a time, on a thread of its own. */
#ifndef LORD_VAULT_BKWAYS_H
#define LORD_VAULT_BKWAYS_H

#include "vault_int.h"

/* want: which security key */
enum { BKW_DEV_ANY = 1, BKW_DEV_OTHER, BKW_DEV_NEW, BKW_DEV_NEXT };      /* NEXT: another one, and it is waited for */

int  bkways_handle(Chan *c, uint32_t id, const char *op, const Vj *j, VMsg *m, int own);     /* 1 if it handled op */
int  bkways_ctl(const char *op, const Vj *j, VMsg *m);         /* 1 if it was one of its control messages */
int  bkways_fd(void);                                          /* readable: bkways_dispatch() (vault.c's loop) */
void bkways_dispatch(void);
int  bkways_uses_key(void);                                    /* it is talking to a security key now */

#endif
