/* snap.h — the cube's pictures of desktops (docs/CUBE.md "Snapshots"; AGENTS.md "The cube").
 *
 * When the person leaves a desktop (lord.cube.snapshot(id), right before the switch) each GPU display's newest
 * composed frame is drawn once, smaller, into a GPU texture of its own, and that desktop's face on the cube shows it.
 *
 * Security (the reason this file exists apart):
 *   - Every protected node (wm.setProtected, a secret field, a password surface), every handsDeny node (never and
 *     person-only surfaces, a window lent to an agent included) and every protected machine picture is FILLED with the
 *     protected fill on the GPU before the texture is kept (gpu_snap_compose: draw, fill, then stored). Their boxes are the ones of the frame on
 *     screen (Node.prev_box, the last damage walk), widened by one pixel. More than CUBE_PROTECT_MAX of them, a display
 *     whose newest frame is not the one those boxes describe, a Linux menu, popup or fullscreen surface over the
 *     desktop, a direct scanout: nothing is kept (fail closed). The system band is not kept as content: nothing is
 *     kept while a system prompt shows, and the live band is drawn over the cube.
 *   - The texture is tagged no-readback (gpu.h gpu_tex_noread): gpu_tex_read, gpu_tex_read_rows, gpu_frost_image and
 *     gpu_draw_frosted refuse it, and a frame that drew it is never read back for the remote desktop. No lord.* call,
 *     broker verb, Hands path or capture names it: cube_snap_tex is for the prism pass alone (tests/cube_snap_sec.sh).
 *   - Nothing is kept while a guard holds (guard.h cube_guard_snap_ok: kill switch, capture, prompt, lock, agent).
 *   - Freed: lock, logout, user switch, theme change, GPU loss (cube_snap_free_all), a removed desktop (forget).
 *   - Inert: no memory is allocated and no texture made until an official theme that supports the cube calls
 *     lord.cube.snapshot.
 *
 * Budget (the rules agent E wrote, API unchanged): a snapshot is at most `max_w` pixels wide (1920, 1280 on a Raspberry
 * Pi; the display's aspect kept) and all of them together at most `budget` bytes (128 MB, 64 MB on a Pi; 4 bytes a
 * pixel). A new one evicts the least recently used others until it fits; one that can't fit alone is made at half the
 * size, then a quarter, and refused under 64 px. */
#ifndef LORD_CUBE_SNAP_H
#define LORD_CUBE_SNAP_H

#include "../canvas.h"
#include "../ui/ui.h"

#define CUBE_SNAP_MAX 64
#define CUBE_ID_MAX 64
#define CUBE_BUDGET_PC (128L << 20)
#define CUBE_BUDGET_PI (64L << 20)
#define CUBE_SNAP_W_PC 1920
#define CUBE_SNAP_W_PI 1280
#define CUBE_PROTECT_MAX 256            /* boxes filled in one snapshot; more: nothing is kept */
#define CUBE_SNAP_DISPLAYS 4            /* = OUT_MAX */

typedef struct {
    int used;
    int out;                    /* the GPU output it shows */
    char id[CUBE_ID_MAX + 1];   /* the desktop's id */
    int w, h;
    long bytes;
    unsigned long tick;         /* last use (LRU) */
    void *tex;                  /* the caller's texture (GpuTex), NULL until made */
} CubeSnap;

typedef void (*CubeSnapFree)(void *tex);

/* ---- the budget (no GL) ---- */
void cube_snap_config(long budget, int max_w);
void cube_snap_config_for(int pi);              /* the defaults above */
long cube_snap_budget(void);
int  cube_snap_id_ok(const char *id);           /* 1..64 of [A-Za-z0-9._:-] */
/* the size a snapshot of a W x H display gets (before the budget) */
void cube_snap_size(int W, int H, int *w, int *h);
/* room for one w x h snapshot of (out, id): the slot (the same one kept for (out, id) if its size is the same, its
 * texture then reused), with *w, *h perhaps made smaller; NULL when it can't be kept */
