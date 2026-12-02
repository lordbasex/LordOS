/* panelmodes.h — the sizes a built-in panel is offered below its native one (kms.c kms_outputs; docs/DISPLAYS.md,
 * "Built-in panels: more sizes"). Header only, tested by build/panelmodes-test (tests/panelmodes_test.c).
 *
 * A built-in panel (eDP, LVDS, DSI) usually reports only its native mode: a 2880x1800 laptop offered nothing else in
 * Settings → Displays. The display engine scales a smaller source to the panel itself (i915's panel fitter, the
 * connector's "scaling mode": the panel keeps running its native timings), so, as KWin does, the common sizes below
 * the native one are offered too, each at every native refresh rate. A size below the native one is sharper than a
 * fractional scale for some people, and it paints fewer pixels: 1920x1200 is 44 % of 2880x1800. Each copies a native
 * mode's timings (the driver replaces them with the panel's fixed ones anyway), so its refresh is the native one's;
 * DRM_MODE_TYPE_USERDEF says LordOS made it. */
#ifndef LORD_PANELMODES_H
#define LORD_PANELMODES_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <drm/drm_mode.h>

/* KWin's list (DrmConnector's common modes), largest first */
static const uint16_t panel_sizes[][2] = {
    { 3840, 2160 }, { 3200, 1800 }, { 2880, 1620 }, { 2560, 1600 }, { 2560, 1440 }, { 1920, 1200 }, { 1920, 1080 },
    { 1600, 1200 }, { 1600, 900 }, { 1368, 768 }, { 1280, 1024 }, { 1280, 800 }, { 1280, 720 }, { 1024, 768 },
};
#define PANEL_SIZES ((int)(sizeof panel_sizes / sizeof panel_sizes[0]))
#define PANEL_NATIVE_MAX 8                  /* native modes of different refresh looked at (60 and 120 Hz panels) */

static inline int panel_connector(uint32_t type) {
    return type == DRM_MODE_CONNECTOR_eDP || type == DRM_MODE_CONNECTOR_LVDS || type == DRM_MODE_CONNECTOR_DSI;
}

/* Adds the smaller sizes to *modes (n of them, malloc'd; may be reallocated) for a connector of that type. Returns
 * the new count; n unchanged for another connector, no modes, or no memory. */
static inline int panel_modes_add(uint32_t type, struct drm_mode_modeinfo **modes, int n) {
    if (!panel_connector(type) || n <= 0 || !*modes) return n;
    struct drm_mode_modeinfo *m = *modes;
    int nw = 0, nh = 0;                     /* the native size: the largest mode */
    for (int i = 0; i < n; i++)
        if ((long)m[i].hdisplay * m[i].vdisplay > (long)nw * nh) { nw = m[i].hdisplay; nh = m[i].vdisplay; }
    int natives[PANEL_NATIVE_MAX], nn = 0;
    for (int i = 0; i < n && nn < PANEL_NATIVE_MAX; i++) {
        if (m[i].hdisplay != nw || m[i].vdisplay != nh) continue;
        int seen = 0;                       /* one per refresh rate */
        for (int k = 0; k < nn && !seen; k++) seen = m[natives[k]].vrefresh == m[i].vrefresh;
        if (!seen) natives[nn++] = i;
    }
    m = realloc(m, sizeof *m * (size_t)(n + PANEL_SIZES * nn));
    if (!m) return n;
    *modes = m;
    int out = n;
    for (int s = 0; s < PANEL_SIZES; s++) {
        int w = panel_sizes[s][0], h = panel_sizes[s][1];
        if (w > nw || h > nh || (w == nw && h == nh)) continue;
        for (int k = 0; k < nn; k++) {
            const struct drm_mode_modeinfo src = m[natives[k]];
            int dup = 0;                    /* the panel may offer that size itself */
            for (int i = 0; i < out && !dup; i++) dup = m[i].hdisplay == w && m[i].vdisplay == h && m[i].vrefresh == src.vrefresh;
            if (dup) continue;
            struct drm_mode_modeinfo *d = &m[out++];
            *d = src;                       /* the totals, sync and clock stay the panel's */
            d->hdisplay = (uint16_t)w;
            d->vdisplay = (uint16_t)h;
            d->type = DRM_MODE_TYPE_USERDEF;
            snprintf(d->name, sizeof d->name, "%dx%d", w, h);
        }
    }
    return out;
}

#endif
