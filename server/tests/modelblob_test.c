/* modelblob_test.c — src/cube/modelblob.c: what lord-model writes and lord-server reads back (docs/CUBE.md "Community
 * models"). The hand-made models of tests/gltf_build.h go gltf → blob → GltfModel and must come back the same; large
 * textures come back at most 512 px a side; then every kind of lie a blob can tell must be refused with a reason. */
#include "cube/gltf.h"
#include "cube/modelblob.h"
#include "gltf_build.h"

#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int pass, fail;
#define CHECK(cond, name) do { if (cond) pass++; else { fail++; printf("FAILED: %s (line %d)\n", name, __LINE__); } } while (0)

static uint8_t glb[1 << 22];

static int parse(const Seed *s, GltfModel *m) {
    size_t n = seed_glb(s, glb, sizeof glb);
    char err[160];
    int rc = gltf_parse_glb(glb, n, m, err, sizeof err);
    if (rc) printf("  parse: %s\n", err);
    return rc;
}

static int feq(const float *a, const float *b, size_t n) {
    for (size_t i = 0; i < n; i++) if (fabsf(a[i] - b[i]) > 1e-5f) return 0;
    return 1;
}
#define ARR_EQ(a, b, n) ((!(a) && !(b)) || ((a) && (b) && feq(a, b, n)))

static int same(const GltfModel *a, const GltfModel *b) {
    if (a->nnodes != b->nnodes || a->nprims != b->nprims || a->nmats != b->nmats || a->nimages != b->nimages ||
        a->has_skin != b->has_skin || a->nanims != b->nanims || a->nverts_total != b->nverts_total || a->ntris_total != b->ntris_total)
        return 0;
    for (int i = 0; i < a->nnodes; i++) {
        const GltfNode *x = &a->nodes[i], *y = &b->nodes[i];
        if (strcmp(x->name, y->name) || x->parent != y->parent || x->mesh != y->mesh || !feq(x->t, y->t, 3) || !feq(x->r, y->r, 4) ||
            !feq(x->s, y->s, 3) || a->order[i] != b->order[i]) return 0;
    }
    for (int i = 0; i < a->nprims; i++) {
        const GltfPrim *x = &a->prims[i], *y = &b->prims[i];
        size_t n = (size_t)x->nverts;
        if (x->nverts != y->nverts || x->nidx != y->nidx || x->material != y->material || x->node != y->node || x->skinned != y->skinned) return 0;
        if (!feq(x->pos, y->pos, 3 * n) || !feq(x->nrm, y->nrm, 3 * n) || !ARR_EQ(x->uv, y->uv, 2 * n) || !ARR_EQ(x->col, y->col, 4 * n) ||
            !ARR_EQ(x->wgt, y->wgt, 4 * n)) return 0;
        if (!!x->jnt != !!y->jnt || (x->jnt && memcmp(x->jnt, y->jnt, 4 * n)) || memcmp(x->idx, y->idx, (size_t)x->nidx * 2)) return 0;
    }
    for (int i = 0; i < a->nmats; i++) {
        const GltfMaterial *x = &a->mats[i], *y = &b->mats[i];
        if (!feq(x->color, y->color, 4) || !feq(x->emissive, y->emissive, 3) || x->image != y->image || x->alpha != y->alpha ||
            fabsf(x->cutoff - y->cutoff) > 1e-6f || x->double_sided != y->double_sided || strcmp(x->name, y->name)) return 0;
    }
    for (int i = 0; i < a->nimages; i++)
        if (a->images[i].w != b->images[i].w || a->images[i].h != b->images[i].h ||
            memcmp(a->images[i].rgba, b->images[i].rgba, (size_t)a->images[i].w * a->images[i].h * 4)) return 0;
    if (a->has_skin) {
        if (a->skin.njoints != b->skin.njoints) return 0;
        for (int j = 0; j < a->skin.njoints; j++) if (a->skin.joints[j] != b->skin.joints[j] || !feq(a->skin.ibm[j], b->skin.ibm[j], 16)) return 0;
    }
    for (int i = 0; i < a->nanims; i++) {
        const GltfAnim *x = &a->anims[i], *y = &b->anims[i];
        if (strcmp(x->name, y->name) || x->nch != y->nch || fabsf(x->duration - y->duration) > 1e-6f) return 0;
        for (int c = 0; c < x->nch; c++) {
            const GltfChannel *p = &x->ch[c], *q = &y->ch[c];
            if (p->node != q->node || p->path != q->path || p->step != q->step || p->nkeys != q->nkeys) return 0;
            if (!feq(p->time, q->time, (size_t)p->nkeys) || !feq(p->val, q->val, (size_t)p->nkeys * (p->path == GLTF_PATH_R ? 4 : 3))) return 0;
        }
    }
    return feq(a->bmin, b->bmin, 3) && feq(a->bmax, b->bmax, 3);
}

