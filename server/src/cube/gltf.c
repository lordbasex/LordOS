/* gltf.c — LordOS's own minimal glTF 2.0 (.glb) reader; gltf.h says what it accepts and why. */
#include "gltf.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sec/json.h"
#include "stb_image.h"

#define GLB_MAGIC 0x46546C67u   /* "glTF" */
#define CHUNK_JSON 0x4E4F534Au  /* "JSON" */
#define CHUNK_BIN  0x004E4942u  /* "BIN\0" */

enum { CT_I8 = 5120, CT_U8 = 5121, CT_I16 = 5122, CT_U16 = 5123, CT_U32 = 5125, CT_F32 = 5126 };

typedef struct { size_t off, len, stride; } View;

typedef struct {
    int count, ncomp, ct, norm;
    const uint8_t *p;     /* first element */
    size_t stride;        /* bytes between elements */
} Acc;

typedef struct {
    const JVal *root;
    const uint8_t *bin; size_t binlen;
    int nviews; View *views;
    int naccs; const JVal **accs;
    int ntex; int *tex_image;
    char *err; size_t errlen;
    int failed;
} Ctx;

static int fail(Ctx *c, const char *fmt, ...) {
    if (!c->failed && c->err && c->errlen) {
        va_list ap; va_start(ap, fmt);
        vsnprintf(c->err, c->errlen, fmt, ap);
        va_end(ap);
    }
    c->failed = 1;
    return -1;
}

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* ---- JSON helpers: every number that is an index or a count must be an exact non-negative integer ---- */

static const JVal *arr(const JVal *o, const char *k) { const JVal *v = json_get(o, k); return v && v->type == J_ARR ? v : NULL; }
static const JVal *obj(const JVal *o, const char *k) { const JVal *v = json_get(o, k); return v && v->type == J_OBJ ? v : NULL; }
static const JVal *nth(const JVal *a, int i) { if (!a || a->type != J_ARR || i < 0) return NULL; const JVal *v = a->kid; while (v && i--) v = v->next; return v; }

/* key absent: def; present: must be an integer in [lo, hi] or -2 is returned (error) */
static long intval(const JVal *o, const char *k, long def, long lo, long hi) {
    const JVal *v = json_get(o, k);
    if (!v) return def;
    if (v->type != J_NUM || !isfinite(v->num) || v->num != floor(v->num) || v->num < (double)lo || v->num > (double)hi) return -2;
    return (long)v->num;
}

static int numarr(const JVal *a, float *out, int n) {
    if (!a || a->type != J_ARR || (int)a->len != n) return -1;
    int i = 0;
    for (const JVal *v = a->kid; v; v = v->next, i++) {
        if (v->type != J_NUM || !isfinite(v->num) || fabs(v->num) > GLTF_VALUE_MAX) return -1;
        out[i] = (float)v->num;
    }
    return 0;
}

static void copyname(char *dst, const char *src) {
    size_t j = 0;
    if (src) for (size_t i = 0; src[i] && j + 1 < GLTF_NAME_MAX; i++) {
        unsigned char ch = (unsigned char)src[i];
        dst[j++] = (ch >= 0x20 && ch < 0x7f) ? (char)ch : '_';
    }
    dst[j] = 0;
}

/* ---- buffers, views and accessors ---- */

static int read_views(Ctx *c) {
    const JVal *bufs = arr(c->root, "buffers");
    if (!bufs) { c->nviews = 0; return 0; }
    if (bufs->len != 1) return fail(c, "buffers: exactly one (the BIN chunk) is read, %zu given", bufs->len);
    const JVal *b = bufs->kid;
    if (!b || b->type != J_OBJ) return fail(c, "buffers[0]: not an object");
    if (json_get(b, "uri")) return fail(c, "buffers[0]: a uri (only the GLB's own BIN chunk is read)");
    long bl = intval(b, "byteLength", -1, 1, GLTF_FILE_MAX);
    if (bl < 0) return fail(c, "buffers[0].byteLength: missing or out of range");
    if (!c->bin || (size_t)bl > c->binlen) return fail(c, "buffers[0]: longer than the BIN chunk");
    size_t buflen = (size_t)bl;
    const JVal *vs = arr(c->root, "bufferViews");
    if (!vs) return 0;
    if (vs->len > GLTF_VIEWS_MAX) return fail(c, "bufferViews: more than %d", GLTF_VIEWS_MAX);
    c->nviews = (int)vs->len;
    c->views = calloc((size_t)c->nviews + 1, sizeof *c->views);
    if (!c->views) return fail(c, "out of memory");
    int i = 0;
    for (const JVal *v = vs->kid; v; v = v->next, i++) {
        if (v->type != J_OBJ) return fail(c, "bufferViews[%d]: not an object", i);
        long bi = intval(v, "buffer", -1, 0, 0);
        long off = intval(v, "byteOffset", 0, 0, GLTF_FILE_MAX);
        long len = intval(v, "byteLength", -1, 1, GLTF_FILE_MAX);
        long st = intval(v, "byteStride", 0, 4, 252);
        if (bi != 0 || off < 0 || len < 0 || st < 0 || (st && st % 4))
            return fail(c, "bufferViews[%d]: bad buffer, offset, length or stride", i);
        if ((size_t)off + (size_t)len > buflen) return fail(c, "bufferViews[%d]: past the end of the buffer", i);
        c->views[i] = (View){ (size_t)off, (size_t)len, (size_t)st };
    }
    return 0;
}

static int ncomp_of(const char *t) {
    if (!t) return 0;
    if (!strcmp(t, "SCALAR")) return 1;
    if (!strcmp(t, "VEC2")) return 2;
    if (!strcmp(t, "VEC3")) return 3;
    if (!strcmp(t, "VEC4")) return 4;
    if (!strcmp(t, "MAT4")) return 16;
    return 0;   /* MAT2/MAT3 are never needed here */
}
static int csize(int ct) { return ct == CT_I8 || ct == CT_U8 ? 1 : ct == CT_I16 || ct == CT_U16 ? 2 : ct == CT_U32 || ct == CT_F32 ? 4 : 0; }

