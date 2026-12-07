/* aquarium.c — the Cube's interior: a reef tank with skinned fish (GLES2). See aquarium.h. */
#include "aquarium.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "cube/aquagen.h"
#include "cube/aquasim.h"
#include "cube/aquaspecies.h"
#include "cube/gltf.h"

#ifndef AQUA_NO_CODESIG
#include "sec/codesig.h"
#include "cube/modelhost.h"
#include "cube/aquacomm.h"
#endif

#define PI_F 3.14159265f
#define AQ_SEED 0x0c0ffee5u
#define LOG(...) fprintf(stderr, "aquarium: " __VA_ARGS__)
#define GL_ONLY __attribute__((unused))   /* used by the GL path only (a build without GPU has no aquarium) */

GL_ONLY static double now_ms_c(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6; }

/* ---- loading models (no GL) ---- */

#ifndef AQUA_NO_CODESIG
static char *load_signed(const char *rel, size_t max, size_t *len, char *why, size_t whylen) {
    const char *root = codesig_root();
    char path[512];
    if (!root || snprintf(path, sizeof path, "%s/%s", root, rel) >= (int)sizeof path) { snprintf(why, whylen, "no root"); return NULL; }
    return codesig_load(path, max, len, why, whylen);
}
static AquaLoadFn loader = load_signed;
#else
static AquaLoadFn loader = NULL;
#endif

#ifdef AQUA_NO_CODESIG
/* tests only (aquarium-render, cube-bench: built with AQUA_NO_CODESIG): lord-server has no way to read a model other
 * than through codesig_load */
void aquarium_set_loader(AquaLoadFn fn) { loader = fn; }
#endif

#ifndef AQUA_NO_CODESIG
/* A community theme that supports the cube may ship its own models (aquacomm.h): each goes through the sandboxed
 * lord-model only, all of them once, when the first one is asked for. One it doesn't ship, or that lord-model refused,
 * is LordOS's own signed model below. The read of them all is one blocking pass (aquacomm_prefetch), so it gets less
 * than the stall watchdog's 2 s (wdog.h WDOG_STALL_MS); what doesn't fit is LordOS's own model. */
#define AQUA_COMM_BUDGET_MS 1000
static int community_model(const char *name, GltfModel *m) {
    if (!aquacomm_active()) return -1;
    const char *names[AQUACOMM_NAMES_MAX];
    int n = 0;
    for (int k = 0; k < aq_fish_nkinds && n < AQUACOMM_NAMES_MAX; k++) names[n++] = aq_fish_kinds[k].file;
    for (int k = 0; k < aq_prop_nkinds && n < AQUACOMM_NAMES_MAX; k++) names[n++] = aq_prop_kinds[k].file;
    aquacomm_prefetch(names, n, AQUA_COMM_BUDGET_MS);
    return aquacomm_take(name, m);
}
#endif

/* a model's bytes, through the signature check (codesig_load); NULL when missing or refused */
static char *model_bytes(const char *name, size_t *len) {
    char rel[128], why[160];
    *len = 0;
    snprintf(rel, sizeof rel, AQUA_DIR "/%s.glb", name);
    if (!loader) return NULL;
    char *buf = loader(rel, GLTF_FILE_MAX, len, why, sizeof why);
    if (!buf) LOG("%s: not loaded (%s)\n", rel, why);
    return buf;
}
static int load_model(const char *name, GltfModel *m) {
    size_t len = 0;
    memset(m, 0, sizeof *m);
#ifndef AQUA_NO_CODESIG
    if (!community_model(name, m)) return 0;
#endif
    char *buf = model_bytes(name, &len);
    if (!buf) return -1;
    char err[200];
    int rc = gltf_parse_glb((const uint8_t *)buf, len, m, err, sizeof err);
    free(buf);
    if (rc) { LOG(AQUA_DIR "/%s.glb: refused (%s)\n", name, err); gltf_free(m); return -1; }
    return 0;
}

/* ---- small matrix helpers (column-major) ---- */

static void aqm_id(float *m) { memset(m, 0, 16 * sizeof *m); m[0] = m[5] = m[10] = m[15] = 1; }
static void aqm_mul(float *o, const float *a, const float *b) {
    float r[16];
    for (int c = 0; c < 4; c++) for (int rw = 0; rw < 4; rw++) {
        float s = 0;
        for (int k = 0; k < 4; k++) s += a[k * 4 + rw] * b[c * 4 + k];
        r[c * 4 + rw] = s;
    }
    memcpy(o, r, sizeof r);
}
static void aqm_translate(float *m, float x, float y, float z) { aqm_id(m); m[12] = x; m[13] = y; m[14] = z; }
static void aqm_scale(float *m, float s) { aqm_id(m); m[0] = m[5] = m[10] = s; }
static void aqm_rot(float *m, int axis, float a) {   /* 0 = X, 1 = Y, 2 = Z */
    aqm_id(m);
    float c = cosf(a), s = sinf(a);
    int i = (axis + 1) % 3, j = (axis + 2) % 3;
    m[i * 4 + i] = c; m[i * 4 + j] = s; m[j * 4 + i] = -s; m[j * 4 + j] = c;
}
static void xform(const float *m, const float *p, float w, float *o) {
    for (int k = 0; k < 3; k++) o[k] = m[k] * p[0] + m[4 + k] * p[1] + m[8 + k] * p[2] + m[12 + k] * w;
}
static int aqm_inv(float *o, const float *m) {
    float inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    if (fabsf(det) < 1e-20f) return -1;
    for (int i = 0; i < 16; i++) o[i] = inv[i] / det;
    return 0;
}
static float srgb(float c) { return c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1 / 2.4f) - 0.055f; }
static uint8_t u8c(float v) { return (uint8_t)(v < 0 ? 0 : v > 1 ? 255 : (int)(v * 255 + 0.5f)); }

/* ---- a fish model on the CPU: the glTF turned into our vertex format, oriented +X, unit length ---- */

typedef struct {
    int ok;                 /* 1 = from the pack's model, 2 = stand-in */
    GltfModel g;            /* ok == 1 */
    int a_norm, a_fast, a_bite;
    float norm[16];         /* model space → fish space (+X forward, centred, length 1) */
    AqFishMesh mesh;
    int njoints;
    float joint_x[4];       /* stand-in pivots */
    unsigned vbo, ibo;      /* GL names, 0 = not uploaded */
    int tris;
} FishModel;

typedef struct {
    int ok;
    AqMesh mesh;            /* baked rest pose, model space */
    float bmin[3], bmax[3];
    unsigned vbo, ibo;
} PropModel;

/* the vertex colour of a primitive's vertex: material × vertex colour × the texture at its UV (the pack's
 * textures are palettes, one flat colour per material, so per-vertex colour loses nothing) */
static void prim_colour(const GltfModel *m, const GltfPrim *p, int i, uint8_t *out) {
    float c[4] = { 1, 1, 1, 1 };
    if (p->material >= 0) {
        const GltfMaterial *mt = &m->mats[p->material];
        for (int k = 0; k < 4; k++) c[k] = mt->color[k];
        if (mt->image >= 0 && p->uv) {
            const GltfImage *im = &m->images[mt->image];
            float u = p->uv[2 * i] - floorf(p->uv[2 * i]), v = p->uv[2 * i + 1] - floorf(p->uv[2 * i + 1]);
            int x = (int)(u * (float)im->w), y = (int)(v * (float)im->h);
            if (x >= im->w) x = im->w - 1;
            if (y >= im->h) y = im->h - 1;
            const uint8_t *px = im->rgba + ((size_t)y * (size_t)im->w + (size_t)x) * 4;
            for (int k = 0; k < 3; k++) { float l = px[k] / 255.0f; c[k] *= l <= 0.04045f ? l / 12.92f : powf((l + 0.055f) / 1.055f, 2.4f); }
        }
    }
    if (p->col) for (int k = 0; k < 4; k++) c[k] *= p->col[4 * i + k];
    if (p->material >= 0) for (int k = 0; k < 3; k++) c[k] += m->mats[p->material].emissive[k];   /* the anglerfish's lure */
    for (int k = 0; k < 3; k++) out[k] = u8c(srgb(c[k]));
    out[3] = 255;
}

/* Turns a skinned glTF into one AqFishMesh. Unskinned primitives (eyes as separate meshes) ride on joint 0 with
 * their rest transform baked in. -1 when it does not fit (too many joints or vertices). */
