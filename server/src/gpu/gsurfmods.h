/* gsurfmods.h — which modifiers a display's GBM surface is asked for when the plain gbm_surface_create fails
 * (GitHub #291: NVIDIA's driver 550 on a GTX 1060 composed on the CPU with "could not create the context or the
 * surface"). No GBM or EGL here: gpu.c makes the surfaces, build/gsurfmods-test runs this same code.
 *
 * The tries, in order (gpu.c out_setup): the implicit layout (gbm_surface_create, what every Mesa driver takes);
 * then the XRGB8888 modifiers the CRTC's primary plane says it shows (IN_FORMATS, in the plane's order), so the
 * driver picks its own tiling among the ones the screen can show; then linear alone, which every plane that lists
 * it shows. A plane that doesn't say (scan_known 0) gets the linear try only. */
#ifndef LORD_GSURFMODS_H
#define LORD_GSURFMODS_H

#include "../kms.h"

#include <drm/drm_fourcc.h>
#include <stdint.h>

#define GSURF_MODS_MAX 32

/* The plane's XRGB8888 modifiers, without DRM_FORMAT_MOD_INVALID and without repeats, into out (at most max).
 * Their number: 0 when the plane doesn't say or lists none (then only the linear try is left). */
static inline int gsurf_plane_mods(const Kms *k, uint64_t *out, int max) {
    int n = 0;
    if (!k || !k->scan_known) return 0;
    for (int i = 0; i < k->nscan && n < max; i++) {
        if (k->scan[i].fourcc != DRM_FORMAT_XRGB8888 || k->scan[i].modifier == DRM_FORMAT_MOD_INVALID) continue;
        int seen = 0;
        for (int j = 0; j < n && !seen; j++) seen = out[j] == k->scan[i].modifier;
        if (!seen) out[n++] = k->scan[i].modifier;
    }
    return n;
}

/* Is the linear-only try worth making after the plane's list? Not when that list was linear alone (the same
 * try again), nor when the plane says it doesn't show linear XRGB8888. */
static inline int gsurf_try_linear(const Kms *k, const uint64_t *mods, int n) {
    if (n == 1 && mods[0] == DRM_FORMAT_MOD_LINEAR) return 0;
    if (!k || !k->scan_known) return 1;
    for (int i = 0; i < k->nscan; i++)
        if (k->scan[i].fourcc == DRM_FORMAT_XRGB8888 && (k->scan[i].modifier == DRM_FORMAT_MOD_LINEAR ||
                                                         k->scan[i].modifier == DRM_FORMAT_MOD_INVALID)) return 1;
    return 0;
}

#endif