/* a blob of seed `which` */
static uint8_t *blob_of(int which, size_t *len) {
    static Seed s;
    seed_make(&s, which);
    GltfModel m;
    uint8_t *b = NULL;
    char err[160];
    if (parse(&s, &m) || modelblob_fit_images(&m) || modelblob_encode(&m, &b, len, err, sizeof err)) { printf("blob_of %d failed\n", which); exit(2); }
    gltf_free(&m);
    return b;
}

static void refused(const uint8_t *b, size_t n, const char *why, const char *name) {
    GltfModel m;
    char err[160];
    int rc = modelblob_decode(b, n, &m, err, sizeof err);
    int ok = rc == -1 && err[0] && (!why || strstr(err, why));
    if (!ok) printf("  %s: rc=%d err='%s' (wanted '%s')\n", name, rc, err, why ? why : "");
    CHECK(ok, name);
    gltf_free(&m);
    CHECK(m.nnodes == 0 && m.prims == NULL, "gltf_free after a refusal");
}

static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void putf(uint8_t *p, float f) { uint32_t u; memcpy(&u, &f, 4); put32(p, u); }

/* a header field (index 3..9 after magic, version, length) set to v */
static void header_lie(int field, uint32_t v, const char *why, const char *name) {
    size_t n;
    uint8_t *b = blob_of(2, &n);
    put32(b + 4 * field, v);
    refused(b, n, why, name);
    free(b);
}

/* the skinned model changed before encoding: the encoder writes what it is given, the decoder must refuse it */
typedef void (*Lie)(GltfModel *m);
static void model_lie(int which, Lie lie, const char *why, const char *name) {
    static Seed s;
    seed_make(&s, which);
    GltfModel m;
    uint8_t *b = NULL;
    size_t n = 0;
    char err[160];
    if (parse(&s, &m)) { CHECK(0, name); return; }
    lie(&m);
    int rc = modelblob_encode(&m, &b, &n, err, sizeof err);
    gltf_free(&m);
    if (rc) { printf("  %s: the encoder refused: %s\n", name, err); CHECK(0, name); return; }
    refused(b, n, why, name);
    free(b);
}
static void lie_index(GltfModel *m) { m->prims[0].idx[1] = (uint16_t)m->prims[0].nverts; }
static void lie_joint(GltfModel *m) { m->prims[0].jnt[2] = (uint8_t)m->skin.njoints; }
static void lie_material(GltfModel *m) { m->prims[0].material = m->nmats; }
static void lie_prim_node(GltfModel *m) { m->prims[0].node = m->nnodes; }
static void lie_parent_self(GltfModel *m) { m->nodes[1].parent = 1; }
static void lie_cycle(GltfModel *m) { m->nodes[2].parent = 3; m->nodes[3].parent = 2; }
static void lie_nan(GltfModel *m) { m->nodes[0].t[1] = NAN; }
static void lie_inf(GltfModel *m) { m->prims[0].pos[4] = INFINITY; }
static void lie_huge(GltfModel *m) { m->skin.ibm[0][3] = 1e9f; }
static void lie_time(GltfModel *m) { m->anims[0].ch[0].time[1] = -1; }
static void lie_time_order(GltfModel *m) { GltfChannel *c = &m->anims[0].ch[0]; c->time[0] = 0.9f; c->time[1] = 0.1f; }
static void lie_path(GltfModel *m) { m->anims[0].ch[0].path = 3; }
static void lie_step(GltfModel *m) { m->anims[0].ch[0].step = 2; }
static void lie_chan_node(GltfModel *m) { m->anims[0].ch[0].node = -1; }
static void lie_skin_dup(GltfModel *m) { m->skin.joints[1] = m->skin.joints[0]; }
static void lie_skin_node(GltfModel *m) { m->skin.joints[1] = m->nnodes; }
static void lie_alpha(GltfModel *m) { m->mats[0].alpha = 9; }
static void lie_mat_image(GltfModel *m) { m->mats[0].image = 3; }
static void lie_double(GltfModel *m) { m->mats[0].double_sided = 5; }
static void lie_mesh(GltfModel *m) { m->nodes[0].mesh = 100000; }

