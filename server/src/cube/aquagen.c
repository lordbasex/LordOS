/* aquagen.c — the Cube aquarium's procedural geometry; see aquagen.h. Our own shapes, made from a seed. */
#include "aquagen.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PI_F 3.14159265f

const AqGenLevel aq_gen_levels[3] = {
    { 10, 4,  4, 10, 3 },     /* low */
    { 16, 6,  6, 18, 5 },     /* medium */
    { 24, 10, 8, 26, 7 },     /* high */
};

typedef struct { uint32_t s; } Rng;
static float rf(Rng *r) { uint32_t x = r->s ? r->s : 1; x ^= x << 13; x ^= x >> 17; x ^= x << 5; r->s = x; return (float)(x >> 8) / 16777216.0f; }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static uint8_t u8(float v) { return (uint8_t)clampf(v * 255.0f + 0.5f, 0, 255); }

static void norm3(float *v) { float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (l > 1e-12f) { v[0] /= l; v[1] /= l; v[2] /= l; } else { v[0] = 0; v[1] = 1; v[2] = 0; } }
static void cross3(float *o, const float *a, const float *b) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; }

static void hsv(float h, float s, float v, float *rgb) {
    h = (h - floorf(h)) * 6;
    int i = (int)h; float f = h - (float)i, p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    float c[6][3] = { { v, t, p }, { q, v, p }, { p, v, t }, { p, q, v }, { t, p, v }, { v, p, q } };
    memcpy(rgb, c[i % 6], 3 * sizeof(float));
}

void aq_mesh_init(AqMesh *m) { memset(m, 0, sizeof *m); }
void aq_mesh_free(AqMesh *m) { free(m->v); free(m->i); memset(m, 0, sizeof *m); }

int aq_mesh_reserve(AqMesh *m, int nv, int ni) {
    if (m->full || nv < 0 || ni < 0 || m->nv + nv > AQ_MESH_VERTS_MAX || m->ni + ni > AQ_MESH_IDX_MAX) { m->full = 1; return -1; }
    if (m->nv + nv > m->capv) {
        int c = m->capv ? m->capv : 1024;
        while (c < m->nv + nv) c *= 2;
        if (c > AQ_MESH_VERTS_MAX) c = AQ_MESH_VERTS_MAX;
        AqVtx *v = realloc(m->v, (size_t)c * sizeof *v);
        if (!v) { m->full = 1; return -1; }
        m->v = v; m->capv = c;
    }
    if (m->ni + ni > m->capi) {
        int c = m->capi ? m->capi : 2048;
        while (c < m->ni + ni) c *= 2;
        uint16_t *i = realloc(m->i, (size_t)c * sizeof *i);
        if (!i) { m->full = 1; return -1; }
        m->i = i; m->capi = c;
    }
    int first = m->nv;
    m->nv += nv;
    return first;
}

static void vset(AqVtx *v, const float *p, const float *n, const float *rgb, float caustic, float sway) {
    memcpy(v->p, p, sizeof v->p); memcpy(v->n, n, sizeof v->n);
    v->c[0] = u8(rgb[0]); v->c[1] = u8(rgb[1]); v->c[2] = u8(rgb[2]); v->c[3] = u8(caustic);
    v->sway = sway;
}
static void tri(AqMesh *m, int a, int b, int c) { m->i[m->ni++] = (uint16_t)a; m->i[m->ni++] = (uint16_t)b; m->i[m->ni++] = (uint16_t)c; }

/* ---- the floor ---- */

static float face_angle(const AqTank *t, float phi) {   /* the nearest face's normal angle to direction phi */
    float step = 2 * PI_F / (float)t->nsides;
    float k = roundf(phi / step);
    return k * step;
}

float aq_floor_height(const AqTank *t, float x, float z) {
    float h = 0.5f + 0.25f * sinf(x * 7.1f + z * 3.3f) + 0.25f * sinf(z * 10.7f - x * 4.9f);
    float wd = aq_wall_dist(t, x, z, NULL);
    float pile = 1 - clampf(wd / 0.35f, 0, 1);      /* sand banks up against the glass */
    return -t->half_h + AQ_DUNE_H * (0.55f * h + 0.45f * pile * pile);
}

