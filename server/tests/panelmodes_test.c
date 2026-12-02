/* panelmodes_test.c — the sizes a built-in panel is offered below its native one (src/panelmodes.h) */
#include "panelmodes.h"

#include <string.h>

static int fails, total;
static void check(int ok, const char *what) { total++; if (!ok) { fails++; printf("FAIL: %s\n", what); } }

static struct drm_mode_modeinfo mode(int w, int h, int hz) {
    struct drm_mode_modeinfo m;
    memset(&m, 0, sizeof m);
    m.hdisplay = (uint16_t)w; m.vdisplay = (uint16_t)h; m.vrefresh = (uint32_t)hz;
    m.hsync_start = (uint16_t)(w + 48); m.hsync_end = (uint16_t)(w + 80); m.htotal = (uint16_t)(w + 160);
    m.vsync_start = (uint16_t)(h + 3); m.vsync_end = (uint16_t)(h + 9); m.vtotal = (uint16_t)(h + 40);
    m.clock = (uint32_t)((long)m.htotal * m.vtotal * hz / 1000);
    m.type = DRM_MODE_TYPE_PREFERRED | DRM_MODE_TYPE_DRIVER;
    snprintf(m.name, sizeof m.name, "%dx%d", w, h);
    return m;
}

static int has(const struct drm_mode_modeinfo *m, int n, int w, int h, int hz) {
    int c = 0;
    for (int i = 0; i < n; i++) c += m[i].hdisplay == w && m[i].vdisplay == h && (int)m[i].vrefresh == hz;
    return c;
}

int main(void) {
    /* a 2880x1800 laptop panel at 120 and 60 Hz (the one this was written on) */
    struct drm_mode_modeinfo *m = malloc(2 * sizeof *m);
    m[0] = mode(2880, 1800, 120);
    m[1] = mode(2880, 1800, 60);
    int n = panel_modes_add(DRM_MODE_CONNECTOR_eDP, &m, 2);
    check(n == 2 + 2 * 12, "eDP 2880x1800: the 12 smaller sizes of the list, at both refresh rates");
    check(has(m, n, 1920, 1200, 60) == 1 && has(m, n, 1920, 1200, 120) == 1, "1920x1200 at 60 and 120 Hz");
    check(!has(m, n, 3840, 2160, 60) && !has(m, n, 3200, 1800, 60), "nothing larger than the panel");
    check(has(m, n, 2880, 1800, 60) == 1 && has(m, n, 2880, 1800, 120) == 1, "the native modes once each");
    int i1920 = -1;
    for (int i = 0; i < n; i++) if (m[i].hdisplay == 1920 && m[i].vdisplay == 1200 && m[i].vrefresh == 60) i1920 = i;
    check(i1920 >= 0 && m[i1920].htotal == m[1].htotal && m[i1920].vtotal == m[1].vtotal && m[i1920].clock == m[1].clock,
          "a scaled mode keeps the native timings");
    check(i1920 >= 0 && m[i1920].type == DRM_MODE_TYPE_USERDEF && !strcmp(m[i1920].name, "1920x1200"), "made by LordOS, named by its size");
    check(m[0].type & DRM_MODE_TYPE_PREFERRED, "the panel's own modes untouched");
    free(m);

    /* the panel already offers one of the sizes: not twice */
    m = malloc(2 * sizeof *m);
    m[0] = mode(1920, 1200, 60);
    m[1] = mode(1280, 800, 60);
    n = panel_modes_add(DRM_MODE_CONNECTOR_LVDS, &m, 2);
    check(has(m, n, 1280, 800, 60) == 1, "a size the panel offers is not added again");
    check(has(m, n, 1920, 1080, 60) == 1 && has(m, n, 1024, 768, 60) == 1, "LVDS gets them too");
    free(m);

    /* an external monitor keeps its own list */
    m = malloc(sizeof *m);
    m[0] = mode(2560, 1440, 60);
    n = panel_modes_add(DRM_MODE_CONNECTOR_HDMIA, &m, 1);
    check(n == 1, "HDMI: nothing added");
    free(m);

    /* no modes: nothing to scale from */
    m = NULL;
    check(panel_modes_add(DRM_MODE_CONNECTOR_eDP, &m, 0) == 0 && !m, "no modes, no change");

    /* a small panel below every size of the list but 1024x768 */
    m = malloc(sizeof *m);
    m[0] = mode(1280, 720, 60);
    n = panel_modes_add(DRM_MODE_CONNECTOR_DSI, &m, 1);
    check(n == 1, "1280x720 DSI: no size of the list fits inside both sides but its own");
    free(m);

    printf("panelmodes-test: %d/%d ok\n", total - fails, total);
    return fails != 0;
}