/* Resolves accessor ai with every bound checked. maxcount caps its element count. */
static int acc_get(Ctx *c, long ai, int maxcount, Acc *a) {
    if (ai < 0 || ai >= c->naccs) return fail(c, "accessor %ld: no such accessor", ai);
    const JVal *o = c->accs[ai];
    if (!o || o->type != J_OBJ) return fail(c, "accessors[%ld]: not an object", ai);
    if (json_get(o, "sparse")) return fail(c, "accessors[%ld]: sparse accessors are not read", ai);
    long bv = intval(o, "bufferView", -1, 0, (long)c->nviews - 1);
    if (bv < 0) return fail(c, "accessors[%ld]: needs a valid bufferView", ai);
    long off = intval(o, "byteOffset", 0, 0, GLTF_FILE_MAX);
    long ct = intval(o, "componentType", -1, CT_I8, CT_F32);
    long cnt = intval(o, "count", -1, 1, maxcount);
    int nc = ncomp_of(json_str(o, "type"));
    int cs = csize((int)ct);
    if (off < 0 || ct < 0 || cnt < 0 || !nc || !cs) return fail(c, "accessors[%ld]: bad offset, type, componentType or count", ai);
    if (off % cs) return fail(c, "accessors[%ld]: offset not aligned", ai);
    const View *v = &c->views[bv];
    size_t esize = (size_t)nc * (size_t)cs;
    size_t stride = v->stride ? v->stride : esize;
    if (stride < esize) return fail(c, "accessors[%ld]: stride smaller than an element", ai);
    unsigned long long end = (unsigned long long)off + (unsigned long long)stride * (unsigned long long)(cnt - 1) + esize;
    if (end > v->len) return fail(c, "accessors[%ld]: past the end of its buffer view", ai);
    a->count = (int)cnt; a->ncomp = nc; a->ct = (int)ct;
    a->norm = json_bool(o, "normalized", 0);
    a->p = c->bin + v->off + (size_t)off;
    a->stride = stride;
    return 0;
}

/* element i, component k, as a float (normalised integers per the glTF rules) */
static float acc_f(const Acc *a, int i, int k) {
    const uint8_t *p = a->p + (size_t)i * a->stride + (size_t)k * (size_t)csize(a->ct);
    switch (a->ct) {
    case CT_F32: { float f; memcpy(&f, p, 4); return f; }
    case CT_U8:  return a->norm ? p[0] / 255.0f : (float)p[0];
    case CT_I8:  { int8_t s; memcpy(&s, p, 1); return a->norm ? fmaxf(s / 127.0f, -1.0f) : (float)s; }
    case CT_U16: { uint16_t u; memcpy(&u, p, 2); return a->norm ? u / 65535.0f : (float)u; }
    case CT_I16: { int16_t s; memcpy(&s, p, 2); return a->norm ? fmaxf(s / 32767.0f, -1.0f) : (float)s; }
    case CT_U32: { uint32_t u; memcpy(&u, p, 4); return (float)u; }
    }
    return 0;
}
static uint32_t acc_u(const Acc *a, int i, int k) {
    const uint8_t *p = a->p + (size_t)i * a->stride + (size_t)k * (size_t)csize(a->ct);
    switch (a->ct) {
    case CT_U8: return p[0];
    case CT_U16: { uint16_t u; memcpy(&u, p, 2); return u; }
    case CT_U32: { uint32_t u; memcpy(&u, p, 4); return u; }
    }
    return 0xffffffffu;
}

/* reads a float accessor of nc components into a new array; finite values only */
static float *acc_floats(Ctx *c, long ai, int nc, int maxcount, int want_count, int allow_norm, int *count) {
    Acc a;
    if (acc_get(c, ai, maxcount, &a)) return NULL;
    if (a.ncomp != nc) { fail(c, "accessors[%ld]: %d components, %d expected", ai, a.ncomp, nc); return NULL; }
    if (a.ct != CT_F32 && !(allow_norm && a.norm && (a.ct == CT_U8 || a.ct == CT_U16 || a.ct == CT_I8 || a.ct == CT_I16))) {
        fail(c, "accessors[%ld]: component type %d not accepted here", ai, a.ct); return NULL;
    }
    if (want_count >= 0 && a.count != want_count) { fail(c, "accessors[%ld]: %d elements, %d expected", ai, a.count, want_count); return NULL; }
    float *out = malloc((size_t)a.count * (size_t)nc * sizeof(float));
    if (!out) { fail(c, "out of memory"); return NULL; }
    for (int i = 0; i < a.count; i++)
        for (int k = 0; k < nc; k++) {
            float f = acc_f(&a, i, k);
            if (!isfinite(f) || fabsf(f) > GLTF_VALUE_MAX) { free(out); fail(c, "accessors[%ld]: a value that is not finite", ai); return NULL; }
            out[(size_t)i * (size_t)nc + (size_t)k] = f;
        }
    if (count) *count = a.count;
    return out;
}

/* ---- small math ---- */

static void m4_id(float *m) { memset(m, 0, 16 * sizeof(float)); m[0] = m[5] = m[10] = m[15] = 1; }
static void m4_mul(float *o, const float *a, const float *b) {
    float r[16];
    for (int col = 0; col < 4; col++)
        for (int row = 0; row < 4; row++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a[k * 4 + row] * b[col * 4 + k];
            r[col * 4 + row] = s;
        }
    memcpy(o, r, sizeof r);
}
static void m4_trs(float *m, const float *t, const float *q, const float *s) {
    float x = q[0], y = q[1], z = q[2], w = q[3];
    float xx = x * x, yy = y * y, zz = z * z, xy = x * y, xz = x * z, yz = y * z, wx = w * x, wy = w * y, wz = w * z;
    m[0] = (1 - 2 * (yy + zz)) * s[0]; m[1] = 2 * (xy + wz) * s[0];       m[2] = 2 * (xz - wy) * s[0];       m[3] = 0;
    m[4] = 2 * (xy - wz) * s[1];       m[5] = (1 - 2 * (xx + zz)) * s[1]; m[6] = 2 * (yz + wx) * s[1];       m[7] = 0;
    m[8] = 2 * (xz + wy) * s[2];       m[9] = 2 * (yz - wx) * s[2];       m[10] = (1 - 2 * (xx + yy)) * s[2]; m[11] = 0;
    m[12] = t[0]; m[13] = t[1]; m[14] = t[2]; m[15] = 1;
}
static void q_norm(float *q) {
    float l = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (!(l > 1e-8f) || !isfinite(l)) { q[0] = q[1] = q[2] = 0; q[3] = 1; return; }
    for (int i = 0; i < 4; i++) q[i] /= l;
}
static void q_slerp(float *o, const float *a, const float *b, float t) {
    float bb[4] = { b[0], b[1], b[2], b[3] };
    float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    if (d < 0) { d = -d; for (int i = 0; i < 4; i++) bb[i] = -bb[i]; }
    float ka, kb;
    if (d > 0.9995f) { ka = 1 - t; kb = t; }
    else {
        float th = acosf(d), sn = sinf(th);
        ka = sinf((1 - t) * th) / sn; kb = sinf(t * th) / sn;
    }
    for (int i = 0; i < 4; i++) o[i] = ka * a[i] + kb * bb[i];
    q_norm(o);
}

