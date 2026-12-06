/* cube_gate_test.c — src/cube/gate.c: the cube opens only right after the person's own input, once per press, and
 * never faster than the rate limits (docs/CUBE.md "Community themes"). */
#include "cube/gate.h"

#include <linux/input-event-codes.h>
#include <math.h>
#include <stdio.h>

static int pass, fail;
#define CHECK(cond, name) do { if (cond) pass++; else { fail++; printf("FAILED: %s (line %d)\n", name, __LINE__); } } while (0)

int main(void) {
    cube_gate_reset();
    /* no activation at all: a theme's timer, an effect, a switchDesktop of its own */
    CHECK(cube_gate_open(1000) == CUBE_GATE_NO_ACTIVATION, "no press, no open");
    CHECK(!cube_gate_pending(1000), "nothing pending at start");

    /* a key press: one open within the window, then the press is spent */
    cube_gate_activation(CUBE_ACT_KEY, 5000);
    CHECK(cube_gate_pending(5000 + CUBE_ACTIVATION_MS), "pending until the window ends");
    CHECK(cube_gate_open(5100) == CUBE_GATE_OK, "a press opens");
    CHECK(cube_gate_open(5600) == CUBE_GATE_NO_ACTIVATION, "the same press never opens twice");

    /* too old */
    cube_gate_activation(CUBE_ACT_BUTTON, 10000);
    CHECK(cube_gate_open(10000 + CUBE_ACTIVATION_MS + 1) == CUBE_GATE_NO_ACTIVATION, "a press older than the window");
    CHECK(!cube_gate_pending(10000 + CUBE_ACTIVATION_MS + 1), "and it is not pending any more");

    /* the clock going backwards (or a forged time) never counts */
    cube_gate_activation(CUBE_ACT_GESTURE, 20000);
    CHECK(cube_gate_open(19999) == CUBE_GATE_NO_ACTIVATION, "time before the press");
    CHECK(cube_gate_open(20001) == CUBE_GATE_NO_ACTIVATION, "a refused open spends the press");
    cube_gate_activation(CUBE_ACT_KEY, NAN);
    CHECK(!cube_gate_pending(20002), "a NaN time is no press");
    cube_gate_activation(7, 20003);
    CHECK(!cube_gate_pending(20003), "an unknown kind is no press");
    CHECK(cube_gate_open(NAN) == CUBE_GATE_NO_ACTIVATION, "NaN now");

    /* foreign input (an agent, the remote desktop, a test hook) throws the pending press away */
    cube_gate_activation(CUBE_ACT_KEY, 30000);
    cube_gate_foreign();
    CHECK(cube_gate_open(30010) == CUBE_GATE_NO_ACTIVATION, "foreign input after the press: refused");

    /* keys that never count */
    int no[] = { KEY_ESC, KEY_LEFTSHIFT, KEY_RIGHTSHIFT, KEY_LEFTCTRL, KEY_RIGHTCTRL, KEY_LEFTALT, KEY_RIGHTALT, KEY_LEFTMETA,
                 KEY_RIGHTMETA, KEY_CAPSLOCK, KEY_NUMLOCK, KEY_FN, 0, -1, KEY_MAX, 100000 };
    int bad = 0;
    for (unsigned i = 0; i < sizeof no / sizeof no[0]; i++) bad += cube_gate_key_counts(no[i]);
    CHECK(bad == 0, "Esc, modifiers alone and nonsense codes are no activation");
    CHECK(cube_gate_key_counts(KEY_UP) && cube_gate_key_counts(KEY_ENTER) && cube_gate_key_counts(KEY_A) && cube_gate_key_counts(KEY_1),
          "ordinary keys are");

    /* open rate: at least CUBE_OPEN_GAP_MS apart */
    cube_gate_reset();
    cube_gate_activation(CUBE_ACT_KEY, 100000);
    CHECK(cube_gate_open(100000) == CUBE_GATE_OK, "first open");
    cube_gate_activation(CUBE_ACT_KEY, 100100);
    CHECK(cube_gate_open(100100) == CUBE_GATE_RATE, "an open 100 ms later is too soon");
    CHECK(cube_gate_open(100000 + CUBE_OPEN_GAP_MS + 1) == CUBE_GATE_NO_ACTIVATION, "and the rate refusal spent the press");

    /* open burst: at most CUBE_OPEN_BURST in a window, whatever the person presses */
    cube_gate_reset();
    double t = 200000;
    int ok = 0;
    for (int i = 0; i < CUBE_OPEN_BURST + 5; i++, t += CUBE_OPEN_GAP_MS + 1) {
        cube_gate_activation(CUBE_ACT_KEY, t);
        if (cube_gate_open(t) == CUBE_GATE_OK) ok++;
    }
    CHECK(ok == CUBE_OPEN_BURST, "the burst cap holds");
    t = 200000 + CUBE_OPEN_WINDOW_MS + 1;
    cube_gate_activation(CUBE_ACT_KEY, t);
    CHECK(cube_gate_open(t) == CUBE_GATE_OK, "after the window, it opens again");

    /* snapshots: gap and burst */
    cube_gate_reset();
    CHECK(cube_gate_snapshot(1000) == CUBE_GATE_OK, "a snapshot");
    CHECK(cube_gate_snapshot(1050) == CUBE_GATE_RATE, "another 50 ms later is refused");
    int sn = 0;
    cube_gate_reset();
    t = 2000;
    for (int i = 0; i < 60; i++, t += CUBE_SNAP_GAP_MS + 1) if (cube_gate_snapshot(t) == CUBE_GATE_OK) sn++;
    CHECK(sn == CUBE_SNAP_BURST, "the snapshot burst cap holds (60 tries in 6 s)");
    CHECK(cube_gate_snapshot(NAN) == CUBE_GATE_RATE, "NaN now: no snapshot");

    /* words */
    CHECK(cube_gate_word(CUBE_GATE_OK)[0] == 0, "word ok");
    CHECK(cube_gate_word(CUBE_GATE_NO_ACTIVATION)[0] == 'n' && cube_gate_word(CUBE_GATE_RATE)[0] == 'r', "words");

    /* reset (lock, theme change) forgets the press */
    cube_gate_activation(CUBE_ACT_KEY, 900000);
    cube_gate_reset();
    CHECK(cube_gate_open(900001) == CUBE_GATE_NO_ACTIVATION, "reset forgets the press");

    printf("cube-gate-test: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
