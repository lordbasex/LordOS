/* gate.h — who may open the desktop cube, and how often (docs/CUBE.md "Community themes"; AGENTS.md "The desktop
 * cube"). Since 2026-12-06 community themes may support "cube" too, so lord-server never trusts JavaScript to say
 * that the person asked: the cube opens only right after the person's own input, seen here in C.
 *
 *   - User activation. lord-server's input path (main.c, evdev only) calls cube_gate_activation() for a key press,
 *     a button press or the end of a touchpad/touch gesture that the person made on this computer's devices and that
 *     is delivered to the shell (not to a Linux app's window, not to an isolated app). Never for Hands' injected
 *     input, the remote desktop, screen sharing's injected input or the test hooks: those call cube_gate_foreign(),
 *     which also throws away any activation still pending. Esc and the modifier keys alone (Shift, Ctrl, Alt, Meta,
 *     AltGr, Caps Lock) do not count (cube_gate_key_counts).
 *   - lord.cube.open asks cube_gate_open(now): it is allowed only while an activation is pending (at most
 *     CUBE_ACTIVATION_MS old) and it consumes it: one press, one open at most.
 *   - Rate limits, whatever the activation says: opens at least CUBE_OPEN_GAP_MS apart and at most CUBE_OPEN_BURST in
 *     any CUBE_OPEN_WINDOW_MS; snapshots (lord.cube.snapshot: a GPU compose each) at least CUBE_SNAP_GAP_MS apart
 *     and at most CUBE_SNAP_BURST in any CUBE_SNAP_WINDOW_MS. A refused snapshot only means that desktop's face
 *     shows its miniature.
 *
 * Nothing here is reachable from JavaScript except through lord.cube.open / lord.cube.snapshot, which only read the
 * verdict. There is no setter for these numbers, the guards (guard.c) or the kill switch (LORD_CUBE=0, lordos.cube=0):
 * a theme, official or community, cannot change them. Pure C, no I/O, no clock of its own (now is passed in ms of a
 * monotonic clock), so tests/cube_gate_test.c drives it directly. */
#ifndef LORD_CUBE_GATE_H
#define LORD_CUBE_GATE_H

#define CUBE_ACTIVATION_MS   1000.0     /* how long one press of the person's opens the cube */
#define CUBE_OPEN_GAP_MS     400.0      /* two opens at least this far apart */
#define CUBE_OPEN_BURST      12         /* opens in any window of ... */
#define CUBE_OPEN_WINDOW_MS  60000.0
#define CUBE_SNAP_GAP_MS     100.0      /* two snapshots at least this far apart */
#define CUBE_SNAP_BURST      30         /* snapshots in any window of ... */
#define CUBE_SNAP_WINDOW_MS  10000.0

enum { CUBE_ACT_KEY = 1, CUBE_ACT_BUTTON = 2, CUBE_ACT_GESTURE = 3 };
/* cube_gate_open / cube_gate_snapshot */
enum { CUBE_GATE_OK = 0, CUBE_GATE_NO_ACTIVATION = 1, CUBE_GATE_RATE = 2 };

/* The person pressed something delivered to the shell (kind CUBE_ACT_*; a key's evdev code through
 * cube_gate_key_counts first). now: monotonic ms. */
void cube_gate_activation(int kind, double now);
/* 1 when a key press with this evdev code is a user activation (not Esc, not a modifier alone) */
int  cube_gate_key_counts(int code);
/* An AI agent's, the remote desktop's, screen sharing's or a test hook's input arrived: no pending activation survives. */
void cube_gate_foreign(void);
/* lord.cube.open: CUBE_GATE_OK (the activation is consumed and the open counted), else why not. */
int  cube_gate_open(double now);
/* lord.cube.snapshot: CUBE_GATE_OK (counted) or CUBE_GATE_RATE. */
int  cube_gate_snapshot(double now);
/* 1 while an unconsumed activation younger than CUBE_ACTIVATION_MS is pending (tests, the log) */
int  cube_gate_pending(double now);
/* lock, logout, session switch, theme change: forget the activation and the counts */
void cube_gate_reset(void);
/* the closed word for a verdict: "" | "no-activation" | "rate" */
const char *cube_gate_word(int verdict);

#endif
