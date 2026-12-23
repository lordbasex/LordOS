/* gpu.h — GPU composition (Mesa's GBM + EGL + GLES2) and direct scanout (see gpu.c and
 * docs/GPU.md). If there is no usable GPU, gpu_init fails and lord-server keeps going by CPU as always. */
#ifndef LORD_GPU_H
#define LORD_GPU_H

#include <stdint.h>
#include <sys/types.h>
#include "../canvas.h"
#include "../kms.h"

typedef struct GpuTex GpuTex;

/* An app's dmabuf buffer (up to 4 planes). */
typedef struct {
    int width, height, nplanes;
    uint32_t fourcc;
    uint64_t modifier;                  /* DRM_FORMAT_MOD_INVALID = implicit */
    int fd[4];
    uint32_t offset[4], stride[4];
} GpuDmabuf;

typedef struct { uint32_t fourcc; uint64_t modifier; } GpuFormat;

int  gpu_init(Kms *k);                  /* 0 if it is active; LORD_GPU=0 turns it off */
int  gpu_active(void);
void gpu_shutdown(void);
const char *gpu_renderer(void);         /* "llvmpipe (LLVM …)", "AMD Radeon …" */

/* What System Information shows of the GPU path (docs/BENCHMARK.md, "The GPU as separate layers").
 * why: the last gpu_init's outcome, a fixed code: "on", "not-built" (built without Mesa), "env-off"
 * (LORD_GPU=0), "no-3d", "no-gbm", "no-egl", "no-config", "no-context", "software" (llvmpipe and
 * the like), "shaders", or "" (never tried). The rest is the live context's, "" or 0 without one
 * (the renderer also names the software one that was turned down);
 * scanouts counts the frames shown directly since lord-server started; driver: the kernel driver of the card the
 * last gpu_init tried ("nvidia", "amdgpu", "i915"...; "" before any). */
typedef struct {
    const char *why, *renderer, *render_node, *driver;
    int dmabuf;
    unsigned long scanouts;
} GpuInfo;
void gpu_info(GpuInfo *i);

/* Formats/modifiers that can be imported (linux-dmabuf) and the DRM device. */
int  gpu_formats(GpuFormat *out, int max);
int  gpu_device(dev_t *dev);

/* Textures: from premultiplied ARGB pixels (shm) or from a dmabuf (EGLImage). */
GpuTex *gpu_tex_pixels(GpuTex *t, const uint32_t *px, int w, int h, int opaque);
/* Only the rect r of px changed: uploaded alone into the live texture of the same size (else all of px, as above). */
GpuTex *gpu_tex_pixels_rect(GpuTex *t, const uint32_t *px, int w, int h, int opaque, Rect r);
GpuTex *gpu_tex_dmabuf(const GpuDmabuf *d);
/* Drawn opaque (its 4th byte is never alpha) or not; a dmabuf's import decides it from its fourcc, which a machine's
 * scanout (an A format whose 4th byte means nothing, vm/vmpixel.h) overrides */
void    gpu_tex_set_opaque(GpuTex *t, int opaque);
void    gpu_tex_free(GpuTex *t);
int     gpu_tex_width(const GpuTex *t);       /* 0 for NULL */

/* NV12 video frames (docs/MEDIA.md, "Video frames"): the Y plane in one texture (w × h, one byte a texel) and the
 * interleaved U, V plane in another (w/2 × h/2, two bytes), uploaded from lord-media's ring; gpu_yuv_convert draws them
 * into an RGBA texture (opaque) with the video's matrix (nv12.h), which is then drawn like any picture (gpu_draw). One
 * conversion a frame, however many displays show it. Planes: stride bytes a row (≥ w), w and h even. NULL without a GPU
 * or on a GL error; a stale one (another context) is freed and made again. */
typedef struct GpuYuv GpuYuv;
GpuYuv *gpu_yuv_upload(GpuYuv *t, const uint8_t *y, int ystride, const uint8_t *uv, int uvstride, int w, int h);
/* src into *dst (made, or remade at src's size, as needed): 0 ok, -1 failed (*dst is then left as it was) */
int     gpu_yuv_convert(const GpuYuv *src, GpuTex **dst, int matrix, int full);
/* the same, drawn smaller (w × h, at most src's): a zero-copy frame larger than its box, filtered by the GPU (2:1 is a
 * 2 × 2 average) */