static void floor_vertex(AqMesh *m, int at, const AqTank *t, float x, float z, Rng *r) {
    float y = aq_floor_height(t, x, z), e = 0.004f;
    float n[3] = { -(aq_floor_height(t, x + e, z) - aq_floor_height(t, x - e, z)) / (2 * e), 1,
                   -(aq_floor_height(t, x, z + e) - aq_floor_height(t, x, z - e)) / (2 * e) };
    norm3(n);
    float p[3] = { x, y, z }, k = 0.92f + rf(r) * 0.08f;
    float rgb[3] = { 0.80f * k, 0.70f * k, 0.53f * k };
    vset(&m->v[at], p, n, rgb, 1, 0);
}

void aq_gen_floor(AqMesh *m, const AqTank *t, const AqGenLevel *lv, uint32_t seed) {
    Rng r = { seed ^ 0x51ed };
    if (t->nsides <= 2) {
        int nx = lv->floor_rings * 2, nz = 3;
        int base = aq_mesh_reserve(m, (nx + 1) * (nz + 1), nx * nz * 6);
        if (base < 0) return;
        for (int iz = 0; iz <= nz; iz++)
            for (int ix = 0; ix <= nx; ix++)
                floor_vertex(m, base + iz * (nx + 1) + ix, t, (ix / (float)nx * 2 - 1) * t->card_half_w, (iz / (float)nz * 2 - 1) * t->apothem, &r);
        for (int iz = 0; iz < nz; iz++)
            for (int ix = 0; ix < nx; ix++) {
                int a = base + iz * (nx + 1) + ix;
                tri(m, a, a + nx + 1, a + 1); tri(m, a + 1, a + nx + 1, a + nx + 2);
            }
        return;
    }
    int R = lv->floor_rings, S = t->nsides * lv->floor_sectors_per_face;
    int base = aq_mesh_reserve(m, 1 + R * S, S * 3 + (R - 1) * S * 6);
    if (base < 0) return;
    floor_vertex(m, base, t, 0, 0, &r);
    float half = PI_F / (float)t->nsides;
    for (int ri = 1; ri <= R; ri++) {
        float f = (float)ri / (float)R;
        for (int si = 0; si < S; si++) {
            /* sectors run from each face's left corner to its right one, so the polygon's corners are vertices */
            int face = si / lv->floor_sectors_per_face, k = si % lv->floor_sectors_per_face;
            float a = (float)face * 2 * half;
            float phi = a - half + 2 * half * (float)k / (float)lv->floor_sectors_per_face;
            float rb = t->apothem / cosf(phi - face_angle(t, phi)) * 1.002f;
            floor_vertex(m, base + 1 + (ri - 1) * S + si, t, sinf(phi) * rb * f, cosf(phi) * rb * f, &r);
        }
    }
    for (int si = 0; si < S; si++) tri(m, base, base + 1 + si, base + 1 + (si + 1) % S);
    for (int ri = 1; ri < R; ri++)
        for (int si = 0; si < S; si++) {
            int a = base + 1 + (ri - 1) * S + si, b = base + 1 + (ri - 1) * S + (si + 1) % S;
            int c = a + S, d = b + S;
            tri(m, a, c, b); tri(m, b, c, d);
        }
}

/* ---- rocks: a displaced, flattened icosahedron split once, flat shaded (the low-poly look of the fish) ---- */

static const float ICO_V[12][3] = {
    { -1, 1.618f, 0 }, { 1, 1.618f, 0 }, { -1, -1.618f, 0 }, { 1, -1.618f, 0 },
    { 0, -1, 1.618f }, { 0, 1, 1.618f }, { 0, -1, -1.618f }, { 0, 1, -1.618f },
    { 1.618f, 0, -1 }, { 1.618f, 0, 1 }, { -1.618f, 0, -1 }, { -1.618f, 0, 1 } };
