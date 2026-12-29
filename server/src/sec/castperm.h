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
/* "Allow the whole screen without asking" (docs/LINUX-APP-PERMISSIONS.md 3.3): 1 only for a program already allowed that the
 * person turned it on for. Setting any answer above turns it off. It is for what was installed then, never for the id alone:
 * the Debian package that brought its entry, or the Flatpak ref, its origin and which installation it is in. Another one
 * under the same id doesn't have it. Kept by root (remote/sharegrant.h), through share-grant: what permisos.json says of it
 * is worth nothing. castperm_whole_set: 0, root was asked, and castperm_on_whole's function hears how it went (off: it is off
 * from this moment, written down or not); -1 it can't be. castperm_whole_saved: what Privacy shows. */
int  castperm_whole(const char *who);
/* 0, or -1: turned on, it needs an "allow" that was written down and must be written down itself, or it stays off; turned
 * off, it is off at once, and -1 says that it couldn't be written down (it holds until the session ends). */
int  castperm_whole_set(const char *who, int on);
int  castperm_whole_saved(const char *who);
void castperm_on_whole(void (*fn)(const char *who, int ok));
int  castperm_admin_reply(int id, const char *kind);     /* 1: it was one of these requests' */
/* Turns it off for every program that isn't there any more, or is another one now. To be called often: it looks only at the
 * session's start and when the installed programs changed (apps_changes). It also turns on what waited for
 * the packages' lists. 1: it waits for them, call it again soon; 2: in a second. */
int  castperm_sweep(void);
/* Which package brought what, that the calls above and launchid_of may need (a start script, a program not told apart while
 * some app is refused: castperm_any_no). Reading it is up to a second of a busy disk, so a thread does it, and only when
 * it changed: 1 it is in hand (or can't be had), 0 it is being read: ask again in a moment (ui/portal.c waits, portal_tick).
 * Asked without it, the calls above don't read it: a start script's program isn't told apart, and castperm_denied says -1. */
int  castperm_ready(void);
int  castperm_any_no(void);
/* Refused by the person. who: the name known ("" none); sure: castperm_tell said it. 1 and the refused app in out (for the
 * notice), or 0. A no goes further than the name: with sure, every entry that starts the same program (Chrome's package
 * brings two); without it, whatever name the process has, by the file it runs: the refused app's own program, or one its
 * Debian package brought. -1: only the packages' lists could say so, and they aren't in hand (castperm_ready). */
int  castperm_denied(const char *who, int sure, int pid, char *out, size_t n);

#endif