static void test_round_trips(void) {
    static Seed s;
    for (int w = 0; w < NSEEDS; w++) {
        seed_make(&s, w);
        GltfModel a, b;
        uint8_t *blob = NULL;
        size_t n = 0;
        char err[160];
        CHECK(parse(&s, &a) == 0, "seed parses");
        CHECK(modelblob_fit_images(&a) == 0, "fit");
        int rc = modelblob_encode(&a, &blob, &n, err, sizeof err);
        if (rc) printf("  encode %d: %s\n", w, err);
        CHECK(rc == 0 && n % 4 == 0 && n <= MODELBLOB_MAX, "encodes");
        rc = modelblob_decode(blob, n, &b, err, sizeof err);
        if (rc) printf("  decode %d: %s\n", w, err);
        CHECK(rc == 0, "decodes");
        CHECK(rc == 0 && same(&a, &b), "the same model comes back");
        /* posing the decoded model works like the parsed one */
        if (!rc && b.has_skin) {
            float trs[GLTF_NODES_MAX][10], world[GLTF_NODES_MAX][16], pal[GLTF_JOINTS_MAX][12];
            gltf_sample(&b, 0, 0.5f, trs);
            gltf_world(&b, (const float (*)[10])trs, world);
            CHECK(gltf_palette(&b, (const float (*)[16])world, pal) == b.skin.njoints, "the decoded skin poses");
        }
        gltf_free(&a); gltf_free(&b);
        /* every cut is refused, never read past */
        for (size_t cut = 0; cut < n; cut += 4) {
            GltfModel m;
            if (modelblob_decode(blob, cut, &m, err, sizeof err) == 0) { CHECK(0, "a cut blob decoded"); gltf_free(&m); break; }
            gltf_free(&m);
        }
        CHECK(1, "every cut refused");
        /* four more bytes: refused */
        uint8_t *longer = calloc(1, n + 4);
        memcpy(longer, blob, n);
        put32(longer + 8, (uint32_t)(n + 4));
        refused(longer, n + 4, "after the last section", "trailing bytes");
        free(longer);
        free(blob);
    }
}

static void test_big_texture(void) {
    int w = 1024, h = 600;
    uint8_t *px = malloc((size_t)w * h * 4);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        uint8_t *p = px + ((size_t)y * w + x) * 4;
        p[0] = (uint8_t)(x < w / 2 ? 255 : 0); p[1] = (uint8_t)(y < h / 2 ? 255 : 0); p[2] = 40; p[3] = 255;
    }
    int plen = 0;
    unsigned char *png = stbi_write_png_to_mem(px, w * 4, w, h, 4, &plen);
    free(px);
    static Seed s;
    seed_textured_png(&s, png, (size_t)plen);
    STBIW_FREE(png);
    GltfModel a, b;
    uint8_t *blob = NULL;
    size_t n = 0;
    char err[160];
    if (parse(&s, &a)) { CHECK(0, "big texture parses"); return; }
    CHECK(a.images[0].w == 1024 && a.images[0].h == 600, "the texture is 1024x600 in the file");
    CHECK(modelblob_encode(&a, &blob, &n, err, sizeof err) == -1, "the encoder refuses an image not scaled down");
    CHECK(modelblob_fit_images(&a) == 0 && a.images[0].w == 512 && a.images[0].h == 300, "scaled to 512x300");
    const uint8_t *q = a.images[0].rgba;
    CHECK(q[0] == 255 && q[1] == 255 && q[(size_t)(299 * 512 + 511) * 4] == 0 && q[(size_t)(299 * 512 + 511) * 4 + 1] == 0, "quadrants kept");
    CHECK(modelblob_encode(&a, &blob, &n, err, sizeof err) == 0, "encodes");
    CHECK(modelblob_decode(blob, n, &b, err, sizeof err) == 0 && same(&a, &b), "round trip");
    /* an image side above 512 in the blob itself: refused */
    size_t at = 40 + (size_t)a.nnodes * 96 + (size_t)a.nmats * 92;
    put32(blob + at, 513);
    refused(blob, n, "images[0]", "an image wider than 512");
    gltf_free(&a); gltf_free(&b);
    free(blob);
}