static int fish_from_gltf(FishModel *fm) {
    GltfModel *m = &fm->g;
    if (!m->has_skin || m->skin.njoints > AQUA_JOINTS_MAX) return -1;
    int nv = 0, ni = 0;
    for (int i = 0; i < m->nprims; i++) { nv += m->prims[i].nverts; ni += m->prims[i].nidx; }
    if (nv > 65535 || nv <= 0) return -1;
    AqFishMesh *f = &fm->mesh;
    f->v = calloc((size_t)nv, sizeof *f->v);
    f->i = calloc((size_t)ni, sizeof *f->i);
    if (!f->v || !f->i) return -1;
    float (*trs)[10] = malloc((size_t)m->nnodes * sizeof *trs);
    float (*world)[16] = malloc((size_t)m->nnodes * sizeof *world);
    float pal[GLTF_JOINTS_MAX][12];
    if (!trs || !world) { free(trs); free(world); return -1; }
    gltf_sample(m, -1, 0, trs);
    gltf_world(m, (const float (*)[10])trs, world);
    gltf_palette(m, (const float (*)[16])world, pal);
    float p0[16], p0inv[16];
    aqm_id(p0);
    for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++) p0[c * 4 + r] = pal[0][r * 4 + c];
    if (aqm_inv(p0inv, p0)) aqm_id(p0inv);
    for (int pi = 0; pi < m->nprims; pi++) {
        const GltfPrim *p = &m->prims[pi];
        float bake[16];
        if (!p->skinned) aqm_mul(bake, p0inv, world[p->node]);
        for (int i = 0; i < p->nverts; i++) {
            AqFishVtx *v = &f->v[f->nv + i];
            if (p->skinned) {
                memcpy(v->p, p->pos + 3 * i, sizeof v->p);
                memcpy(v->n, p->nrm + 3 * i, sizeof v->n);
                int sum = 0;
                for (int k = 0; k < 4; k++) { v->j[k] = p->jnt[4 * i + k]; v->w[k] = u8c(p->wgt[4 * i + k]); sum += v->w[k]; }
                v->w[0] = (uint8_t)(v->w[0] + (255 - sum));   /* weights sum to exactly 255 */
            } else {
                xform(bake, p->pos + 3 * i, 1, v->p);
                xform(bake, p->nrm + 3 * i, 0, v->n);
                float l = sqrtf(v->n[0] * v->n[0] + v->n[1] * v->n[1] + v->n[2] * v->n[2]);
                if (l > 1e-9f) for (int k = 0; k < 3; k++) v->n[k] /= l;
                v->w[0] = 255;
            }
            prim_colour(m, p, i, v->c);
        }
        for (int i = 0; i < p->nidx; i++) f->i[f->ni + i] = (uint16_t)(p->idx[i] + f->nv);
        f->nv += p->nverts; f->ni += p->nidx;
    }
    f->njoints = m->skin.njoints;
    fm->njoints = f->njoints;
    fm->tris = f->ni / 3;
    /* orientation: the body's long axis is the bounding box's longest horizontal side; the tail is the end that
     * moves most while it swims */
    float ext[3];
    for (int k = 0; k < 3; k++) ext[k] = m->bmax[k] - m->bmin[k];
    int ax = ext[0] >= ext[2] ? 0 : 2;
    float c[3] = { (m->bmin[0] + m->bmax[0]) / 2, (m->bmin[1] + m->bmax[1]) / 2, (m->bmin[2] + m->bmax[2]) / 2 };
    double mv_lo = 0, mv_hi = 0;
    if (fm->a_norm >= 0) {
        float dur = m->anims[fm->a_norm].duration;
        for (int s = 0; s < 6; s++) {
            gltf_sample(m, fm->a_norm, dur * (float)s / 6, trs);
            gltf_world(m, (const float (*)[10])trs, world);
            float pa[GLTF_JOINTS_MAX][12];
            gltf_palette(m, (const float (*)[16])world, pa);
            for (int i = 0; i < f->nv; i += 3) {
                const AqFishVtx *v = &f->v[i];
                float o[3] = { 0, 0, 0 };
                for (int k = 0; k < 4; k++) {
                    if (!v->w[k]) continue;
                    const float *r = pa[v->j[k]];
                    for (int q = 0; q < 3; q++) o[q] += v->w[k] / 255.0f * (r[4 * q] * v->p[0] + r[4 * q + 1] * v->p[1] + r[4 * q + 2] * v->p[2] + r[4 * q + 3]);
                }
                float d = (o[0] - v->p[0]) * (o[0] - v->p[0]) + (o[1] - v->p[1]) * (o[1] - v->p[1]) + (o[2] - v->p[2]) * (o[2] - v->p[2]);
                if (v->p[ax] < c[ax]) mv_lo += d; else mv_hi += d;
            }
        }
    }
    float head_sign = mv_lo >= mv_hi ? 1.0f : -1.0f;   /* the head is at the end that moves less */
    if (getenv("AQUA_DEBUG")) LOG("fish axis %c, head toward %c (motion %.3g vs %.3g), extents %.2f %.2f %.2f\n", ax ? 'Z' : 'X', head_sign > 0 ? '+' : '-', mv_hi, mv_lo, ext[0], ext[1], ext[2]);
    float len = ext[ax] > 1e-6f ? ext[ax] : 1;
    float T[16], R[16], S[16], tmp[16];
    aqm_translate(T, -c[0], -c[1], -c[2]);
    /* bring +head_sign along axis ax onto +X */
    if (ax == 0) aqm_rot(R, 1, head_sign > 0 ? 0 : PI_F);
    else aqm_rot(R, 1, head_sign > 0 ? PI_F / 2 : -PI_F / 2);   /* aqm_rot(Y, a) takes +Z to (sin a, 0, cos a) */
    aqm_scale(S, 1 / len);
    aqm_mul(tmp, R, T);
    aqm_mul(fm->norm, S, tmp);
    /* the rotation sign convention is checked once: +head must land on +X */
    float head[3] = { c[0], c[1], c[2] }, hx[3];
    head[ax] += head_sign * len * 0.5f;
    xform(fm->norm, head, 1, hx);
    if (hx[0] < 0) { aqm_rot(R, 1, PI_F); aqm_mul(fm->norm, R, fm->norm); }
    free(trs); free(world);
    return 0;
}

/* a prop: every primitive at its rest pose, baked to static vertices */
static int prop_from_gltf(PropModel *pm, const GltfModel *m) {
    aq_mesh_init(&pm->mesh);
    float (*trs)[10] = malloc((size_t)m->nnodes * sizeof *trs);
    float (*world)[16] = malloc((size_t)m->nnodes * sizeof *world);
    float pal[GLTF_JOINTS_MAX][12];
    if (!trs || !world) { free(trs); free(world); return -1; }
    gltf_sample(m, -1, 0, trs);
    gltf_world(m, (const float (*)[10])trs, world);
    int nj = gltf_palette(m, (const float (*)[16])world, pal);
    for (int pi = 0; pi < m->nprims; pi++) {
        const GltfPrim *p = &m->prims[pi];
        int base = aq_mesh_reserve(&pm->mesh, p->nverts, p->nidx);
        if (base < 0) break;
        for (int i = 0; i < p->nverts; i++) {
            AqVtx *v = &pm->mesh.v[base + i];
            if (p->skinned && nj) {
                float o[3] = { 0, 0, 0 }, n[3] = { 0, 0, 0 };
                for (int k = 0; k < 4; k++) {
                    float w = p->wgt[4 * i + k];
                    const float *r = pal[p->jnt[4 * i + k]], *q = p->pos + 3 * i, *qn = p->nrm + 3 * i;
                    for (int a = 0; a < 3; a++) {
                        o[a] += w * (r[4 * a] * q[0] + r[4 * a + 1] * q[1] + r[4 * a + 2] * q[2] + r[4 * a + 3]);
                        n[a] += w * (r[4 * a] * qn[0] + r[4 * a + 1] * qn[1] + r[4 * a + 2] * qn[2]);
                    }
                }
                memcpy(v->p, o, sizeof o); memcpy(v->n, n, sizeof n);
            } else {
                xform(world[p->node], p->pos + 3 * i, 1, v->p);
                xform(world[p->node], p->nrm + 3 * i, 0, v->n);
            }
            float l = sqrtf(v->n[0] * v->n[0] + v->n[1] * v->n[1] + v->n[2] * v->n[2]);
            if (l > 1e-9f) for (int k = 0; k < 3; k++) v->n[k] /= l;
            prim_colour(m, p, i, v->c);
            v->c[3] = 230;
            v->sway = 0;
        }
        for (int i = 0; i < p->nidx; i++) pm->mesh.i[pm->mesh.ni++] = (uint16_t)(p->idx[i] + base);
    }
    free(trs); free(world);
    if (pm->mesh.full || !pm->mesh.nv) { aq_mesh_free(&pm->mesh); return -1; }
    for (int k = 0; k < 3; k++) { pm->bmin[k] = 1e30f; pm->bmax[k] = -1e30f; }
    for (int i = 0; i < pm->mesh.nv; i++)
        for (int k = 0; k < 3; k++) { pm->bmin[k] = fminf(pm->bmin[k], pm->mesh.v[i].p[k]); pm->bmax[k] = fmaxf(pm->bmax[k], pm->mesh.v[i].p[k]); }
    pm->ok = 1;
    return 0;
}

/* Every model of the pack through the same conversion the scene uses (no GL): fish must be skinned with at most
 * AQUA_JOINTS_MAX joints, fit 16-bit indices and have a swim clip; props must bake. For tests and the asset check. */
int aquarium_check_models(int *fish_ok, int *props_ok, int verbose) {
    *fish_ok = *props_ok = 0;
    for (int k = 0; k < aq_fish_nkinds; k++) {
        FishModel fm;
        memset(&fm, 0, sizeof fm);
        if (load_model(aq_fish_kinds[k].file, &fm.g)) continue;
        fm.a_norm = gltf_find_anim(&fm.g, "Swimming_Normal");
        fm.a_fast = gltf_find_anim(&fm.g, "Swimming_Fast");
        fm.a_bite = gltf_find_anim(&fm.g, "Attack");
        int ok = fm.a_norm >= 0 && !fish_from_gltf(&fm);
        if (verbose) printf("  %-16s %s joints %d tris %5d clips normal/fast/bite %d/%d/%d anims %d\n", aq_fish_kinds[k].file, ok ? "ok " : "BAD",
                            fm.g.skin.njoints, fm.tris, fm.a_norm, fm.a_fast, fm.a_bite, fm.g.nanims);
        *fish_ok += ok;
        aq_fishmesh_free(&fm.mesh);
        gltf_free(&fm.g);
    }
    for (int k = 0; k < aq_prop_nkinds; k++) {
        GltfModel g;
        PropModel pm;
        memset(&pm, 0, sizeof pm);
        if (load_model(aq_prop_kinds[k].file, &g)) continue;
        int ok = !prop_from_gltf(&pm, &g);
        if (verbose) printf("  %-16s %s tris %5d\n", aq_prop_kinds[k].file, ok ? "ok " : "BAD", pm.mesh.ni / 3);
        *props_ok += ok;
        aq_mesh_free(&pm.mesh);
        gltf_free(&g);
    }
    return *fish_ok == aq_fish_nkinds && *props_ok == aq_prop_nkinds ? 0 : -1;
}

/* ---- the scene state (one per process: there is one GL context at a time) ---- */

