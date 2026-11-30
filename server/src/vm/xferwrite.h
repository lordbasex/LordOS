/* xferwrite.h — whether a machine may write into its own transfer folder (docs/VIRTUALIZATION.md 6.7.1, "Writing from
 * the machine"; GitHub #292; approved by the maintainer on 2026-11-29; AGENTS.md "Machines' transfer folder").
 *
 * Why: the transfer folder (<library>/Transfer/<name>) is served to the guest by virtiofsd. Before 0.8.9.6.4 it was always
 * writable. Now it is read-only until the person answers, the first time the machine starts from its window, a
 * person-only question naming the machine ("Allow Writing" or "Read Only"). The answer is kept per machine in a list
 * only lord-server writes, from that answer or from Configure → Sharing:
 *
 *   ~/.config/lordos/machines-transfer.json   { "version": 1, "machines": { "<machine id>": "write" | "read" } }
 *
 * The list is in fsops_protected (with its .tmp), so no app writes it through lord.fs; lord.vm.setTransferWrite, the
 * only writer, is refused to an AI agent's input (hands_native_guard). lord-vm reads it at each start (before its own
 * Landlock) and starts the transfer folder's virtiofsd without --readonly only for "write". A machine that isn't listed
 * (never asked, or the list can't be read) starts read-only. A Duplicate keeps its machine's id, so it shares the answer.
 * What a writable machine writes is quarantined by lord-vm (xferquar.h).
 *
 * Every function runs with the person's own rights: no root, no admin action. The file is read and written only through
 * a descriptor of its folder opened without following a link: a list that is a link, another user's, group or
 * world-writable, larger than XW_TEXT_MAX or not JSON is never read (every machine reads as XW_ASK) nor overwritten. */
#ifndef LORD_VM_XFERWRITE_H
#define LORD_VM_XFERWRITE_H

#include <stddef.h>

#define XW_FILE "machines-transfer.json"          /* in ~/.config/lordos */
#define XW_MAX 1024                               /* machines listed */
#define XW_TEXT_MAX (256u << 10)                  /* the file's size cap */

enum { XW_ASK = 0, XW_READ, XW_WRITE };

/* The list's folder (tests: any absolute folder). Without it, ~/.config/lordos of $HOME (else the password database's
 * home). 0, or -1 */
int xw_init(const char *cfgdir);

/* "ask", "read", "write" ↔ XW_*; xw_parse → -1 for anything else */
const char *xw_name(int state);
int xw_parse(const char *s);

/* What the list says of machine id (vm_uuid_valid): XW_READ, XW_WRITE, or XW_ASK (not listed, a bad id, a list that
 * can't be read) */
int xw_state(const char *id);

/* The person's answer (lord-server only; the caller checks hands_native_guard): XW_WRITE, XW_READ, or XW_ASK to forget it
 * (asked again at the next start from the machine's window). Re-reads the file, writes it whole again (a new 0600 file,
 * O_EXCL|O_NOFOLLOW, fsync, rename) and prints one audit line on stderr. 0, or -1 (a bad id or state, XW_MAX reached, a
 * list that can't be read, can't write) */
int xw_set(const char *id, int state);

#endif
