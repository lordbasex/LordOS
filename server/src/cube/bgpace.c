/* bgpace.c — the live background's pace (bgpace.h). */
#include "bgpace.h"

#include <math.h>

double bgpace_rate(const BgPaceEnv *e) {
    if (!e || !e->wanted || e->off || e->cube_open || e->locked || !e->visible) return 0;
    double r = BGPACE_FPS;
    double idle = isfinite(e->idle_ms) && e->idle_ms > 0 ? e->idle_ms : 0;
    if (e->battery || idle >= BGPACE_IDLE_MS) r = BGPACE_FPS_SLOW;
    if (idle >= BGPACE_DEEP_IDLE_MS) r = BGPACE_FPS_IDLE;
    double hz = isfinite(e->refresh_hz) && e->refresh_hz >= 1 ? e->refresh_hz : 60;
    return r < hz ? r : hz;
}

int bgpace_due(const BgPaceEnv *e, double now, double last, int still_done, double *next_ms) {
    if (next_ms) *next_ms = -1;
    double r = bgpace_rate(e);
    if (r <= 0 || !isfinite(now)) return 0;
    if (e->reduce_motion) return !still_done;
    if (!isfinite(last) || last < 0 || now < last) return 1;
    double period = 1000.0 / r;
    if (now - last >= period - 0.5) return 1;
    if (next_ms) *next_ms = last + period;
    return 0;
}