/* ---- nodes ---- */

static int read_nodes(Ctx *c, GltfModel *m) {
    const JVal *ns = arr(c->root, "nodes");
    if (!ns || !ns->len) return fail(c, "nodes: none");
    if (ns->len > GLTF_NODES_MAX) return fail(c, "nodes: more than %d", GLTF_NODES_MAX);
    int n = (int)ns->len;
    m->nodes = calloc((size_t)n, sizeof *m->nodes);
    m->order = calloc((size_t)n, sizeof *m->order);
    if (!m->nodes || !m->order) return fail(c, "out of memory");
    m->nnodes = n;
    for (int i = 0; i < n; i++) m->nodes[i].parent = -1;
    int i = 0;
    for (const JVal *v = ns->kid; v; v = v->next, i++) {
        GltfNode *nd = &m->nodes[i];
        if (v->type != J_OBJ) return fail(c, "nodes[%d]: not an object", i);
        copyname(nd->name, json_str(v, "name"));
        nd->s[0] = nd->s[1] = nd->s[2] = 1; nd->r[3] = 1;
        const JVal *mx = json_get(v, "matrix");
        if (mx) {
            float f[16], id[16];
            m4_id(id);
            if (numarr(mx, f, 16)) return fail(c, "nodes[%d].matrix: not 16 numbers", i);
            for (int k = 0; k < 16; k++) if (fabsf(f[k] - id[k]) > 1e-6f) return fail(c, "nodes[%d].matrix: only translation/rotation/scale are read", i);
        }
        if (json_get(v, "translation") && numarr(json_get(v, "translation"), nd->t, 3)) return fail(c, "nodes[%d].translation", i);
        if (json_get(v, "rotation") && numarr(json_get(v, "rotation"), nd->r, 4)) return fail(c, "nodes[%d].rotation", i);
        if (json_get(v, "scale") && numarr(json_get(v, "scale"), nd->s, 3)) return fail(c, "nodes[%d].scale", i);
        q_norm(nd->r);
        long me = intval(v, "mesh", -1, 0, 1 << 20);
        if (me == -2) return fail(c, "nodes[%d].mesh: bad index", i);
        nd->mesh = (int)me;
        long sk = intval(v, "skin", -1, 0, 0);
        if (sk == -2) return fail(c, "nodes[%d].skin: only skin 0 is read", i);
        const JVal *ch = json_get(v, "children");
        if (ch) {
            if (ch->type != J_ARR) return fail(c, "nodes[%d].children: not an array", i);
            for (const JVal *k = ch->kid; k; k = k->next) {
                if (k->type != J_NUM || k->num != floor(k->num) || k->num < 0 || k->num >= n || (int)k->num == i)
                    return fail(c, "nodes[%d].children: bad index", i);
                int ci = (int)k->num;
                if (m->nodes[ci].parent != -1) return fail(c, "nodes[%d]: two parents", ci);
                m->nodes[ci].parent = i;
            }
        }
    }
    /* no cycles and a bounded depth: every parent chain ends within GLTF_DEPTH_MAX - 1 steps */
    for (int a = 0; a < n; a++) {
        int p = m->nodes[a].parent, steps = 0;
        while (p >= 0) {
            if (++steps >= GLTF_DEPTH_MAX) return fail(c, "nodes: a cycle or more than %d levels", GLTF_DEPTH_MAX);
            p = m->nodes[p].parent;
        }
    }
    /* parents before children: breadth-first from the roots */
    int head = 0, tail = 0;
    for (int a = 0; a < n; a++) if (m->nodes[a].parent < 0) m->order[tail++] = a;
    while (head < tail) {
        int p = m->order[head++];
        for (int a = 0; a < n; a++) if (m->nodes[a].parent == p) m->order[tail++] = a;
    }
    if (tail != n) return fail(c, "nodes: a cycle");
    return 0;
}

/* ---- materials, textures, images ---- */

/* The PNG's chunk structure, walked before stb_image sees it: IHDR first (13 bytes), every chunk inside the view,
 * at least one IDAT and none empty (stb would memcpy into a NULL buffer for an empty first IDAT), IEND last. */
static int png_chunks_ok(const uint8_t *p, size_t len) {
    size_t pos = 8;
    int n = 0, idat = 0;
    while (pos + 12 <= len) {
        uint32_t cl = (uint32_t)p[pos] << 24 | (uint32_t)p[pos + 1] << 16 | (uint32_t)p[pos + 2] << 8 | p[pos + 3];
        const uint8_t *t = p + pos + 4;
        if (cl > len - pos - 12) return 0;
        if (n++ == 0 && (memcmp(t, "IHDR", 4) || cl != 13)) return 0;
        if (!memcmp(t, "IDAT", 4)) { if (!cl) return 0; idat = 1; }
        pos += 12 + (size_t)cl;
        if (!memcmp(t, "IEND", 4)) return idat && pos == len;
    }
    return 0;
}