static const uint8_t ICO_F[20][3] = {
    { 0, 11, 5 }, { 0, 5, 1 }, { 0, 1, 7 }, { 0, 7, 10 }, { 0, 10, 11 }, { 1, 5, 9 }, { 5, 11, 4 }, { 11, 10, 2 },
    { 10, 7, 6 }, { 7, 1, 8 }, { 3, 9, 4 }, { 3, 4, 2 }, { 3, 2, 6 }, { 3, 6, 8 }, { 3, 8, 9 }, { 4, 9, 5 },
    { 2, 4, 11 }, { 6, 2, 10 }, { 8, 6, 7 }, { 9, 8, 1 } };

static float bump(const float *d, float seed) {
    return 1 + 0.18f * sinf(d[0] * 3.1f + seed) * sinf(d[1] * 2.7f + seed * 1.7f) + 0.12f * sinf(d[2] * 4.3f - seed * 0.6f);
}

static void flat_tri(AqMesh *m, const float *a, const float *b, const float *c, const float *rgb, float caustic, float sway) {
    int base = aq_mesh_reserve(m, 3, 3);
    if (base < 0) return;
    float u[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, v[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] }, n[3];
    cross3(n, u, v); norm3(n);
    vset(&m->v[base], a, n, rgb, caustic, sway);
    vset(&m->v[base + 1], b, n, rgb, caustic, sway);
    vset(&m->v[base + 2], c, n, rgb, caustic, sway);
    tri(m, base, base + 1, base + 2);
}

static void rock(AqMesh *m, const float *c, float rad, float sy, const float *rgb, float seed) {
    for (int f = 0; f < 20; f++) {
        float v[6][3];
        for (int k = 0; k < 3; k++) { memcpy(v[k], ICO_V[ICO_F[f][k]], sizeof v[k]); norm3(v[k]); }
        for (int k = 0; k < 3; k++) {   /* midpoints */
            const float *a = v[k], *b = v[(k + 1) % 3];
            float mpt[3] = { a[0] + b[0], a[1] + b[1], a[2] + b[2] };
            norm3(mpt); memcpy(v[3 + k], mpt, sizeof mpt);
        }
        static const int sub[4][3] = { { 0, 3, 5 }, { 3, 1, 4 }, { 5, 4, 2 }, { 3, 4, 5 } };
        for (int s = 0; s < 4; s++) {
            float p[3][3];
            for (int k = 0; k < 3; k++) {
                const float *d = v[sub[s][k]];
                float b = bump(d, seed) * rad;
                p[k][0] = c[0] + d[0] * b;
                p[k][1] = c[1] + fmaxf(d[1], -0.35f) * b * sy;     /* flat bottom sunk in the sand */
                p[k][2] = c[2] + d[2] * b;
            }
            float shade = 0.9f + 0.1f * sinf(seed * 13 + (float)(f * 4 + s));
            float col[3] = { rgb[0] * shade, rgb[1] * shade, rgb[2] * shade };
            flat_tri(m, p[0], p[1], p[2], col, 0.9f, 0);
        }
    }
}

/* ---- plants: ribbons that bend and sway; the tip moves most ---- */

static void blade(AqMesh *m, const float *base, float h, float w, float dir, float bend, const float *rgb, int segs) {
    int b = aq_mesh_reserve(m, (segs + 1) * 2, segs * 6);
    if (b < 0) return;
    float side[3] = { cosf(dir), 0, -sinf(dir) }, lean[3] = { -side[2], 0, side[0] };
    for (int s = 0; s <= segs; s++) {
        float f = (float)s / (float)segs;
        float c[3] = { base[0] + lean[0] * bend * f * f * h, base[1] + h * f, base[2] + lean[2] * bend * f * f * h };
        float ww = w * (1 - 0.85f * f) * (s == 0 ? 0.9f : 1);
        float tang[3] = { lean[0] * bend * 2 * f, 1, lean[2] * bend * 2 * f }, n[3];
        cross3(n, side, tang); norm3(n);
        float tint = 0.75f + 0.35f * f;
        float col[3] = { rgb[0] * tint, rgb[1] * tint, rgb[2] * tint };
        float sway = powf(f, 1.5f);
        float l[3] = { c[0] - side[0] * ww, c[1], c[2] - side[2] * ww }, r[3] = { c[0] + side[0] * ww, c[1], c[2] + side[2] * ww };
        vset(&m->v[b + 2 * s], l, n, col, 0.6f, sway);
        vset(&m->v[b + 2 * s + 1], r, n, col, 0.6f, sway);
    }
    for (int s = 0; s < segs; s++) { int a = b + 2 * s; tri(m, a, a + 2, a + 1); tri(m, a + 1, a + 2, a + 3); }
}