typedef struct {
    int prop;               /* index in aq_prop_kinds */
    float model[16];        /* placement: model space → tank */
    int bob;                /* the boat bobs on the surface */
} Placed;

#define PLACED_MAX 8

static struct {
    int gl;                         /* GL objects made in this context */
    int quality, nfaces, fish_req;
    float apothem, half_h, card_w;
    int built;                      /* environment built for the values above */
    AqSim sim;
    AqSpecies sp[64];
    int pick[64], npick;
    FishModel fish[64];             /* by aq_fish_kinds index; loaded lazily */
    PropModel props[32];            /* by aq_prop_kinds index */
    Placed placed[PLACED_MAX]; int nplaced;
    AqMesh floor, decor;
    unsigned floor_vbo, floor_ibo, decor_vbo, decor_ibo, ray_vbo, surf_vbo, bub_vbo;
    int floor_ni, decor_ni, surf_n, ray_n;
    unsigned prog[3][6];            /* per quality: sand, static, fish, rays, points, surface */
    unsigned pvs[3][6], pfs[3][6];  /* compiled shaders waiting for their link (programs made a step at a time) */
    unsigned char pstage[3][6];     /* 0 nothing, 1 vertex shader compiled, 2 fragment too, 3 linked */
    unsigned char pready[3], pfail[3];
    double last_time;
    int has_time;
    int warm;                       /* one-off work in this draw (aq_warming) */
    AquaStats st;
    unsigned comm_gen;              /* aquacomm_generation() the models were loaded for */
} A;

enum { P_SAND, P_STATIC, P_FISH, P_RAYS, P_POINTS, P_SURF, P_N };

/* ---- simulation side (no GL) ---- */

static void tank_of(AqTank *t) {
    t->nsides = A.nfaces;
    t->apothem = A.apothem;
    t->half_h = A.half_h;
    t->card_half_w = A.card_w;
}

GL_ONLY static const int FISH_CAP[3] = { 20, 35, 60 };
GL_ONLY static const int BUBBLES[3] = { 40, 80, 140 };
GL_ONLY static const int RAYS[3] = { 3, 6, 9 };

int aquarium_feed(float x, float z) {
    if (!A.built) return 0;
    return aq_sim_feed(&A.sim, x, z, 8);
}
int aquarium_feed_ray(const float o[3], const float d[3]) {
    if (!A.built || fabsf(d[1]) < 1e-5f) return 0;
    float t = (A.half_h - o[1]) / d[1];
    if (t < 0) return 0;
    return aquarium_feed(o[0] + d[0] * t, o[2] + d[2] * t);
}
void aquarium_tap(const float p[3]) { if (A.built) aq_sim_scare(&A.sim, p, 0.35f); }
void aquarium_warm(float seconds) { for (float t = 0; A.built && t < seconds; t += 0.05f) aq_sim_step(&A.sim, 0.05f); }
void aquarium_stats(AquaStats *s) { *s = A.st; }

static float rnd32(uint32_t *r) { uint32_t x = *r ? *r : 1; x ^= x << 13; x ^= x >> 17; x ^= x << 5; *r = x; return (float)(x >> 8) / 16777216.0f; }

/* ---- preparing before the cube opens (scene.h prepare; cube VM QA 2026-12-06: the first open read 52 models and
 * compiled 21 programs inside one frame, 3.4 s on a VM) ----
 * Once armed (the first aq_prepare), draw never reads a model: one not ready yet is asked for here and left out of the
 * frame (a fish species, a prop, the worm) until it is. The bytes still come only through the signature check
 * (model_bytes: codesig_load); lord-server parses them in the sandboxed helper lord-model, PREP_JOBS at a time, and
 * reads the answer between frames (modelhost.h: non-blocking, re-validated by modelblob_decode). Without the helper
 * (a test build, a broken install) the signed bytes are parsed here as before, one model per step. */
enum { PREP_FISH = 1, PREP_PROP = 2 };
enum { PI_QUEUED, PI_RUNNING, PI_DONE };
#define PREP_MAX 112
#define PREP_JOBS 2
typedef struct {
    int what, kind, state;
#ifndef AQUA_NO_CODESIG
    LordModelJob job;
#endif
} PrepItem;
static struct {
    int armed;                      /* aq_prepare ran: draw never reads a model or compiles now */
    int n, running, fish;
    int helper;                     /* 1 lord-model, 0 parse here (no helper, or a test build) */
    int props_changed;              /* a prop became ready: place them again */
    PrepItem it[PREP_MAX];
} PR = {
#ifndef AQUA_NO_CODESIG
    .helper = 1,
#endif
    .fish = -1 };

GL_ONLY static void prep_want(int what, int kind) {
    for (int i = 0; i < PR.n; i++) if (PR.it[i].what == what && PR.it[i].kind == kind) return;
    if (PR.n >= PREP_MAX) return;
    PrepItem *it = &PR.it[PR.n++];
    memset(it, 0, sizeof *it);
    it->what = what;
    it->kind = kind;
    it->state = PI_QUEUED;
}

GL_ONLY static void place_props(uint32_t seed) {
    A.nplaced = 0;
    AqTank t; tank_of(&t);
    uint32_t r = seed ^ 0x9e37u;
    int want[PLACED_MAX], nw = 0;
    int card = A.nfaces <= 2;
    /* two lures and a rod on the sand, the toy boat on the surface; a sunken pier at high quality */
    int lures = card ? 1 : 2;
    for (int i = 0; i < lures; i++) want[nw++] = (int)(rnd32(&r) * 6);                    /* Lure_1..6 */
    if (!card) want[nw++] = 6 + (int)(rnd32(&r) * 5);                                      /* FishingRod_Lvl1..5 */
    if (!card) want[nw++] = 12;                                                        /* Boat */
    if (!card && A.quality == CUBE_SQ_HIGH) want[nw++] = 15;                            /* Dock_Stairs */
    for (int w = 0; w < nw && A.nplaced < PLACED_MAX; w++) {
        int k = want[w];
        PropModel *pm = &A.props[k];
        if (!pm->ok) {
            if (PR.armed) { prep_want(PREP_PROP, k); continue; }     /* placed again when it is ready */
            GltfModel g;
            if (load_model(aq_prop_kinds[k].file, &g)) continue;
            int rc = prop_from_gltf(pm, &g);
            gltf_free(&g);
            if (rc) continue;
        }
        float ext[3], c[3];
        for (int q = 0; q < 3; q++) { ext[q] = pm->bmax[q] - pm->bmin[q]; c[q] = (pm->bmin[q] + pm->bmax[q]) / 2; }
        float longest = fmaxf(ext[0], fmaxf(ext[1], ext[2]));
        if (longest < 1e-6f) continue;
        float s = aq_prop_kinds[k].len * (card ? 0.4f : 1) / longest;
        int kind = aq_prop_kinds[k].kind;
        float M[16], T0[16], S[16], R1[16], R2[16], T1[16], tmp[16];
        aqm_translate(T0, -c[0], -c[1], -c[2]);
        aqm_scale(S, s);
        aqm_id(R1);
        if ((kind == AQ_PROP_ROD || kind == AQ_PROP_LURE) && ext[1] >= ext[0] && ext[1] >= ext[2]) aqm_rot(R1, 2, PI_F / 2);  /* lay it down */
        float yaw = rnd32(&r) * 2 * PI_F;
        aqm_rot(R2, 1, yaw);
        float footprint = 0.5f * aq_prop_kinds[k].len * (card ? 0.4f : 1);
        float x = 0, z = 0, y;
        if (kind == AQ_PROP_BOAT) {
            { float u = rnd32(&r) * 0.5f, v = rnd32(&r); aq_tank_point(&t, u, v, footprint + 0.05f, &x, &z); }
            float hull = ext[1] * s;
            y = A.half_h - 0.01f + hull * 0.15f;           /* the keel under the water, the deck just over it */
        } else if (kind == AQ_PROP_DOCK) {
            { float u = 0.92f + rnd32(&r) * 0.08f, v = rnd32(&r); aq_tank_point(&t, u, v, footprint + 0.05f, &x, &z); }   /* against the back glass */
            float tilt[16]; aqm_rot(tilt, 2, 0.18f);
            aqm_mul(R1, tilt, R1);
            y = aq_floor_height(&t, x, z) + ext[1] * s * 0.3f;  /* half sunk in the sand */
        } else {
            { float u = rnd32(&r), v = rnd32(&r); aq_tank_point(&t, u, v, footprint + 0.05f, &x, &z); }
            float tilt[16]; aqm_rot(tilt, 0, (rnd32(&r) - 0.5f) * 0.4f);
            aqm_mul(R1, tilt, R1);
            float h = (ext[0] < ext[1] && ext[1] >= ext[2] && (kind == AQ_PROP_ROD || kind == AQ_PROP_LURE) ? ext[0] : ext[1]) * s;
            y = aq_floor_height(&t, x, z) + h * 0.3f;          /* resting, a little buried */
        }
        aqm_translate(T1, x, y, z);
        aqm_mul(tmp, S, T0); aqm_mul(M, R1, tmp); aqm_mul(tmp, R2, M); aqm_mul(M, T1, tmp);
        Placed *pl = &A.placed[A.nplaced++];
        pl->prop = k;
        memcpy(pl->model, M, sizeof M);
        pl->bob = kind == AQ_PROP_BOAT;
    }
    A.st.props = A.nplaced;
}

