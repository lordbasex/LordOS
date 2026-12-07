/* cube_render_test.c — the cube's GL pass (src/cube/view.c) on a surfaceless EGL context of a render node
 * (gpu_init_offscreen). Mesa's llvmpipe proves correctness only; a real GPU's speed and driver behaviour are not
 * proven here. Checks: the prism is drawn (face in the middle, background in the corners), a turn shows two faces,
 * the interior scene is drawn between the back and the front faces (hidden behind opaque glass, seen through 50 %),
 * no GL error turns the cube off, every texture the cube makes is refused by gpu_tex_read / gpu_tex_read_rows, and a
 * normal texture still reads (control). `build/cube-render-test out.ppm` also writes the frame.
 * Exit 0 pass, 1 fail, 77 no render node (tests/run_suites.sh reports it skipped). */
#include "../src/cube/input.h"
#include "../src/cube/scene.h"
#include "../src/cube/view.h"
#include "../src/gpu/gpuext.h"

#include <GLES2/gl2.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

enum { W = 640, H = 360 };
static uint32_t px[W * H];
/* rows are bottom-up (glReadPixels); (x, y) top-down */
static uint32_t at(int x, int y) { return px[(size_t)(H - 1 - y) * W + x]; }
static int rr(uint32_t c) { return (c >> 16) & 255; }
static int gg(uint32_t c) { return (c >> 8) & 255; }
static int bb(uint32_t c) { return c & 255; }

static void on_emit(const char *t, const char *j) { (void)t; (void)j; }
static int closed = -1;
static void on_closed(int why) { closed = why; }

/* a scene that paints the middle of the frame pure red, as the interior */
static int scene_draws;
static int sc_init(void) { return 0; }
static void sc_draw(const CubeSceneCtx *c) {
    scene_draws++;
    glEnable(GL_SCISSOR_TEST);
    glScissor(c->vw / 2 - 20, c->vh / 2 - 20, 40, 40);
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
}
static const CubeScene red = { "test-red", sc_init, sc_draw, NULL, NULL, NULL, NULL };

static int render(void) {
    CubeFrame f = { NULL, NULL, 0, 0, 0, 0 };
    return gpu_offscreen_draw(W, H, cube_view_draw, &f, px);
}

static void ppm(const char *path) {
    FILE *fp = fopen(path, "wb");
    if (!fp) return;
    fprintf(fp, "P6\n%d %d\n255\n", W, H);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) { uint32_t c = at(x, y); fputc(rr(c), fp); fputc(gg(c), fp); fputc(bb(c), fp); }
    fclose(fp);
}