/* ---- coral: branching (a 5-sided tube that forks), and brain coral (a ribbed dome) ---- */

static void tube(AqMesh *m, const float *p0, const float *p1, float r0, float r1, const float *rgb, float sway0, float sway1) {
    const int N = 5;
    int b = aq_mesh_reserve(m, N * 2, N * 6);
    if (b < 0) return;
    float ax[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] };
    norm3(ax);
    float ref[3] = { fabsf(ax[1]) < 0.9f ? 0.0f : 1.0f, fabsf(ax[1]) < 0.9f ? 1.0f : 0.0f, 0 }, u[3], v[3];
    cross3(u, ax, ref); norm3(u); cross3(v, ax, u);
    for (int k = 0; k < N; k++) {
        float a = (float)k * 2 * PI_F / N, n[3] = { u[0] * cosf(a) + v[0] * sinf(a), u[1] * cosf(a) + v[1] * sinf(a), u[2] * cosf(a) + v[2] * sinf(a) };
        float q0[3] = { p0[0] + n[0] * r0, p0[1] + n[1] * r0, p0[2] + n[2] * r0 }, q1[3] = { p1[0] + n[0] * r1, p1[1] + n[1] * r1, p1[2] + n[2] * r1 };
        float tip[3] = { fminf(1, rgb[0] * 1.15f + 0.05f), fminf(1, rgb[1] * 1.15f + 0.05f), fminf(1, rgb[2] * 1.15f + 0.05f) };
        vset(&m->v[b + k], q0, n, rgb, 0.8f, sway0);
        vset(&m->v[b + N + k], q1, n, tip, 0.8f, sway1);
    }
    for (int k = 0; k < N; k++) { int a = b + k, c = b + (k + 1) % N; tri(m, a, a + N, c); tri(m, c, a + N, c + N); }
}

static void branch(AqMesh *m, Rng *r, const float *p, const float *d, float len, float rad, int depth, const float *rgb) {
    float q[3] = { p[0] + d[0] * len, p[1] + d[1] * len, p[2] + d[2] * len };
    tube(m, p, q, rad, rad * 0.7f, rgb, 0, 0);
    if (depth <= 0) return;
    int kids = 2 + (rf(r) < 0.4f);
    for (int k = 0; k < kids; k++) {
        float a = rf(r) * 2 * PI_F, spread = 0.45f + rf(r) * 0.35f;
        float nd[3] = { d[0] + cosf(a) * spread, d[1], d[2] + sinf(a) * spread };
        norm3(nd);
        if (nd[1] < 0.25f) { nd[1] = 0.25f; norm3(nd); }
        branch(m, r, q, nd, len * (0.7f + rf(r) * 0.15f), rad * 0.7f, depth - 1, rgb);
    }
}