/* fish kind `kind` from its parsed model (g: taken; NULL when missing or refused), or the procedural stand-in */
GL_ONLY static FishModel *fish_adopt(int kind, GltfModel *g) {
    FishModel *fm = &A.fish[kind];
    memset(fm, 0, sizeof *fm);
    A.warm = 1;                     /* a model checked and converted now */
    if (g) {
        fm->g = *g;
        memset(g, 0, sizeof *g);
        fm->a_norm = gltf_find_anim(&fm->g, "Swimming_Normal");
        fm->a_fast = gltf_find_anim(&fm->g, "Swimming_Fast");
        fm->a_bite = gltf_find_anim(&fm->g, "Attack");
        if (fm->a_norm < 0) fm->a_norm = fm->g.nanims ? 0 : -1;
        if (!fish_from_gltf(fm)) { fm->ok = 1; A.st.models_loaded++; return fm; }
        LOG("%s: does not fit (joints %d, max %d)\n", aq_fish_kinds[kind].file, fm->g.skin.njoints, AQUA_JOINTS_MAX);
        aq_fishmesh_free(&fm->mesh);
        gltf_free(&fm->g);
        A.st.models_refused++;
    }
    memset(fm, 0, sizeof *fm);
    const char *n = aq_fish_kinds[kind].file;
    if (aq_gen_fish(&fm->mesh, aq_fish_kinds[kind].hue, strstr(n, "Clown") != NULL)) return NULL;
    fm->ok = 2;
    fm->njoints = fm->mesh.njoints;
    memcpy(fm->joint_x, fm->mesh.joint_x, sizeof fm->joint_x);
    aqm_id(fm->norm);
    fm->tris = fm->mesh.ni / 3;
    A.st.standins++;
    return fm;
}

GL_ONLY static FishModel *fish_model(int kind) {
    FishModel *fm = &A.fish[kind];
    if (fm->ok) return fm;
    if (PR.armed) { prep_want(PREP_FISH, kind); return NULL; }     /* not in this frame: aq_prepare brings it */
    GltfModel g;
    return fish_adopt(kind, load_model(aq_fish_kinds[kind].file, &g) ? NULL : &g);
}

/* an item's model arrived (g: taken), or will not (NULL) */
GL_ONLY static void prep_finish(PrepItem *it, GltfModel *g) {
    it->state = PI_DONE;
    if (it->what == PREP_FISH) {
        if (!A.fish[it->kind].ok) fish_adopt(it->kind, g);
        else if (g) gltf_free(g);
        return;
    }
    PropModel *pm = &A.props[it->kind];
    if (g) {
        if (!pm->ok) prop_from_gltf(pm, g);
        gltf_free(g);
    }
    A.warm = 1;
    PR.props_changed = 1;
}

/* models: the helpers' answers read, new ones started, until the deadline. 1 more to come. */
GL_ONLY static int prep_models(double deadline) {
    int more = 0;
#ifndef AQUA_NO_CODESIG
    for (int i = 0; i < PR.n; i++) {
        PrepItem *it = &PR.it[i];
        if (it->state != PI_RUNNING) continue;
        if (now_ms_c() >= deadline) { more = 1; break; }
        GltfModel g;
        char err[160];
        int r = lordmodel_poll(&it->job, &g, err, sizeof err);
        if (r == 1) { more = 1; continue; }
        PR.running--;
        if (r) LOG("%s.glb: refused (%s)\n", it->what == PREP_FISH ? aq_fish_kinds[it->kind].file : aq_prop_kinds[it->kind].file, err);
        prep_finish(it, r ? NULL : &g);
    }
#endif
    for (int i = 0; i < PR.n; i++) {
        PrepItem *it = &PR.it[i];
        if (it->state != PI_QUEUED) continue;
        if (now_ms_c() >= deadline || (PR.helper && PR.running >= PREP_JOBS)) { more = 1; break; }
        const char *name = it->what == PREP_FISH ? aq_fish_kinds[it->kind].file : aq_prop_kinds[it->kind].file;
#ifndef AQUA_NO_CODESIG
        if (aquacomm_active()) {
            /* a community style's own models first, read in one pass with every lord-model slot free */
            if (aquacomm_pending() && PR.running) { more = 1; break; }
            GltfModel cg;
            if (!community_model(name, &cg)) { prep_finish(it, &cg); continue; }
        }
#endif
        size_t len = 0;
        char *buf = model_bytes(name, &len);       /* the signature check, always */
        if (!buf) { prep_finish(it, NULL); continue; }
#ifndef AQUA_NO_CODESIG
        if (PR.helper) {
            char err[160];
            if (!lordmodel_start_mem(&it->job, (const uint8_t *)buf, len, err, sizeof err)) {
                free(buf);
                it->state = PI_RUNNING;
                PR.running++;
                more = 1;
                continue;
            }
            if (strstr(err, "already running")) { free(buf); more = 1; break; }    /* a community model's turn */
            LOG("lord-model: %s: the signed models are read here\n", err);
            PR.helper = 0;
        }
#endif
        GltfModel g;
        char err[200];
        int rc = gltf_parse_glb((const uint8_t *)buf, len, &g, err, sizeof err);
        free(buf);
        if (rc) { LOG(AQUA_DIR "/%s.glb: refused (%s)\n", name, err); gltf_free(&g); }
        prep_finish(it, rc ? NULL : &g);
    }
    for (int i = 0; i < PR.n && !more; i++) if (PR.it[i].state != PI_DONE) more = 1;
    return more;
}

/* what the fish setting will show (every species of the mix; fewer fish use a part of it), the props and the worm */
GL_ONLY static void prep_list(int fish) {
    int pick[64];
    int nf = fish < 0 ? 0 : fish > 60 ? 60 : fish;
    int n = nf ? aq_species_mix(nf, AQ_SEED, pick, 64) : 0;
    for (int i = 0; i < n; i++) if (pick[i] >= 0 && pick[i] < aq_fish_nkinds) prep_want(PREP_FISH, pick[i]);
    static const int props[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 15 };   /* lures, rods, the worm, the boat, the pier */
    for (size_t i = 0; i < sizeof props / sizeof *props; i++) if (props[i] < aq_prop_nkinds) prep_want(PREP_PROP, props[i]);
}

/* the palette of one fish this frame (3 rows of 4 per joint) */
GL_ONLY static int fish_palette(FishModel *fm, const AqFish *f, float (*pal)[12]) {
    if (fm->ok == 2) {   /* stand-in: a travelling wave down the three joints */
        float acc[16], tmp[16];
        aqm_id(acc);
        float amp = 0.18f + 0.12f * f->fast, ph = f->anim_t * 2 * PI_F * 1.6f;
        for (int k = 0; k < fm->njoints; k++) {
            float a = amp * (float)(k + 1) / 3 * sinf(ph - (float)k * 0.9f);
            float T[16], R[16], Ti[16];
            aqm_translate(T, fm->joint_x[k], 0, 0); aqm_rot(R, 1, a); aqm_translate(Ti, -fm->joint_x[k], 0, 0);
            aqm_mul(tmp, R, Ti); aqm_mul(tmp, T, tmp); aqm_mul(acc, acc, tmp);
            for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++) pal[k][r * 4 + c] = acc[c * 4 + r];
        }
        return fm->njoints;
    }
    GltfModel *m = &fm->g;
    static float trs[GLTF_NODES_MAX][10], tb[GLTF_NODES_MAX][10];
    static float world[GLTF_NODES_MAX][16];
    float dn = fm->a_norm >= 0 ? m->anims[fm->a_norm].duration : 1;
    float tn = f->anim_t;
    if (fm->a_fast >= 0 && f->fast > 0.01f) {
        float df = m->anims[fm->a_fast].duration;
        /* the two clips in step: the same share of their cycles */
        float ph = dn > 0 ? fmodf(tn, dn) / dn : 0;
        gltf_sample_blend(m, fm->a_norm, tn, fm->a_fast, ph * df, f->fast, trs);
    } else gltf_sample(m, fm->a_norm, tn, trs);
    if (fm->a_bite >= 0 && f->bite > 0) {
        float db = m->anims[fm->a_bite].duration, u = 1 - f->bite / 0.6f;
        gltf_sample(m, fm->a_bite, u * db, tb);
        float w = sinf(PI_F * fminf(1, fmaxf(0, u)));
        for (int i = 0; i < m->nnodes; i++) {
            for (int k = 0; k < 3; k++) { trs[i][k] += (tb[i][k] - trs[i][k]) * w; trs[i][7 + k] += (tb[i][7 + k] - trs[i][7 + k]) * w; }
            float d = 0;
            for (int k = 0; k < 4; k++) d += trs[i][3 + k] * tb[i][3 + k];
            float sgn = d < 0 ? -1.0f : 1.0f;
            for (int k = 0; k < 4; k++) trs[i][3 + k] += (sgn * tb[i][3 + k] - trs[i][3 + k]) * w;
        }
    }
    gltf_world(m, (const float (*)[10])trs, world);
    return gltf_palette(m, (const float (*)[16])world, pal);
}

/* the fish's placement: tank ← position ← heading (Y) ← pitch (Z) ← bank (X) ← size ← normalisation */
GL_ONLY static void fish_matrix(const FishModel *fm, const AqFish *f, float L, float *out) {
    float T[16], Ry[16], Rz[16], Rx[16], S[16], a[16], b[16];
    aqm_translate(T, f->p[0], f->p[1], f->p[2]);
    aqm_rot(Ry, 1, f->heading);
    aqm_rot(Rz, 2, f->pitch);
    aqm_rot(Rx, 0, f->bank);
    aqm_scale(S, L);
    aqm_mul(a, T, Ry); aqm_mul(b, a, Rz); aqm_mul(a, b, Rx); aqm_mul(b, a, S); aqm_mul(out, b, fm->norm);
}

#ifdef LORD_GPU
/* =================================================================================== GL */
#include <GLES2/gl2.h>

