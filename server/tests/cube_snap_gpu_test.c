/* cube_snap_gpu_test.c — the cube's snapshot on the GPU (gpu.c gpu_snap_compose_tex; docs/CUBE.md "Snapshots"), on a
 * surfaceless context of a render node: never a display, never the session's.
 *
 *   build/cube-snap-gpu-test RENDER_NODE
 *
 * A 1920x1080 "screen" whose protected boxes hold a secret colour is drawn into snapshots of several sizes with those
 * boxes as the fill list (mapped by cube_snap_map's rules, here by hand). Checked: no pixel of a snapshot holds the
 * secret colour or anything mixed from it; every filled pixel is the protected fill; the rest is the picture, upright;
 * gpu_tex_read, gpu_tex_read_rows and gpu_frost_image refuse the snapshot; it can't be drawn over from a texture that
 * is not a snapshot; a texture reused for a new snapshot holds nothing of the old one. Exit 77: no usable render node. */
#include "gpu/gpu.h"
#include "gpu/gpuext.h"
#include "ui/ui.h"

#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define SECRET 0xffff00ffu              /* magenta: nothing else in the picture has both red and blue high */
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "%s:%d: FAILED %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint32_t bg(int x, int y) { return 0xff000000u | (uint32_t)((x * 255 / 1920) & 255) << 8 | (uint32_t)((y * 255 / 1080) & 255); }
/* any blend with magenta: red and blue both up, and not the grey fill */
static int secretish(uint32_t p) { return p != PAINT_PROTECT_FILL && ((p >> 16) & 255) > 40 && (p & 255) > 40u + ((p >> 8) & 255) / 2; }

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: cube-snap-gpu-test RENDER_NODE\n"); return 2; }
    int fd = open(argv[1], O_RDWR | O_CLOEXEC);
    if (fd < 0 || gpu_init_offscreen(fd)) { printf("skipped: needs a GPU render node with EGL (%s)\n", argv[1]); return 77; }
    const char *r = gpu_renderer();
    printf("renderer: %s\n", r);
    /* correctness only: Mesa's software renderer, unless a real GPU is asked for (never on someone's desktop unasked) */
    const char *real = getenv("CUBE_SNAP_REAL_GPU");
    if (!(real && !strcmp(real, "1")) && !strstr(r, "llvmpipe") && !strstr(r, "softpipe") && !strstr(r, "lavapipe")) {
        printf("skipped: needs Mesa's software renderer (this is %s; CUBE_SNAP_REAL_GPU=1 runs it here)\n", r);
        return 77;
    }
    enum { W = 1920, H = 1080 };
    static const Rect prot[] = { { 100, 100, 400, 140 }, { 1500, 900, 1900, 1079 }, { 0, 0, 3, 3 }, { 951, 500, 953, 501 } };
    const int np = (int)(sizeof prot / sizeof *prot);
    uint32_t *px = malloc((size_t)W * H * 4);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint32_t p = bg(x, y);
            for (int i = 0; i < np; i++)
                if (x >= prot[i].x0 && x < prot[i].x1 && y >= prot[i].y0 && y < prot[i].y1) p = SECRET;
            px[(size_t)y * W + x] = p;
        }
    GpuTex *src = gpu_tex_pixels(NULL, px, W, H, 1);
    CHECK(src != NULL);
    static const int sizes[][2] = { { 1920, 1080 }, { 1280, 720 }, { 960, 540 }, { 333, 187 } };
    GpuTex *snap = NULL;
    uint32_t *out = malloc((size_t)W * H * 4);
    for (size_t si = 0; si < sizeof sizes / sizeof *sizes; si++) {
        int w = sizes[si][0], h = sizes[si][1];
        Rect fill[8];
        for (int i = 0; i < np; i++) {   /* cube_snap_map's rule: one physical pixel wider, rounded outward */
            fill[i] = (Rect){ (int)floor((prot[i].x0 - 1) * (double)w / W), (int)floor((prot[i].y0 - 1) * (double)h / H),
                              (int)ceil((prot[i].x1 + 1) * (double)w / W), (int)ceil((prot[i].y1 + 1) * (double)h / H) };
        }
        CHECK(gpu_snap_compose_tex(src, &snap, w, h, fill, np, PAINT_PROTECT_FILL) == 0);
        if (!snap) continue;
        CHECK(gpu_tex_noread_is(snap));
        CHECK(gpu_snap_test_read(snap, out) == 0);
        long secret = 0, unfilled = 0, wrong = 0;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                uint32_t p = out[(size_t)(h - 1 - y) * w + x];   /* texels bottom-up */
                int in = 0;
                for (int i = 0; i < np; i++) in |= x >= fill[i].x0 && x < fill[i].x1 && y >= fill[i].y0 && y < fill[i].y1;
                if (secretish(p)) secret++;
                if (in && p != PAINT_PROTECT_FILL) unfilled++;
                if (!in) {   /* the picture, upright: near the background at that place */
                    uint32_t e = bg((int)((x + 0.5) * W / w), (int)((y + 0.5) * H / h));
                    int dg = abs((int)((p >> 8) & 255) - (int)((e >> 8) & 255)), db = abs((int)(p & 255) - (int)(e & 255));
                    if (dg > 6 || db > 6) wrong++;
                }
            }
        printf("snapshot %dx%d: %ld secret, %ld unfilled, %ld off the picture\n", w, h, secret, unfilled, wrong);
        CHECK(secret == 0);
        CHECK(unfilled == 0);
        CHECK(wrong == 0);
        /* never read back */
        CHECK(gpu_tex_read(snap, out, w, h) == -1);
        CHECK(gpu_tex_read_rows(snap, (uint8_t *)out, 0, 1, 0) == -1);
        CHECK(gpu_frost_image(snap, 0, 0, (float)w, (float)h, 0, 0, (float)w, (float)h, 0, 0, 10, 10, 0, 6, out, w, h) == -1);
    }
    /* a snapshot's texture is only drawn over by a snapshot */
    GpuTex *plain = gpu_tex_pixels(NULL, px, 64, 64, 1);
    GpuTex *p2 = plain;
    CHECK(gpu_snap_compose_tex(src, &p2, 64, 64, NULL, 0, PAINT_PROTECT_FILL) == -1 && p2 == plain);
    CHECK(gpu_tex_read(plain, out, 64, 64) == 0);           /* a plain texture still reads back (the check is the tag) */
    gpu_tex_free(plain);
    /* bad arguments keep nothing */
    GpuTex *none = NULL;
    CHECK(gpu_snap_compose_tex(src, &none, 0, 10, NULL, 0, PAINT_PROTECT_FILL) == -1 && none == NULL);
    CHECK(gpu_snap_compose_tex(src, &none, 10, 10, NULL, 2, PAINT_PROTECT_FILL) == -1 && none == NULL);
    CHECK(gpu_snap_compose_tex(NULL, &none, 10, 10, NULL, 0, PAINT_PROTECT_FILL) == -1 && none == NULL);
    /* no output in an offscreen context: the screen path keeps nothing */
    CHECK(gpu_snap_compose(0, &none, 64, 64, NULL, 0, PAINT_PROTECT_FILL) == -1 && none == NULL);
    gpu_tex_free(snap);
    gpu_tex_free(src);
    free(px);
    free(out);
    printf("cube-snap-gpu-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