static void brain(AqMesh *m, const float *c, float rad, const float *rgb, float seed) {
    const int A = 12, B = 5;
    int b = aq_mesh_reserve(m, (A + 1) * (B + 1), A * B * 6);
    if (b < 0) return;
    for (int j = 0; j <= B; j++)
        for (int i = 0; i <= A; i++) {
            float th = (float)i / A * 2 * PI_F, ph = (float)j / B * PI_F * 0.5f;
            float n[3] = { cosf(th) * cosf(ph), sinf(ph), sinf(th) * cosf(ph) };
            float rr = rad * (1 + 0.07f * sinf(th * 9 + seed) * sinf(ph * 7));
            float p[3] = { c[0] + n[0] * rr, c[1] + n[1] * rr * 0.6f, c[2] + n[2] * rr };
            float k = 0.85f + 0.15f * sinf(th * 9 + ph * 5 + seed);
            float col[3] = { rgb[0] * k, rgb[1] * k, rgb[2] * k };
            vset(&m->v[b + j * (A + 1) + i], p, n, col, 0.9f, 0);
        }
    for (int j = 0; j < B; j++)
        for (int i = 0; i < A; i++) {
            int a = b + j * (A + 1) + i;
            tri(m, a, a + 1, a + A + 1); tri(m, a + 1, a + A + 2, a + A + 1);
        }
}

static int clear_of(const float *xz, const AqRock *rocks, int n, float r, const float *aer) {
    for (int i = 0; i < n; i++) {
        float dx = xz[0] - rocks[i].x, dz = xz[1] - rocks[i].z;
        if (dx * dx + dz * dz < (r + rocks[i].r) * (r + rocks[i].r)) return 0;
    }
    float dx = xz[0] - aer[0], dz = xz[1] - aer[2];
    return dx * dx + dz * dz > (r + 0.08f) * (r + 0.08f);
}

