/* launchid.h — is this process the very one lord-server started for an app? (docs/LINUX-APP-PERMISSIONS.md 2.3)
 *
 * A Linux program is told apart for the permission to share the screen only by this: the launcher (apps.c) hands over a
 * pidfd of each process it starts, with the app's desktop id, and a D-Bus caller is that app when the bus's own pidfd
 * of it (GetConnectionCredentials' ProcessFD) names the same live process. Leaving its scope (Chrome) or being updated
 * while it runs changes nothing. A program started any other way, or one that fails a rule below, is nobody: the
 * chooser asks, and nothing is remembered.
 *
 * What it doesn't say: that nobody prepared the program before it started (its profile, a library a file of the home
 * folder names). */
#ifndef LORD_SEC_LAUNCHID_H
#define LORD_SEC_LAUNCHID_H

#include <stddef.h>

/* May a launch be recorded at all: a system entry (/usr/share/applications), not started through a shell, env, an
 * interpreter, flatpak, pkexec or xdg-open (argv0: the Exec line's program as written; prog: as found), a program and
 * folders only root can write, and no variable in env that loads code or changes what is run. A script: only a plain
 * shell's (sh, dash or bash, with no option but -e, -u and -x), with a PATH of root's folders. 1, LAUNCHID_SCRIPT for a script, or 0. */
#define LAUNCHID_SCRIPT 2
int launchid_may(int system_entry, const char *argv0, const char *prog, char *const *env);
/* The parts of it, and of launchid_of, on their own. */
int launchid_env_ok(char *const *env);
int launchid_script(const char *path);          /* 0 no script, 1 a plain shell's, -1 any other's */
int launchid_path_ok(char *const *env);         /* PATH: only folders of root's (or none there yet, in one of root's) */
int launchid_root_only(const char *path);       /* a regular file and every folder up to / : root's, no one else writes */
int launchid_interpreter(const char *path);     /* by its base name: python3.13, bash, node, ld-linux…: 1 or 0 */

/* The process at pidfd (taken over: closed here in every case) was just started for app (a desktop id) from prog. */
void launchid_add(int pidfd, const char *app, const char *prog);
/* The app of the process the bus says is pid, held by its pidfd (not taken): 0 and "desktop:<id>" in out; -1 nobody.
 * It must be a recorded process, alive before and after, running a file of root's that is no interpreter: the program that
 * was started or, once a start script became another, one of the app's own package (launchid_own). */
int launchid_of(int pid, int pidfd, char *out, size_t n);
/* (sec/castperm.c; the tests have their own) Did the Debian package that brought app's entry bring exe too? 1 or 0. */
int launchid_own(const char *app, const char *exe);
/* Records kept (the ones whose process ended are dropped first). */
int launchid_count(void);

#endif
