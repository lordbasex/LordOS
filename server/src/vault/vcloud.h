/* vcloud.h — each vault in step with one object of an account, or with none (docs/PASSWORDS-VAULTS.md 8; AGENTS.md "Several vaults", V5).
 *
 * Off until the person chooses the account. The file here is the one in use, and nothing of it waits for this. What comes next is decided in
 * vcloudp.c; the object goes and comes with cloud/cloud_object.h; what is joined is that vault's own lord-vault's to say (vplace.h,
 * VPlaceCloud). Nothing is ever deleted in the account.
 *
 *   - ~/.local/share/lordos/vault-cloud/<the vault's identity>/ is lord-server's only: "state" (which account and object, and what was last known
 *     to be there) and, for a moment, the encrypted file that goes or comes. On the deny list, and no lord-vault can write in it: which object is
 *     written in the account, and which file is sent, never come from what a lord-vault wrote.
 *   - No name, address or path goes to a log.
 * Everything here may be called from any thread but where it says so; none waits for the network. */
#ifndef LORD_VAULT_VCLOUD_H
#define LORD_VAULT_VCLOUD_H

#include <stddef.h>

int   vcloud_init(const char *home, void (*changed)(void));       /* after vplace_init and with the accounts read; changed: from its threads */
/* NULL, or why: "none", "lvault", "unsaved", "removed" (no such account), "name" (the object must be a .kdbx), "taken" (another vault's), "io" */
const char *vcloud_on(unsigned no, const char *account, const char *object);
const char *vcloud_off(unsigned no);                      /* what is in the account stays there */
const char *vcloud_off_id(const char *vault);             /* the same, of one that has just left the list */
/* "now": look; "again": it was deleted there; "send": ours, over the one that waits for the person; "use": that one, an older version of this vault, or one of a
 * later format, whose items come and which gets ours back in the one it has.
 * For these two name is its "which", from the list: what they were told about, and nothing is done if another came since. "join": the file beside it
 * with that name. NULL, or "off" / "bad" */
const char *vcloud_do(unsigned no, const char *what, const char *name);
/* How each is, is told in the list of vaults (vplace_list_json): "cloud":{"account","object","state","why","which","checked","theirs","beside"} */
char *vcloud_accounts(void);                              /* [{"id","name","kind","provider","address","why"}]; to free */
/* a vault that another computer sends: brought to that folder of the home, as if it had been chosen in the dialog (vplace_came). It waits for the network, so
 * never from lord-server's own thread. done(u, json): {"token":…} or {"error":…} */
void  vcloud_fetch(const char *account, const char *object, const char *folder, void (*done)(void *u, const char *json), void *u);

#ifdef VPLACE_TEST
extern double vcloud_test_pace;                           /* the waits are this many times shorter */
int   vcloud_test_rest(unsigned no);                      /* 1: nothing to do now */
void  vcloud_test_end(void);
int   vcloud_test_state(const char *vault);            /* 0: its record on the disk is taken */
#endif

#endif