static int read_images(Ctx *c, GltfModel *m) {
    const JVal *is = arr(c->root, "images");
    if (is) {
        if (is->len > GLTF_IMAGES_MAX) return fail(c, "images: more than %d", GLTF_IMAGES_MAX);
        m->nimages = (int)is->len;
        m->images = calloc((size_t)m->nimages + 1, sizeof *m->images);
        if (!m->images) return fail(c, "out of memory");
        int i = 0;
        size_t pixels = 0;
        for (const JVal *v = is->kid; v; v = v->next, i++) {
            if (v->type != J_OBJ) return fail(c, "images[%d]: not an object", i);
            if (json_get(v, "uri")) return fail(c, "images[%d]: a uri (only images inside the GLB are read)", i);
            const char *mt = json_str(v, "mimeType");
            if (!mt || strcmp(mt, "image/png")) return fail(c, "images[%d]: only image/png is read", i);
            long bv = intval(v, "bufferView", -1, 0, (long)c->nviews - 1);
            if (bv < 0) return fail(c, "images[%d]: needs a bufferView", i);
            const View *vw = &c->views[bv];
            const uint8_t *p = c->bin + vw->off;
            static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
            if (vw->len < 33 || memcmp(p, sig, 8) || vw->len > (size_t)INT32_MAX || !png_chunks_ok(p, vw->len))
                return fail(c, "images[%d]: not a PNG", i);
            int w = 0, h = 0, comp = 0;
            if (!stbi_info_from_memory(p, (int)vw->len, &w, &h, &comp) || w < 1 || h < 1 || w > GLTF_IMAGE_MAX || h > GLTF_IMAGE_MAX)
                return fail(c, "images[%d]: size not accepted", i);
            pixels += (size_t)w * (size_t)h;
            if (pixels > GLTF_IMAGE_PIXELS) return fail(c, "images: more than %u pixels together", GLTF_IMAGE_PIXELS);
            int w2, h2;
            uint8_t *px = stbi_load_from_memory(p, (int)vw->len, &w2, &h2, &comp, 4);
            if (!px) return fail(c, "images[%d]: the PNG does not decode", i);
            if (w2 != w || h2 != h) { stbi_image_free(px); return fail(c, "images[%d]: size changed while decoding", i); }
            m->images[i] = (GltfImage){ w, h, px };
        }
    }
    const JVal *ts = arr(c->root, "textures");
    if (ts) {
        if (ts->len > GLTF_MATS_MAX) return fail(c, "textures: more than %d", GLTF_MATS_MAX);
        c->ntex = (int)ts->len;
        c->tex_image = calloc((size_t)c->ntex + 1, sizeof(int));
        if (!c->tex_image) return fail(c, "out of memory");
        int i = 0;
        for (const JVal *v = ts->kid; v; v = v->next, i++) {
            long src = v->type == J_OBJ ? intval(v, "source", -1, 0, (long)m->nimages - 1) : -2;
            if (src < 0) return fail(c, "textures[%d]: needs a valid source", i);
            c->tex_image[i] = (int)src;
        }
    }
    return 0;
}

static int read_materials(Ctx *c, GltfModel *m) {
    const JVal *ms = arr(c->root, "materials");
    if (!ms) return 0;
    if (ms->len > GLTF_MATS_MAX) return fail(c, "materials: more than %d", GLTF_MATS_MAX);
    m->nmats = (int)ms->len;
    m->mats = calloc((size_t)m->nmats + 1, sizeof *m->mats);
    if (!m->mats) return fail(c, "out of memory");
    int i = 0;
    for (const JVal *v = ms->kid; v; v = v->next, i++) {
        GltfMaterial *mt = &m->mats[i];
        mt->color[0] = mt->color[1] = mt->color[2] = mt->color[3] = 1;
        mt->image = -1;
        mt->cutoff = 0.5f;
        if (v->type != J_OBJ) return fail(c, "materials[%d]: not an object", i);
        copyname(mt->name, json_str(v, "name"));
        const JVal *em = json_get(v, "emissiveFactor");
        if (em && numarr(em, mt->emissive, 3)) return fail(c, "materials[%d].emissiveFactor", i);
        for (int k = 0; k < 3; k++) mt->emissive[k] = fminf(1, fmaxf(0, mt->emissive[k]));
        const JVal *am = json_get(v, "alphaMode");
        if (am) {
            if (am->type != J_STR) return fail(c, "materials[%d].alphaMode: not text", i);
            if (!strcmp(am->str, "OPAQUE")) mt->alpha = GLTF_ALPHA_OPAQUE;
            else if (!strcmp(am->str, "MASK")) mt->alpha = GLTF_ALPHA_MASK;
            else if (!strcmp(am->str, "BLEND")) mt->alpha = GLTF_ALPHA_BLEND;
            else return fail(c, "materials[%d].alphaMode: unknown", i);
        }
        const JVal *co = json_get(v, "alphaCutoff");
        if (co) {
            if (co->type != J_NUM || !isfinite(co->num) || co->num < 0 || co->num > 1) return fail(c, "materials[%d].alphaCutoff", i);
            mt->cutoff = (float)co->num;
        }
        const JVal *ds = json_get(v, "doubleSided");
        if (ds) {
            if (ds->type != J_BOOL) return fail(c, "materials[%d].doubleSided: not a boolean", i);
            mt->double_sided = ds->num != 0;
        }
        const JVal *pbr = obj(v, "pbrMetallicRoughness");
        if (!pbr) continue;
        const JVal *bc = json_get(pbr, "baseColorFactor");
        if (bc && numarr(bc, mt->color, 4)) return fail(c, "materials[%d].baseColorFactor", i);
        for (int k = 0; k < 4; k++) mt->color[k] = fminf(1, fmaxf(0, mt->color[k]));
        const JVal *bt = obj(pbr, "baseColorTexture");
        if (bt) {
            long ti = intval(bt, "index", -1, 0, (long)c->ntex - 1);
            long tc = intval(bt, "texCoord", 0, 0, 0);
            if (ti < 0 || tc < 0) return fail(c, "materials[%d].baseColorTexture: bad index or texCoord", i);
            mt->image = c->tex_image[ti];
        }
    }
    return 0;
}

/* ---- skin ---- */

static int read_skin(Ctx *c, GltfModel *m) {
    const JVal *ss = arr(c->root, "skins");
    if (!ss || !ss->len) return 0;
    if (ss->len > 1) return fail(c, "skins: only one skin is read");
    const JVal *s = ss->kid;
    const JVal *js = s->type == J_OBJ ? arr(s, "joints") : NULL;
    if (!js || !js->len || js->len > GLTF_JOINTS_MAX) return fail(c, "skins[0].joints: 1 to %d joints", GLTF_JOINTS_MAX);
    GltfSkin *sk = &m->skin;
    sk->njoints = (int)js->len;
    int i = 0;
    for (const JVal *v = js->kid; v; v = v->next, i++) {
        if (v->type != J_NUM || v->num != floor(v->num) || v->num < 0 || v->num >= m->nnodes) return fail(c, "skins[0].joints[%d]: bad node", i);
        sk->joints[i] = (int)v->num;
        for (int k = 0; k < i; k++) if (sk->joints[k] == sk->joints[i]) return fail(c, "skins[0].joints: node %d twice", sk->joints[i]);
    }
    long ib = intval(s, "inverseBindMatrices", -1, 0, GLTF_ACCESSORS_MAX);
    if (ib == -2) return fail(c, "skins[0].inverseBindMatrices: bad index");
    if (ib >= 0) {
        float *f = acc_floats(c, ib, 16, GLTF_JOINTS_MAX, sk->njoints, 0, NULL);
        if (!f) return -1;
        memcpy(sk->ibm, f, (size_t)sk->njoints * 16 * sizeof(float));
        free(f);
    } else for (i = 0; i < sk->njoints; i++) m4_id(sk->ibm[i]);
    m->has_skin = 1;
    return 0;
}

