/* modelblob.c — lord-model's compact model: written in the sandbox, read again by lord-server (modelblob.h). */
#include "modelblob.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fail(char *err, size_t errlen, const char *fmt, ...) {
    if (err && errlen) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(err, errlen, fmt, ap);
        va_end(ap);
    }
    return -1;
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* writing (lord-model)                                                                                              */

typedef struct { uint8_t *b; size_t n, cap; int oom; } W;

static void w_bytes(W *w, const void *p, size_t n) {
    if (w->oom) return;
    size_t pad = (4 - (n & 3)) & 3;
    if (w->n + n + pad > MODELBLOB_MAX) { w->oom = 2; return; }
    if (w->n + n + pad > w->cap) {
        size_t c = w->cap ? w->cap : 4096;
        while (c < w->n + n + pad) c *= 2;
        uint8_t *nb = realloc(w->b, c);
        if (!nb) { w->oom = 1; return; }
        w->b = nb; w->cap = c;
    }
    if (n) memcpy(w->b + w->n, p, n);
    memset(w->b + w->n + n, 0, pad);
    w->n += n + pad;
}
static void w_u32(W *w, uint32_t v) {
    uint8_t p[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
    w_bytes(w, p, 4);
}
static void w_i32(W *w, int v) { w_u32(w, (uint32_t)v); }
static void w_f32(W *w, float f) { uint32_t u; memcpy(&u, &f, 4); w_u32(w, u); }
static void w_fs(W *w, const float *f, size_t n) { for (size_t i = 0; i < n; i++) w_f32(w, f[i]); }
static void w_name(W *w, const char *s) {
    char nm[MODELBLOB_NAME] = { 0 };
    for (int i = 0; i < MODELBLOB_NAME - 1 && s[i]; i++) nm[i] = s[i] >= 0x20 && s[i] < 0x7f ? s[i] : '_';
    w_bytes(w, nm, sizeof nm);
}

size_t modelblob_error(const char *why, uint8_t *buf, size_t cap) {
    char s[MODELBLOB_WHY_MAX + 1];
    size_t n = 0;
    for (const char *p = why ? why : "refused"; *p && n < MODELBLOB_WHY_MAX; p++) s[n++] = *p >= 0x20 && *p < 0x7f ? *p : '?';
    size_t total = 8 + ((n + 3) & ~(size_t)3);
    if (cap < total) return 0;
    memset(buf, 0, total);
    uint32_t h[2] = { MODELBLOB_ERR_MAGIC, (uint32_t)n };
    for (int i = 0; i < 2; i++) for (int k = 0; k < 4; k++) buf[4 * i + k] = (uint8_t)(h[i] >> (8 * k));
    memcpy(buf + 8, s, n);
    return total;
}

int modelblob_fit_images(GltfModel *m) {
    for (int i = 0; i < m->nimages; i++) {
        GltfImage *im = &m->images[i];
        if (im->w <= MODELBLOB_IMAGE_SIDE && im->h <= MODELBLOB_IMAGE_SIDE) continue;
        int big = im->w > im->h ? im->w : im->h;
        int nw = (int)((long)im->w * MODELBLOB_IMAGE_SIDE / big), nh = (int)((long)im->h * MODELBLOB_IMAGE_SIDE / big);
        if (nw < 1) nw = 1;
        if (nh < 1) nh = 1;
        uint8_t *o = malloc((size_t)nw * nh * 4);
        if (!o) return -1;
        for (int y = 0; y < nh; y++) {
            int y0 = (int)((long)y * im->h / nh), y1 = (int)((long)(y + 1) * im->h / nh);
            if (y1 <= y0) y1 = y0 + 1;
            for (int x = 0; x < nw; x++) {
                int x0 = (int)((long)x * im->w / nw), x1 = (int)((long)(x + 1) * im->w / nw);
                if (x1 <= x0) x1 = x0 + 1;
                unsigned long acc[4] = { 0, 0, 0, 0 }, cnt = 0;
                for (int sy = y0; sy < y1 && sy < im->h; sy++)
                    for (int sx = x0; sx < x1 && sx < im->w; sx++, cnt++)
                        for (int k = 0; k < 4; k++) acc[k] += im->rgba[((size_t)sy * im->w + sx) * 4 + k];
                for (int k = 0; k < 4; k++) o[((size_t)y * nw + x) * 4 + k] = (uint8_t)(cnt ? acc[k] / cnt : 0);
            }
        }
        free(im->rgba);            /* stbi_image_free is free() (stb's default allocator) */
        im->rgba = o; im->w = nw; im->h = nh;
    }
    return 0;
}

int modelblob_encode(const GltfModel *m, uint8_t **out, size_t *len, char *err, size_t errlen) {
    *out = NULL; *len = 0;
    if (m->nnodes < 1 || m->nnodes > MODELBLOB_NODES_MAX) return fail(err, errlen, "model: %d nodes", m->nnodes);
    if (m->nprims < 1 || m->nprims > MODELBLOB_PRIMS_MAX) return fail(err, errlen, "model: %d primitives", m->nprims);
    if (m->nmats > MODELBLOB_MATS_MAX || m->nimages > MODELBLOB_IMAGES_MAX || m->nanims > MODELBLOB_ANIMS_MAX)
        return fail(err, errlen, "model: too many materials, images or animations");
    if (m->has_skin && (m->skin.njoints < 1 || m->skin.njoints > MODELBLOB_JOINTS_MAX)) return fail(err, errlen, "model: %d joints", m->skin.njoints);
    long verts = 0, idx = 0, keys = 0;
    for (int i = 0; i < m->nprims; i++) { verts += m->prims[i].nverts; idx += m->prims[i].nidx; }
    for (int a = 0; a < m->nanims; a++) for (int c = 0; c < m->anims[a].nch; c++) keys += m->anims[a].ch[c].nkeys;
    if (verts > MODELBLOB_VERTS_TOTAL) return fail(err, errlen, "model: more than %d vertices", MODELBLOB_VERTS_TOTAL);
    if (idx > MODELBLOB_INDICES_TOTAL) return fail(err, errlen, "model: more than %d indices", MODELBLOB_INDICES_TOTAL);
    if (keys > MODELBLOB_KEYS_TOTAL) return fail(err, errlen, "model: more than %d animation keys", MODELBLOB_KEYS_TOTAL);
    for (int i = 0; i < m->nimages; i++)
        if (m->images[i].w > MODELBLOB_IMAGE_SIDE || m->images[i].h > MODELBLOB_IMAGE_SIDE) return fail(err, errlen, "model: image %d not scaled down", i);

    W w = { 0 };
    w_u32(&w, MODELBLOB_MAGIC); w_u32(&w, MODELBLOB_VERSION); w_u32(&w, 0);
    w_i32(&w, m->nnodes); w_i32(&w, m->nprims); w_i32(&w, m->nmats); w_i32(&w, m->nimages);
    w_i32(&w, m->has_skin ? 1 : 0); w_i32(&w, m->has_skin ? m->skin.njoints : 0); w_i32(&w, m->nanims);
    for (int i = 0; i < m->nnodes; i++) {
        const GltfNode *n = &m->nodes[i];
        w_name(&w, n->name); w_i32(&w, n->parent); w_i32(&w, n->mesh);
        w_fs(&w, n->t, 3); w_fs(&w, n->r, 4); w_fs(&w, n->s, 3);
    }
    for (int i = 0; i < m->nmats; i++) {
        const GltfMaterial *t = &m->mats[i];
        w_fs(&w, t->color, 4); w_fs(&w, t->emissive, 3);
        w_i32(&w, t->image); w_i32(&w, t->alpha); w_f32(&w, t->cutoff); w_i32(&w, t->double_sided);
        w_name(&w, t->name);
    }
    for (int i = 0; i < m->nimages; i++) {
        const GltfImage *im = &m->images[i];
        w_i32(&w, im->w); w_i32(&w, im->h);
        w_bytes(&w, im->rgba, (size_t)im->w * im->h * 4);
    }
    if (m->has_skin) {
        for (int j = 0; j < m->skin.njoints; j++) w_i32(&w, m->skin.joints[j]);
        for (int j = 0; j < m->skin.njoints; j++) w_fs(&w, m->skin.ibm[j], 16);
    }
    for (int i = 0; i < m->nprims; i++) {
        const GltfPrim *p = &m->prims[i];
        int skinned = p->skinned && p->jnt && p->wgt;
        uint32_t fl = (p->uv ? MODELBLOB_UV : 0) | (p->col ? MODELBLOB_COL : 0) | (skinned ? MODELBLOB_SKIN : 0);
        w_i32(&w, p->nverts); w_i32(&w, p->nidx); w_i32(&w, p->material); w_i32(&w, p->node); w_u32(&w, fl);
        size_t n = (size_t)p->nverts;
        w_fs(&w, p->pos, 3 * n); w_fs(&w, p->nrm, 3 * n);
        if (p->uv) w_fs(&w, p->uv, 2 * n);
        if (p->col) w_fs(&w, p->col, 4 * n);
        if (skinned) { w_bytes(&w, p->jnt, 4 * n); w_fs(&w, p->wgt, 4 * n); }
        uint8_t *ix = malloc((size_t)p->nidx * 2 + 1);
        if (!ix) { w.oom = 1; break; }
        for (int k = 0; k < p->nidx; k++) { ix[2 * k] = (uint8_t)p->idx[k]; ix[2 * k + 1] = (uint8_t)(p->idx[k] >> 8); }
        w_bytes(&w, ix, (size_t)p->nidx * 2);
        free(ix);
    }
    for (int a = 0; a < m->nanims; a++) {
        const GltfAnim *an = &m->anims[a];
        w_name(&w, an->name); w_i32(&w, an->nch);
        for (int c = 0; c < an->nch; c++) {
            const GltfChannel *ch = &an->ch[c];
            w_i32(&w, ch->node); w_i32(&w, ch->path); w_i32(&w, ch->step); w_i32(&w, ch->nkeys);
            w_fs(&w, ch->time, (size_t)ch->nkeys);
            w_fs(&w, ch->val, (size_t)ch->nkeys * (ch->path == GLTF_PATH_R ? 4 : 3));
        }
    }
    if (w.oom) { free(w.b); return fail(err, errlen, w.oom == 2 ? "model: the blob would pass %u bytes" : "out of memory", MODELBLOB_MAX); }
    for (int k = 0; k < 4; k++) w.b[8 + k] = (uint8_t)(w.n >> (8 * k));
    *out = w.b; *len = w.n;
    return 0;
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* reading (lord-server): untrusted bytes                                                                            */

typedef struct { const uint8_t *b; size_t n, at; char *err; size_t errlen; int bad; } R;

static int r_need(R *r, size_t n) {
    if (r->bad) return -1;
    if (n > r->n - r->at) { r->bad = 1; fail(r->err, r->errlen, "blob: cut short at byte %zu", r->at); return -1; }
    return 0;
}
static uint32_t r_u32(R *r) {
    if (r_need(r, 4)) return 0;
    const uint8_t *p = r->b + r->at;
    r->at += 4;
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static int r_i32(R *r) { return (int)r_u32(r); }
/* a float that must be finite and within ±GLTF_VALUE_MAX */
static int r_fs(R *r, float *out, size_t n, const char *what) {
    if (r_need(r, n * 4)) return -1;
    for (size_t i = 0; i < n; i++) {
        uint32_t u = r_u32(r);
        float f;
        memcpy(&f, &u, 4);
        if (!isfinite(f) || fabsf(f) > GLTF_VALUE_MAX) { r->bad = 1; return fail(r->err, r->errlen, "%s: a value not finite or out of range", what); }
        out[i] = f;
    }
    return 0;
}
static int r_bytes(R *r, void *out, size_t n) {
    size_t padded = (n + 3) & ~(size_t)3;
    if (padded < n || r_need(r, padded)) return -1;
    if (n) memcpy(out, r->b + r->at, n);
    r->at += padded;
    return 0;
}
static int r_name(R *r, char *out, const char *what) {
    char nm[MODELBLOB_NAME];
    if (r_bytes(r, nm, sizeof nm)) return -1;
    if (!memchr(nm, 0, sizeof nm)) { r->bad = 1; return fail(r->err, r->errlen, "%s: name not terminated", what); }
    for (int i = 0; nm[i]; i++) if (nm[i] < 0x20 || nm[i] > 0x7e) nm[i] = '_';
    memcpy(out, nm, sizeof nm);
    return 0;
}
/* n elements of at least `each` bytes still fit: checked before an array of n is allocated */
static int r_room(R *r, long n, size_t each, const char *what) {
    if (r->bad) return -1;
    if (n < 0 || (size_t)n > (r->n - r->at) / (each ? each : 1)) { r->bad = 1; return fail(r->err, r->errlen, "%s: more than the blob holds", what); }
    return 0;
}

static void norm3(float *n) {
    float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (l > 1e-12f && isfinite(l)) { n[0] /= l; n[1] /= l; n[2] /= l; } else { n[0] = 0; n[1] = 1; n[2] = 0; }
}
static void norm4(float *q) {
    float l = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (!(l > 1e-8f) || !isfinite(l)) { q[0] = q[1] = q[2] = 0; q[3] = 1; return; }
    for (int i = 0; i < 4; i++) q[i] /= l;
}
static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

static int decode(R *r, GltfModel *m) {
    char *err = r->err;
    size_t el = r->errlen;
    if (r->n < 8) return fail(err, el, "blob: %zu bytes", r->n);
    uint32_t magic = r_u32(r);
    if (magic == MODELBLOB_ERR_MAGIC) {
        uint32_t n = r_u32(r);
        char why[MODELBLOB_WHY_MAX + 1];
        if (n > MODELBLOB_WHY_MAX || r->n != 8 + (((size_t)n + 3) & ~(size_t)3)) return fail(err, el, "lord-model: a malformed answer");
        memcpy(why, r->b + 8, n);
        why[n] = 0;
        for (uint32_t i = 0; i < n; i++) if (why[i] < 0x20 || why[i] > 0x7e) why[i] = '?';
        return fail(err, el, "lord-model: %s", why);
    }
    if (magic != MODELBLOB_MAGIC) return fail(err, el, "blob: not a model");
    if (r->n > MODELBLOB_MAX || r->n < 40 || (r->n & 3)) return fail(err, el, "blob: %zu bytes", r->n);
    if (r_u32(r) != MODELBLOB_VERSION) return fail(err, el, "blob: unknown version");
    if (r_u32(r) != r->n) return fail(err, el, "blob: the header's length is not the blob's");
    int nn = r_i32(r), np = r_i32(r), nm = r_i32(r), ni = r_i32(r), hs = r_i32(r), nj = r_i32(r), na = r_i32(r);
    if (nn < 1 || nn > MODELBLOB_NODES_MAX) return fail(err, el, "blob: %d nodes", nn);
    if (np < 1 || np > MODELBLOB_PRIMS_MAX) return fail(err, el, "blob: %d primitives", np);
    if (nm < 0 || nm > MODELBLOB_MATS_MAX) return fail(err, el, "blob: %d materials", nm);
    if (ni < 0 || ni > MODELBLOB_IMAGES_MAX) return fail(err, el, "blob: %d images", ni);
    if (hs != 0 && hs != 1) return fail(err, el, "blob: bad skin flag");
    if (hs ? nj < 1 || nj > MODELBLOB_JOINTS_MAX : nj != 0) return fail(err, el, "blob: %d joints", nj);
    if (na < 0 || na > MODELBLOB_ANIMS_MAX) return fail(err, el, "blob: %d animations", na);

    /* nodes */
    if (r_room(r, nn, MODELBLOB_NAME + 48, "nodes")) return -1;
    m->nodes = calloc((size_t)nn, sizeof *m->nodes);
    m->order = calloc((size_t)nn, sizeof *m->order);
    if (!m->nodes || !m->order) return fail(err, el, "out of memory");
    m->nnodes = nn;
    for (int i = 0; i < nn; i++) {
        GltfNode *n = &m->nodes[i];
        if (r_name(r, n->name, "nodes")) return -1;
        n->parent = r_i32(r);
        n->mesh = r_i32(r);
        if (r_fs(r, n->t, 3, "nodes") || r_fs(r, n->r, 4, "nodes") || r_fs(r, n->s, 3, "nodes")) return -1;
        if (n->parent < -1 || n->parent >= nn || n->parent == i) return fail(err, el, "nodes[%d]: bad parent", i);
        if (n->mesh < -1 || n->mesh >= GLTF_MESHES_MAX) return fail(err, el, "nodes[%d]: bad mesh", i);
        norm4(n->r);
    }
    for (int a = 0; a < nn; a++) {
        int p = m->nodes[a].parent, steps = 0;
        while (p >= 0) {
            if (++steps >= GLTF_DEPTH_MAX) return fail(err, el, "nodes: a cycle or more than %d levels", GLTF_DEPTH_MAX);
            p = m->nodes[p].parent;
        }
    }
    int head = 0, tail = 0;
    for (int a = 0; a < nn; a++) if (m->nodes[a].parent < 0) m->order[tail++] = a;
    while (head < tail) {
        int p = m->order[head++];
        for (int a = 0; a < nn && tail < nn; a++) if (m->nodes[a].parent == p) m->order[tail++] = a;
    }
    if (tail != nn) return fail(err, el, "nodes: a cycle");

    /* materials */
    if (r_room(r, nm, 44 + MODELBLOB_NAME, "materials")) return -1;
    m->mats = calloc((size_t)nm + 1, sizeof *m->mats);
    if (!m->mats) return fail(err, el, "out of memory");
    for (int i = 0; i < nm; i++) {
        GltfMaterial *t = &m->mats[i];
        if (r_fs(r, t->color, 4, "materials") || r_fs(r, t->emissive, 3, "materials")) return -1;
        t->image = r_i32(r);
        t->alpha = r_i32(r);
        if (r_fs(r, &t->cutoff, 1, "materials")) return -1;
        t->double_sided = r_i32(r);
        if (r_name(r, t->name, "materials")) return -1;
        m->nmats = i + 1;
        if (t->image < -1 || t->image >= ni) return fail(err, el, "materials[%d]: bad image", i);
        if (t->alpha < GLTF_ALPHA_OPAQUE || t->alpha > GLTF_ALPHA_BLEND) return fail(err, el, "materials[%d]: bad alpha mode", i);
        if (t->double_sided != 0 && t->double_sided != 1) return fail(err, el, "materials[%d]: bad double-sided flag", i);
        for (int k = 0; k < 4; k++) t->color[k] = clamp01(t->color[k]);
        for (int k = 0; k < 3; k++) t->emissive[k] = clamp01(t->emissive[k]);
        t->cutoff = clamp01(t->cutoff);
    }

    /* images */
    m->images = calloc((size_t)ni + 1, sizeof *m->images);
    if (!m->images) return fail(err, el, "out of memory");
    for (int i = 0; i < ni; i++) {
        int w = r_i32(r), h = r_i32(r);
        if (r->bad) return -1;
        if (w < 1 || h < 1 || w > MODELBLOB_IMAGE_SIDE || h > MODELBLOB_IMAGE_SIDE) return fail(err, el, "images[%d]: %dx%d", i, w, h);
        size_t bytes = (size_t)w * h * 4;
        if (r_room(r, (long)bytes, 1, "images")) return -1;
        GltfImage *im = &m->images[i];
        im->rgba = malloc(bytes);
        if (!im->rgba) return fail(err, el, "out of memory");
        m->nimages = i + 1;
        im->w = w; im->h = h;
        if (r_bytes(r, im->rgba, bytes)) return -1;
    }

    /* skin */
    if (hs) {
        m->has_skin = 1;
        m->skin.njoints = nj;
        for (int j = 0; j < nj; j++) {
            int nd = r_i32(r);
            if (r->bad) return -1;
            if (nd < 0 || nd >= nn) return fail(err, el, "skin: joint %d's node", j);
            for (int k = 0; k < j; k++) if (m->skin.joints[k] == nd) return fail(err, el, "skin: joint %d twice", nd);
            m->skin.joints[j] = nd;
        }
        for (int j = 0; j < nj; j++) if (r_fs(r, m->skin.ibm[j], 16, "skin")) return -1;
    }

    /* primitives */
    if (r_room(r, np, 20, "primitives")) return -1;
    m->prims = calloc((size_t)np, sizeof *m->prims);
    if (!m->prims) return fail(err, el, "out of memory");
    long verts = 0, idx = 0;
    for (int i = 0; i < np; i++) {
        GltfPrim *p = &m->prims[i];
        m->nprims = i + 1;
        int nv = r_i32(r), nx = r_i32(r);
        p->material = r_i32(r);
        p->node = r_i32(r);
        uint32_t fl = r_u32(r);
        if (r->bad) return -1;
        if (nv < 1 || nv > MODELBLOB_VERTS_MAX || (verts += nv) > MODELBLOB_VERTS_TOTAL) return fail(err, el, "primitives[%d]: %d vertices", i, nv);
        if (nx < 3 || nx % 3 || nx > GLTF_INDICES_MAX || (idx += nx) > MODELBLOB_INDICES_TOTAL) return fail(err, el, "primitives[%d]: %d indices", i, nx);
        if (p->material < -1 || p->material >= nm) return fail(err, el, "primitives[%d]: bad material", i);
        if (p->node < 0 || p->node >= nn) return fail(err, el, "primitives[%d]: bad node", i);
        if (fl & ~(uint32_t)(MODELBLOB_UV | MODELBLOB_COL | MODELBLOB_SKIN)) return fail(err, el, "primitives[%d]: unknown flags", i);
        if ((fl & MODELBLOB_SKIN) && !hs) return fail(err, el, "primitives[%d]: skinned without a skin", i);
        size_t per = 24 + (fl & MODELBLOB_UV ? 8 : 0) + (fl & MODELBLOB_COL ? 16 : 0) + (fl & MODELBLOB_SKIN ? 20 : 0);
        if (r_room(r, nv, per, "primitives")) return -1;
        p->nverts = nv;
        size_t n = (size_t)nv;
        p->pos = malloc(n * 3 * sizeof(float));
        p->nrm = malloc(n * 3 * sizeof(float));
        if (!p->pos || !p->nrm) return fail(err, el, "out of memory");
        if (r_fs(r, p->pos, 3 * n, "positions") || r_fs(r, p->nrm, 3 * n, "normals")) return -1;
        for (size_t v = 0; v < n; v++) norm3(p->nrm + 3 * v);
        if (fl & MODELBLOB_UV) {
            if (!(p->uv = malloc(n * 2 * sizeof(float)))) return fail(err, el, "out of memory");
            if (r_fs(r, p->uv, 2 * n, "uv")) return -1;
        }
        if (fl & MODELBLOB_COL) {
            if (!(p->col = malloc(n * 4 * sizeof(float)))) return fail(err, el, "out of memory");
            if (r_fs(r, p->col, 4 * n, "colours")) return -1;
            for (size_t k = 0; k < 4 * n; k++) p->col[k] = clamp01(p->col[k]);
        }
        if (fl & MODELBLOB_SKIN) {
            p->jnt = malloc(n * 4);
            p->wgt = malloc(n * 4 * sizeof(float));
            if (!p->jnt || !p->wgt) return fail(err, el, "out of memory");
            if (r_bytes(r, p->jnt, n * 4) || r_fs(r, p->wgt, 4 * n, "weights")) return -1;
            for (size_t v = 0; v < n; v++) {
                float sum = 0;
                for (int k = 0; k < 4; k++) {
                    if (p->jnt[4 * v + k] >= nj) return fail(err, el, "primitives[%d]: joint %d past the skin's %d", i, p->jnt[4 * v + k], nj);
                    float *w = &p->wgt[4 * v + k];
                    if (*w < 0) *w = 0;
                    sum += *w;
                }
                if (sum > 1e-6f) for (int k = 0; k < 4; k++) p->wgt[4 * v + k] /= sum;
                else { p->wgt[4 * v] = 1; p->wgt[4 * v + 1] = p->wgt[4 * v + 2] = p->wgt[4 * v + 3] = 0; }
            }
            p->skinned = 1;
        }
        if (r_room(r, nx, 2, "indices")) return -1;
        p->idx = malloc((size_t)nx * sizeof(uint16_t));
        if (!p->idx) return fail(err, el, "out of memory");
        if (r_need(r, ((size_t)nx * 2 + 3) & ~(size_t)3)) return -1;
        const uint8_t *ib = r->b + r->at;
        for (int k = 0; k < nx; k++) {
            uint16_t u = (uint16_t)(ib[2 * k] | ib[2 * k + 1] << 8);
            if (u >= nv) return fail(err, el, "primitives[%d]: index %u past %d vertices", i, u, nv);
            p->idx[k] = u;
        }
        r->at += ((size_t)nx * 2 + 3) & ~(size_t)3;
        p->nidx = nx;
    }
    m->nverts_total = (int)verts;
    m->ntris_total = (int)(idx / 3);

    /* animations */
    if (r_room(r, na, MODELBLOB_NAME + 4, "animations")) return -1;
    m->anims = calloc((size_t)na + 1, sizeof *m->anims);
    if (!m->anims) return fail(err, el, "out of memory");
    long keys = 0;
    for (int a = 0; a < na; a++) {
        GltfAnim *an = &m->anims[a];
        m->nanims = a + 1;
        if (r_name(r, an->name, "animations")) return -1;
        int nc = r_i32(r);
        if (r->bad) return -1;
        if (nc < 0 || nc > MODELBLOB_CHANNELS_MAX || r_room(r, nc, 24, "channels")) return fail(err, el, "animations[%d]: %d channels", a, nc);
        an->ch = calloc((size_t)nc + 1, sizeof *an->ch);
        if (!an->ch) return fail(err, el, "out of memory");
        for (int c = 0; c < nc; c++) {
            GltfChannel *ch = &an->ch[c];
            ch->node = r_i32(r); ch->path = r_i32(r); ch->step = r_i32(r);
            int nk = r_i32(r);
            if (r->bad) return -1;
            if (ch->node < 0 || ch->node >= nn) return fail(err, el, "animations[%d].channels[%d]: bad node", a, c);
            if (ch->path < GLTF_PATH_T || ch->path > GLTF_PATH_S) return fail(err, el, "animations[%d].channels[%d]: bad path", a, c);
            if (ch->step != 0 && ch->step != 1) return fail(err, el, "animations[%d].channels[%d]: bad interpolation", a, c);
            if (nk < 1 || nk > MODELBLOB_KEYS_MAX || (keys += nk) > MODELBLOB_KEYS_TOTAL) return fail(err, el, "animations[%d].channels[%d]: %d keys", a, c, nk);
            int comp = ch->path == GLTF_PATH_R ? 4 : 3;
            if (r_room(r, nk, 4 + 4 * (size_t)comp, "keys")) return -1;
            ch->time = malloc((size_t)nk * sizeof(float));
            ch->val = malloc((size_t)nk * comp * sizeof(float));
            if (!ch->time || !ch->val) { free(ch->time); free(ch->val); ch->time = ch->val = NULL; return fail(err, el, "out of memory"); }
            ch->nkeys = nk;
            an->nch = c + 1;
            if (r_fs(r, ch->time, (size_t)nk, "keys") || r_fs(r, ch->val, (size_t)nk * comp, "keys")) return -1;
            for (int k = 0; k < nk; k++)
                if (ch->time[k] < 0 || ch->time[k] > GLTF_TIME_MAX || (k && ch->time[k] < ch->time[k - 1]))
                    return fail(err, el, "animations[%d].channels[%d]: key times must rise from 0", a, c);
            if (comp == 4) for (int k = 0; k < nk; k++) norm4(ch->val + 4 * k);
            if (ch->time[nk - 1] > an->duration) an->duration = ch->time[nk - 1];
        }
    }
    if (r->bad) return -1;
    if (r->at != r->n) return fail(err, el, "blob: %zu bytes after the last section", r->n - r->at);

    /* rest-pose bounds, computed here (gltf.c's own pose code) */
    float (*trs)[10] = malloc((size_t)nn * sizeof *trs);
    float (*world)[16] = malloc((size_t)nn * sizeof *world);
    float (*pal)[12] = malloc(GLTF_JOINTS_MAX * sizeof *pal);
    if (!trs || !world || !pal) { free(trs); free(world); free(pal); return fail(err, el, "out of memory"); }
    gltf_sample(m, -1, 0, trs);
    gltf_world(m, (const float (*)[10])trs, world);
    gltf_palette(m, (const float (*)[16])world, pal);
    for (int k = 0; k < 3; k++) { m->bmin[k] = 1e30f; m->bmax[k] = -1e30f; }
    for (int pi = 0; pi < m->nprims; pi++) {
        const GltfPrim *p = &m->prims[pi];
        for (int i = 0; i < p->nverts; i++) {
            const float *v = p->pos + 3 * i;
            float o[3] = { 0, 0, 0 };
            if (p->skinned) {
                for (int k = 0; k < 4; k++) {
                    float w = p->wgt[4 * i + k];
                    if (!w) continue;
                    const float *q = pal[p->jnt[4 * i + k]];
                    for (int j = 0; j < 3; j++) o[j] += w * (q[4 * j] * v[0] + q[4 * j + 1] * v[1] + q[4 * j + 2] * v[2] + q[4 * j + 3]);
                }
            } else {
                const float *w = world[p->node];
                for (int j = 0; j < 3; j++) o[j] = w[j] * v[0] + w[4 + j] * v[1] + w[8 + j] * v[2] + w[12 + j];
            }
            for (int k = 0; k < 3; k++) { if (o[k] < m->bmin[k]) m->bmin[k] = o[k]; if (o[k] > m->bmax[k]) m->bmax[k] = o[k]; }
        }
    }
    free(trs); free(world); free(pal);
    for (int k = 0; k < 3; k++)
        if (!isfinite(m->bmin[k]) || !isfinite(m->bmax[k]) || m->bmax[k] - m->bmin[k] > 1e6f) return fail(err, el, "blob: bounds not finite");
    return 0;
}

int modelblob_decode(const uint8_t *buf, size_t len, GltfModel *m, char *err, size_t errlen) {
    memset(m, 0, sizeof *m);
    if (err && errlen) err[0] = 0;
    if (!buf) return fail(err, errlen, "blob: none");
    R r = { buf, len, 0, err, errlen, 0 };
    int rc = decode(&r, m);
    if (rc && err && errlen && !err[0]) fail(err, errlen, "blob: refused");
    return rc;
}
