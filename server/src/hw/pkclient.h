/* pkclient.h — asking the session's polkit agent (hw/pkagent.c) to answer for a process: lord-pkexec does it for
 * its caller, and the launcher's child for the app it is about to become (docs/PRIVACY.md, "Authentication for
 * Linux apps"). It sends a pid over the agent's socket in $XDG_RUNTIME_DIR and waits for the answer; lord-server
 * checks the rest (the peer's user, that the pid is the peer or its parent, the session). No privilege, no secret. */
#ifndef LORD_HW_PKCLIENT_H
#define LORD_HW_PKCLIENT_H

#include <sys/types.h>

/* 1: the agent registered for pid; 0: it said no, or there is no agent, or no answer within timeout_ms.
 * keep 0: lord-pkexec, for its caller, until that one request ends; keep 1: for the asking process itself
 * (pid must be getpid()), for its whole life. */
int pkclient_ask(pid_t pid, int keep, int timeout_ms);

#endif