static const char *GLSL_COMMON =
    "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n"
    "uniform float u_time; uniform vec3 u_eye; uniform vec3 u_fog; uniform float u_fogk; uniform float u_half_h; uniform float u_fog0;\n"
    "float caustic(vec2 p, float t) {\n"
    "  vec2 q = p; float s = 0.0;\n"
    "  for (int i = 0; i < CAUSTIC_ITERS; i++) { q = q * 1.6 + vec2(sin(q.y * 1.3 + t * 0.9), cos(q.x * 1.1 - t * 0.7)); s += abs(sin(q.x + q.y)); }\n"
    "  s /= float(CAUSTIC_ITERS);\n"
    "  return pow(max(1.0 - s, 0.0), 6.0);\n"
    "}\n"
    "vec3 water(vec3 c, vec3 wp) {\n"
    "  float f = 1.0 - exp(-max(length(wp - u_eye) - u_fog0, 0.0) * u_fogk);   /* water starts at the glass */\n"
    "  float depth = clamp((u_half_h - wp.y) / (2.0 * u_half_h), 0.0, 1.0);\n"
    "  c *= mix(vec3(1.0), vec3(0.82, 0.94, 1.0), depth);\n"
    "  return mix(c, u_fog, f);\n"
    "}\n"
    "vec3 light(vec3 n, vec3 c) {\n"
    "  vec3 l = normalize(vec3(0.3, 1.0, 0.25));\n"
    "  float d = max(dot(n, l), 0.0);\n"
    "  vec3 amb = mix(vec3(0.30, 0.40, 0.44), vec3(0.80, 0.90, 0.95), n.y * 0.5 + 0.5);\n"
    "  return c * (amb + vec3(1.0, 0.97, 0.88) * d * 0.65);\n"
    "}\n";

/* sand: ripples and caustics, lit like the rest */
static const char *VS_STATIC =
    "uniform mat4 u_vp; uniform mat4 u_model; uniform float u_time; uniform float u_sway;\n"
    "attribute vec3 a_pos; attribute vec3 a_nrm; attribute vec4 a_col; attribute float a_sway;\n"
    "varying vec3 v_wp; varying vec3 v_n; varying vec4 v_col; varying float v_sway;\n"
    "void main() {\n"
    "  vec4 wp = u_model * vec4(a_pos, 1.0);\n"
    "  float s = a_sway * u_sway;\n"
    "  wp.x += s * (sin(u_time * 1.1 + wp.z * 3.0 + wp.x * 2.0) * 0.05 + sin(u_time * 2.3 + wp.x * 7.0) * 0.012);\n"
    "  wp.z += s * cos(u_time * 0.9 + wp.x * 2.5) * 0.04;\n"
    "  v_wp = wp.xyz; v_n = mat3(u_model) * a_nrm; v_col = a_col; v_sway = a_sway;\n"
    "  gl_Position = u_vp * wp;\n"
    "}\n";
static const char *FS_SAND =
    "varying vec3 v_wp; varying vec3 v_n; varying vec4 v_col; varying float v_sway;\n"
    "uniform float u_ck;\n"
    "void main() {\n"
    "  vec3 c = v_col.rgb * (1.0 + 0.07 * sin(v_wp.x * 55.0 + sin(v_wp.z * 18.0) * 2.0) + 0.03 * sin(v_wp.z * 90.0 + v_wp.x * 13.0));\n"
    "  c = light(normalize(v_n), c);\n"
    "  c += vec3(0.55, 0.95, 1.0) * caustic(v_wp.xz * 3.2, u_time) * u_ck;\n"
    "  gl_FragColor = vec4(water(c, v_wp), 1.0);\n"
    "}\n";
static const char *FS_STATIC =
    "varying vec3 v_wp; varying vec3 v_n; varying vec4 v_col; varying float v_sway;\n"
    "uniform float u_ck;\n"
    "void main() {\n"
    "  vec3 n = normalize(v_n);\n"
    "  if (v_sway > 0.0 && dot(n, u_eye - v_wp) < 0.0) n = -n;   /* blades are two-sided */\n"
    "  vec3 c = light(n, v_col.rgb);\n"
    "  c += vec3(0.5, 0.9, 1.0) * caustic(v_wp.xz * 3.2, u_time) * u_ck * v_col.a * max(n.y, 0.0);\n"
    "  gl_FragColor = vec4(water(c, v_wp), 1.0);\n"
    "}\n";

/* fish: GPU skinning, the joint palette in uniforms as 3 vec4 rows per joint */
static const char *VS_FISH =
    "uniform mat4 u_vp; uniform mat4 u_model; uniform vec4 u_bones[96];\n"
    "attribute vec3 a_pos; attribute vec3 a_nrm; attribute vec4 a_col; attribute vec4 a_jnt; attribute vec4 a_wgt;\n"
    "varying vec3 v_wp; varying vec3 v_n; varying vec4 v_col;\n"
    "vec3 sk(int j, vec4 p) { return vec3(dot(u_bones[j * 3], p), dot(u_bones[j * 3 + 1], p), dot(u_bones[j * 3 + 2], p)); }\n"
    "void main() {\n"
    "  vec4 p = vec4(a_pos, 1.0), n = vec4(a_nrm, 0.0);\n"
    "  vec3 sp = sk(int(a_jnt.x), p) * a_wgt.x + sk(int(a_jnt.y), p) * a_wgt.y + sk(int(a_jnt.z), p) * a_wgt.z + sk(int(a_jnt.w), p) * a_wgt.w;\n"
    "  vec3 sn = sk(int(a_jnt.x), n) * a_wgt.x + sk(int(a_jnt.y), n) * a_wgt.y + sk(int(a_jnt.z), n) * a_wgt.z + sk(int(a_jnt.w), n) * a_wgt.w;\n"
    "  vec4 wp = u_model * vec4(sp, 1.0);\n"
    "  v_wp = wp.xyz; v_n = mat3(u_model) * sn; v_col = a_col;\n"
    "  gl_Position = u_vp * wp;\n"
    "}\n";
static const char *FS_FISH =
    "varying vec3 v_wp; varying vec3 v_n; varying vec4 v_col;\n"
    "uniform float u_ck;\n"
    "void main() {\n"
    "  vec3 n = normalize(v_n);\n"
    "  vec3 c = light(n, v_col.rgb);\n"
    "  vec3 h = normalize(normalize(u_eye - v_wp) + normalize(vec3(0.3, 1.0, 0.25)));\n"
    "  c += vec3(0.9, 0.97, 1.0) * pow(max(dot(n, h), 0.0), 40.0) * 0.35;\n"
    "  c += vec3(0.5, 0.9, 1.0) * caustic(v_wp.xz * 3.2, u_time) * u_ck * max(n.y, 0.0);\n"
    "  gl_FragColor = vec4(water(c, v_wp), 1.0);\n"
    "}\n";

/* light rays: slanted quads from the surface, turned toward the camera around their own axis, additive */
static const char *VS_RAYS =
    "uniform mat4 u_vp; uniform vec3 u_eye; uniform float u_raylen;\n"
    "attribute vec3 a_pos; attribute vec4 a_par;   /* a_pos: top centre; a_par: side (-1/1), v (0 top..1 bottom), width, phase */\n"
    "varying vec2 v_uv; varying float v_ph;\n"
    "void main() {\n"
    "  vec3 axis = normalize(vec3(0.22, -1.0, 0.12));\n"
    "  vec3 c = a_pos + axis * a_par.y * u_raylen;\n"
    "  vec3 side = normalize(cross(axis, u_eye - c));\n"
    "  vec3 p = c + side * a_par.x * a_par.z * (1.0 + a_par.y * 0.8);\n"
    "  v_uv = vec2(a_par.x * 0.5 + 0.5, a_par.y); v_ph = a_par.w;\n"
    "  gl_Position = u_vp * vec4(p, 1.0);\n"
    "}\n";
static const char *FS_RAYS =
    "varying vec2 v_uv; varying float v_ph;\n"
    "uniform float u_rk;\n"
    "void main() {\n"
    "  float a = pow(1.0 - v_uv.y, 1.6) * sin(3.14159 * v_uv.x) * (0.6 + 0.4 * sin(u_time * 0.7 + v_ph)) * u_rk;\n"
    "  gl_FragColor = vec4(vec3(0.75, 0.95, 1.0) * a, 0.0);   /* premultiplied, alpha 0: additive */\n"
    "}\n";

/* bubbles and food flakes: point sprites sized in the world */
static const char *VS_POINTS =
    "uniform mat4 u_vp; uniform float u_psz;\n"
    "attribute vec4 a_pos;   /* xyz, radius */\n"
    "varying vec3 v_wp;\n"
    "void main() {\n"
    "  vec4 cp = u_vp * vec4(a_pos.xyz, 1.0);\n"
    "  v_wp = a_pos.xyz;\n"
    "  gl_PointSize = clamp(a_pos.w * u_psz / max(cp.w, 0.01), 1.0, 48.0);\n"
    "  gl_Position = cp;\n"
    "}\n";
static const char *FS_POINTS =
    "varying vec3 v_wp; uniform vec4 u_tint; uniform float u_solid;\n"
    "void main() {\n"
    "  vec2 q = gl_PointCoord * 2.0 - 1.0; float d = length(q);\n"
    "  if (d > 1.0) discard;\n"
    "  float rim = smoothstep(0.55, 0.95, d) * (1.0 - smoothstep(0.92, 1.0, d));\n"
    "  float spot = 1.0 - smoothstep(0.0, 0.3, length(q - vec2(-0.35, -0.35)));\n"
    "  float a = mix(rim * 0.55 + spot * 0.8 + 0.06, 1.0 - smoothstep(0.8, 1.0, d), u_solid) * u_tint.a;\n"
    "  vec3 c = mix(u_tint.rgb, water(u_tint.rgb, v_wp), u_solid);\n"
    "  gl_FragColor = vec4(c * a, a);\n"
    "}\n";

/* the water surface from below: bright, rippling; from above: a faint film */
static const char *VS_SURF =
    "uniform mat4 u_vp; attribute vec3 a_pos; varying vec3 v_wp;\n"
    "void main() { v_wp = a_pos; gl_Position = u_vp * vec4(a_pos, 1.0); }\n";