/* ---- meshes ---- */

static void compute_normals(GltfPrim *p) {
    memset(p->nrm, 0, (size_t)p->nverts * 3 * sizeof(float));
    for (int t = 0; t + 2 < p->nidx; t += 3) {
        const float *a = p->pos + 3 * p->idx[t], *b = p->pos + 3 * p->idx[t + 1], *d = p->pos + 3 * p->idx[t + 2];
        float u[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, v[3] = { d[0] - a[0], d[1] - a[1], d[2] - a[2] };
        float n[3] = { u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] };
        for (int k = 0; k < 3; k++) for (int j = 0; j < 3; j++) p->nrm[3 * p->idx[t + k] + j] += n[j];
    }
    for (int i = 0; i < p->nverts; i++) {
        float *n = p->nrm + 3 * i, l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (l > 1e-12f) { n[0] /= l; n[1] /= l; n[2] /= l; } else { n[0] = 0; n[1] = 1; n[2] = 0; }
    }
}

static int read_prim(Ctx *c, GltfModel *m, const JVal *pv, int node, int skinned, GltfPrim *p) {
    p->node = node;
    const JVal *at = obj(pv, "attributes");
    if (!at) return fail(c, "primitive: no attributes");
    long mode = intval(pv, "mode", 4, 0, 6);
    if (mode != 4) return fail(c, "primitive: only triangles are read");
    if (json_get(pv, "targets")) { /* morph targets: ignored */ }
    long mat = intval(pv, "material", -1, 0, (long)m->nmats - 1);
    if (mat == -2) return fail(c, "primitive: bad material");
    p->material = (int)mat;
    long pa = intval(at, "POSITION", -1, 0, GLTF_ACCESSORS_MAX);
    if (pa < 0) return fail(c, "primitive: no POSITION");
    if (!(p->pos = acc_floats(c, pa, 3, GLTF_VERTS_MAX, -1, 0, &p->nverts))) return -1;
    if (m->nverts_total + p->nverts > GLTF_VERTS_TOTAL) return fail(c, "meshes: more than %d vertices", GLTF_VERTS_TOTAL);
    m->nverts_total += p->nverts;
    int nv = p->nverts;
    long a;
    if ((a = intval(at, "NORMAL", -1, 0, GLTF_ACCESSORS_MAX)) == -2) return fail(c, "primitive: bad NORMAL");
    if (a >= 0 && !(p->nrm = acc_floats(c, a, 3, GLTF_VERTS_MAX, nv, 0, NULL))) return -1;
    if ((a = intval(at, "TEXCOORD_0", -1, 0, GLTF_ACCESSORS_MAX)) == -2) return fail(c, "primitive: bad TEXCOORD_0");
    if (a >= 0 && !(p->uv = acc_floats(c, a, 2, GLTF_VERTS_MAX, nv, 1, NULL))) return -1;
    if ((a = intval(at, "COLOR_0", -1, 0, GLTF_ACCESSORS_MAX)) == -2) return fail(c, "primitive: bad COLOR_0");
    if (a >= 0) {
        Acc ca;
        if (acc_get(c, a, GLTF_VERTS_MAX, &ca)) return -1;
        if (ca.ncomp != 3 && ca.ncomp != 4) return fail(c, "primitive: COLOR_0 must be VEC3 or VEC4");
        float *f = acc_floats(c, a, ca.ncomp, GLTF_VERTS_MAX, nv, 1, NULL);
        if (!f) return -1;
        p->col = malloc((size_t)nv * 4 * sizeof(float));
        if (!p->col) { free(f); return fail(c, "out of memory"); }
        for (int i = 0; i < nv; i++) for (int k = 0; k < 4; k++)
            p->col[4 * i + k] = k < ca.ncomp ? fminf(1, fmaxf(0, f[i * ca.ncomp + k])) : 1;
        free(f);
    }
    long ja = intval(at, "JOINTS_0", -1, 0, GLTF_ACCESSORS_MAX), wa = intval(at, "WEIGHTS_0", -1, 0, GLTF_ACCESSORS_MAX);
    if (ja == -2 || wa == -2) return fail(c, "primitive: bad JOINTS_0 or WEIGHTS_0");
    if (skinned) {
        if (ja < 0 || wa < 0) return fail(c, "primitive: a skinned node's primitive without JOINTS_0 and WEIGHTS_0");
        Acc j;
        if (acc_get(c, ja, GLTF_VERTS_MAX, &j)) return -1;
        if (j.ncomp != 4 || (j.ct != CT_U8 && j.ct != CT_U16) || j.count != nv) return fail(c, "primitive: JOINTS_0 must be %d VEC4 of u8/u16", nv);
        if (!(p->wgt = acc_floats(c, wa, 4, GLTF_VERTS_MAX, nv, 1, NULL))) return -1;
        p->jnt = malloc((size_t)nv * 4);
        if (!p->jnt) return fail(c, "out of memory");
        for (int i = 0; i < nv; i++) {
            float sum = 0;
            for (int k = 0; k < 4; k++) {
                uint32_t ji = acc_u(&j, i, k);
                float w = p->wgt[4 * i + k];
                if (w < 0) w = 0;
                if (ji >= (uint32_t)m->skin.njoints) {
                    if (w > 0) return fail(c, "primitive: joint %u past the skin's %d", ji, m->skin.njoints);
                    ji = 0;
                }
                p->jnt[4 * i + k] = (uint8_t)ji;
                p->wgt[4 * i + k] = w;
                sum += w;
            }
            if (sum > 1e-6f) for (int k = 0; k < 4; k++) p->wgt[4 * i + k] /= sum;
            else { p->wgt[4 * i] = 1; p->wgt[4 * i + 1] = p->wgt[4 * i + 2] = p->wgt[4 * i + 3] = 0; }
        }
        p->skinned = 1;
    }
    long ia = intval(pv, "indices", -1, 0, GLTF_ACCESSORS_MAX);
    if (ia == -2) return fail(c, "primitive: bad indices");
    if (ia >= 0) {
        Acc ix;
        if (acc_get(c, ia, GLTF_INDICES_MAX, &ix)) return -1;
        if (ix.ncomp != 1 || (ix.ct != CT_U8 && ix.ct != CT_U16 && ix.ct != CT_U32)) return fail(c, "primitive: indices must be unsigned scalars");
        if (ix.count % 3) return fail(c, "primitive: index count not a multiple of 3");
        if (m->ntris_total + ix.count / 3 > GLTF_INDICES_TOTAL / 3) return fail(c, "meshes: more than %d indices", GLTF_INDICES_TOTAL);
        p->nidx = ix.count;
        p->idx = malloc((size_t)ix.count * sizeof(uint16_t));
        if (!p->idx) return fail(c, "out of memory");
        for (int i = 0; i < ix.count; i++) {
            uint32_t u = acc_u(&ix, i, 0);
            if (u >= (uint32_t)nv) return fail(c, "primitive: index %u past %d vertices", u, nv);
            p->idx[i] = (uint16_t)u;
        }
    } else {
        if (nv % 3) return fail(c, "primitive: vertex count not a multiple of 3");
        p->nidx = nv;
        p->idx = malloc((size_t)nv * sizeof(uint16_t));
        if (!p->idx) return fail(c, "out of memory");
        for (int i = 0; i < nv; i++) p->idx[i] = (uint16_t)i;
    }
    if (m->ntris_total + p->nidx / 3 > GLTF_INDICES_TOTAL / 3) return fail(c, "meshes: more than %d indices", GLTF_INDICES_TOTAL);
    m->ntris_total += p->nidx / 3;
    if (!p->nrm) {
        p->nrm = malloc((size_t)nv * 3 * sizeof(float));
        if (!p->nrm) return fail(c, "out of memory");
        compute_normals(p);
    } else for (int i = 0; i < nv; i++) {
        float *n = p->nrm + 3 * i, l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (l > 1e-12f) { n[0] /= l; n[1] /= l; n[2] /= l; } else { n[0] = 0; n[1] = 1; n[2] = 0; }
    }
    return 0;
}

