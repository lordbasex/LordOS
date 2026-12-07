/* input.h — the cube's state machine and input (docs/CUBE.md), with no GL and no lord-server state: guard.c (agent S)
 * gives it the environment (CubeEnv) each tick, main.c the person's input, js_cube.c opens and closes it, view.c draws
 * what it says.
 * build/cube-test drives it alone.
 *
 * Security (AGENTS.md, "The cube"): while open it takes every key and pointer event (the caller hands them here and
 * nowhere else); Esc always closes; an AI agent's or the remote desktop's input closes it (cube_core_foreign_input);
 * a system prompt, the lock, a capture starting, the GPU going away or a display change close it at the next tick;
 * it does not open while any of those holds; 60 s without input close it; LORD_CUBE=0 / lordos.cube=0 keep it off;
 * frames slower than 1.2 x the refresh step the quality down and, still slow at the lowest, close it and keep it closed
 * for a cooldown (CUBE_SLOW_COOL_MS, longer each time); the CUBE_SLOW_STRIKES-th time it is off for the session. The
 * first frames after it opens or steps down, and any frame that compiled, built or loaded something, are warm-up and
 * never counted. */
#ifndef LORD_CUBE_INPUT_H
#define LORD_CUBE_INPUT_H

#include <stdint.h>
#include "physics.h"
#include "prism.h"

/* why it can't open now (lord.cube.available().why) */
enum { CUBE_WHY_OK, CUBE_WHY_OFF, CUBE_WHY_CPU, CUBE_WHY_SOFTWARE, CUBE_WHY_CAPTURE, CUBE_WHY_SLOW, CUBE_WHY_DISPLAY,
       CUBE_WHY_PROMPT, CUBE_WHY_LOCKED, CUBE_WHY_AGENT, CUBE_WHY_COOLDOWN, CUBE_WHY_N };
/* why it closed (__lordCube('closed').why) */
enum { CUBE_C_SELECT, CUBE_C_ESC, CUBE_C_API, CUBE_C_AGENT, CUBE_C_PROMPT, CUBE_C_LOCK, CUBE_C_CAPTURE, CUBE_C_SLOW,
       CUBE_C_GPU, CUBE_C_DISPLAY, CUBE_C_WATCHDOG, CUBE_C_OFF, CUBE_C_N };
enum { CUBE_M_ROTATE, CUBE_M_SWITCH };
enum { CUBE_Q_LOW, CUBE_Q_MEDIUM, CUBE_Q_HIGH, CUBE_Q_AUTO };
enum { CUBE_E_OK = 0, CUBE_E_ARGS = -1, CUBE_E_BUSY = -2, CUBE_E_UNAVAILABLE = -3 };

#define CUBE_MINI_MAX 32
#define CUBE_ID_MAX 64
#define CUBE_WATCHDOG_MS 60000.0
#define CUBE_SLOW_WINDOW 30
#define CUBE_WARM_FRAMES 10             /* frames not counted after it opens or steps down */
#define CUBE_SLOW_COOL_MS 30000.0       /* closed for slow frames: offered again after this, x4 the second time */
#define CUBE_SLOW_STRIKES 3             /* the third close for slow frames in a session: off until the session ends */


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
/* One display's own miniature of a face (sdk/cube.js: the desktop's windows that are on that display, as fractions of
 * it; keyed by connector in JavaScript, by output index here: js_cube.c resolves it) */