int aq_gen_decor(AqMesh *m, const AqTank *t, const AqGenLevel *lv, uint32_t seed, const float aerator[3], AqRock *rocks, int maxrocks) {
    Rng r = { seed ^ 0xa11ce };
    int nr = 0;
    int card = t->nsides <= 2;
    float scale = card ? 0.35f : 1;
    static const float ROCK[4][3] = { { 0.42f, 0.40f, 0.45f }, { 0.50f, 0.44f, 0.40f }, { 0.36f, 0.38f, 0.42f }, { 0.55f, 0.50f, 0.46f } };
    for (int tries = 0; nr < lv->rocks && nr < maxrocks && tries < 200; tries++) {
        float rad = (0.08f + rf(&r) * 0.12f) * scale, xz[2];
        { float u = rf(&r), v = rf(&r); aq_tank_point(t, u, v, rad + 0.05f, &xz[0], &xz[1]); }
        if (!clear_of(xz, rocks, nr, rad, aerator)) continue;
        float sy = 0.55f + rf(&r) * 0.4f;
        float c[3] = { xz[0], aq_floor_height(t, xz[0], xz[1]) + rad * 0.12f, xz[1] };
        rock(m, c, rad, sy, ROCK[nr % 4], rf(&r) * 10);
        rocks[nr] = (AqRock){ xz[0], xz[1], rad * 1.1f, rad * sy * 1.1f + 0.02f };
        nr++;
    }
    /* the aerator: a small round stone the bubbles come out of */
    {
        float c[3] = { aerator[0], aq_floor_height(t, aerator[0], aerator[2]) + 0.005f, aerator[2] };
        static const float grey[3] = { 0.30f, 0.32f, 0.36f };
        rock(m, c, 0.035f * (card ? 0.6f : 1), 0.55f, grey, 3.3f);
    }
    /* plants, mostly toward the walls (behind the fish when seen through a face) */
    for (int i = 0; i < lv->plants; i++) {
        float xz[2], u = 0.55f + rf(&r) * 0.45f, a = rf(&r);
        aq_tank_point(t, u * u, a, 0.06f, &xz[0], &xz[1]);
        if (!clear_of(xz, rocks, nr, 0.03f, aerator)) continue;
        int kelp = rf(&r) < 0.35f;
        float h = (kelp ? 0.45f + rf(&r) * 0.5f : 0.12f + rf(&r) * 0.22f) * t->half_h * 2 * (card ? 0.6f : 1);
        float rgb[3];
        hsv(kelp ? 0.16f + rf(&r) * 0.06f : 0.26f + rf(&r) * 0.1f, kelp ? 0.75f : 0.65f, 0.38f + rf(&r) * 0.2f, rgb);
        int blades = kelp ? 3 + (int)(rf(&r) * 3) : 5 + (int)(rf(&r) * 4);
        for (int k = 0; k < blades; k++) {
            float ox = (rf(&r) - 0.5f) * 0.06f, oz = (rf(&r) - 0.5f) * 0.06f;
            float bp[3] = { xz[0] + ox, 0, xz[1] + oz };
            bp[1] = aq_floor_height(t, bp[0], bp[2]) - 0.005f;
            float bh = h * (0.6f + rf(&r) * 0.5f), bw = (kelp ? 0.016f : 0.008f) * (card ? 0.6f : 1), dir = rf(&r) * 2 * PI_F;
            float bend = (rf(&r) - 0.5f) * 0.5f;
            /* the tip must stay inside the glass, with room for the shader's sway (0.062 at most) */
            float room = aq_wall_dist(t, bp[0], bp[2], NULL) - bw - 0.07f;
            if (room < 0) room = 0;
            if (fabsf(bend) * bh > room) bend = (bend < 0 ? -1.0f : 1.0f) * room / bh;
            blade(m, bp, bh, bw, dir, bend, rgb, kelp ? 8 : 5);
        }
    }
    /* coral: branching on the sand or a rock, and brain coral */
    static const float CORAL[5][3] = { { 1.0f, 0.44f, 0.57f }, { 1.0f, 0.62f, 0.37f }, { 0.78f, 0.49f, 1.0f }, { 1.0f, 0.82f, 0.45f }, { 0.36f, 0.85f, 0.80f } };
    for (int i = 0; i < lv->corals; i++) {
        float xz[2];
        /* a branching coral reaches about 2.6 × its first branch sideways; keep that inside the glass */
        { float u = rf(&r), v = rf(&r); aq_tank_point(t, u, v, card ? 0.04f : 0.32f, &xz[0], &xz[1]); }
        float y = aq_floor_height(t, xz[0], xz[1]);
        for (int k = 0; k < nr; k++) {   /* on a rock: sit on its top */
            float dx = xz[0] - rocks[k].x, dz = xz[1] - rocks[k].z;
            if (dx * dx + dz * dz < rocks[k].r * rocks[k].r * 0.5f) y = -t->half_h + rocks[k].h * 0.85f;
        }
        const float *col = CORAL[(i + (int)(seed % 5)) % 5];
        if (i % 3 == 2) {
            float c[3] = { xz[0], y, xz[1] };
            brain(m, c, (0.05f + rf(&r) * 0.04f) * scale, col, rf(&r) * 10);
        } else {
            Rng rr = { seed * 31u + (uint32_t)i * 7919u + 1 };
            float p[3] = { xz[0], y - 0.005f, xz[1] }, d[3] = { 0, 1, 0 };
            branch(m, &rr, p, d, (0.06f + rf(&r) * 0.04f) * scale * t->half_h / 0.56f, 0.012f * scale, 2, col);
        }
    }
    return nr;
}

/* ---- the stand-in fish ---- */

void aq_fishmesh_free(AqFishMesh *f) { free(f->v); free(f->i); memset(f, 0, sizeof *f); }

static void fweights(float x, uint8_t *j, uint8_t *w, const float *jx) {
    /* linear blend between the two joints around x (joints ordered head → tail, x decreasing) */
    j[0] = j[1] = j[2] = j[3] = 0; w[0] = 255; w[1] = w[2] = w[3] = 0;
    if (x >= jx[0]) return;
    for (int k = 0; k < 2; k++)
        if (x >= jx[k + 1]) {
            float f = (jx[k] - x) / (jx[k] - jx[k + 1]);
            j[0] = (uint8_t)k; j[1] = (uint8_t)(k + 1);
            w[1] = u8(f); w[0] = (uint8_t)(255 - w[1]);
            return;
        }
    j[0] = 2;
}

