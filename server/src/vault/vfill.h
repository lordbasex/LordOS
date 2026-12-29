/* vfill.h — the items of every OPEN vault, for the Terminal's password bars and the sign-ins of the desktop's apps (<AutofillButton>,
 * <SaveLoginOffer>): docs/PASSWORDS-VAULTS.md 6, AGENTS.md "Several vaults" V6 (approved by the maintainer on 2026-12-28).
 *
 * lord-server asks each open vault's lord-vault for its list and makes ONE answer of them: which vaults are open, by number and name, and of
 * each item only what a sign-in is matched and shown with. Never a secret; a vault that is locked isn't asked, opened nor named; one that locks
 * while it is asked is left out as if it had been locked before. What another vault's process says may come from a file made to do harm: it is
 * read strictly, cleaned and bounded, and the vault's number is put here. Nothing waits: the answer is ready when all have said theirs, or
 * after VFILL_MS without the ones that haven't, which are named as late.
 *
 * With one vault in the list, or while somebody else sees or controls this computer's screen, there is no answer to give (0) and everything is as
 * with one vault: only the principal. */
#ifndef LORD_VAULT_VFILL_H
#define LORD_VAULT_VFILL_H

#include <stddef.h>
#include <stdint.h>

#define VFILL_MS 3000
#define VFILL_ITEMS 20000                /* of one vault: the rest is left out */
#define VFILL_BYTES (8u << 20)           /* what one vault may say */

/* fn() != 0: nobody is watching or controlling the screen (main.c, js_vault_set_alone) */
void vfill_set_alone(int (*fn)(void));
/* Has the person several vaults in the list, open or not? */
int   vfill_several(void);
/* Looks in all of them: the answer's number, or 0 when it is as with one vault, or -1 */
uint32_t vfill_start(double now_ms, int *err);
/* A private answer of lord-vault's (sec/brokerkr.c): 1 if it was one of these. It is the caller's to wipe and free */
int   vfill_reply(uint32_t id, const char *rep, size_t len);
int   vfill_pending(void);
/* The next answer that is ready, as JSON (malloc), or NULL:
 * {"ok":true,"save":no,"vaults":[{"no","name"}…],"entries":[{"vault","id","cat","title","sub","url","host"}…],"late":[no…]} */
char *vfill_take(double now_ms, uint32_t *id, size_t *len);
/* May a password come from that vault, or be saved in it, now? It is in the list and open, and nobody else is here. 0 the principal too */
int   vfill_may(unsigned no);

#endif
