/* gate.c — user activation and rate limits for the desktop cube (gate.h). */
#include "gate.h"

#include <linux/input-event-codes.h>
#include <math.h>
#include <string.h>

static struct {
    double act;                         /* time of the pending activation, or -1 */
    double opens[CUBE_OPEN_BURST];      /* ring of the last opens' times */
    int nopen, oh;
    double snaps[CUBE_SNAP_BURST];
    int nsnap, sh;
    double last_open, last_snap;
} G = { .act = -1, .last_open = -1e18, .last_snap = -1e18 };

void cube_gate_reset(void) {
    memset(&G, 0, sizeof G);
    G.act = -1;
    G.last_open = G.last_snap = -1e18;
}

int cube_gate_key_counts(int code) {
    switch (code) {
    case KEY_ESC:
    case KEY_LEFTSHIFT: case KEY_RIGHTSHIFT: case KEY_LEFTCTRL: case KEY_RIGHTCTRL:
    case KEY_LEFTALT: case KEY_RIGHTALT: case KEY_LEFTMETA: case KEY_RIGHTMETA:
    case KEY_CAPSLOCK: case KEY_NUMLOCK: case KEY_SCROLLLOCK: case KEY_FN:
        return 0;
    default:
        return code > 0 && code < KEY_MAX;
    }
}

void cube_gate_activation(int kind, double now) {
    if (kind < CUBE_ACT_KEY || kind > CUBE_ACT_GESTURE || !isfinite(now)) return;
    G.act = now;
}

void cube_gate_foreign(void) { G.act = -1; }

int cube_gate_pending(double now) {
    return G.act >= 0 && isfinite(now) && now >= G.act && now - G.act <= CUBE_ACTIVATION_MS;
}

/* how many times in ring[0..n) are within window of now */
static int in_window(const double *ring, int n, double now, double window) {
    int k = 0;
    for (int i = 0; i < n; i++) if (now - ring[i] < window) k++;
    return k;
}

int cube_gate_open(double now) {
    if (!cube_gate_pending(now)) { G.act = -1; return CUBE_GATE_NO_ACTIVATION; }
    if (now - G.last_open < CUBE_OPEN_GAP_MS || in_window(G.opens, G.nopen, now, CUBE_OPEN_WINDOW_MS) >= CUBE_OPEN_BURST) {
        G.act = -1;                     /* refused: the press is spent anyway, so a loop can't wait for the window */
        return CUBE_GATE_RATE;
    }
    G.act = -1;
    G.last_open = now;
    G.opens[G.oh] = now;
    G.oh = (G.oh + 1) % CUBE_OPEN_BURST;
    if (G.nopen < CUBE_OPEN_BURST) G.nopen++;
    return CUBE_GATE_OK;
}

int cube_gate_snapshot(double now) {
    if (!isfinite(now)) return CUBE_GATE_RATE;
    if (now - G.last_snap < CUBE_SNAP_GAP_MS || in_window(G.snaps, G.nsnap, now, CUBE_SNAP_WINDOW_MS) >= CUBE_SNAP_BURST)
        return CUBE_GATE_RATE;
    G.last_snap = now;
    G.snaps[G.sh] = now;
    G.sh = (G.sh + 1) % CUBE_SNAP_BURST;
    if (G.nsnap < CUBE_SNAP_BURST) G.nsnap++;
    return CUBE_GATE_OK;
}

const char *cube_gate_word(int verdict) {
    return verdict == CUBE_GATE_NO_ACTIVATION ? "no-activation" : verdict == CUBE_GATE_RATE ? "rate" : "";
}
