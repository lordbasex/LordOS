/* guard.h — when the cube may show and keep pictures of desktops (docs/CUBE.md "Guards"; AGENTS.md "The cube").
 *
 * No GL and no lord-server state of its own: main.c gives a host table (CubeGuardHost) that says what lord-server knows
 * (a GPU composes, a capture runs, a system prompt shows, an AI agent's input is being delivered…), and the hooks
 * below are called where those things happen. The cube's state machine (gpu/cubecore.c, agent E) reads CubeEnv each
 * tick and refuses to open or closes; the snapshots (snap.c) ask cube_guard_snap_ok() before keeping anything.
 *
 * Rules (fail closed: anything unknown counts as "no"):
 *   - LORD_CUBE=0 in the environment or lordos.cube=0 on the kernel command line: off for the whole session.
 *   - Not offered, and closed at once, while any capture runs (screen recording, a remote desktop viewer, a shared
 *     screen, a cast, the ScreenCast portal), a system prompt or Screenshots' selection shows, the screen is locked or
 *     the session is away from the monitor (lock, text console, user switch, logout), or an AI agent's input is being
 *     delivered.
 *   - Input that is not the person's (an AI agent's, the remote desktop's, the test hooks', the screen-sharing API's)
 *     closes the cube and is dropped (cube_guard_input).
 *   - Leaving the monitor (lock, switch, logout) frees every snapshot. */
#ifndef LORD_CUBE_GUARD_H
#define LORD_CUBE_GUARD_H

/* What lord-server says of itself (lord.cube.available, the cube's tick): CubeEnv, defined once in input.h (agent E)
 * with the kill switch as its first field. */
#include "input.h"

/* main.c's answers; any NULL member counts as the unsafe answer (no GPU, a capture runs, a prompt shows, locked,
 * an agent, a display the cube can't draw). */
typedef struct {
    int (*gpu)(void);
    int (*software)(void);
    int (*capture)(void);
    int (*prompt)(void);
    int (*agent)(void);
    int (*display_ok)(void);
    int (*greeter)(void);       /* this lord-server draws the login screen */
} CubeGuardHost;

/* Why the cube is closed by a guard (the state machine maps them to its own words: 'lock', 'capture', 'agent', …). */
enum { CUBE_GUARD_LOCK, CUBE_GUARD_CAPTURE, CUBE_GUARD_AGENT, CUBE_GUARD_PROMPT, CUBE_GUARD_GPU };
/* Input origins (cube_guard_input) */
enum { CUBE_IN_PERSON, CUBE_IN_AGENT, CUBE_IN_REMOTE, CUBE_IN_TESTHOOK, CUBE_IN_SHARE };

void cube_guard_host(const CubeGuardHost *h);
/* The cube's state machine: how to close it now (why: CUBE_GUARD_*), and whether it is open. Either may be NULL
 * (no cube built in: the guards then only free snapshots). */
void cube_guard_closer(void (*close)(int why), int (*is_open)(void));

/* 1 when env says off: env "0" (LORD_CUBE) or the word lordos.cube=0 on the command line. Pure (tests). */
int  cube_guard_kill_parse(const char *env, const char *cmdline);
/* The same for this process (LORD_CUBE and /proc/cmdline, read once). */
int  cube_guard_killed(void);
void cube_guard_reset_kill(void);   /* tests: read them again */

void cube_guard_env(CubeEnv *e);
/* Every condition for keeping a picture of a desktop now: not killed, a GPU (not a software one), no capture, no
 * prompt, not locked or away, no agent input. */
int  cube_guard_snap_ok(void);

/* An input event's origin while the cube may be open. 0: the person's, the cube takes it as usual. 1: someone else's;
 * the cube was closed (if open) and the caller drops the event. */
int  cube_guard_input(int origin);

/* The session leaves the monitor (main.c/mirror.c mirror_session: lock, vt, switch, logout; the seat lost): the cube
 * closes and every snapshot is freed. json: mirror_session's message (only its "a" word is looked at); NULL = away. */
void cube_guard_session(const char *json);
/* The session is on the monitor again (the display attached after an unlock) */
void cube_guard_session_back(void);
int  cube_guard_away(void);

/* Theme code is untrusted (community themes may use the cube, maintainer 2026-12-06): a snapshot is taken only right
 * after the person's own key or button press on this computer's devices (main.c on_input; never an agent's, the remote
 * desktop's, the test hooks' or the sharing API's), at most CUBE_TAKES_PER_PRESS of them per press within
 * CUBE_PRESS_MS, and at least CUBE_TAKE_GAP_MS apart. Whatever JavaScript calls, it can't make lord-server draw and keep
 * pictures on its own schedule. now: ms, monotonic. */
#define CUBE_PRESS_MS 1500.0
#define CUBE_TAKES_PER_PRESS 4
#define CUBE_TAKE_GAP_MS 50.0
void cube_guard_person_press(double now);
/* 1 and one take used when a snapshot may be taken now; 0 refused */
int  cube_guard_take_allowed(double now);

/* Called each main-loop pass while the cube is open: closes it at once when a guard holds (before the next frame is
 * composed, so a capture starting never sees it). Returns 1 when it closed it. */
int  cube_guard_tick(void);

#endif