CubeSnap *cube_snap_reserve(int out, const char *id, int *w, int *h, CubeSnapFree fr);
CubeSnap *cube_snap_find(int out, const char *id);     /* NULL if none; counts as a use */
void cube_snap_drop(CubeSnap *s, CubeSnapFree fr);
void cube_snap_forget(const char *id, CubeSnapFree fr); /* "*" every one */
void cube_snap_forget_out(int out, CubeSnapFree fr);
long cube_snap_total(void);
int  cube_snap_count(void);

/* ---- what is filled (no GL; tests/cube_snap_test.c) ---- */
/* A node whose box is filled: protected, handsDeny (any level), or a protected machine picture (media_protected, may be
 * NULL in tests). */
int  cube_node_guarded(const Node *n, int (*media_protected)(int id));
/* The boxes (logical, as on screen in the last frame) of every guarded node, each the union of its whole subtree's
 * boxes (a child drawn outside its parent is covered too). Returns how many, or -1 when more than max (fail closed). */
int  cube_protect_boxes(const Node *root, int (*media_protected)(int id), Box *out, int max);

/* How a display maps the logical space (main.c's OutView / paint.c's PaintView): px = (logical - (x, y)) * k + (dx, dy),
 * a W x H physical frame. */
typedef struct { float x, y, k, dx, dy; int W, H; } CubeSnapView;
/* The boxes in a w x h snapshot of that display: outward-rounded, one physical pixel wider on each side, clipped;
 * empty ones dropped. Returns how many were written to out (at most n). */
int  cube_snap_map(const Box *in, int n, const CubeSnapView *v, int w, int h, Rect *out);

/* ---- taking them (lord-server) ---- */
typedef struct {
    int gpu_out;                /* gpu.c's output; -1 composed by the CPU (no snapshot) */
    CubeSnapView v;
    int settled;                /* its newest frame is the one the last damage walk describes (no pending damage, no
                                 * frame prepared and not yet shown, not a direct scanout) */
    int upright;                /* not rotated or mirrored */
    int cube_frame;             /* its newest frame is the cube's own (the cube open, or closed before a desktop frame
                                 * was shown on it): a picture of the cube, whose live face is drawn smaller and turned
                                 * where no box of the tree lies, so its protected pixels would not be filled */
} CubeSnapDisplay;

typedef struct {
    const Node *(*root)(void);
    int (*media_protected)(int id);             /* may be NULL */
    int (*layer1_busy)(void);                   /* a Linux menu, popup, drag icon or fullscreen surface is drawn over
                                                 * the desktop (wl.c): their pixels lie outside any node's box */
    int (*display)(int i, CubeSnapDisplay *d);  /* i in [0, CUBE_SNAP_DISPLAYS): 0 when that display is in use */
    /* draws the GPU output's newest frame into *dst (w x h), fills the rects, tags it no-readback: 0 ok
     * (gpu.h gpu_snap_compose; tests give their own) */
    int (*compose)(int gpu_out, void **dst, int w, int h, const Rect *fill, int nfill, unsigned fill_argb);
    void (*free_tex)(void *tex);                /* gpu_tex_free */
    unsigned (*generation)(void);               /* gpu_generation: a new GPU context frees every snapshot */
    double (*now)(void);                        /* ms, monotonic (the person's-press rule, guard.h) */
    int pi;                                     /* a Raspberry Pi: the smaller budget */
} CubeSnapHost;

void cube_snap_host(const CubeSnapHost *h);
/* lord.cube.snapshot(id): 1 when at least one display's picture was kept, 0 none (see the rules above). Only right
 * after the person's own press, a few per press (guard.h cube_guard_take_allowed): theme code, official or community,
 * can't make it draw and keep pictures on its own schedule. */
int  cube_snap_take(const char *id);
/* The texture of (out, id) for the prism pass alone (gpu/cube.c), or NULL. Never handed to anything else. */
void *cube_snap_tex(int out, const char *id);
void cube_snap_free_all(void);
/* Each main-loop pass (an integer compared): the GPU context changed (lost, restarted, the CPU path) → every snapshot
 * freed; their GL names died with the old context and gpu_tex_free frees only their memory. */
void cube_snap_poll(void);

#endif
