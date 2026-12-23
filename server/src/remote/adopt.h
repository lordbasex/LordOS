/* adopt.h — the sessions that are still running when lord-sessiond starts (docs/SESSIONS.md, "Restarting lord-sessiond"): KillMode=process
 * leaves them alive, and the new one has to take them back. */
#ifndef LORD_ADOPT_H
#define LORD_ADOPT_H

#include <sys/types.h>

/* Asks the kernel, and nothing that a user can answer or hold up. A session's lord-server is the child of the process of lord-sessiond's that
 * waits for it (sess.c session_reaper), and stays so when lord-sessiond itself is replaced: a process of a person's (uid 1000 to 59999)
 * whose parent is root's, is called "lord-sessreap" and runs lord-sessiond's own file. All three: a set-uid program run through a link of that
 * name (su, sudo) is root's, has that name, and has a child of the user's.
 * exe: that file's path; the one of before an upgrade is the same path and " (deleted)". proc: "/proc", or a test's.
 * Calls fn for each; how many */
int adopt_sessions(const char *proc, const char *exe, void (*fn)(pid_t pid, uid_t uid));

#endif
