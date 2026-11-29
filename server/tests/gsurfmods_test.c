/* gsurfmods_test.c — the modifiers a display's GBM surface is asked for after the implicit layout fails
 * (src/gpu/gsurfmods.h, GitHub #291). */
#include "../src/gpu/gsurfmods.h"

#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static void add(Kms *k, uint32_t fourcc, uint64_t mod) {
    k->scan[k->nscan].fourcc = fourcc;
    k->scan[k->nscan].modifier = mod;
    k->nscan++;
    k->scan_known = 1;
}

int main(void) {
    uint64_t m[GSURF_MODS_MAX];
    Kms k;

    /* the GTX 1060's plane on driver 550 (the #291 log): six block-linear layouts, then linear */
    memset(&k, 0, sizeof k);
    static const uint64_t nv[] = { 0x3000000004fe015ull, 0x3000000004fe014ull, 0x3000000004fe013ull,
                                   0x3000000004fe012ull, 0x3000000004fe011ull, 0x3000000004fe010ull, 0 };
    for (int i = 0; i < 7; i++) { add(&k, DRM_FORMAT_XRGB8888, nv[i]); add(&k, DRM_FORMAT_ARGB8888, nv[i]); }
    add(&k, DRM_FORMAT_XRGB8888, nv[0]);                    /* a repeat is asked once */
    int n = gsurf_plane_mods(&k, m, GSURF_MODS_MAX);
    CHECK(n == 7);
    for (int i = 0; i < 7 && i < n; i++) CHECK(m[i] == nv[i]);
    CHECK(gsurf_try_linear(&k, m, n));                      /* NVIDIA may refuse the list and take linear alone */

    /* the cap */
    CHECK(gsurf_plane_mods(&k, m, 3) == 3 && m[2] == nv[2]);

    /* a plane that lists linear alone: no second, identical try */
    memset(&k, 0, sizeof k);
    add(&k, DRM_FORMAT_XRGB8888, DRM_FORMAT_MOD_LINEAR);
    n = gsurf_plane_mods(&k, m, GSURF_MODS_MAX);
    CHECK(n == 1 && m[0] == DRM_FORMAT_MOD_LINEAR);
    CHECK(!gsurf_try_linear(&k, m, n));

    /* the implicit modifier isn't a modifier to ask for; it still means linear is shown */
    memset(&k, 0, sizeof k);
    add(&k, DRM_FORMAT_XRGB8888, DRM_FORMAT_MOD_INVALID);
    add(&k, DRM_FORMAT_ARGB8888, DRM_FORMAT_MOD_LINEAR);
    n = gsurf_plane_mods(&k, m, GSURF_MODS_MAX);
    CHECK(n == 0);
    CHECK(gsurf_try_linear(&k, m, n));

    /* tiled only (a plane that doesn't show linear XRGB8888): no linear try */
    memset(&k, 0, sizeof k);
    add(&k, DRM_FORMAT_XRGB8888, 0x0100000000000001ull);   /* I915_FORMAT_MOD_X_TILED */
    n = gsurf_plane_mods(&k, m, GSURF_MODS_MAX);
    CHECK(n == 1);
    CHECK(!gsurf_try_linear(&k, m, n));

    /* the plane doesn't say (no IN_FORMATS): only the linear try */
    memset(&k, 0, sizeof k);
    CHECK(gsurf_plane_mods(&k, m, GSURF_MODS_MAX) == 0);
    CHECK(gsurf_try_linear(&k, m, 0));
    CHECK(gsurf_plane_mods(NULL, m, GSURF_MODS_MAX) == 0);

    if (fails) { fprintf(stderr, "gsurfmods-test: %d failed\n", fails); return 1; }
    printf("gsurfmods-test: ok\n");
    return 0;
}