static void test_refusals(void) {
    size_t n;
    uint8_t *b = blob_of(2, &n);
    refused(b, 0, NULL, "empty");
    refused(NULL, 10, NULL, "NULL");
    put32(b, 0x12345678);
    refused(b, n, "not a model", "bad magic");
    free(b);
    header_lie(1, 2, "version", "unknown version");
    header_lie(2, 44, "length", "header length lies");
    header_lie(3, 0, "nodes", "zero nodes");
    header_lie(3, GLTF_NODES_MAX + 1, "nodes", "too many nodes");
    header_lie(3, 0x7fffffff, "nodes", "a huge node count");
    header_lie(4, 0, "primitives", "zero primitives");
    header_lie(4, 0xffffffff, "primitives", "negative primitives");
    header_lie(5, 0xffffffff, "materials", "negative materials");
    header_lie(6, MODELBLOB_IMAGES_MAX + 1, "images", "too many images");
    header_lie(7, 2, "skin", "skin flag 2");
    header_lie(8, 0, "joints", "skin with no joints");
    header_lie(8, MODELBLOB_JOINTS_MAX + 1, "joints", "33 joints");
    header_lie(9, MODELBLOB_ANIMS_MAX + 1, "animations", "too many animations");
    header_lie(9, 1000, NULL, "more animations than there are");
    /* NaN in the triangle's first node's translation (header 40 bytes, name 48, parent, mesh) */
    b = blob_of(0, &n);
    putf(b + 40 + 48 + 8, NAN);
    refused(b, n, "not finite", "NaN in a node");
    free(b);

    model_lie(1, lie_index, "past", "an index past the vertices");
    model_lie(2, lie_joint, "joint", "a joint past the skin");
    model_lie(1, lie_material, "material", "a material past the list");
    model_lie(1, lie_prim_node, "node", "a primitive's node past the list");
    model_lie(2, lie_parent_self, "parent", "a node its own parent");
    model_lie(2, lie_cycle, "cycle", "a parent cycle");
    model_lie(2, lie_nan, "not finite", "NaN translation");
    model_lie(2, lie_inf, "not finite", "infinite position");
    model_lie(2, lie_huge, "out of range", "a matrix value past 1e6");
    model_lie(2, lie_time, "rise", "a negative key time");
    model_lie(2, lie_time_order, "rise", "key times going back");
    model_lie(2, lie_path, "path", "an unknown path");
    model_lie(2, lie_step, "interpolation", "an unknown interpolation");
    model_lie(2, lie_chan_node, "node", "a channel's node -1");
    model_lie(2, lie_skin_dup, "twice", "a joint twice");
    model_lie(2, lie_skin_node, "joint", "a joint's node past the list");
    model_lie(1, lie_alpha, "alpha", "an unknown alpha mode");
    model_lie(3, lie_mat_image, "image", "a material's image past the list");
    model_lie(1, lie_double, "double", "a double-sided flag 5");
    model_lie(0, lie_mesh, "mesh", "a node's mesh past the cap");

    /* the encoder's own caps */
    GltfModel big;
    memset(&big, 0, sizeof big);
    GltfNode nd = { .parent = -1, .mesh = 0, .r = { 0, 0, 0, 1 }, .s = { 1, 1, 1 } };
    GltfPrim pr[2] = { { .nverts = 40000, .nidx = 3 }, { .nverts = 40000, .nidx = 3 } };
    big.nnodes = 1; big.nodes = &nd; big.nprims = 2; big.prims = pr;
    uint8_t *out = NULL;
    size_t ol = 0;
    char err[160];
    CHECK(modelblob_encode(&big, &out, &ol, err, sizeof err) == -1 && strstr(err, "vertices"), "the encoder refuses 80000 vertices");

    /* lord-model's error answer */
    uint8_t e[256];
    size_t el = modelblob_error("glb: bad\x01 JSON chunk", e, sizeof e);
    GltfModel m;
    CHECK(el > 8 && modelblob_decode(e, el, &m, err, sizeof err) == -1 && !strcmp(err, "lord-model: glb: bad? JSON chunk"), "an error answer is told, cleaned");
    gltf_free(&m);
    put32(e + 4, 200);
    refused(e, el, "malformed", "an error answer with a lying length");
    char longwhy[400];
    memset(longwhy, 'x', sizeof longwhy - 1);
    longwhy[sizeof longwhy - 1] = 0;
    el = modelblob_error(longwhy, e, sizeof e);
    CHECK(el == 8 + MODELBLOB_WHY_MAX, "a long reason is cut");
}

/* the converted Quaternius fish (when there): every one fits a community model's caps and comes back the same */
static void test_assets(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) { printf("real assets: skipped: needs %s (the converted fish)\n", dir); return; }
    struct dirent *e;
    int n = 0;
    while ((e = readdir(d))) {
        size_t l = strlen(e->d_name);
        if (l < 5 || strcmp(e->d_name + l - 4, ".glb")) continue;
        char path[4096];
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        size_t len = fread(glb, 1, sizeof glb, f);
        fclose(f);
        GltfModel a, b;
        uint8_t *blob = NULL;
        size_t bl = 0;
        char err[160];
        int ok = !gltf_parse_glb(glb, len, &a, err, sizeof err) && !modelblob_fit_images(&a) && !modelblob_encode(&a, &blob, &bl, err, sizeof err) &&
                 !modelblob_decode(blob, bl, &b, err, sizeof err);
        if (!ok) printf("  %s: %s\n", e->d_name, err);
        CHECK(ok && same(&a, &b), "a converted fish round-trips");
        if (ok) gltf_free(&b);
        gltf_free(&a);
        free(blob);
        n++;
    }
    closedir(d);
    printf("real assets: %d files in %s\n", n, dir);
}

int main(int argc, char **argv) {
    test_round_trips();
    test_big_texture();
    test_refusals();
    const char *dir = argc > 1 ? argv[1] : getenv("GLTF_ASSETS");
    test_assets(dir && *dir ? dir : "/var/tmp/lordos-cube/assets/glb");
    printf("modelblob-test: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
