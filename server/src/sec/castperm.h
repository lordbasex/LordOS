/* castperm.h — a Linux program's permission to share the screen (docs/LINUX-APP-PERMISSIONS.md; ui/portal.c asks here).
 *
 * The first time, a program LordOS can tell is asked about with a yes or a no; from then on "allow" only means that the
 * chooser may open. A program it can't tell has the chooser each time, and nothing is kept. "Deny" is looser on purpose:
 * it also stops the same program started another way. Decisions are the "screen" permission of "desktop:<id>" or
 * "flatpak:<id>" in permisos.json (sec/perms.h). */
#ifndef LORD_SEC_CASTPERM_H
#define LORD_SEC_CASTPERM_H

#include <stddef.h>

enum { CASTPERM_ASK, CASTPERM_ALLOW, CASTPERM_DENY };

/* Can the caller (the bus's pid and pidfd of it) be told apart: a Flatpak app by its root-owned scope (scope: what
 * appid_of_pid said, "" nothing), else the very process the launcher started (sec/launchid.h). 1 and its name in out, or 0. */
int  castperm_tell(int pid, int pidfd, const char *scope, char *out, size_t n);
/* a name a decision may be kept under (Settings > Privacy hands it back): "desktop:<id>" or "flatpak:<id>", plain characters */
int  castperm_name_ok(const char *who);
int  castperm_get(const char *who);
/* 0, or -1 when it couldn't be written down: it holds all the same until the session ends (a no for any name; the rest only
 * for one castperm_name_ok takes). */
int  castperm_set(const char *who, int state);
/* Reads which package brought what, on a thread of its own and only when it changed: ahead of the calls above and
 * launchid_of, that need it (a start script, a program not told apart while some app is refused: castperm_any_no). */
void castperm_ready(void);
int  castperm_any_no(void);
/* Refused by the person. who: the name known ("" none); sure: castperm_tell said it. 1 and the refused app in out (for the
 * notice), or 0. A no goes further than the name: with sure, every entry that starts the same program (Chrome's package
 * brings two); without it, whatever name the process has, by the file it runs: the refused app's own program, or one its
 * Debian package brought. */
int  castperm_denied(const char *who, int sure, int pid, char *out, size_t n);

#endif