static int read_meshes(Ctx *c, GltfModel *m) {
    const JVal *ms = arr(c->root, "meshes");
    if (ms && ms->len > GLTF_MESHES_MAX) return fail(c, "meshes: more than %d", GLTF_MESHES_MAX);
    int nm = ms ? (int)ms->len : 0;
    m->prims = calloc(GLTF_PRIMS_MAX, sizeof *m->prims);
    if (!m->prims) return fail(c, "out of memory");
    const JVal *nodes = arr(c->root, "nodes");
    for (int i = 0; i < m->nnodes; i++) {
        GltfNode *nd = &m->nodes[i];
        if (nd->mesh < 0) continue;
        if (nd->mesh >= nm) return fail(c, "nodes[%d].mesh: no such mesh", i);
        const JVal *mesh = nth(ms, nd->mesh);
        const JVal *ps = mesh && mesh->type == J_OBJ ? arr(mesh, "primitives") : NULL;
        if (!ps || !ps->len) return fail(c, "meshes[%d]: no primitives", nd->mesh);
        int skinned = json_get(nth(nodes, i), "skin") != NULL;
        if (skinned && !m->has_skin) return fail(c, "nodes[%d]: a skin that is not there", i);
        for (const JVal *pv = ps->kid; pv; pv = pv->next) {
            if (m->nprims >= GLTF_PRIMS_MAX) return fail(c, "meshes: more than %d primitives", GLTF_PRIMS_MAX);
            if (pv->type != J_OBJ) return fail(c, "meshes[%d]: a primitive that is not an object", nd->mesh);
            GltfPrim *p = &m->prims[m->nprims++];
            if (read_prim(c, m, pv, i, skinned, p)) return -1;
        }
    }
    if (!m->nprims) return fail(c, "meshes: nothing to draw");
    return 0;
}

/* ---- animations ---- */