int     gpu_yuv_convert_to(const GpuYuv *src, GpuTex **dst, int w, int h, int matrix, int full);
int     gpu_yuv_current(const GpuYuv *t);
long    gpu_yuv_bytes(const GpuYuv *t);     /* what its planes hold in GPU memory (w × h × 1.5) */
void    gpu_yuv_free(GpuYuv *t);
/* Zero-copy (docs/MOVING-WALLPAPERS.md): lord-media's VA-API surface as two dmabuf planes (R8 and GR88, or R16 and
 * GR1616 for 10 bits), already checked by the caller (mp_dma_check); imported as external textures, freed with it.
 * gpu_dmabuf_plane_ok: that plane format and modifier are ones this driver imports (eglQueryDmaBufModifiersEXT). */
GpuYuv *gpu_yuv_import(const GpuDmabuf *y, const GpuDmabuf *uv);
int     gpu_dmabuf_plane_ok(uint32_t fourcc, uint64_t modifier);
/* The loop cache's frames: a source's planes copied on the GPU into textures of its own, packed (RGBA8 texels holding
 * four Y or two U, V pairs: 1.5 bytes a pixel), with no read back; drawn back to RGBA by gpu_pack_convert. NULL when it
 * can't (no highp in fragment shaders, out of memory). gpu_pack_ready: the programs exist on this GPU. */
typedef struct GpuPack GpuPack;
GpuPack *gpu_yuv_pack(const GpuYuv *src);
int      gpu_pack_convert(const GpuPack *k, GpuTex **dst, int matrix, int full);
int      gpu_pack_current(const GpuPack *k);
long     gpu_pack_bytes(const GpuPack *k);
void     gpu_pack_free(GpuPack *k);
int      gpu_pack_ready(void);
/* tests and benchmarks only: a surfaceless context on a render node (never lord-server's) */
int      gpu_init_offscreen(int render_fd);
void     gpu_offscreen_finish(void);

/* GPU context lifetime. Each gpu_init that succeeds starts a new context ("generation"); a
 * texture made in an earlier one is stale: its GL name and EGLImage died with that context, so it
 * must never be drawn and gpu_tex_free only frees its memory. The session leaving and coming back
 * to the monitor, a remote viewer, a display change or a failed frame all re-create the context. */
int      gpu_tex_current(const GpuTex *t);  /* 1 if t belongs to the live context */
unsigned gpu_generation(void);              /* 0 while there is no GPU */
/* Hooks for the compositor: lost() runs inside gpu_shutdown with the old context still current
 * (last chance to read textures back or free them); changed() runs once the switch is done, after
 * a successful gpu_init and after gpu_shutdown (to re-import buffers and re-send dmabuf feedback). */
void gpu_set_hooks(void (*lost)(void), void (*changed)(void));
/* Reads a texture back as premultiplied ARGB pixels (t->w × t->h, rows top to bottom), for the
 * last good frame of a dmabuf window when the GPU goes away. 0 on success. */
int  gpu_tex_read(const GpuTex *t, uint32_t *px, int w, int h);
/* Rows [y, y + h) of a texture into px, the texture's own size (t->w × t->h, rows top to bottom), as the B, G, R, X
 * bytes of x8r8g8b8 (alpha 255), through a framebuffer kept between calls; flip: the texture's first row is the
 * picture's bottom. For Machines' 3D pictures (js_vm.c, a dmabuf QEMU draws into). 0 on success; -1 without a GPU
 * context, a stale texture or a GL error. Never waits on anything but the GPU's own work on that texture. */
int  gpu_tex_read_rows(const GpuTex *t, uint8_t *px, int y, int h, int flip);

/* One frame: what changed in the UI canvas is uploaded, the layers are drawn and the flip is done.
 * draw_layer(0) = app windows (below the UI), draw_layer(1) = app menus and
 * fullscreen (on top). */
int  gpu_frame(int out, const Canvas *scene, Rect damage, void (*draw_layer)(int layer));

/* GPU drag: the dragged window composited on the GPU with the CPU's own arithmetic (docs/GPU.md, "The
 * dragged window on the GPU"). paint_root_gdrag (ui/paint.c) leaves the window's rectangle w out of the
 * scene and fills this; one shader then writes, inside w, the layer (lpx) over the copy of what is
 * below (bpx) exactly as canvas_blit's blit_row does. The two are textures of their own, uploaded
 * only where they changed (ldirty, bdirty; *full: all of it). */
#define GDRAG_DIRTY 16
/* At most this many pixels of the two textures are sent in one frame: a frame that would need more is
 * painted by the CPU, and the rest is sent after its flip is queued (paint_gdrag_feed, gpu_gdrag_feed), a slice
 * a frame, so no frame uploads a whole screen (docs/GPU.md, "Uploads without a stall"). 1 MB. */