static const char *FS_SURF =
    "varying vec3 v_wp;\n"
    "void main() {\n"
    "  vec2 p = v_wp.xz * 6.0;\n"
    "  float r = sin(p.x + u_time * 1.3 + sin(p.y * 0.7 + u_time)) * sin(p.y * 1.2 - u_time * 1.1 + sin(p.x * 0.5));\n"
    "  float below = step(u_eye.y, v_wp.y);\n"
    "  float c = caustic(v_wp.xz * 2.0, u_time * 0.8);\n"
    "  vec3 col = mix(vec3(0.55, 0.88, 0.95), vec3(0.8, 0.98, 1.0), 0.5 + 0.5 * r) + c * 0.4;\n"
    "  float a = mix(0.14, 0.42 + 0.12 * r, below);\n"
    "  gl_FragColor = vec4(col * a, a);\n"
    "}\n";

enum { L_POS = 0, L_NRM = 1, L_COL = 2, L_X1 = 3, L_X2 = 4 };   /* attribute locations */

static unsigned shader(GLenum type, const char *pre, const char *common, const char *src) {
    GLuint s = glCreateShader(type);
    const char *parts[3] = { pre, common, src };
    glShaderSource(s, 3, parts, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[1024]; glGetShaderInfoLog(s, sizeof log, NULL, log); LOG("shader: %s\n", log); glDeleteShader(s); return 0; }
    return s;
}

/* the programs, one GL step at a time (a shader compiled, or a program linked), so preparing them between frames
 * never holds the screen for more than one compile (aq_prepare) */
static const struct { const char *const *vs, *const *fs; const char *a3, *a4; } PSRC[P_N] = {
    [P_SAND] = { &VS_STATIC, &FS_SAND, "a_sway", NULL },
    [P_STATIC] = { &VS_STATIC, &FS_STATIC, "a_sway", NULL },
    [P_FISH] = { &VS_FISH, &FS_FISH, "a_jnt", "a_wgt" },
    [P_RAYS] = { &VS_RAYS, &FS_RAYS, "a_par", NULL },
    [P_POINTS] = { &VS_POINTS, &FS_POINTS, NULL, NULL },
    [P_SURF] = { &VS_SURF, &FS_SURF, NULL, NULL },
};

/* one step of program i at quality q: 1 it is ready, 0 a step was done (more to do), -1 it failed */
static int prog_step(int q, int i) {
    if (A.pfail[q]) return -1;
    if (A.pstage[q][i] >= 3) return 1;
    static const int ITERS[3] = { 2, 3, 3 };
    char pre[128], vpre[160];
    snprintf(pre, sizeof pre, "#define CAUSTIC_ITERS %d\n", ITERS[q]);
    snprintf(vpre, sizeof vpre, "%sprecision highp float;\n", pre);
    A.warm = 1;
    if (A.pstage[q][i] == 0) {
        if (!(A.pvs[q][i] = shader(GL_VERTEX_SHADER, vpre, "", *PSRC[i].vs))) { A.pfail[q] = 1; return -1; }
        A.pstage[q][i] = 1;
        return 0;
    }
    if (A.pstage[q][i] == 1) {
        if (!(A.pfs[q][i] = shader(GL_FRAGMENT_SHADER, pre, GLSL_COMMON, *PSRC[i].fs))) {
            glDeleteShader(A.pvs[q][i]); A.pvs[q][i] = 0; A.pfail[q] = 1; return -1;
        }
        A.pstage[q][i] = 2;
        return 0;
    }
    GLuint p = glCreateProgram();
    glAttachShader(p, A.pvs[q][i]); glAttachShader(p, A.pfs[q][i]);
    glBindAttribLocation(p, L_POS, "a_pos");
    glBindAttribLocation(p, L_NRM, "a_nrm");
    glBindAttribLocation(p, L_COL, "a_col");
    if (PSRC[i].a3) glBindAttribLocation(p, L_X1, PSRC[i].a3);
    if (PSRC[i].a4) glBindAttribLocation(p, L_X2, PSRC[i].a4);
    glLinkProgram(p);
    glDeleteShader(A.pvs[q][i]); glDeleteShader(A.pfs[q][i]);
    A.pvs[q][i] = A.pfs[q][i] = 0;
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { char log[1024]; glGetProgramInfoLog(p, sizeof log, NULL, log); LOG("link: %s\n", log); glDeleteProgram(p); A.pfail[q] = 1; return -1; }
    A.prog[q][i] = p;
    A.pstage[q][i] = 3;
    return 1;
}

/* one step towards quality q's programs: 1 all ready, 0 a step done, -1 failed */
static int programs_step(int q) {
    if (A.pready[q]) return 1;
    for (int i = 0; i < P_N; i++) {
        int r = prog_step(q, i);
        if (r < 0) return -1;
        if (r == 0) return 0;
    }
    A.pready[q] = 1;
    return 1;
}

/* every program of quality q now (draw, before aq_prepare ever ran): 0 ready, -1 failed */
static int programs(int q) {
    int r;
    while ((r = programs_step(q)) == 0) {}
    if (r < 0) { LOG("shaders failed: no aquarium\n"); A.gl = 0; return -1; }
    return 0;
}

static void common_uniforms(GLuint p, const CubeSceneCtx *c, float t) {
    glUseProgram(p);
    glUniformMatrix4fv(glGetUniformLocation(p, "u_vp"), 1, GL_FALSE, c->viewproj);
    glUniform1f(glGetUniformLocation(p, "u_time"), t);
    glUniform3fv(glGetUniformLocation(p, "u_eye"), 1, c->eye);
    glUniform3f(glGetUniformLocation(p, "u_fog"), 0.03f, 0.19f, 0.26f);
    glUniform1f(glGetUniformLocation(p, "u_fogk"), 0.35f);
    glUniform1f(glGetUniformLocation(p, "u_half_h"), c->half_h);
    float e = sqrtf(c->eye[0] * c->eye[0] + c->eye[1] * c->eye[1] + c->eye[2] * c->eye[2]);
    glUniform1f(glGetUniformLocation(p, "u_fog0"), fmaxf(0, e - c->circumradius));
}

static void static_attribs(void) {
    glEnableVertexAttribArray(L_POS); glEnableVertexAttribArray(L_NRM); glEnableVertexAttribArray(L_COL); glEnableVertexAttribArray(L_X1);
    glVertexAttribPointer(L_POS, 3, GL_FLOAT, GL_FALSE, sizeof(AqVtx), (void *)offsetof(AqVtx, p));
    glVertexAttribPointer(L_NRM, 3, GL_FLOAT, GL_FALSE, sizeof(AqVtx), (void *)offsetof(AqVtx, n));
    glVertexAttribPointer(L_COL, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(AqVtx), (void *)offsetof(AqVtx, c));
    glVertexAttribPointer(L_X1, 1, GL_FLOAT, GL_FALSE, sizeof(AqVtx), (void *)offsetof(AqVtx, sway));
}

static void upload_mesh(const AqMesh *m, unsigned *vbo, unsigned *ibo) {
    if (!*vbo) glGenBuffers(1, vbo);
    if (!*ibo) glGenBuffers(1, ibo);
    glBindBuffer(GL_ARRAY_BUFFER, *vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)m->nv * sizeof(AqVtx)), m->v, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, *ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)((size_t)m->ni * sizeof(uint16_t)), m->i, GL_STATIC_DRAW);
}

