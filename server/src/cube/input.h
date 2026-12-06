/* input.h — the cube's state machine and input (docs/CUBE.md), with no GL and no lord-server state: guard.c (agent S)
 * gives it the environment (CubeEnv) each tick, main.c the person's input, js_cube.c opens and closes it, view.c draws
 * what it says.
 * build/cube-test drives it alone.
 *
 * Security (AGENTS.md, "The cube"): while open it takes every key and pointer event (the caller hands them here and
 * nowhere else); Esc always closes; an AI agent's or the remote desktop's input closes it (cube_core_foreign_input);
 * a system prompt, the lock, a capture starting, the GPU going away or a display change close it at the next tick;
 * it does not open while any of those holds; 60 s without input close it; LORD_CUBE=0 / lordos.cube=0 keep it off;
 * frames slower than 1.2 x the refresh step the quality down and, at the lowest, turn it off for the session. */
#ifndef LORD_CUBE_INPUT_H
#define LORD_CUBE_INPUT_H

#include <stdint.h>
#include "physics.h"
#include "prism.h"

/* why it can't open now (lord.cube.available().why) */
enum { CUBE_WHY_OK, CUBE_WHY_OFF, CUBE_WHY_CPU, CUBE_WHY_SOFTWARE, CUBE_WHY_CAPTURE, CUBE_WHY_SLOW, CUBE_WHY_DISPLAY,
       CUBE_WHY_PROMPT, CUBE_WHY_LOCKED, CUBE_WHY_AGENT, CUBE_WHY_N };
/* why it closed (__lordCube('closed').why) */
enum { CUBE_C_SELECT, CUBE_C_ESC, CUBE_C_API, CUBE_C_AGENT, CUBE_C_PROMPT, CUBE_C_LOCK, CUBE_C_CAPTURE, CUBE_C_SLOW,
       CUBE_C_GPU, CUBE_C_DISPLAY, CUBE_C_WATCHDOG, CUBE_C_OFF, CUBE_C_N };
enum { CUBE_M_ROTATE, CUBE_M_SWITCH };
enum { CUBE_Q_LOW, CUBE_Q_MEDIUM, CUBE_Q_HIGH, CUBE_Q_AUTO };
enum { CUBE_E_OK = 0, CUBE_E_ARGS = -1, CUBE_E_BUSY = -2, CUBE_E_UNAVAILABLE = -3, CUBE_E_ACTIVATION = -4, CUBE_E_RATE = -5 };

#define CUBE_MINI_MAX 32
#define CUBE_ID_MAX 64
#define CUBE_WATCHDOG_MS 60000.0
#define CUBE_SLOW_WINDOW 30
/* Opening needs the person's own fresh cube shortcut or trigger press (cube_core_activation; trigger.h): one open per activation, within this many ms. And no more than CUBE_RATE_N opens per CUBE_RATE_MS, at least
 * CUBE_RATE_GAP_MS apart (a theme can't flash the cube). */
#define CUBE_ACTIVATION_MS 1000.0
#define CUBE_RATE_GAP_MS 400.0
#define CUBE_RATE_N 12
#define CUBE_RATE_MS 60000.0

const char *cube_why_word(int why);
const char *cube_close_word(int c);

/* What lord-server says of itself each tick: filled by cube_guard_env() (guard.h, agent S, which may define the same
 * struct: both are guarded by LORD_CUBE_ENV_DEFINED and must stay field for field the same). */
#ifndef LORD_CUBE_ENV_DEFINED
#define LORD_CUBE_ENV_DEFINED
typedef struct {
    int killed;         /* LORD_CUBE=0 or lordos.cube=0 on the kernel command line */
    int gpu;            /* a display composes on the GPU */
    int software;       /* that GPU is a software renderer (LORD_GPU=1 with llvmpipe) */
    int capture;        /* a capture runs: recording, remote desktop viewer, screen share, cast, ScreenCast */
    int prompt;         /* a system prompt or Screenshots' selection shows (paint_safety_prompt) */
    int locked;         /* the lock screen or the greeter */
    int agent;          /* an AI agent's input is being delivered now (hands_injecting) */
    int display_ok;     /* the display layout is one the cube draws (no rotated or mirrored display) */
} CubeEnv;
#endif

