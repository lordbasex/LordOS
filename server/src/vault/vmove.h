/* vmove.h — an item from one open vault to another (docs/PASSWORDS-VAULTS.md 6; AGENTS.md "Several vaults", V4).
 *
 * Two lord-vaults, and a pipe between them that lord-server made after the person's press and never reads. In order:
 *
 *   lord-server → both   VW_CTL {"op":"move-pipe","n":N,"end":"give"|"take"} with an end of the pipe
 *   Passwords → source   {"op":"move-give","n":N,"ids":[…],"copy":b}      the parcel goes in the pipe
 *   Passwords → the other {"op":"move-take","n":N,"copy":b,"again":"…"}   it saves, reads its file again from the disk, and says
 *                          {"ok","saved","items":[{"from","id","sum"}]}
 *   Passwords → source   {"op":"move-drop","n":N,"items":[{"id":from,"sum"}]}      only what the other has read back
 *
 * The parcel is a KeePass document of its own with those items whole, encrypted with a key of one use that goes before it, so what
 * reads it is the reader every .kdbx goes through, with its limits. "sum" is of all an item holds, with that key: the source removes an
 * item only if the sum is that of what it gave and of what it has now. Cut anywhere, an item is in one vault or in both, never in none;
 * and a move asked for again finds what had arrived and doesn't make another. */
#ifndef LORD_VAULT_VMOVE_H
#define LORD_VAULT_VMOVE_H

#include "vault_int.h"
#include <poll.h>

#define VMOVE_ITEMS 500                 /* at once */
#define VMOVE_BYTES (128u << 20)        /* a parcel */

void vmove_pipe(const Vj *j, VMsg *m);                                            /* from lord-server; it takes the descriptor */
int  vmove_handle(Chan *c, uint32_t id, const char *op, const Vj *j, Vault *v);   /* 1 if it was one of its own; v is open */
void vmove_forget(void);                                                          /* the vault is locked: what was on its way ends, and nothing given stays known */
void vmove_tick(void);                                                            /* a pipe nobody came for, and a parcel that takes too long */
int  vmove_fds(struct pollfd pf[2]);                                              /* what the main loop waits for besides its own: 0 to 2 */
void vmove_ready(const struct pollfd *pf, int n);                                 /* and what came of it; once a turn, also with none */

#endif
