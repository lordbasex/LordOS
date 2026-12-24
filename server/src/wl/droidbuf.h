/* droidbuf.h — the buffers Android's composer sends when it draws on the graphics card (docs/ANDROID-GPU.md). Pure,
 * header-only (tests/droidbuf_test.c); wl.c uses it for Android's client only.
 *
 * With the card, every layer of an Android app comes as one dma-buf with one plane: the composer (Waydroid's
 * hwcomposer, zwp_linux_dmabuf_v1 version 3) sends the first descriptor, offset and stride of the gralloc's buffer and its
 * format. For RGB that is all of it. A video's layer is YUV with its planes one after another in that same buffer, and
 * the composer doesn't say so: as it stands it can't be imported, and refusing it is a protocol error, which ends the
 * composer's connection and with it every Android window. The layout is Android's gralloc's (minigbm
 * drv_bo_from_format): for YV12 each colour plane's stride is half the first one's, up to 16 bytes. */
#ifndef LORD_WL_DROIDBUF_H
#define LORD_WL_DROIDBUF_H

#include <drm/drm_fourcc.h>
#include <stdint.h>
#include "../gpu/gpu.h"

#define DROIDBUF_YV12_ANDROID fourcc_code('9', '9', '9', '7')       /* minigbm's DRM_FORMAT_YVU420_ANDROID */

/* the formats Android's composer is told of (gpu.c known[]): a card that can't import one of these can't show Android */
static inline int droidbuf_rgb32(uint32_t f) {
    return f == DRM_FORMAT_ARGB8888 || f == DRM_FORMAT_XRGB8888 || f == DRM_FORMAT_ABGR8888 || f == DRM_FORMAT_XBGR8888;
}
/* the planes g really has, in *out (the same descriptor, never closed twice: out is only for the import): 1 when it is
 * a YUV buffer of Android's and every plane lies inside its size bytes, 0 when it is none of these (out = g), -1 when
 * it is one and doesn't fit */
static inline int droidbuf_planes(const GpuDmabuf *g, uint64_t size, GpuDmabuf *out) {
    *out = *g;
    int android = g->fourcc == DROIDBUF_YV12_ANDROID;
    if (g->nplanes != 1 || (!android && g->fourcc != DRM_FORMAT_YVU420 && g->fourcc != DRM_FORMAT_NV12)) return 0;
    if (g->width <= 0 || g->height <= 0 || g->width > 16384 || g->height > 16384 || g->stride[0] < (uint32_t)g->width || g->stride[0] > 65536) return -1;
    uint64_t s = g->stride[0], h = (uint64_t)g->height, ch = (h + 1) / 2, y = (uint64_t)g->offset[0] + s * h, end;
    out->fd[1] = g->fd[0];
    out->offset[1] = (uint32_t)y;
    if (g->fourcc == DRM_FORMAT_NV12) {
        out->nplanes = 2;
        out->stride[1] = (uint32_t)s;
        end = y + s * ch;
    } else {
        uint64_t cs = android ? (s / 2 + 15) & ~15ull : (s + 1) / 2;
        out->nplanes = 3;
        out->fourcc = DRM_FORMAT_YVU420;                            /* Y, then Cr, then Cb, as Android orders them */
        out->fd[2] = g->fd[0];
        out->offset[2] = (uint32_t)(y + cs * ch);
        out->stride[1] = out->stride[2] = (uint32_t)cs;
        end = y + 2 * cs * ch;
    }
    return end <= UINT32_MAX && end <= size ? 1 : -1;
}
/* a format without an alpha channel: drawn opaque */
static inline int droidbuf_opaque(uint32_t f) {
    return f == DRM_FORMAT_XRGB8888 || f == DRM_FORMAT_XBGR8888 || f == DRM_FORMAT_RGB565 || f == DRM_FORMAT_BGR565 || f == DRM_FORMAT_RGB888 ||
           f == DRM_FORMAT_BGR888 || f == DRM_FORMAT_NV12 || f == DRM_FORMAT_YVU420 || f == DROIDBUF_YV12_ANDROID;
}

#endif