#define CUBE_MINI_OUTS 4                /* = OUT_MAX (outputs.h; view.c checks) */
typedef struct {
    int out;                            /* the display's index in lord-server, 0..CUBE_MINI_OUTS-1 */
    int nframes;
    CubeRect frames[CUBE_MINI_MAX];
} CubeMiniOut;
typedef struct {
    char id[CUBE_ID_MAX + 1];
    int has_mini;
    int nframes;
    CubeRect frames[CUBE_MINI_MAX];     /* fractions of the display, 0..1: any display without its own below */
    uint32_t accent;                    /* 0xRRGGBB */
    int nouts;
    CubeMiniOut outs[CUBE_MINI_OUTS];   /* per display (each out at most once) */
} CubeFace;
/* the frames display `out` draws for face f's miniature: its own when the SDK sent them, else the shared ones */
int cube_face_frames(const CubeFace *f, int out, const CubeRect **frames);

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
/* The person's click inside the cube that is not on the front face (cube_core_button: only this computer's own
 * pointer reaches it; an agent's, the remote desktop's or a test hook's input closes the cube first). The ray is in
 * the prism's own coordinates (the interior scene's: scene.h). CUBE_CLICK_WATER: it meets the water surface (the top
 * cap) before any glass, o/d the ray; CUBE_CLICK_GLASS: it meets a face that is not the front one, p the point.
 * main.c hands them to the aquarium (aquarium_feed_ray, aquarium_tap). NULL: nothing. */
enum { CUBE_CLICK_WATER = 1, CUBE_CLICK_GLASS = 2 };
typedef void (*CubeClick)(int kind, const float o[3], const float d[3], const float p[3]);
void cube_core_on_click(CubeClick fn);
/* (tests) the click a display point (x, y) of a w x h display would be: CUBE_CLICK_*, 0 for nothing or the front face */
int  cube_core_click_kind(float x, float y, int w, int h, float o[3], float d[3], float p[3]);
void cube_core_lowend(int lowend);         /* start AUTO at medium (an iGPU, a Pi) */
int  cube_core_start_quality(void);        /* the level the next open starts at (CUBE_Q_LOW..HIGH): what to prepare first */
int  cube_id_ok(const char *id);           /* a desktop id: 1..64 of [A-Za-z0-9._:-] */
const CubeState *cube_core(void);
int  cube_core_is_open(void);
int  cube_core_available(const CubeEnv *e);                    /* CUBE_WHY_* */
/* aspect: the main display's w/h (the prism's shape). The person's activation and the rate limit are gate.c's,
 * asked by js_cube.c before this. */
int  cube_core_open(const CubeOpenReq *r, const CubeEnv *e, float aspect, double now_ms);
void cube_core_close(int why);                                  /* no-op when closed */
/* clamps; 0. A quality asked while open never raises the level drawn: the steps down and the "slow" off are the
 * engine's and nothing undoes them (no call resets them; a theme can't). */
int  cube_core_config(const CubeConfig *c);
/* each frame or loop pass: guards, the watchdog, physics, the face events, switch mode's end. 1 while open. */
int  cube_core_tick(const CubeEnv *e, double now_ms);
/* the time between two shown frames of the cube and the display's refresh period (ms): steps quality down */
void cube_core_frame_time(double interval_ms, double period_ms);
/* Where one frame interval went (ms, summed over the displays drawn in it): logged with the step when the guard trips,
 * so a slow cube says whether its own drawing or the rest of the compositor took the time. */
typedef struct {
    float paint;        /* the UI painted on the CPU (paint_out) */
    float layout;       /* layout and the JS frame callbacks (paint_ui) */
    float cube;         /* the cube's GL pass on the CPU, faces and aquarium (cube_view_draw) */
    float upload;       /* UI pixels sent to the GPU */
    float swap;         /* eglSwapBuffers and the page flip's submission */
    int outs;           /* displays drawn */
} CubeFramePhases;
void cube_core_frame_phases(double interval_ms, double period_ms, const CubeFramePhases *ph);
/* One-off work in this frame (programs compiled, the tank built, models loaded, targets made): the next intervals are
 * warm-up, not counted against the quality. */
void cube_core_warming(void);
/* (tests) the clock the slow cooldown is read with (ms, monotonic); NULL: CLOCK_MONOTONIC */
void cube_core_clock(double (*now_ms)(void));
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
