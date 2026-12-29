/* safevault.h — safes inside lord-vault (docs/ENCRYPTED-DISKS.md part A; AGENTS.md "2026-12-23, Safes", S2 and S3).
 *
 * lord-server's own C code asks (VW_SREQ on the system channel, never JavaScript and never the Passwords app):
 *   safe-create    [file, key pipe]  password, pin, key, keep, title, where, max (how large it may get, when its file grows)
 *   safe-open      [file, key pipe]  way: password | key | recovery | passwords, and its field
 *   safe-twin      [file, key pipe, new file, its key pipe]  way: as safe-open's. The new file gets the same header, for a smaller copy (section 18.7)
 *   safe-info      [file]
 *   safe-add       [file]            kind: password | key, password, pin, and a proof
 *   safe-remove    [file]            slot, and a proof
 *   safe-recovery  [file]            a proof
 * proof: password | key | recovery, with proofPassword, proofPin or proofRecovery: a way that stays is opened first, which is
 * also where the volume key comes from. rid: the caller's name for the request in the events below.
 * A disk that fails in the middle of one of these three. "left" in an answer that isn't an error: "data" (remove, recovery) what was
 * taken away no longer opens the file, its old area isn't cleared; "old" (recovery) the new key opens it, and the old one may still;
 * "unsure" (recovery) the new key may open it or not, and the old one does. The error "unsure" (add, remove): whether it was made
 * can't be known. Any other error: nothing changed. A recovery key that may be in the file is always in the answer.
 * "one": true (create, open, add, remove, recovery): it is done, and the disk took only one of the header's two copies. Never said by info: a
 * copy that a cut left behind is written again the next time the safe opens.
 *
 * The file is a descriptor, never a path ("where" is only the text an item of Passwords shows). The volume key is written to
 * the key pipe, whose other end only the root helper reads, and is in no answer. Each request runs on a thread of its own,
 * one at a time, so that a key derivation or a finger that doesn't come holds nothing else of lord-vault's.
 *
 * Events, only to lord-server (they never reach JavaScript): {"ev":"safe","rid":N,"st":"device","want":W} asks for a
 * security key (answered with the control message safe-device, with its descriptor or without one), "touch" and "work". The control message
 * safe-cancel stops waiting for a key, and keeps the volume key of a derivation that is running from being handed over. */
#ifndef LORD_VAULT_SAFEVAULT_H
#define LORD_VAULT_SAFEVAULT_H

#include "vault_int.h"

/* The most Argon2 memory a slot of a file may ask for: lord-vault's own limit is 1024 MB (vault.c lockdown), and it may be
 * opening Passwords at the same time. LordOS's own slots use at most 256 MiB (vf_calibrate) */
#define SAFE_ARGON_KIB (512u << 10)
#define SAFE_SECTOR 4096u

/* want: which security key */
enum { SAFE_DEV_ANY = 1, SAFE_DEV_OTHER, SAFE_DEV_NEW };

int  safevault_handle(Chan *c, uint32_t id, const char *op, const Vj *j, VMsg *m, int own);  /* 1 if it handled op */
int  safevault_ctl(const char *op, const Vj *j, VMsg *m);      /* safe-device, safe-cancel: 1 if it was one */
int  safevault_fd(void);                                       /* readable: safevault_dispatch() (vault.c's loop) */
void safevault_dispatch(void);
int  safevault_uses_key(void);                                 /* a safe is talking to a security key now */
int  vault_uses_key(void);                                     /* the vault itself is, vault.c */

#endif
