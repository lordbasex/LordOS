/* view.h — the cube's GL pass (docs/CUBE.md): one display's frame while the cube is open, drawn by
 * gpu_frame_custom (gpuext.h) instead of the normal composition. */
#ifndef LORD_CUBE_VIEW_H
#define LORD_CUBE_VIEW_H

#include "../gpu/gpu.h"

/* What main.c hands view.c for one display's frame */
typedef struct {
    void (*layer)(int layer);   /* main.c's app windows (0) and menus (1), without the cursor */
    GpuTex *band;               /* the safety band painted alone (privacy pill, Hands banner…) into a texture of the
                                 * display's size, transparent elsewhere; or NULL */
    float band_x, band_y, band_w, band_h;   /* the part of it to draw, at the same place (physical px) */
} CubeFrame;

/* gpu_frame_custom's draw: ctx is a CubeFrame. The live face (the desktop shown now) is composed again each frame;
 * the others are snapshots (snap.h) or miniatures. Any GL error turns the cube off (cube_core_turn_off). */
void cube_view_draw(void *ctx, int out, int W, int H);
void cube_view_closed(void);    /* the cube closed: its big textures freed (context current or not) */
void cube_view_lost(void);      /* the context died: everything forgotten (GL names already gone) */
/* Between frames: the cube's programs, then the interior's (scene.h prepare: its programs and models), a little at a
 * time until deadline_ms (monotonic). main.c calls it from the time a style that supports the cube asks for it
 * (lord.cube.available / config / open) until it returns 0, so the first open draws at once. 1 more to do. */
int cube_view_prepare(double deadline_ms);
/* The live background (a style that lists "cube" and takes the aquarium as its desktop's background; docs/CUBE.md
 * "The live background"): the cube's own tank seen from just in front of its front glass, drawn into *dst (made or
 * kept at W x H x scale, at most 1920 px wide) on the GPU. Never while the cube shows. 0 drawn, -1 not (no GPU, no
 * programs yet, a GL error). */
typedef struct {
    float main_aspect;          /* the main display's width / height: the prism the cube uses (the same tank) */
    int nfaces;                 /* the cube's face count (3..9; anything else: 4) */
    int quality;                /* CUBE_SQ_*: the cube's start level, so opening it finds the same tank */
    int fish, reduce_motion;
    float scale;                /* the picture's size against the display's (0.25..1) */
    double time_s;              /* a monotonic clock in seconds (the fish move by its steps, at most 50 ms at a time) */
    float dt;
} CubeBgParams;
int  cube_view_background(int out, GpuTex **dst, int W, int H, const CubeBgParams *p);
void cube_view_background_free(void);      /* its framebuffers (the textures are the caller's) */
/* the last frame's GL time in ms as measured on the CPU side around the draw (for the logs) */
double cube_view_last_ms(void);

#endif
