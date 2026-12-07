/* stoporigin.h — the Hands origin (hands/hands.h HANDS_ORIGIN_*) that the shell's recovery after a task the watchdog
 * stopped runs as (ui/js.c on_interrupt, after_stop).
 *
 * The recovery (runtime/index.js __lordStopped) puts React and its scheduler back in order and schedules again whatever
 * work was queued: a render, timers, effects. Some of it may have come from an AI agent's input. Run as the shell's own,
 * it would launder that work: an agent's update would render and run its effects with the shell's trust, and a
 * person-only or shell-only native (hands.c hands_origin_refused) would let it through. So the recovery runs as the most
 * refused of the stopped run's origin and HANDS_ORIGIN_OTHER: never the shell's (OTHER is refused while the agent owns
 * the input, like any callback nobody classified), and the agent's when the stopped run was the agent's. Timers and
 * frames it sets keep that origin (the prelude's lord.__origin). Pure: tests/hands_test.c, tests/timer_order_test.c. */
#ifndef LORD_STOPORIGIN_H
#define LORD_STOPORIGIN_H

#include "../hands/hands.h"

/* At the stop: the most refused of what was noted before (an earlier stop not yet recovered), the run's origin, the
 * worst a callback of the main loop's call ran as (hot_worst, while inside __lordTick or __lordFrame), and the agent's
 * while its input is delivered. */
static inline int stop_origin_note(int noted, int run_origin, int hot_call, int hot_worst, int delivering) {
    int o = noted;
    if (run_origin > o) o = run_origin;
    if (hot_call && hot_worst > o) o = hot_worst;
    if (delivering) o = HANDS_ORIGIN_AGENT;
    if (o < HANDS_ORIGIN_SHELL || o > HANDS_ORIGIN_AGENT) o = HANDS_ORIGIN_AGENT;     /* never anything but the three */
    return o;
}

/* The recovery's origin: never the shell's */
static inline int stop_origin_recovery(int noted) {
    return noted > HANDS_ORIGIN_OTHER ? noted : HANDS_ORIGIN_OTHER;
}

#endif
