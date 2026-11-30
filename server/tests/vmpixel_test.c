/* vmpixel_test.c — a machine's picture is always composited opaque (src/vm/vmpixel.h, GitHub #305): every format a
 * picture may come in is drawn opaque, the A ones too, and its place is filled with the window's background whenever
 * there is no texture to draw, so the Machines window never turns see-through while the guest changes its display
 * mode. */
#include "../src/vm/vmpixel.h"

#include <stdio.h>

static int fails, checks;
#define CHECK(cond, what) do { checks++; if (!(cond)) { fails++; fprintf(stderr, "FAIL: %s\n", what); } } while (0)

int main(void) {
    /* 1. the X formats and the A ones (virgl's scanouts) alike: the 4th byte is never alpha */
    CHECK(vmpix_opaque(VD_FOURCC_XRGB8888), "XRGB8888 opaque");
    CHECK(vmpix_opaque(VD_FOURCC_XBGR8888), "XBGR8888 opaque");
    CHECK(vmpix_opaque(VD_FOURCC_ARGB8888), "ARGB8888 opaque (a scanout: alpha means nothing)");
    CHECK(vmpix_opaque(VD_FOURCC_ABGR8888), "ABGR8888 opaque (a scanout: alpha means nothing)");

    /* 2. the formats are exactly those a machine's picture may have (vd_msg_valid): anything else isn't one */
    for (uint32_t f = 0; f < 0x10000; f++) {
        uint32_t four = f * 0x9e3779b1u;
        int known = four == VD_FOURCC_XRGB8888 || four == VD_FOURCC_ARGB8888 || four == VD_FOURCC_XBGR8888 || four == VD_FOURCC_ABGR8888;
        if (vmpix_opaque(four) != known) { CHECK(0, "only the four 32-bit RGB formats"); break; }
    }
    CHECK(!vmpix_opaque(0x3231564eu), "NV12 isn't a machine's picture");
    CHECK(!vmpix_opaque(0), "no format isn't one");

    /* 3. the backing: a machine's picture with no texture (a new size, a dmabuf torn down, QEMU's 2D placeholder after
     * a 3D picture) is an opaque fill, never the hole in the UI */
    CHECK(vmpix_backing(1, 0) == VMPIX_BACKING, "a machine's picture without a texture: backed");
    CHECK((VMPIX_BACKING >> 24) == 0xff, "the backing is opaque");
    CHECK(vmpix_backing(1, 1) == 0, "a machine's picture with a texture: the texture alone (no extra fill)");
    CHECK(vmpix_backing(0, 0) == 0, "another source (a moving wallpaper) without a texture: unchanged, nothing drawn");
    CHECK(vmpix_backing(0, 1) == 0, "another source with a texture: nothing extra");

    /* 4. a mode change as the GPU path sees it, frame by frame: whatever happens, each frame draws an opaque texture
     * or the opaque backing in the picture's place (never 0 there) */
    {
        struct { int have_tex; uint32_t fourcc; } seq[] = {
            { 1, VD_FOURCC_ABGR8888 },  /* the greeter, a virgl dmabuf */
            { 0, 0 },                    /* ScanoutDMABUF gone: the 2D placeholder's size comes (set_picture) */
            { 1, VD_FOURCC_XRGB8888 },  /* "Display output is not active", 2D */
            { 0, 0 },                    /* a new size again */
            { 1, VD_FOURCC_ARGB8888 },  /* the session, a new dmabuf whose first frames have alpha 0 */
        };
        int see_through = 0;
        for (unsigned i = 0; i < sizeof seq / sizeof seq[0]; i++) {
            int opaque_tex = seq[i].have_tex && vmpix_opaque(seq[i].fourcc);
            uint32_t bg = vmpix_backing(1, seq[i].have_tex);
            if (!opaque_tex && (bg >> 24) != 0xff) see_through++;
        }
        CHECK(see_through == 0, "a mode change: no frame leaves the window see-through");
    }

    printf("vmpixel-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