int main(int argc, char **argv) {
    int fd = -1;
    /* CUBE_RENDER_NODE=/dev/dri/renderDN picks one GPU of several (with CUBE_RENDER_HW=1 for a hardware one) */
    const char *node = getenv("CUBE_RENDER_NODE");
    if (node && !strncmp(node, "/dev/dri/renderD", 16)) fd = open(node, O_RDWR | O_CLOEXEC);
    DIR *d = fd < 0 ? opendir("/dev/dri") : NULL;
    struct dirent *e;
    while (d && fd < 0 && (e = readdir(d))) {
        if (strncmp(e->d_name, "renderD", 7)) continue;
        char p[300];
        snprintf(p, sizeof p, "/dev/dri/%s", e->d_name);
        fd = open(p, O_RDWR | O_CLOEXEC);
    }
    if (d) closedir(d);
    if (fd < 0 || gpu_init_offscreen(fd)) { printf("cube-render-test: skipped: needs a render node with EGL\n"); return 77; }
    printf("cube-render-test: renderer %s\n", gpu_renderer());
    /* a software renderer only, unless asked: a real GPU belongs to whoever owns the machine (CUBE_RENDER_HW=1) */
    const char *hw = getenv("CUBE_RENDER_HW");
    if (!strstr(gpu_renderer(), "llvmpipe") && !strstr(gpu_renderer(), "softpipe") && !(hw && !strcmp(hw, "1"))) {
        printf("cube-render-test: skipped: needs a software renderer (llvmpipe), or CUBE_RENDER_HW=1\n");
        gpu_shutdown();
        return 77;
    }

    cube_core_init(on_emit, on_closed);
    CubeEnv env = { 0, 1, 0, 0, 0, 0, 0, 1 };
    CubeOpenReq r;
    memset(&r, 0, sizeof r);
    r.mode = CUBE_M_ROTATE;
    r.n = 4;
    r.current = 0;
    r.to = -1;
    for (int i = 0; i < 4; i++) {
        snprintf(r.faces[i].id, sizeof r.faces[i].id, "d%d", i);
        r.faces[i].has_mini = 1;
        r.faces[i].nframes = 1;
        r.faces[i].frames[0] = (CubeRect){ 0.0f, 0.0f, 1.0f, 1.0f };   /* a frame over the whole face: easy to see */
        r.faces[i].accent = 0x40c080;
    }
    CubeConfig cfg = { CUBE_Q_HIGH, 1.0f, 0, 0 };
    cube_core_config(&cfg);
    CHECK(cube_core_open(&r, &env, (float)W / H, 2) == CUBE_E_OK, "opens");
    for (double t = 2; t < 1500; t += 16) cube_core_tick(&env, t);   /* settled and zoomed in */

    /* 1. the front face in the middle, the background in the corners */
    CHECK(render() == 0, "frame drawn");
    if (argc > 1) ppm(argv[1]);
    uint32_t mid = at(W / 2, H / 2), corner = at(2, 2);
    CHECK(cube_core_is_open(), "no GL error turned it off");
    CHECK(rr(mid) > 20 && gg(mid) > 25, "face in the middle (%06x)", mid & 0xffffff);
    CHECK(bb(corner) > rr(corner) && gg(corner) < 90, "reef background in the corner (%06x)", corner & 0xffffff);
    CHECK(mid != corner, "face differs from background");

    /* 2. half a face turned: the edge between two faces is near the middle and both sides are faces */
    CubeState *st = (CubeState *)cube_core();
    float yaw0 = st->ph.yaw;
    st->ph.yaw = yaw0 + st->pr.step * 0.5f;
    st->ph.target = -1;
    CHECK(render() == 0, "turned frame drawn");
    uint32_t left = at(W / 2 - 60, H / 2), right = at(W / 2 + 60, H / 2);
    CHECK(rr(left) > 15 && rr(right) > 15, "two faces at a half turn (%06x %06x)", left & 0xffffff, right & 0xffffff);
    CHECK(left != right, "shaded differently");
    st->ph.yaw = yaw0;

    /* 3. the interior: hidden behind opaque glass, seen through 50 % glass */
    cube_scene_set(&red);
    CHECK(render() == 0 && scene_draws == 1, "scene drawn once a frame");
    mid = at(W / 2, H / 2);
    CHECK(!(rr(mid) > 200 && gg(mid) < 40), "opaque glass hides the interior (%06x)", mid & 0xffffff);
    cfg.glass = 0.5f;
    cube_core_config(&cfg);
    CHECK(render() == 0, "glass frame drawn");
    uint32_t mid2 = at(W / 2, H / 2);
    CHECK(rr(mid2) > rr(mid) + 40, "50 %% glass shows the interior (%06x over %06x)", mid2 & 0xffffff, mid & 0xffffff);
    CHECK(cube_core_is_open(), "still on after the scene");
    if (argc > 2) ppm(argv[2]);
    cube_scene_set(NULL);

    /* 4. no read back of anything the cube made; a normal texture still reads */
    GpuTex *t = NULL;
    CHECK(gpu_target(&t, 64, 32) != NULL, "target");
    uint32_t buf[64 * 32];
    uint8_t rows[64 * 32 * 4];
    CHECK(gpu_tex_read(t, buf, 64, 32) == 0, "control: a normal texture reads");
    gpu_tex_noread(t);
    CHECK(gpu_tex_read(t, buf, 64, 32) == -1, "noread: gpu_tex_read refused");
    CHECK(gpu_tex_read_rows(t, rows, 0, 32, 0) == -1, "noread: gpu_tex_read_rows refused");
    CHECK(gpu_tex_noread_is(t) && gpu_tex_noread_is(NULL), "noread is sticky; NULL counts as noread");
    gpu_tex_free(t);

    /* 5. closing frees the cube's textures */
    cube_core_close(CUBE_C_API);
    CHECK(!cube_core_is_open() && closed == CUBE_C_API, "closed");
    cube_view_closed();

    printf("cube-render-test: %d checks, %d failed\n", checks, fails);
    gpu_shutdown();
    return fails ? 1 : 0;
}