#define GDRAG_FEED_PX 262144L
typedef struct GpuDrag {
    Rect w;                             /* where the shader writes (the output's physical px, top-down) */
    const uint32_t *lpx;                /* the layer: lw × lh, its pixel (0, 0) at (lx, ly) */
    int lw, lh, lx, ly;
    const uint32_t *bpx;                /* the copy of what is below: bw × bh, the scene's size */
    int bw, bh;
    Rect ldirty[GDRAG_DIRTY], bdirty[GDRAG_DIRTY];    /* in the layer's and the copy's pixels */
    int nl, nb, lfull, bfull;
    Rect strip[4];                      /* what the CPU painted around w this frame (uploaded to the UI texture) */
    int nstrip;
    const uint32_t *ref;                /* LORD_GPU_VERIFY: the CPU's pixels for w (w's width a row), or NULL */
    long frame;                         /* its number, for the log */
} GpuDrag;
/* 1 if GPU drag may be used on that output: LORD_GPU_DRAG is not 0 (on by default), the shader has 24-bit floats, the self-test
 * (every valid premultiplied combination, and a placement pass at least as large as the output, drawn
 * into a framebuffer and read back) gave the CPU's pixels. gpu_init runs that test, once per GL renderer
 * and version. */
int  gpu_gdrag_ready(int out);
void gpu_gdrag_max(int *lw, int *lh);    /* the largest layer the self-test's placement covered (0 without GPU drag) */
/* gpu_frame with several UI rectangles to upload and, with gdrag, the window composited over w (gdrag
 * without dirty rectangles redraws the last one: a frame with no UI damage while the scene's w is
 * stale). Returns -1 like gpu_frame; *gdrag_drawn says whether the GPU drag quad was drawn. -2: gdrag was given but
 * its quad could not be drawn (GPU drag turned off, or its textures are not that output's): nothing was
 * shown, and the caller paints w on the CPU in its next frame. */
int  gpu_frame_ex(int out, const Canvas *scene, const Rect *dmg, int n, const GpuDrag *gdrag, int *gdrag_drawn,
                  void (*draw_layer)(int layer));
/* The buffer-age scissor (LORD_GPU_SCISSOR=1, docs/GPU.md): the next gpu_frame_ex of this output draws only the
 * UI, no app window, menu or cursor, so it may redraw only what changed. Asked before every frame; unset, it is
 * composed whole. */
void gpu_scissor_quiet(int out, int quiet);
int  gpu_gdrag_holds(int out);             /* the GPU drag textures hold that output's last upload, in this context */
/* Texture which (0 the copy of what is below, 1 the layer) of output out gets r of px (w × h, stride w),
 * between frames (paint_gdrag_feed's up). 1: it held nothing of that output at that size: it is now that
 * output's, and the caller sends all of it again; 0 sent; -1 failed (GPU drag is then off). */
int  gpu_gdrag_feed(int out, int which, const uint32_t *px, int w, int h, Rect r);
/* Where the last gpu_frame_ex of an output spent its time (LordBench's frame phases, bench/lbframes.h) */
typedef struct {
    double up_ms;                       /* the UI texture's rectangles */
    long up_px;
    double gdrag_ms;                       /* the GPU drag textures' uploads for the quad */
    long gdrag_px;
    int gdrag_full;                        /* one of them was sent whole */
    double swap_ms;                     /* eglSwapBuffers */
    double submit_ms;                   /* the front buffer, its framebuffer and the page flip */
    long comp_px;                       /* what the frame composed: the output, or the scissor's rectangle */
} GpuFrameTimes;
void gpu_frame_times(int out, GpuFrameTimes *t);
/* While on, each frame takes a native fence after eglSwapBuffers (EGL_ANDROID_native_fence_sync); at
 * the frame's flip gpu_fence_time gives when the GPU finished it (the sync file's signal time): 1 known,
 * 0 unknown (no fence, or not signalled yet). Each fence is read once and closed. Off: nothing is taken. */
void gpu_fence_on(int on);
int  gpu_fence_time(int out, uint64_t *ns);
/* uploaded pixels of the copy of what is below and of the layer, and GPU drag quads drawn, since the last call */
void gpu_gdrag_stats(long *below_px, long *layer_px, long *quads);
/* Another display (docs/DISPLAYS.md): its own GBM/EGL surface on the same context; gpu_init made
 * output 0. Returns the output index for gpu_frame, or -1 (then that display goes by the CPU). */
int  gpu_add_output(Kms *k);
void gpu_draw(GpuTex *t, float dx, float dy, float dw, float dh,
              float sx, float sy, float sw, float sh, Rect clip, float opacity);
/* The same with each corner's texture point given (texture pixels: top-left, top-right, bottom-left, bottom-right as x, y
 * pairs): a turned or flipped buffer (wl_surface.set_buffer_transform) drawn upright. */