static int read_anims(Ctx *c, GltfModel *m) {
    const JVal *as = arr(c->root, "animations");
    if (!as) return 0;
    if (as->len > GLTF_ANIMS_MAX) return fail(c, "animations: more than %d", GLTF_ANIMS_MAX);
    m->anims = calloc(as->len + 1, sizeof *m->anims);
    if (!m->anims) return fail(c, "out of memory");
    long keys_total = 0;
    for (const JVal *av = as->kid; av; av = av->next) {
        int ai = m->nanims++;
        GltfAnim *an = &m->anims[ai];
        if (av->type != J_OBJ) return fail(c, "animations[%d]: not an object", ai);
        copyname(an->name, json_str(av, "name"));
        const JVal *chs = arr(av, "channels"), *sms = arr(av, "samplers");
        if (!chs || !sms) return fail(c, "animations[%d]: needs channels and samplers", ai);
        if (chs->len > GLTF_CHANNELS_MAX || sms->len > GLTF_CHANNELS_MAX) return fail(c, "animations[%d]: more than %d channels", ai, GLTF_CHANNELS_MAX);
        an->ch = calloc(chs->len + 1, sizeof *an->ch);
        if (!an->ch) return fail(c, "out of memory");
        int ci = 0;
        for (const JVal *cv = chs->kid; cv; cv = cv->next, ci++) {
            const JVal *tg = cv->type == J_OBJ ? obj(cv, "target") : NULL;
            const char *path = tg ? json_str(tg, "path") : NULL;
            if (!tg || !path) return fail(c, "animations[%d].channels[%d]: needs a target path", ai, ci);
            int pth = !strcmp(path, "translation") ? GLTF_PATH_T : !strcmp(path, "rotation") ? GLTF_PATH_R : !strcmp(path, "scale") ? GLTF_PATH_S : -1;
            if (pth < 0) { if (!strcmp(path, "weights")) continue; return fail(c, "animations[%d].channels[%d]: unknown path", ai, ci); }
            long nd = intval(tg, "node", -1, 0, (long)m->nnodes - 1);
            long si = intval(cv, "sampler", -1, 0, (long)sms->len - 1);
            if (nd < 0 || si < 0) return fail(c, "animations[%d].channels[%d]: bad node or sampler", ai, ci);
            const JVal *sm = nth(sms, (int)si);
            if (!sm || sm->type != J_OBJ) return fail(c, "animations[%d].samplers[%ld]: not an object", ai, si);
            const char *ip = json_str(sm, "interpolation");
            int cubic = ip && !strcmp(ip, "CUBICSPLINE"), step = ip && !strcmp(ip, "STEP");
            if (ip && !cubic && !step && strcmp(ip, "LINEAR")) return fail(c, "animations[%d].samplers[%ld]: unknown interpolation", ai, si);
            long in = intval(sm, "input", -1, 0, GLTF_ACCESSORS_MAX), out = intval(sm, "output", -1, 0, GLTF_ACCESSORS_MAX);
            if (in < 0 || out < 0) return fail(c, "animations[%d].samplers[%ld]: bad input or output", ai, si);
            GltfChannel *ch = &an->ch[an->nch];
            int nk = 0;
            if (!(ch->time = acc_floats(c, in, 1, GLTF_KEYS_MAX, -1, 0, &nk))) return -1;
            ch->nkeys = nk;
            keys_total += nk;
            if (keys_total > GLTF_KEYS_TOTAL) return fail(c, "animations: more than %d keys", GLTF_KEYS_TOTAL);
            an->nch++;
            for (int k = 0; k < nk; k++)
                if (ch->time[k] < 0 || ch->time[k] > GLTF_TIME_MAX || (k && ch->time[k] < ch->time[k - 1]))
                    return fail(c, "animations[%d].samplers[%ld]: key times must rise from 0", ai, si);
            int nc = pth == GLTF_PATH_R ? 4 : 3, outn = 0;
            float *v = acc_floats(c, out, nc, GLTF_KEYS_MAX * 3, cubic ? nk * 3 : nk, pth == GLTF_PATH_R, &outn);
            if (!v) return -1;
            if (cubic) {   /* in-tangent, value, out-tangent: keep the values */
                for (int k = 0; k < nk; k++) memmove(v + (size_t)k * nc, v + ((size_t)k * 3 + 1) * nc, (size_t)nc * sizeof(float));
            }
            ch->val = v;
            ch->node = (int)nd; ch->path = pth; ch->step = step;
            if (pth == GLTF_PATH_R) for (int k = 0; k < nk; k++) q_norm(v + 4 * k);
            if (ch->time[nk - 1] > an->duration) an->duration = ch->time[nk - 1];
        }
    }
    return 0;
}

/* ---- the container ---- */

int gltf_parse_glb(const uint8_t *buf, size_t len, GltfModel *m, char *err, size_t errlen) {
    memset(m, 0, sizeof *m);
    Ctx c = { .err = err, .errlen = errlen };
    if (err && errlen) err[0] = 0;
    JDoc doc = { 0 };
    int rc = -1;
    if (!buf || len < 20 || len > GLTF_FILE_MAX) { fail(&c, "glb: size %zu not accepted", len); goto out; }
    if (rd32(buf) != GLB_MAGIC || rd32(buf + 4) != 2) { fail(&c, "glb: not a version 2 binary glTF"); goto out; }
    if (rd32(buf + 8) != len) { fail(&c, "glb: the header's length is not the file's"); goto out; }
    uint32_t jl = rd32(buf + 12);
    if (rd32(buf + 16) != CHUNK_JSON || jl == 0 || jl > GLTF_JSON_MAX || (size_t)jl > len - 20) { fail(&c, "glb: bad JSON chunk"); goto out; }
    const char *json = (const char *)buf + 20;
    size_t pos = 20 + (size_t)jl;
    pos = (pos + 3) & ~(size_t)3;
    if (pos > len) { fail(&c, "glb: bad JSON chunk padding"); goto out; }
    if (pos + 8 <= len) {
        uint32_t bl = rd32(buf + pos);
        if (rd32(buf + pos + 4) != CHUNK_BIN || (size_t)bl > len - pos - 8) { fail(&c, "glb: bad BIN chunk"); goto out; }
        c.bin = buf + pos + 8; c.binlen = bl;
        pos += 8 + (size_t)bl;
        pos = (pos + 3) & ~(size_t)3;
        if (pos < len) { fail(&c, "glb: data after the BIN chunk"); goto out; }
    } else if (pos != len) { fail(&c, "glb: trailing bytes"); goto out; }
    /* the JSON chunk is padded with spaces: trim them for the strict parser */
    size_t jlen = jl;
    while (jlen && (json[jlen - 1] == ' ' || json[jlen - 1] == 0)) jlen--;
    char jerr[96];
    if (json_parse(json, jlen, &doc, jerr, sizeof jerr)) { fail(&c, "json: %s", jerr); goto out; }
    c.root = doc.root;
    if (!c.root || c.root->type != J_OBJ) { fail(&c, "json: not an object"); goto out; }
    const JVal *asset = obj(c.root, "asset");
    const char *ver = asset ? json_str(asset, "version") : NULL;
    if (!ver || strncmp(ver, "2.", 2)) { fail(&c, "asset.version: not 2.x"); goto out; }
    if (json_get(c.root, "extensionsRequired")) { fail(&c, "extensionsRequired: no extension is supported"); goto out; }
    const JVal *accs = arr(c.root, "accessors");
    if (accs) {
        if (accs->len > GLTF_ACCESSORS_MAX) { fail(&c, "accessors: more than %d", GLTF_ACCESSORS_MAX); goto out; }
        c.naccs = (int)accs->len;
        c.accs = calloc((size_t)c.naccs + 1, sizeof *c.accs);
        if (!c.accs) { fail(&c, "out of memory"); goto out; }
        int i = 0;
        for (const JVal *v = accs->kid; v; v = v->next) c.accs[i++] = v;
    }
    if (read_views(&c) || read_nodes(&c, m) || read_images(&c, m) || read_materials(&c, m) || read_skin(&c, m) ||
        read_meshes(&c, m) || read_anims(&c, m)) goto out;
    /* rest-pose bounds */
    {
        float (*trs)[10] = malloc((size_t)m->nnodes * sizeof *trs);
        float (*world)[16] = malloc((size_t)m->nnodes * sizeof *world);
        float (*pal)[12] = malloc(GLTF_JOINTS_MAX * sizeof *pal);
        if (!trs || !world || !pal) { free(trs); free(world); free(pal); fail(&c, "out of memory"); goto out; }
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
                        const float *r = pal[p->jnt[4 * i + k]];
                        for (int j = 0; j < 3; j++) o[j] += w * (r[4 * j] * v[0] + r[4 * j + 1] * v[1] + r[4 * j + 2] * v[2] + r[4 * j + 3]);
                    }
                } else {
                    const float *w = world[p->node];
                    for (int j = 0; j < 3; j++) o[j] = w[j] * v[0] + w[4 + j] * v[1] + w[8 + j] * v[2] + w[12 + j];
                }
                for (int k = 0; k < 3; k++) { if (o[k] < m->bmin[k]) m->bmin[k] = o[k]; if (o[k] > m->bmax[k]) m->bmax[k] = o[k]; }
            }
        }
        free(trs); free(world); free(pal);
        for (int k = 0; k < 3; k++) if (!isfinite(m->bmin[k]) || !isfinite(m->bmax[k]) || m->bmax[k] - m->bmin[k] > 1e6f) { fail(&c, "meshes: bounds not finite"); goto out; }
    }
    rc = 0;
