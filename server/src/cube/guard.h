/* guard.h — when the cube may show (agent S owns guard.c and this header's full version; docs/CUBE.md "Guards").
 * The engine (E) calls only what is declared here; S's guard.h replaces this file on merge (a superset).
 *
 *   cube_guard_env      CubeEnv (input.h) from lord-server's own state each tick, never from JavaScript: the kill
 *                       switch (LORD_CUBE=0, lordos.cube=0), GPU / software renderer, any capture running, a system
 *                       prompt, the lock or the session away, an AI agent's input being delivered, the display layout
 *   cube_guard_input    input that is not the person's (origin != CUBE_IN_PERSON) closes the cube: 1 = drop the event */
#ifndef LORD_CUBE_GUARD_H
#define LORD_CUBE_GUARD_H

#include "input.h"

enum { CUBE_IN_PERSON, CUBE_IN_AGENT, CUBE_IN_REMOTE, CUBE_IN_TESTHOOK, CUBE_IN_SHARE };

void cube_guard_env(CubeEnv *e);
int  cube_guard_input(int origin);
int  cube_guard_killed(void);

#endif
