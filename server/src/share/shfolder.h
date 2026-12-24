/* shfolder.h — may this folder be shared? Asked by the root side when a folder is shared and again at every start
 * (lord-sharemount), docs/FOLDER-SHARING.md section 7. */
#ifndef LORD_SHARE_SHFOLDER_H
#define LORD_SHARE_SHFOLDER_H

#include <stdint.h>
#include <sys/types.h>

typedef enum {
    SHF_OK, SHF_GONE,                   /* not there, or it can't be reached */
    SHF_LINK,                           /* a link somewhere on its way */
    SHF_HOME,                           /* the home itself, or not inside it */
    SHF_OWNER,                          /* somebody else's */
    SHF_PROTECTED,                      /* is, lies in or holds a folder of LordOS's own, or the Machines library */
    SHF_VAULT,                          /* holds the Passwords vault, where the person keeps it */
    SHF_FS,                             /* a network, cloud or other file system folders can't be shared from, or an open safe */
    SHF_FAILED,
    SHF_MOVED,                          /* another folder than the one that was shared (lord-sharemount) */
    SHF_COUNT
} ShFolder;
const char *shf_word(ShFolder r);       /* "ok", "gone", "link", "home", "owner", "protected", "vault", "fs", "failed", "moved" */

/* Opens path (O_PATH) with the owner's own rights, never root's, and checks it: a child process becomes the owner, opens
 * it without following any link and answers with the descriptor, so root never walks a path a person controls. SHF_OK:
 * *fd is the folder (the caller closes it) and *ino its inode. What was checked is that descriptor and nothing is looked
 * up again. home is the owner's from passwd. */
ShFolder shf_open(const char *path, const char *home, const char *user, uid_t uid, gid_t gid, int *fd, uint64_t *ino);

/* The Passwords vault may be a .kdbx in any folder of the person's (docs/PASSWORDS-KDBX.md 6.4, vault/vplace.c's record). 1:
 * real is a folder that holds it, or the one from before a conversion, by its path or by what the folder is; or the record
 * can't be read. A folder inside the vault's is not one: from a share nothing above it can be seen. With this process's rights */
int shf_vault_hit(const char *home, const char *real);
extern const char *shf_sys;             /* "/sys"; the tests have their own */

/* the same check in this process, with its own rights (the child's body; tests) */
ShFolder shf_check(const char *path, const char *home, uid_t uid, int *fd);

#endif