void gpu_draw_uv(GpuTex *t, float dx, float dy, float dw, float dh, const float uv[8], Rect clip, float opacity);
/* clip (physical px of the display being drawn) filled with one premultiplied ARGB color, replacing what is there: a
 * machine's picture with no texture at that moment keeps an opaque place (vm/vmpixel.h, GitHub #305) */
void gpu_fill(Rect clip, uint32_t argb);

/* Frosted glass over a GPU picture (docs/MOVING-WALLPAPERS.md, "The frosted surfaces over the video"): what of t lies under
 * the box (bx, by, bw × bh, a rounded rectangle of radius rad; physical px of the output being drawn), blurred as
 * canvas_backdrop_blur blurs a radius of blur px (at 1/2 or 1/4 of the size, three box passes as one Gaussian), drawn
 * into the box inside clip, opaque. t is mapped as gpu_draw maps it (sx, sy, sw × sh of the texture onto dx, dy, dw ×
 * dh). So a moving wallpaper under the Dock or a frosted window is blurred by the GPU with each frame, with no CPU work
 * and no read back. 0 drawn, -1 not (no GPU, a stale texture, a GL error: the caller's CPU path then does it). */
int  gpu_draw_frosted(GpuTex *t, float dx, float dy, float dw, float dh, float sx, float sy, float sw, float sh,
                      float bx, float by, float bw, float bh, float rad, int blur, Rect clip);
/* Tests (build/motion-bench frost): the same into a W × H transparent image read back into px (premultiplied ARGB, rows
 * top to bottom), the box and the mapping in that image's pixels; px NULL: drawn into a W × H image kept between calls and
 * not read back (a benchmark's timing). 0 ok. */
int  gpu_frost_image(GpuTex *t, float dx, float dy, float dw, float dh, float sx, float sy, float sw, float sh,
                     float bx, float by, float bw, float bh, float rad, int blur, uint32_t *px, int W, int H);

/* The remote desktop's copy of the next composed frame (docs/REMOTE.md, "Video (WebRTC)"): the
 * next gpu_frame of a w×h display reads the whole frame back into px (0xAARRGGBB, rows top to
 * bottom) before showing it; gpu_read_done says whether it did. */
void gpu_read_next(uint32_t *px, int w, int h);
int  gpu_read_done(void);

/* Direct scanout of a fullscreen dmabuf (without composing). 0 if the flip was sent: done(data) is called when the
 * buffer leaves the screen. -1 if it can't be shown: done is never called, nothing changed, and the frame is composed. */
int  gpu_scanout(const GpuDmabuf *d, void (*done)(void *), void *data);
/* The same, and tear = 1 flips it without waiting for vblank when the driver can (tearing-control-v1's "async", a
 * fullscreen game; docs/WAYLAND.md, "Frame timing"). gpu_flip_torn: the last flip was one (no vblank's time). */
int  gpu_scanout_tear(const GpuDmabuf *d, void (*done)(void *), void *data, int tear);
int  gpu_flip_torn(void);
/* Can it be shown directly? (output size, format and primary plane modifier) */
int  gpu_can_scanout(const GpuDmabuf *d, int w, int h);

/* The cube's snapshots (cube/snap.h, docs/CUBE.md "Snapshots"; AGENTS.md "The cube"). gpu_snap_compose draws GPU output
 * out's newest composed frame (its own GBM buffer, never a direct scanout) into *dst (w x h, made or reused; only a
 * snapshot's own texture; rows bottom-up as gpu_compose_to's), then clears each rect of fill (the snapshot's pixels,
 * top row first) to argb, and tags it no-readback before any pixel enters it. 0 ok; -1 nothing kept (*dst freed and NULL if it was drawn half way).
 * gpu_snap_compose_tex: the same from any texture (tests). A no-readback texture is refused by gpu_tex_read,
 * gpu_tex_read_rows, gpu_frost_image and gpu_draw_frosted, and a frame that drew it (gpu_draw, gpu_tex_bind) is never
 * read back for the remote desktop (gpu_read_next) nor by LORD_GPU_VERIFY. */
int  gpu_snap_compose(int out, GpuTex **dst, int w, int h, const Rect *fill, int nfill, uint32_t argb);
int  gpu_snap_compose_tex(const GpuTex *src, GpuTex **dst, int w, int h, const Rect *fill, int nfill, uint32_t argb);
/* For a pass with its own program (the cube's prism): binds t on texture unit `unit` (0..7), marking the frame when t is
 * no-readback. 1 an external (samplerExternalOES) texture, 0 a sampler2D one, -1 not drawable (stale, NULL). */
int  gpu_tex_bind(const GpuTex *t, int unit);
#ifdef LORD_GPU_SNAP_TEST
int  gpu_snap_test_read(const GpuTex *t, uint32_t *px);     /* tests only, never in lord-server */
#endif

#endif