typedef struct { float x, y, w, h; } CubeRect;
typedef struct {
    char id[CUBE_ID_MAX + 1];
    int has_mini;
    int nframes;
    CubeRect frames[CUBE_MINI_MAX];     /* fractions of the display, 0..1 */
    uint32_t accent;                    /* 0xRRGGBB */
} CubeFace;

typedef struct {
    int mode, n, current, to, rtl;
    CubeFace faces[CUBE_FACES_MAX];
} CubeOpenReq;

typedef struct {
    int quality;        /* CUBE_Q_*, AUTO by default */
    float glass;        /* 0.5..1 */
    int fish;           /* 0..60 */
    int reduce;         /* reduced motion */
} CubeConfig;

/* What gpu/cube.c reads to draw (cube_core) */
typedef struct {
    int open, mode, n, current, rtl, front;
    CubeFace faces[CUBE_FACES_MAX];
    CubePrism pr;
    CubePhys ph;
    CubeConfig cfg;
    int quality;                        /* the level drawn now (CUBE_Q_LOW..HIGH) */
    double opened_ms, last_ms, time_s;  /* time_s: seconds since it opened */
    float dt;
    float aspect;                       /* the prism's display aspect */
} CubeState;

typedef void (*CubeEmit)(const char *type, const char *json);
typedef void (*CubeClosed)(int why);

/* emit: the __lordCube events (js_cube.c); closed: after every close (main.c: full repaint, input back) */
void cube_core_init(CubeEmit emit, CubeClosed closed);
void cube_core_lowend(int lowend);         /* start AUTO at medium (an iGPU, a Pi) */
int  cube_id_ok(const char *id);           /* a desktop id: 1..64 of [A-Za-z0-9._:-] */
const CubeState *cube_core(void);
int  cube_core_is_open(void);
int  cube_core_available(const CubeEnv *e);                    /* CUBE_WHY_* */
/* the person pressed the cube's shortcut or a cube trigger on this computer (trigger.h; main.c on_input / tp_button) */
enum { CUBE_ACT_ROTATE = 1, CUBE_ACT_SWITCH = 2 };
void cube_core_activation(double now_ms, int kind);     /* kind: what it may open (trigger.h decides) */
/* aspect: the main display's w/h (the prism's shape). Needs an unused activation of the last CUBE_ACTIVATION_MS
 * (rotate mode: a ROTATE one; switch mode: either)
 * (consumed by any attempt that gets that far) and the rate limit; CUBE_E_ACTIVATION / CUBE_E_RATE otherwise. */
int  cube_core_open(const CubeOpenReq *r, const CubeEnv *e, float aspect, double now_ms);
void cube_core_close(int why);                                  /* no-op when closed */
/* clamps; 0. A quality asked while open never raises the level drawn: the steps down and the "slow" off are the
 * engine's and nothing undoes them (no call resets them; a theme can't). */
int  cube_core_config(const CubeConfig *c);
/* each frame or loop pass: guards, the watchdog, physics, the face events, switch mode's end. 1 while open. */
int  cube_core_tick(const CubeEnv *e, double now_ms);
/* the time between two shown frames of the cube and the display's refresh period (ms): steps quality down */
void cube_core_frame_time(double interval_ms, double period_ms);
void cube_core_turn_off(void);                                  /* a GL error: off for the session, closes */

/* Input while open; each returns 1 when it took the event (always, while open), 0 when closed. */
int  cube_core_key(int code, int value, double now_ms);
/* x, y: the pointer on the display w x h where the cube is drawn (physical px) */
int  cube_core_button(int button, int down, float x, float y, int w, int h, double now_ms);
int  cube_core_motion(float dx, float dy, int w, int h, double now_ms);
int  cube_core_wheel(float steps, double now_ms);
/* a touchpad swipe (phase: 0 begin, 1 update, 2 end); dx in px of a w-px-wide display */
int  cube_core_swipe(int phase, float dx, float dy, int w, int h, double now_ms);
/* an AI agent's or the remote desktop's input: closes it (CUBE_C_AGENT); 1 when it was open (the event is dropped) */
int  cube_core_foreign_input(void);

/* The camera for a display of aspect `aspect`: view, projection, view*projection, eye */
void cube_core_camera(float aspect, float view[16], float proj[16], float vp[16], float eye[3]);

#endif
