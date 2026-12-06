/* gpuext.h — what the cube (src/cube, docs/CUBE.md) needs of the GPU path beyond gpu.h: a display's composition
 * drawn into a texture, a frame drawn by a caller instead of the normal composition, and textures that can never be
 * read back. Only the cube uses these. */
#ifndef LORD_GPUEXT_H
#define LORD_GPUEXT_H

#include "gpu.h"

/* called inside gpu_shutdown (before the compositor's own hook): the cube forgets its textures and snapshots */
void     gpu_set_cube_lost(void (*lost)(void));
/* *dst made or kept as an RGBA render target of w × h in this context (a stale one remade). NULL without a GPU. */
GpuTex  *gpu_target(GpuTex **dst, int w, int h);
/* The live background's picture (cube/view.c cube_view_background, media/cubebg.c): made or kept like gpu_target, and
 * marked scene-only: gpu_target, gpu_compose_to and the snapshots refuse it, so no desktop is ever drawn into it and it
 * may be read back (screenshots, frosted glass). NULL for a texture of any other kind (*dst a face, a snapshot…). */
GpuTex  *gpu_scene_target(GpuTex **dst, int w, int h);
int      gpu_tex_scene_only_is(const GpuTex *t);       /* scene-only and not no-readback */
/* From now on gpu_tex_read and gpu_tex_read_rows refuse t (sticky; the cube's faces and snapshots hold other desktops'
 * pixels, docs/CUBE.md "Pixels of other desktops"). No call returns its pixels in any other way. */
void     gpu_tex_noread(GpuTex *t);
int      gpu_tex_noread_is(const GpuTex *t);
/* the GL name of a live texture and how to sample it; 0 for a stale one or without a GPU (src/cube/view.c only) */
unsigned gpu_tex_gl(const GpuTex *t, int *external, int *swap, int *opaque);
int      gpu_tex_height(const GpuTex *t);
int      gpu_out_size(int out, int *W, int *H);       /* 0 ok */
int      gpu_lowend(void);                            /* a Raspberry Pi's V3D / VC4 or another small GPU */
/* Display out's composition as gpu_frame draws it (draw_layer(0), the UI texture as last uploaded, draw_layer(1))
 * into dst, scaled to dst's size, then each of fill[0..nfill) (that display's physical px) filled with fill_argb,
 * opaque. dst's rows are bottom-up (GL's). The caller's draw_layer must leave out the cursor. 0 ok, -1 failed. */
int      gpu_compose_to(GpuTex *dst, int out, void (*draw_layer)(int layer), const Rect *fill, int nfill, uint32_t fill_argb);
/* A frame of display out drawn by draw() instead of the composition: the UI rectangles dmg[0..n) are uploaded to its
 * UI texture first (so a later gpu_compose_to has them), then draw(ctx, out, W, H) draws into the back buffer
 * (the framebuffer bound on entry, which draw() treats as the screen; viewport W × H, blending premultiplied), then the swap and the page flip as gpu_frame_ex. -1 failed
 * (the caller goes on by CPU as after gpu_frame_ex). */
int      gpu_frame_custom(int out, const Canvas *scene, const Rect *dmg, int n, void (*draw)(void *ctx, int out, int W, int H),
                          void *ctx);
/* the GL context made current (on some display's surface) for work between frames: compiling the cube's programs and
 * uploading its models before it opens (cube/view.c cube_view_prepare). 1 current, 0 no GPU. */
int      gpu_make_current(void);
/* tests only (build/cube-render-test): draw() into a W × H target of gpu_init_offscreen's context and read back
 * (refused in any context that has a display, so never in lord-server). */
int      gpu_offscreen_draw(int W, int H, void (*draw)(void *ctx, int out, int W, int H), void *ctx, uint32_t *px);

#endif
