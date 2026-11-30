/* xferwrite.h — whether a machine may write into its own transfer folder (docs/VIRTUALIZATION.md 6.7.1, "Writing from
 * the machine"; GitHub #292; approved by the maintainer on 2026-11-29; AGENTS.md "Machines' transfer folder").
 *
 * Why: the transfer folder (<library>/Transfer/<name>) is served to the guest by virtiofsd. Before 0.8.9.6.4 it was always
 * writable. Now it is read-only until the person answers, the first time the machine starts from its window, a
 * person-only question naming the machine ("Allow Writing" or "Read Only"). The answer is kept per machine in a list
 * only lord-server writes, from that answer or from Configure → Sharing:
 *
 *   ~/.config/lordos/machines-transfer.json
 *   { "version": 3, "machines": [ { "id": "<machine id>", "dir": "<machine folder, for the log>", "dev": "<st_dev>",
 *                                   "ino": "<st_ino>", "nonce": "<64 hex>", "state": "write"|"read" } ] }
 *
 * Who the answer is for (security reviews of 06c607c48 and abad153d4): a machine's id is in its machine.json, so an
 * imported machine or a crafted export can carry the id of a machine the person allowed. The answer is therefore tied
 * to the machine's folder on this computer as well: its device and inode, and a random nonce lord-server writes into
 * the folder when the person answers (XW_NONCE_FILE, 32 random bytes as hex, 0600). The nonce is what a reused inode
 * number can't bring back (a folder deleted and made again, on file systems with or without birth times), and no
 * import carries it: Export copies only the machine's own files and an import refuses any file its manifest doesn't
 * list from vmx_path_ok's names (vm/vmexport.c), which XW_NONCE_FILE isn't. An imported machine is a new folder without
 * the nonce: never answered, so read-only. A Duplicate is a new folder (another inode; a copied nonce doesn't match
 * it): asked again, its answer its own. A machine renamed with the machine off (6.26: the same folder, the nonce
 * inside) keeps its answer. A folder without a valid nonce matches nothing.
 *
 * The list is in fsops_protected (with its .tmp), so no app writes it through lord.fs; lord.vm.setTransferWrite, the
 * only writer, is refused to an AI agent's input (hands_native_guard). lord-vm reads it at each start (before its own
 * Landlock) and starts the transfer folder's virtiofsd without --readonly only for "write". A machine that isn't listed
 * (never asked, or the list can't be read) starts read-only. What a writable machine writes is quarantined by lord-vm
 * (xferquar.h).
 *
 * Every function runs with the person's own rights: no root, no admin action. The file is read and written only through
 * a descriptor of its folder opened without following a link: a list that is a link, another user's, group or
 * world-writable, larger than XW_TEXT_MAX, not JSON or of another version is never read (every machine reads as XW_ASK)
 * nor overwritten. */
#ifndef LORD_VM_XFERWRITE_H
#define LORD_VM_XFERWRITE_H

#include <limits.h>
#include <stddef.h>

#define XW_FILE "machines-transfer.json"          /* in ~/.config/lordos */
#define XW_NONCE_FILE "transfer-grant"          /* in the machine folder */
#define XW_MAX 1024                               /* answers kept; past that the oldest is forgotten (asked again) */
#define XW_TEXT_MAX (1u << 20)                    /* the file's size cap */

enum { XW_ASK = 0, XW_READ, XW_WRITE };

/* The list's folder (tests: any absolute folder). Without it, ~/.config/lordos of $HOME (else the password database's
 * home). 0, or -1 */
int xw_init(const char *cfgdir);

/* "ask", "read", "write" ↔ XW_*; xw_parse → -1 for anything else */
const char *xw_name(int state);
int xw_parse(const char *s);

/* What the list says of machine id (vm_uuid_valid) in its folder dir (the .lordvm folder, which must exist and be a real
 * folder): XW_READ, XW_WRITE, or XW_ASK (not listed for this very folder, a bad id or folder, a list that can't be read) */
int xw_state(const char *id, const char *dir);

/* The person's answer (lord-server only; the caller checks hands_native_guard): XW_WRITE, XW_READ, or XW_ASK to forget it
 * (asked again at the next start from the machine's window). For write or read, gives the folder its nonce first when it
 * has none. Re-reads the file, writes it whole again (a new 0600 file,
 * O_EXCL|O_NOFOLLOW, fsync, rename) and prints one audit line on stderr. 0, or -1 (a bad id, folder or state, a list
 * that can't be read, can't write) */
int xw_set(const char *id, const char *dir, int state);

#endif