out:
    json_free(&doc);
    free(c.views); free(c.accs); free(c.tex_image);
    if (rc && !c.failed) fail(&c, "glb: refused");
    return rc;
}

void gltf_free(GltfModel *m) {
    if (!m) return;
    for (int i = 0; i < m->nprims; i++) {
        GltfPrim *p = &m->prims[i];
        free(p->pos); free(p->nrm); free(p->uv); free(p->col); free(p->jnt); free(p->wgt); free(p->idx);
    }
    free(m->prims);
    for (int i = 0; i < m->nimages; i++) stbi_image_free(m->images[i].rgba);
    free(m->images);
    for (int a = 0; a < m->nanims; a++) {
        for (int k = 0; k < m->anims[a].nch; k++) { free(m->anims[a].ch[k].time); free(m->anims[a].ch[k].val); }
        free(m->anims[a].ch);
    }
    free(m->anims);
    free(m->nodes); free(m->order); free(m->mats);
    memset(m, 0, sizeof *m);
}

int gltf_find_anim(const GltfModel *m, const char *name) {
    if (!m || !name || !*name) return -1;
    for (int i = 0; i < m->nanims; i++) if (!strcmp(m->anims[i].name, name)) return i;
    for (int i = 0; i < m->nanims; i++) if (strstr(m->anims[i].name, name)) return i;
    return -1;
}

/* ---- pose ---- */

static void chan_eval(const GltfChannel *ch, float t, float *out) {
    int nc = ch->path == GLTF_PATH_R ? 4 : 3, n = ch->nkeys;
    if (n == 1 || t <= ch->time[0]) { memcpy(out, ch->val, (size_t)nc * sizeof(float)); return; }
    if (t >= ch->time[n - 1]) { memcpy(out, ch->val + (size_t)(n - 1) * nc, (size_t)nc * sizeof(float)); return; }
    int lo = 0, hi = n - 1;
    while (hi - lo > 1) { int mid = (lo + hi) / 2; if (ch->time[mid] <= t) lo = mid; else hi = mid; }
    const float *a = ch->val + (size_t)lo * nc, *b = ch->val + (size_t)hi * nc;
    float span = ch->time[hi] - ch->time[lo], u = span > 1e-9f ? (t - ch->time[lo]) / span : 0;
    if (ch->step) { memcpy(out, a, (size_t)nc * sizeof(float)); return; }
    if (nc == 4) q_slerp(out, a, b, u);
    else for (int k = 0; k < 3; k++) out[k] = a[k] + (b[k] - a[k]) * u;
}

void gltf_sample(const GltfModel *m, int anim, float t, float (*trs)[10]) {
    for (int i = 0; i < m->nnodes; i++) {
        const GltfNode *n = &m->nodes[i];
        memcpy(trs[i], n->t, 3 * sizeof(float));
        memcpy(trs[i] + 3, n->r, 4 * sizeof(float));
        memcpy(trs[i] + 7, n->s, 3 * sizeof(float));
    }
    if (anim < 0 || anim >= m->nanims) return;
    const GltfAnim *a = &m->anims[anim];
    if (!isfinite(t)) t = 0;
    if (a->duration > 0) { t = fmodf(t, a->duration); if (t < 0) t += a->duration; } else t = 0;
    for (int k = 0; k < a->nch; k++) {
        const GltfChannel *ch = &a->ch[k];
        float v[4];
        chan_eval(ch, t, v);
        float *d = trs[ch->node] + (ch->path == GLTF_PATH_T ? 0 : ch->path == GLTF_PATH_R ? 3 : 7);
        memcpy(d, v, (ch->path == GLTF_PATH_R ? 4 : 3) * sizeof(float));
    }
}

void gltf_sample_blend(const GltfModel *m, int a, float ta, int b, float tb, float w, float (*trs)[10]) {
    gltf_sample(m, a, ta, trs);
    if (b < 0 || !(w > 0)) return;
    float tmp[GLTF_NODES_MAX][10];
    gltf_sample(m, b, tb, tmp);
    if (w > 1) w = 1;
    for (int i = 0; i < m->nnodes; i++) {
        for (int k = 0; k < 3; k++) { trs[i][k] += (tmp[i][k] - trs[i][k]) * w; trs[i][7 + k] += (tmp[i][7 + k] - trs[i][7 + k]) * w; }
        float q[4];
        q_slerp(q, trs[i] + 3, tmp[i] + 3, w);
        memcpy(trs[i] + 3, q, sizeof q);
    }
}

void gltf_world(const GltfModel *m, const float (*trs)[10], float (*world)[16]) {
    for (int oi = 0; oi < m->nnodes; oi++) {
        int i = m->order[oi];
        float local[16], q[4];
        memcpy(q, trs[i] + 3, sizeof q);
        q_norm(q);
        m4_trs(local, trs[i], q, trs[i] + 7);
        int p = m->nodes[i].parent;
        if (p >= 0) m4_mul(world[i], world[p], local);
        else memcpy(world[i], local, sizeof local);
    }
}

int gltf_palette(const GltfModel *m, const float (*world)[16], float (*pal)[12]) {
    if (!m->has_skin) return 0;
    for (int j = 0; j < m->skin.njoints; j++) {
        float r[16];
        m4_mul(r, world[m->skin.joints[j]], m->skin.ibm[j]);
        for (int row = 0; row < 3; row++)
            for (int col = 0; col < 4; col++) pal[j][row * 4 + col] = r[col * 4 + row];
    }
    return m->skin.njoints;
}
