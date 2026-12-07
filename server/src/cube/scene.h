/* scene.h — the interior scene hook (docs/CUBE.md): the one scene drawn inside the prism, between its back and front
 * faces (the aquarium, agent A: src/cube/aquarium*.c). The engine (view.c) owns the context, the frame, the prism,
 * the scene framebuffer, input and timing; the scene only draws the volume inside. Contract: /var/tmp/lordos-cube/api.md
 * section 1 (and docs/CUBE.md once merged). */
#ifndef LORD_CUBE_SCENE_H
#define LORD_CUBE_SCENE_H

#include "prism.h"

enum { CUBE_SQ_LOW = 0, CUBE_SQ_MEDIUM = 1, CUBE_SQ_HIGH = 2 };

typedef struct {
    /* column-major 4x4 (GL convention: P * V * world). Right-handed, Y up. The prism's yaw and pitch are already in
     * `view` (the world turns with the prism, so fish stay inside it). */
    float view[16], proj[16], viewproj[16];
    float eye[3];               /* the camera in world units (after the prism's rotation is undone) */
    int   nfaces;
    float apothem, circumradius, half_h;    /* the interior: the n-gon of that apothem, y in [-half_h, half_h] */
    float yaw, pitch;
    double time;                /* seconds since the cube opened */
    float dt;                   /* seconds since the last frame, 0..0.1 */
    int   quality;              /* CUBE_SQ_* */
    int   vw, vh;               /* the scene framebuffer's size */
    int   reduce_motion;
    int   fish;                 /* 0..60 */
    int   out;                  /* the GPU output (each display draws its own prism) */
} CubeSceneCtx;

typedef struct {
    const char *name;
    int  (*init)(void);                         /* once per GL context, lazily at the first open; -1: no interior */
    void (*draw)(const CubeSceneCtx *c);        /* GL state on entry and exit: api.md section 1 */
    void (*lost)(void);                         /* the context died: forget GL names, delete nothing */
    void (*close)(void);                        /* may be NULL */
    /* may be NULL: 1 when the last draw did one-off work (compiled, built the tank, loaded or uploaded models), so the
     * cube's quality guard doesn't count that frame (input.h cube_core_warming) */
    int  (*warming)(void);
    /* may be NULL: between frames, before the cube opens (or while it shows, for what is still missing), with the
     * context current and init done: compile programs and read models a little at a time, starting with `quality`
     * (CUBE_SQ_*), for `fish` fish, until deadline_ms (monotonic). 1 more to do, 0 done, -1 nothing will come. Once
     * called, draw never loads or compiles synchronously again: what is not ready yet is left out of the frame and
     * comes in a later one (cube VM QA, 2026-12-06: the first open stopped the screen for 3.4 s). */
    int  (*prepare)(int quality, int fish, double deadline_ms);
} CubeScene;

void cube_scene_set(const CubeScene *s);        /* NULL: no interior */

#endif
