/* droidbuf_test.c — the planes of the buffers Android's composer sends in one piece (src/wl/droidbuf.h). */
#include "../src/wl/droidbuf.h"
#include <stdio.h>
static int bad, n;
#define CHECK(c, ...) do { n++; if (!(c)) { bad++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static GpuDmabuf buf(uint32_t f, int w, int h, uint32_t stride, uint32_t off) {
    return (GpuDmabuf){ .width = w, .height = h, .nplanes = 1, .fourcc = f, .modifier = DRM_FORMAT_MOD_LINEAR, .fd = { 7, -1, -1, -1 }, .offset = { off }, .stride = { stride } };
}
int main(void) {
    GpuDmabuf o, g;
    /* RGB: as it came */
    static const uint32_t rgb[] = { DRM_FORMAT_ABGR8888, DRM_FORMAT_XBGR8888, DRM_FORMAT_ARGB8888, DRM_FORMAT_XRGB8888, DRM_FORMAT_RGB565, DRM_FORMAT_BGR888 };
    for (int i = 0; i < 6; i++) { g = buf(rgb[i], 64, 64, 256, 0); CHECK(droidbuf_planes(&g, 1 << 20, &o) == 0 && o.nplanes == 1 && o.fourcc == rgb[i], "rgb %d", i); }
    /* YV12 of Android's: 1280x720, Cr at 921600, Cb 230400 after it */
    g = buf(DROIDBUF_YV12_ANDROID, 1280, 720, 1280, 0);
    CHECK(droidbuf_planes(&g, 1382400, &o) == 1 && o.nplanes == 3 && o.fourcc == DRM_FORMAT_YVU420, "yv12");
    CHECK(o.offset[1] == 921600 && o.offset[2] == 1152000 && o.stride[1] == 640 && o.stride[2] == 640 && o.fd[1] == 7 && o.fd[2] == 7, "yv12 planes %u %u %u", o.offset[1], o.offset[2], o.stride[1]);
    CHECK(droidbuf_planes(&g, 1382399, &o) == -1, "yv12: one byte short");
    CHECK(droidbuf_planes(&g, 0, &o) == -1, "yv12: a size nobody knows");
    /* its colour stride goes up to 16 bytes, odd heights up */
    g = buf(DROIDBUF_YV12_ANDROID, 340, 241, 352, 64);
    CHECK(droidbuf_planes(&g, 1 << 20, &o) == 1 && o.stride[1] == 176 && o.offset[1] == 64 + 352 * 241 && o.offset[2] == o.offset[1] + 176 * 121, "yv12 odd");
    g = buf(DROIDBUF_YV12_ANDROID, 40, 16, 48, 0);
    CHECK(droidbuf_planes(&g, 1 << 20, &o) == 1 && o.stride[1] == 32, "yv12: 24 up to 32: %u", o.stride[1]);
    g = buf(DRM_FORMAT_YVU420, 40, 16, 48, 0);
    CHECK(droidbuf_planes(&g, 1 << 20, &o) == 1 && o.stride[1] == 24, "plain YVU420: %u", o.stride[1]);
    g = buf(DRM_FORMAT_NV12, 1920, 1080, 1920, 0);
    CHECK(droidbuf_planes(&g, 3110400, &o) == 1 && o.nplanes == 2 && o.offset[1] == 2073600 && o.stride[1] == 1920 && droidbuf_planes(&g, 3110399, &o) == -1, "nv12");
    /* already told plane by plane, or a size that makes no sense */
    g.nplanes = 2;
    CHECK(droidbuf_planes(&g, 1 << 30, &o) == 0 && o.nplanes == 2, "two planes: untouched");
    g = buf(DRM_FORMAT_NV12, 1920, 1080, 100, 0);
    CHECK(droidbuf_planes(&g, 1 << 30, &o) == -1, "a stride under its width");
    g = buf(DRM_FORMAT_NV12, 16384, 16384, 65536, 0xfffffff0u);
    CHECK(droidbuf_planes(&g, UINT64_MAX, &o) == -1, "past 4 GiB");
    CHECK(droidbuf_opaque(DRM_FORMAT_RGB565) && droidbuf_opaque(DRM_FORMAT_NV12) && !droidbuf_opaque(DRM_FORMAT_ABGR8888) && !droidbuf_opaque(DRM_FORMAT_ARGB8888), "opaque");
    CHECK(droidbuf_rgb32(DRM_FORMAT_ABGR8888) && !droidbuf_rgb32(DRM_FORMAT_RGB565), "rgb32");
    printf("droidbuf-test: %d checks, %d failed\n", n, bad);
    return bad != 0;
}