static void build_env(const CubeSceneCtx *c) {
    A.warm = 1;
    A.quality = c->quality < 0 ? 0 : c->quality > 2 ? 2 : c->quality;
    A.nfaces = c->nfaces; A.apothem = c->apothem; A.half_h = c->half_h;
    A.card_w = c->vw > 0 && c->vh > 0 ? c->half_h * (float)c->vw / (float)c->vh : c->half_h * 1.6f;
    int nf = c->fish < 0 ? 0 : c->fish > FISH_CAP[A.quality] ? FISH_CAP[A.quality] : c->fish;
    if (A.nfaces <= 2 && nf > 8) nf = 8;
    A.fish_req = c->fish;
    AqTank t; tank_of(&t);
    for (int i = 0; i < aq_fish_nkinds; i++) { A.sp[i] = aq_fish_kinds[i].sim; A.sp[i].len *= 1.5f; A.sp[i].cruise *= 1.3f; }
    if (A.nfaces <= 2) for (int i = 0; i < aq_fish_nkinds; i++) A.sp[i].len *= 0.6f;
    A.npick = aq_species_mix(nf, AQ_SEED, A.pick, 64);
    aq_sim_init(&A.sim, &t, A.sp, aq_fish_nkinds, A.pick, A.npick, nf, AQ_SEED);
    aq_sim_set_bubbles(&A.sim, BUBBLES[A.quality]);
    const AqGenLevel *lv = &aq_gen_levels[A.quality];
    aq_mesh_free(&A.floor); aq_mesh_free(&A.decor);
    aq_gen_floor(&A.floor, &t, lv, AQ_SEED);
    AqRock rocks[AQ_ROCKS_MAX];
    int nr = aq_gen_decor(&A.decor, &t, lv, AQ_SEED, A.sim.aerator, rocks, AQ_ROCKS_MAX);
    aq_sim_set_rocks(&A.sim, rocks, nr);
    upload_mesh(&A.floor, &A.floor_vbo, &A.floor_ibo); A.floor_ni = A.floor.ni;
    upload_mesh(&A.decor, &A.decor_vbo, &A.decor_ibo); A.decor_ni = A.decor.ni;
    /* the water surface: the polygon just under the top */
    {
        float v[(CUBE_FACES_MAX * 4 + 2) * 3];
        int n = 0;
        float y = A.half_h - 0.012f;
        v[n++] = 0; v[n++] = y; v[n++] = 0;
        if (A.nfaces <= 2) {
            float pts[5][2] = { { -A.card_w, -A.apothem }, { A.card_w, -A.apothem }, { A.card_w, A.apothem }, { -A.card_w, A.apothem }, { -A.card_w, -A.apothem } };
            for (int i = 0; i < 5; i++) { v[n++] = pts[i][0]; v[n++] = y; v[n++] = pts[i][1]; }
        } else {
            float half = PI_F / (float)A.nfaces, rr = A.apothem / cosf(half);
            for (int i = 0; i <= A.nfaces; i++) {
                float a = (float)i * 2 * half - half;
                v[n++] = sinf(a) * rr; v[n++] = y; v[n++] = cosf(a) * rr;
            }
        }
        A.surf_n = n / 3;
        if (!A.surf_vbo) glGenBuffers(1, &A.surf_vbo);
        glBindBuffer(GL_ARRAY_BUFFER, A.surf_vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(n * sizeof(float)), v, GL_STATIC_DRAW);
    }
    /* light rays: quads hanging from the surface */
    {
        float v[9 * 6 * 7];
        int n = 0, nr2 = A.nfaces <= 2 ? 2 : RAYS[A.quality];
        uint32_t r = AQ_SEED;
        for (int i = 0; i < nr2; i++) {
            r ^= r << 13; r ^= r >> 17; r ^= r << 5;
            float u = (float)(r >> 8) / 16777216.0f;
            r ^= r << 13; r ^= r >> 17; r ^= r << 5;
            float w = (float)(r >> 8) / 16777216.0f;
            float x, z;
            aq_tank_point(&t, u * 0.8f, w, 0.3f, &x, &z);
            float top[3] = { x, A.half_h - 0.01f, z }, width = 0.05f + u * 0.06f, ph = (float)i * 1.7f;
            /* the vertex shader moves each corner down the slanted axis by v × u_raylen */
            float corners[6][2] = { { -1, 0 }, { 1, 0 }, { 1, 1 }, { -1, 0 }, { 1, 1 }, { -1, 1 } };
            for (int k = 0; k < 6; k++) {
                v[n++] = top[0]; v[n++] = top[1]; v[n++] = top[2];
                v[n++] = corners[k][0]; v[n++] = corners[k][1];
                v[n++] = width; v[n++] = ph;
            }
        }
        A.ray_n = n / 7;
        if (!A.ray_vbo) glGenBuffers(1, &A.ray_vbo);
        glBindBuffer(GL_ARRAY_BUFFER, A.ray_vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(n * sizeof(float)), v, GL_STATIC_DRAW);
    }
    if (!A.bub_vbo) glGenBuffers(1, &A.bub_vbo);
    place_props(AQ_SEED);
    for (int i = 0; i < A.nplaced; i++) {
        PropModel *pm = &A.props[A.placed[i].prop];
        if (!pm->vbo) upload_mesh(&pm->mesh, &pm->vbo, &pm->ibo);
    }
    /* food: the worm, when the model is there */
    if (!A.props[11].ok && PR.armed) prep_want(PREP_PROP, 11);
    else if (!A.props[11].ok) {
        GltfModel g;
        if (!load_model(aq_prop_kinds[11].file, &g)) { prop_from_gltf(&A.props[11], &g); gltf_free(&g); }
    }
    if (A.props[11].ok && !A.props[11].vbo) upload_mesh(&A.props[11].mesh, &A.props[11].vbo, &A.props[11].ibo);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    A.built = 1;
    A.has_time = 0;
}

static void draw_static(GLuint p, unsigned vbo, unsigned ibo, int ni, const float *model, float sway) {
    float id[16];
    if (!model) { aqm_id(id); model = id; }
    glUniformMatrix4fv(glGetUniformLocation(p, "u_model"), 1, GL_FALSE, model);
    glUniform1f(glGetUniformLocation(p, "u_sway"), sway);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    static_attribs();
    glDrawElements(GL_TRIANGLES, ni, GL_UNSIGNED_SHORT, 0);
    A.st.draws++; A.st.tris += ni / 3;
}

static double now_ms(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6; }

#ifndef AQUA_NO_CODESIG
/* the theme changed (a community theme's models in or out, aquacomm.h): every model is loaded again for the new one */
static void drop_models(void) {
    for (int i = 0; i < 64; i++) {
        FishModel *fm = &A.fish[i];
        if (fm->vbo) glDeleteBuffers(1, &fm->vbo);
        if (fm->ibo) glDeleteBuffers(1, &fm->ibo);
        if (fm->ok) aq_fishmesh_free(&fm->mesh);
        if (fm->ok == 1) gltf_free(&fm->g);
        memset(fm, 0, sizeof *fm);
    }
    for (int i = 0; i < 32; i++) {
        PropModel *pm = &A.props[i];
        if (pm->vbo) glDeleteBuffers(1, &pm->vbo);
        if (pm->ibo) glDeleteBuffers(1, &pm->ibo);
        if (pm->ok) aq_mesh_free(&pm->mesh);
        memset(pm, 0, sizeof *pm);
    }
    A.nplaced = 0;
    A.st.models_loaded = A.st.models_refused = A.st.standins = A.st.props = 0;
    A.built = 0;
    /* what aq_prepare had asked for was the old theme's: asked again (prep_list) at its next step */
    for (int i = 0; i < PR.n; i++) if (PR.it[i].state == PI_RUNNING) lordmodel_cancel(&PR.it[i].job);
    PR.n = 0; PR.running = 0; PR.fish = -1; PR.props_changed = 0;
}
static void comm_check(void) {
    if (A.comm_gen != aquacomm_generation()) { drop_models(); A.comm_gen = aquacomm_generation(); }
}
#endif

