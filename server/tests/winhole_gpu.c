/* winhole_gpu.c: gpu.c for tests/winhole_test.c, with a way to compose a frame offscreen in the order gpu_frame_ex does
 * (the app windows, the UI over them, the menus). gpu.c is included: a display's size (G.cur) is set here by hand. */
#include "../src/gpu/gpu.c"

#include "winhole.h"

typedef struct { const Canvas *scene; void (*layer)(int); } Frame;

static void compose(void *ctx, int out, int W, int H) {
    (void)out;
    const Frame *f = ctx;
    static GOut fake;
    fake.W = W;
    fake.H = H;
    G.cur = &fake;
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    f->layer(0);
    static GpuTex *ui;
    ui = gpu_tex_pixels(ui, f->scene->px, W, H, 0);
    gpu_draw(ui, 0, 0, (float)W, (float)H, 0, 0, (float)W, (float)H, (Rect){ 0, 0, W, H }, 1);
    f->layer(1);
    G.cur = NULL;
}

int winhole_compose(const Canvas *scene, void (*layer)(int), uint32_t *px) {
    Frame f = { scene, layer };
    if (gpu_offscreen_draw(scene->w, scene->h, compose, &f, px)) return -1;
    /* glReadPixels' rows are bottom-up */
    for (int y = 0; y < scene->h / 2; y++)
        for (int x = 0; x < scene->w; x++) {
            uint32_t *a = &px[(size_t)y * scene->w + x], *b = &px[(size_t)(scene->h - 1 - y) * scene->w + x], t = *a;
            *a = *b;
            *b = t;
        }
    return 0;
}

const char *winhole_renderer(void) { return G.renderer; }
