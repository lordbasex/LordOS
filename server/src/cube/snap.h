/* snap.h — the cube's other-desktop faces (agent S implements snap.c; docs/CUBE.md "Pixels of other desktops").
 * Interface owned by the engine (E): js_cube.c calls cube_snap_take / cube_snap_forget, view.c cube_snap_face,
 * main.c gives the host and calls cube_snap_lost.
 *
 * Rules S keeps: a snapshot is composed on the GPU (gpu_compose_to, gpuext.h) with every protected / secret-field /
 * handsDeny / person-only box filled with PAINT_PROTECT_FILL before it is kept (more boxes than it can track: nothing
 * kept, fail closed); marked gpu_tex_noread at once; budget 128 MB (64 MB on a Pi), at most 1920 px wide (1280),
 * LRU then lower resolution; all freed on lock, logout, theme change, session switch and GPU loss. No function here or
 * anywhere returns a snapshot's pixels. */
#ifndef LORD_CUBE_SNAP_H
#define LORD_CUBE_SNAP_H

#include "../canvas.h"
#include "../gpu/gpu.h"

/* One GPU display as main.c sees it: its GPU output, its physical size, and its view (logical → physical:
 * (logical - (x, y)) * k + (dx, dy), as ui.h PaintView). */
typedef struct { int gpu, W, H; float x, y, k, dx, dy; } CubeOutView;
typedef struct {
    int (*outputs)(CubeOutView *out, int max);          /* the GPU displays now */
    /* that display's composition into dst (scaled to dst), its fill boxes filled (gpu_compose_to with main.c's layer
     * drawing and no cursor); 0 ok */
    int (*compose)(int gpu, GpuTex *dst, const Rect *fill, int nfill);
} CubeSnapHost;
void cube_snap_host(const CubeSnapHost *h);

int     cube_snap_take(const char *id);     /* lord.cube.snapshot(id): 1 kept on at least one display */
void    cube_snap_forget(const char *id);   /* "*" every one */
void    cube_snap_lost(void);               /* the GL context died (gpu hook): every one forgotten, nothing deleted */
/* view.c: the face for (GPU output, desktop id), a no-readback texture with GL's bottom-up rows; NULL → miniature */
GpuTex *cube_snap_face(int gpu, const char *id);

#endif