static void aq_draw(const CubeSceneCtx *c) {
    double t0 = now_ms();
    int q = c->quality < 0 ? 0 : c->quality > 2 ? 2 : c->quality;
    if (!A.gl) return;
#ifndef AQUA_NO_CODESIG
    comm_check();
#endif
    if (!A.pready[q]) {
        if (PR.armed) return;               /* aq_prepare is compiling them: no interior until they are ready */
        if (programs(q)) return;
    }
    if (!A.built || q != A.quality || c->nfaces != A.nfaces || fabsf(c->apothem - A.apothem) > 1e-4f ||
        fabsf(c->half_h - A.half_h) > 1e-4f || c->fish != A.fish_req)
        build_env(c);
    if (PR.props_changed && A.built) {      /* props that came after the tank was built: placed now */
        PR.props_changed = 0;
        place_props(AQ_SEED);
        for (int i = 0; i < A.nplaced; i++) {
            PropModel *pm = &A.props[A.placed[i].prop];
            if (!pm->vbo) upload_mesh(&pm->mesh, &pm->vbo, &pm->ibo);
        }
        if (A.props[11].ok && !A.props[11].vbo) upload_mesh(&A.props[11].mesh, &A.props[11].vbo, &A.props[11].ibo);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    }
    /* physics once per frame time, whatever the number of displays */
    double ts = now_ms();
    if (!c->reduce_motion) {
        /* up to a quarter of a second at a time, in the physics' own steps: the live background draws as few as 5
         * pictures a second when idle (cube/bgpace.h) and its fish must not swim in slow motion */
        if (A.has_time && c->time > A.last_time)
            for (double d = fmin(0.25, c->time - A.last_time); d > 1e-6; d -= 0.05) aq_sim_step(&A.sim, (float)fmin(0.05, d));
        A.last_time = c->time; A.has_time = 1;
    }
    A.st.sim_ms = (float)(now_ms() - ts);
    float t = c->reduce_motion ? 12.0f : (float)fmod(c->time + 12.0, 600.0);
    A.st.draws = 0; A.st.tris = 0; A.st.fish = A.sim.nfish;
    static const float CK_FLOOR[3] = { 0.8f, 1.0f, 1.1f }, CK_OBJ[3] = { 0.0f, 0.6f, 0.7f }, CK_FISH[3] = { 0, 0, 0.45f };
    /* opaque: sand, decor, props, fish, food */
    GLuint p = A.prog[q][P_SAND];
    common_uniforms(p, c, t);
    glUniform1f(glGetUniformLocation(p, "u_ck"), CK_FLOOR[q]);
    draw_static(p, A.floor_vbo, A.floor_ibo, A.floor_ni, NULL, 0);
    p = A.prog[q][P_STATIC];
    common_uniforms(p, c, t);
    glUniform1f(glGetUniformLocation(p, "u_ck"), CK_OBJ[q]);
    draw_static(p, A.decor_vbo, A.decor_ibo, A.decor_ni, NULL, c->reduce_motion ? 0 : 1);
    for (int i = 0; i < A.nplaced; i++) {
        const Placed *pl = &A.placed[i];
        PropModel *pm = &A.props[pl->prop];
        float M[16];
        memcpy(M, pl->model, sizeof M);
        if (pl->bob && !c->reduce_motion) { float B[16], tmp[16]; aqm_translate(B, 0, 0.006f * sinf(t * 1.1f), 0); aqm_mul(tmp, B, M); memcpy(M, tmp, sizeof M); }
        draw_static(p, pm->vbo, pm->ibo, pm->mesh.ni, M, 0);
    }
    if (A.props[11].ok) {
        PropModel *wm = &A.props[11];
        float ext = fmaxf(wm->bmax[0] - wm->bmin[0], fmaxf(wm->bmax[1] - wm->bmin[1], wm->bmax[2] - wm->bmin[2]));
        float s = aq_prop_kinds[11].len / (ext > 1e-6f ? ext : 1);
        for (int k = 0; k < AQ_FOOD_MAX; k++) {
            const AqFood *fd = &A.sim.food[k];
            if (!fd->alive) continue;
            float T[16], R[16], S[16], C[16], a[16], b[16];
            aqm_translate(C, -(wm->bmin[0] + wm->bmax[0]) / 2, -(wm->bmin[1] + wm->bmax[1]) / 2, -(wm->bmin[2] + wm->bmax[2]) / 2);
            aqm_scale(S, s); aqm_rot(R, 1, fd->spin * t); aqm_translate(T, fd->p[0], fd->p[1], fd->p[2]);
            aqm_mul(a, S, C); aqm_mul(b, R, a); aqm_mul(a, T, b);
            draw_static(p, wm->vbo, wm->ibo, wm->mesh.ni, a, 0);
        }
    }
    p = A.prog[q][P_FISH];
    common_uniforms(p, c, t);
    glUniform1f(glGetUniformLocation(p, "u_ck"), CK_FISH[q]);
    GLint u_model = glGetUniformLocation(p, "u_model"), u_bones = glGetUniformLocation(p, "u_bones");
    glEnableVertexAttribArray(L_POS); glEnableVertexAttribArray(L_NRM); glEnableVertexAttribArray(L_COL);
    glEnableVertexAttribArray(L_X1); glEnableVertexAttribArray(L_X2);
    int bound = -1;
    double pose_ms = 0;
    for (int i = 0; i < A.sim.nfish; i++) {
        const AqFish *f = &A.sim.fish[i];
        FishModel *fm = fish_model(f->species);
        if (!fm) continue;
        if (!fm->vbo) {
            A.warm = 1;
            glGenBuffers(1, &fm->vbo); glGenBuffers(1, &fm->ibo);
            glBindBuffer(GL_ARRAY_BUFFER, fm->vbo);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)fm->mesh.nv * sizeof(AqFishVtx)), fm->mesh.v, GL_STATIC_DRAW);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, fm->ibo);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)((size_t)fm->mesh.ni * sizeof(uint16_t)), fm->mesh.i, GL_STATIC_DRAW);
            bound = -1;
        }
        if (bound != f->species) {
            glBindBuffer(GL_ARRAY_BUFFER, fm->vbo);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, fm->ibo);
            glVertexAttribPointer(L_POS, 3, GL_FLOAT, GL_FALSE, sizeof(AqFishVtx), (void *)offsetof(AqFishVtx, p));
            glVertexAttribPointer(L_NRM, 3, GL_FLOAT, GL_FALSE, sizeof(AqFishVtx), (void *)offsetof(AqFishVtx, n));
            glVertexAttribPointer(L_COL, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(AqFishVtx), (void *)offsetof(AqFishVtx, c));
            glVertexAttribPointer(L_X1, 4, GL_UNSIGNED_BYTE, GL_FALSE, sizeof(AqFishVtx), (void *)offsetof(AqFishVtx, j));
            glVertexAttribPointer(L_X2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(AqFishVtx), (void *)offsetof(AqFishVtx, w));
            bound = f->species;
        }
        float pal[AQUA_JOINTS_MAX][12], M[16];
        double tp = now_ms();
        int nj = fish_palette(fm, f, pal);
        pose_ms += now_ms() - tp;
        if (nj <= 0 || nj > AQUA_JOINTS_MAX) continue;
        fish_matrix(fm, f, A.sp[f->species].len * f->scale, M);
        glUniformMatrix4fv(u_model, 1, GL_FALSE, M);
        glUniform4fv(u_bones, nj * 3, &pal[0][0]);
        glDrawElements(GL_TRIANGLES, fm->mesh.ni, GL_UNSIGNED_SHORT, 0);
        A.st.draws++; A.st.tris += fm->tris;
    }
    glDisableVertexAttribArray(L_X2);
    A.st.pose_ms = (float)pose_ms;
    /* transparent: no depth writes */
    glDepthMask(GL_FALSE);
    p = A.prog[q][P_SURF];
    common_uniforms(p, c, t);
    glBindBuffer(GL_ARRAY_BUFFER, A.surf_vbo);
    glDisableVertexAttribArray(L_NRM); glDisableVertexAttribArray(L_COL); glDisableVertexAttribArray(L_X1);
    glVertexAttribPointer(L_POS, 3, GL_FLOAT, GL_FALSE, 0, 0);
    glDrawArrays(GL_TRIANGLE_FAN, 0, A.surf_n);
    A.st.draws++;
    p = A.prog[q][P_RAYS];
    common_uniforms(p, c, t);
    glUniform1f(glGetUniformLocation(p, "u_rk"), q == 0 ? 0.07f : 0.09f);
    glUniform1f(glGetUniformLocation(p, "u_raylen"), (2 * c->half_h - 0.02f) / 0.97f * 0.92f);
    glBindBuffer(GL_ARRAY_BUFFER, A.ray_vbo);
    glEnableVertexAttribArray(L_X1);
    glVertexAttribPointer(L_POS, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float), 0);
    glVertexAttribPointer(L_X1, 4, GL_FLOAT, GL_FALSE, 7 * sizeof(float), (void *)(3 * sizeof(float)));
    glDrawArrays(GL_TRIANGLES, 0, A.ray_n);
    glDisableVertexAttribArray(L_X1);
    A.st.draws++;
    /* bubbles, then food flakes when there is no worm model */
    {
        float pts[(AQ_BUBBLES_MAX + AQ_FOOD_MAX) * 4];
        int n = 0;
        for (int i = 0; i < A.sim.nbub; i++) { memcpy(&pts[n * 4], A.sim.bub[i].p, 3 * sizeof(float)); pts[n * 4 + 3] = A.sim.bub[i].r; n++; }
        int nb = n;
        if (!A.props[11].ok) for (int k = 0; k < AQ_FOOD_MAX; k++) if (A.sim.food[k].alive) { memcpy(&pts[n * 4], A.sim.food[k].p, 3 * sizeof(float)); pts[n * 4 + 3] = 0.006f; n++; }
        p = A.prog[q][P_POINTS];
        common_uniforms(p, c, t);
        glUniform1f(glGetUniformLocation(p, "u_psz"), c->proj[5] * (float)c->vh);
        glBindBuffer(GL_ARRAY_BUFFER, A.bub_vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)n * 4 * sizeof(float)), pts, GL_STREAM_DRAW);
        glVertexAttribPointer(L_POS, 4, GL_FLOAT, GL_FALSE, 0, 0);
        glUniform4f(glGetUniformLocation(p, "u_tint"), 0.85f, 0.97f, 1.0f, 1.0f);
        glUniform1f(glGetUniformLocation(p, "u_solid"), 0);
        if (nb) { glDrawArrays(GL_POINTS, 0, nb); A.st.draws++; }
        if (n > nb) {
            glDepthMask(GL_TRUE);
            glUniform4f(glGetUniformLocation(p, "u_tint"), 0.95f, 0.66f, 0.38f, 1.0f);
            glUniform1f(glGetUniformLocation(p, "u_solid"), 1);
            glDrawArrays(GL_POINTS, nb, n - nb);
            A.st.draws++;
        }
    }
    /* leave the state the engine expects (api.md §1) */
    glDepthMask(GL_TRUE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    for (int i = 0; i < 8; i++) glDisableVertexAttribArray((GLuint)i);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    A.st.cpu_ms = (float)(now_ms() - t0);
}

static int aq_init(void) {
    while (glGetError() != GL_NO_ERROR) {}
    GLint vu = 0;
    glGetIntegerv(GL_MAX_VERTEX_UNIFORM_VECTORS, &vu);
    if (vu < 96 + 16) { LOG("only %d vertex uniform vectors: no aquarium\n", vu); return -1; }
    A.gl = 1;
    /* the programs are compiled by aq_prepare between frames, or by the first draw that needs them */
    if (glGetError() != GL_NO_ERROR) { A.gl = 0; return -1; }
    return 0;
}

/* scene.h prepare: the start quality's programs first, then the others; the models in lord-model meanwhile */
static int aq_prepare(int quality, int fish, double deadline) {
    if (!A.gl) return -1;
#ifndef AQUA_NO_CODESIG
    comm_check();
#endif
    PR.armed = 1;
    if (PR.fish != fish) { PR.fish = fish; prep_list(fish); }
    int more = prep_models(deadline);       /* the helpers start first: they parse while the programs compile */
    int q0 = quality < 0 ? 0 : quality > 2 ? 2 : quality;
    int order[3] = { q0, q0 == 0 ? 1 : q0 - 1, q0 == 2 ? 0 : q0 == 1 ? 2 : 2 };
    for (int k = 0; k < 3; k++) {
        int q = order[k];
        while (!A.pready[q] && !A.pfail[q]) {
            if (now_ms_c() >= deadline) return 1;
            if (programs_step(q) < 0) LOG("shaders failed at quality %d\n", q);
        }
    }
    if (A.pfail[q0]) return -1;
    if (now_ms_c() < deadline) more = prep_models(deadline);
    else more = 1;
    return more;
}

static void forget_gl(void) {
    A.gl = 0; A.built = 0;
    memset(A.prog, 0, sizeof A.prog);
    memset(A.pvs, 0, sizeof A.pvs); memset(A.pfs, 0, sizeof A.pfs); memset(A.pstage, 0, sizeof A.pstage);
    memset(A.pready, 0, sizeof A.pready); memset(A.pfail, 0, sizeof A.pfail);
    A.floor_vbo = A.floor_ibo = A.decor_vbo = A.decor_ibo = A.ray_vbo = A.surf_vbo = A.bub_vbo = 0;
    for (int i = 0; i < 64; i++) A.fish[i].vbo = A.fish[i].ibo = 0;
    for (int i = 0; i < 32; i++) A.props[i].vbo = A.props[i].ibo = 0;
}

static void aq_lost(void) { forget_gl(); }

static void aq_close(void) {
    /* keep the models on the CPU and the GL objects (re-opening is instant); the fish stay where they were */
}

/* the draw just done built, compiled, loaded or uploaded something (the cube's guard skips that frame) */
static int aq_warming(void) { int w = A.warm; A.warm = 0; return w; }
static const CubeScene SCENE = { "aquarium", aq_init, aq_draw, aq_lost, aq_close, aq_warming, aq_prepare };
const CubeScene *aquarium_scene(void) { return &SCENE; }
void aquarium_register(void) { cube_scene_set(&SCENE); }

#else   /* no GPU in this build: the scene is not offered (the cube itself is GPU only) */
const CubeScene *aquarium_scene(void) { return NULL; }
void aquarium_register(void) {}
#endif
