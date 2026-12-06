/* gate.h — who may open the desktop cube, and how often (docs/CUBE.md "Opening"; AGENTS.md "The desktop cube").
 * One implementation for official and community themes (agents E and M, 2026-12-06; the stricter rule of each):
 * lord-server never trusts JavaScript to say that the person asked.
 *
 *   - User activation, noted only by main.c from this computer's devices (trigger.h decides what counts):
 *       CUBE_ACT_ROTATE  ❖⇧↑ matched in C before any JavaScript, or a primary press on a node the shell marked
 *                        cubeTrigger (never inside an app surface, terminal or video): opens either mode
 *       CUBE_ACT_SWITCH  ❖⌃← / ❖⌃→ matched in C: opens only mode 'switch'
 *     Typing, other keys, clicks in windows, touchpad gestures, and anything from an AI agent, the remote desktop,
 *     screen sharing or the test hooks never count; that input calls cube_gate_foreign(), which also throws away an
 *     activation still pending.
 *   - lord.cube.open asks cube_gate_open(now, mode): only while an activation is pending (at most CUBE_ACTIVATION_MS
 *     old) and it consumes it, whatever the verdict: one press, one try.
 *   - Rate limits: opens at least CUBE_OPEN_GAP_MS apart and at most CUBE_OPEN_BURST in any CUBE_OPEN_WINDOW_MS;
 *     snapshots (lord.cube.snapshot: a GPU compose each) at least CUBE_SNAP_GAP_MS apart, at most CUBE_SNAP_BURST in
 *     any CUBE_SNAP_WINDOW_MS (a refused one only means that face shows its miniature).
 *
 * No setter for these numbers, the guards (guard.c) or the kill switch: no theme can change them. Pure C, no clock of
 * its own (now: monotonic ms, the same clock main.c and js_cube.c use), driven directly by build/cube-test. */
#ifndef LORD_CUBE_GATE_H
#define LORD_CUBE_GATE_H

#define CUBE_ACTIVATION_MS   1000.0
#define CUBE_OPEN_GAP_MS     400.0
#define CUBE_OPEN_BURST      12
#define CUBE_OPEN_WINDOW_MS  60000.0
#define CUBE_SNAP_GAP_MS     100.0
#define CUBE_SNAP_BURST      30
#define CUBE_SNAP_WINDOW_MS  10000.0

enum { CUBE_ACT_ROTATE = 1, CUBE_ACT_SWITCH = 2 };
enum { CUBE_GATE_OK = 0, CUBE_GATE_NO_ACTIVATION = 1, CUBE_GATE_RATE = 2 };

void cube_gate_activation(int kind, double now);
void cube_gate_foreign(void);
/* switch_mode: the open asked for mode 'switch' (a CUBE_ACT_SWITCH press opens nothing else) */
int  cube_gate_open(double now, int switch_mode);
int  cube_gate_snapshot(double now);
int  cube_gate_pending(double now);
void cube_gate_reset(void);             /* lock, logout, session switch, theme change */
const char *cube_gate_word(int verdict);  /* "" | "no-activation" | "rate" */

#endif