int aq_gen_fish(AqFishMesh *f, float hue, int stripes) {
    memset(f, 0, sizeof *f);
    const int RINGS = 12, AROUND = 10;
    int nbody = (RINGS + 1) * AROUND, nfin = 3 * 4;
    f->v = calloc((size_t)(nbody + nfin), sizeof *f->v);
    f->i = calloc((size_t)(RINGS * AROUND * 6 + nfin), sizeof *f->i);
    if (!f->v || !f->i) { aq_fishmesh_free(f); return -1; }
    f->njoints = 3;
    f->joint_x[0] = 0.15f; f->joint_x[1] = -0.1f; f->joint_x[2] = -0.35f;
    float body[3], belly[3], fin[3];
    hsv(hue, 0.85f, 0.95f, body);
    hsv(hue, 0.35f, 1.0f, belly);
    hsv(hue + 0.03f, 0.7f, 1.0f, fin);
    for (int ri = 0; ri <= RINGS; ri++) {
        float u = (float)ri / RINGS, x = 0.5f - u * 0.92f;
        float h = 0.2f * sinf(PI_F * powf(u, 0.75f)) * (1 - 0.35f * u) + 0.012f, w = h * 0.5f;
        for (int a = 0; a < AROUND; a++) {
            float th = (float)a / AROUND * 2 * PI_F;
            AqFishVtx *v = &f->v[ri * AROUND + a];
            v->p[0] = x; v->p[1] = cosf(th) * h; v->p[2] = sinf(th) * w;
            v->n[0] = 0.25f * (u < 0.5f ? 1.0f : -1.0f); v->n[1] = cosf(th) / (h > 0 ? 1 : 1); v->n[2] = sinf(th) * 2;
            norm3(v->n);
            float k = 0.5f + 0.5f * cosf(th);          /* back dark, belly light */
            float c[3];
            for (int i = 0; i < 3; i++) c[i] = body[i] * k + belly[i] * (1 - k);
            if (stripes && (fabsf(u - 0.25f) < 0.04f || fabsf(u - 0.55f) < 0.04f)) c[0] = c[1] = c[2] = 0.97f;
            if (ri == 2 && (a == 2 || a == 8)) c[0] = c[1] = c[2] = 0.05f;   /* eyes */
            v->c[0] = u8(c[0]); v->c[1] = u8(c[1]); v->c[2] = u8(c[2]); v->c[3] = 255;
            fweights(x, v->j, v->w, f->joint_x);
        }
    }
    for (int ri = 0; ri < RINGS; ri++)
        for (int a = 0; a < AROUND; a++) {
            int p = ri * AROUND + a, q = ri * AROUND + (a + 1) % AROUND;
            f->i[f->ni++] = (uint16_t)p; f->i[f->ni++] = (uint16_t)(p + AROUND); f->i[f->ni++] = (uint16_t)q;
            f->i[f->ni++] = (uint16_t)q; f->i[f->ni++] = (uint16_t)(p + AROUND); f->i[f->ni++] = (uint16_t)(q + AROUND);
        }
    f->nv = nbody;
    /* fins: tail (two triangles), dorsal, and a ventral one */
    static const float FIN[4][3][3] = {
        { { -0.40f, 0, 0 }, { -0.62f, 0.16f, 0 }, { -0.55f, 0.0f, 0 } },
        { { -0.40f, 0, 0 }, { -0.55f, 0.0f, 0 }, { -0.62f, -0.16f, 0 } },
        { { 0.15f, 0.18f, 0 }, { -0.20f, 0.12f, 0 }, { -0.12f, 0.26f, 0 } },
        { { 0.05f, -0.16f, 0 }, { -0.15f, -0.10f, 0 }, { -0.12f, -0.21f, 0 } } };
    for (int k = 0; k < 4; k++)
        for (int c = 0; c < 3; c++) {
            AqFishVtx *v = &f->v[f->nv];
            memcpy(v->p, FIN[k][c], sizeof v->p);
            v->n[0] = 0; v->n[1] = 0; v->n[2] = 1;
            v->c[0] = u8(fin[0]); v->c[1] = u8(fin[1]); v->c[2] = u8(fin[2]); v->c[3] = 255;
            fweights(v->p[0], v->j, v->w, f->joint_x);
            f->i[f->ni++] = (uint16_t)f->nv++;
        }
    return 0;
}
