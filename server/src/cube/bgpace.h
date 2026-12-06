/* bgpace.h — when the cube's live background draws a new picture, and how often (docs/CUBE.md "The live background").
 * Pure: no GL, no clock of its own; bgpace.c, driven by main.c and tested alone by build/cube-test.
 *
 * The rules (maintainer, 2026-12-06: "Cube has no wallpaper; the desktop's background is the aquarium"):
 *   - nothing at all while the cube is off for the session (kill switch, no GPU or a software renderer, too slow), while
 *     the cube itself shows, on the lock screen or the greeter, while a display is off, or when no part of the
 *     background shows (a maximized or full-screen window over it: the caller says what is seen);
 *   - Reduce motion: one picture, then still;
 *   - at most BGPACE_FPS pictures a second and never faster than the display refreshes; BGPACE_FPS_SLOW on battery or
 *     after BGPACE_IDLE_MS without the person's input; BGPACE_FPS_IDLE after BGPACE_DEEP_IDLE_MS. */
#ifndef LORD_CUBE_BGPACE_H
#define LORD_CUBE_BGPACE_H

#define BGPACE_FPS          24
#define BGPACE_FPS_SLOW     12
#define BGPACE_FPS_IDLE     5
#define BGPACE_IDLE_MS      60000.0
#define BGPACE_DEEP_IDLE_MS 300000.0

typedef struct {
    int wanted;         /* a style that takes the aquarium as its background is running (lord.cube.background) */
    int off;            /* the cube can't show this session: kill switch, CPU path, software renderer, too slow */
    int cube_open;      /* the cube shows (it draws the whole screen) */
    int locked;         /* the lock screen or the greeter */
    int visible;        /* some part of the background shows on some display */
    int battery;        /* on battery */
    int reduce_motion;
    double idle_ms;     /* since the person's last input */
    double refresh_hz;  /* the fastest display's refresh (0: unknown, 60) */
} BgPaceEnv;

/* pictures a second now: 0 none (paused), else the rate */
double bgpace_rate(const BgPaceEnv *e);
/* is a new picture due at now (ms)? last: when the last one was drawn (-1: never), still_done: the one picture Reduce
 * motion allows was drawn. *next_ms: when to look again (-1: nothing to wait for). */
int bgpace_due(const BgPaceEnv *e, double now, double last, int still_done, double *next_ms);

#endif
