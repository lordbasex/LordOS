/* gltf_test.c — the Cube aquarium's glTF reader (src/cube/gltf.c): hand-made GLB files that it must read exactly,
 * and broken or hostile ones it must refuse with a reason (never crash, never leak: make test-asan style runs build
 * this with ASan/UBSan too, see mk/gltf.mk).
 *
 *   build/gltf-test [dir]   dir (optional): every *.glb in it is parsed too and must be accepted (the converted
 *                           Quaternius fish); without it, GLTF_ASSETS or /var/tmp/lordos-cube/assets/glb is tried. */
#include "cube/gltf.h"
#include "gltf_build.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int pass, fail;
#define CHECK(cond, name) do { if (cond) pass++; else { fail++; printf("FAILED: %s (line %d)\n", name, __LINE__); } } while (0)
#define NEAR(a, b) (fabsf((float)(a) - (float)(b)) < 1e-4f)

static uint8_t glb[1 << 20];

static int parse_seed(const Seed *s, GltfModel *m, char *err, size_t errlen) {
    size_t n = seed_glb(s, glb, sizeof glb);
    if (!n) { printf("seed too large\n"); exit(2); }
    return gltf_parse_glb(glb, n, m, err, errlen);
}

/* replaces the first `from` in the seed's JSON by `to`; the test fails loudly if `from` is not there */
static void edit(Seed *s, const char *from, const char *to) {
    char *p = strstr(s->json, from);
    if (!p) { printf("edit: '%s' not in the seed\n", from); exit(2); }
    size_t fl = strlen(from), tl = strlen(to), rest = strlen(p + fl);
    if (strlen(s->json) - fl + tl + 1 > sizeof s->json) { printf("edit: too long\n"); exit(2); }
    memmove(p + tl, p + fl, rest + 1);
    memcpy(p, to, tl);
}

/* the seed `which`, edited from → to, must be refused with an error that contains `why` */
static void refuse(int which, const char *from, const char *to, const char *why, const char *name) {
    static Seed s;
    seed_make(&s, which);
    if (from) edit(&s, from, to);
    GltfModel m;
    char err[160];
    int rc = parse_seed(&s, &m, err, sizeof err);
    int ok = rc == -1 && err[0] && (!why || strstr(err, why));
    if (!ok) printf("  %s: rc=%d err='%s' (wanted '%s')\n", name, rc, err, why ? why : "");
    CHECK(ok, name);
    gltf_free(&m);
    CHECK(m.nnodes == 0 && m.nodes == NULL, "gltf_free zeroes the model");
}

static void refuse_bytes(const uint8_t *b, size_t n, const char *why, const char *name) {
    GltfModel m;
    char err[160];
    int rc = gltf_parse_glb(b, n, &m, err, sizeof err);
    int ok = rc == -1 && err[0] && (!why || strstr(err, why));
    if (!ok) printf("  %s: rc=%d err='%s' (wanted '%s')\n", name, rc, err, why ? why : "");
    CHECK(ok, name);
    gltf_free(&m);
}

static void test_triangle(void) {
    Seed s; seed_triangle(&s);
    GltfModel m; char err[160];
    int rc = parse_seed(&s, &m, err, sizeof err);
    if (rc) printf("  triangle: %s\n", err);
    CHECK(rc == 0, "triangle parses");
    CHECK(m.nnodes == 2 && m.nprims == 2, "triangle: two nodes, the mesh instanced twice");
    CHECK(m.nodes[1].parent == 0 && m.nodes[0].parent == -1, "triangle: parent link");
    CHECK(m.order[0] == 0 && m.order[1] == 1, "triangle: parents first");
    CHECK(!strcmp(m.nodes[0].name, "tri"), "triangle: node name");
    const GltfPrim *p = &m.prims[0];
    CHECK(p->nverts == 3 && p->nidx == 3 && p->idx[2] == 2, "triangle: implicit indices");
    CHECK(p->nrm && NEAR(p->nrm[2], 1) && NEAR(p->nrm[0], 0) && NEAR(p->nrm[8], 1), "triangle: computed normal +z");
    CHECK(p->col && NEAR(p->col[0], 1) && NEAR(p->col[1], 0) && NEAR(p->col[11], 128 / 255.0f), "triangle: normalized u8 colour");
    CHECK(!p->uv && !p->jnt && !p->wgt && !p->skinned && p->material == -1, "triangle: nothing else");
    CHECK(m.prims[1].node == 1, "triangle: second instance on node 1");
    CHECK(NEAR(m.bmin[0], 0) && NEAR(m.bmax[0], 3) && NEAR(m.bmax[1], 1) && NEAR(m.bmin[2], 0), "triangle: bounds include the moved copy");
    CHECK(m.nverts_total == 6 && m.ntris_total == 2, "triangle: totals");
    CHECK(!m.has_skin && m.nanims == 0 && gltf_find_anim(&m, "x") == -1, "triangle: no skin, no animation");
    gltf_free(&m);
}

static void test_quad(void) {
    Seed s; seed_quad(&s);
    GltfModel m; char err[160];
    int rc = parse_seed(&s, &m, err, sizeof err);
    if (rc) printf("  quad: %s\n", err);
    CHECK(rc == 0, "quad parses");
    CHECK(m.nprims == 2 && m.prims[0].nidx == 6 && m.prims[1].nidx == 6, "quad: two indexed primitives");
    CHECK(m.prims[0].idx[5] == 3 && m.prims[1].idx[4] == 2, "quad: u32 and u16 indices");
    CHECK(NEAR(m.prims[0].nrm[2], 1), "quad: normals made unit");
    CHECK(m.prims[0].uv && NEAR(m.prims[0].uv[1], 1) && !m.prims[1].uv, "quad: uv only on the first");
    CHECK(m.nmats == 2 && m.prims[0].material == 0 && m.prims[1].material == 1, "quad: materials");
    const GltfMaterial *a = &m.mats[0], *b = &m.mats[1];
    CHECK(NEAR(a->color[2], 0.6f) && NEAR(a->color[3], 0.5f) && a->alpha == GLTF_ALPHA_BLEND && a->double_sided, "quad: glass material");
    CHECK(NEAR(a->emissive[0], 1) && NEAR(a->emissive[1], 0.5f) && a->image == -1, "quad: emissive");
    CHECK(b->alpha == GLTF_ALPHA_MASK && NEAR(b->cutoff, 0.25f) && !b->double_sided && NEAR(b->color[0], 1), "quad: mask material, defaults");
    CHECK(!strcmp(a->name, "Glass"), "quad: material name");
    CHECK(NEAR(m.nodes[0].r[3], 1), "quad: rest rotation normalised");
    CHECK(NEAR(m.bmin[0], -2) && NEAR(m.bmax[1], 2), "quad: bounds scaled by 2");
    gltf_free(&m);
}

static void skin_vertex(const GltfModel *m, const float (*pal)[12], int v, float *o) {
    const GltfPrim *p = &m->prims[0];
    const float *x = p->pos + 3 * v;
    o[0] = o[1] = o[2] = 0;
    for (int k = 0; k < 4; k++) {
        const float *r = pal[p->jnt[4 * v + k]];
        float w = p->wgt[4 * v + k];
        for (int j = 0; j < 3; j++) o[j] += w * (r[4 * j] * x[0] + r[4 * j + 1] * x[1] + r[4 * j + 2] * x[2] + r[4 * j + 3]);
    }
}

static void test_skinned(void) {
    Seed s; seed_skinned(&s);
    GltfModel m; char err[160];
    int rc = parse_seed(&s, &m, err, sizeof err);
    if (rc) printf("  skinned: %s\n", err);
    CHECK(rc == 0, "skinned parses");
    if (rc) { gltf_free(&m); return; }
    CHECK(m.has_skin && m.skin.njoints == 2 && m.skin.joints[0] == 2 && m.skin.joints[1] == 3, "skinned: joints");
    CHECK(NEAR(m.skin.ibm[1][14], 1), "skinned: inverse bind matrix");
    const GltfPrim *p = &m.prims[0];
    CHECK(p->skinned && p->jnt && p->wgt, "skinned: primitive skinned");
    CHECK(p->jnt[4 * 1] == 0 && NEAR(p->wgt[4 * 3], 1), "skinned: weights normalised");
    CHECK(m.nanims == 2 && !strcmp(m.anims[0].name, "Swimming_Normal"), "skinned: animations");
    CHECK(m.anims[0].nch == 2, "skinned: the weights channel is skipped");
    CHECK(NEAR(m.anims[0].duration, 1) && NEAR(m.anims[1].duration, 2), "skinned: durations");
    CHECK(gltf_find_anim(&m, "Swimming_Fast") == 1 && gltf_find_anim(&m, "Normal") == 0 && gltf_find_anim(&m, "Death") == -1,
          "skinned: find_anim");
    CHECK(gltf_find_anim(&m, NULL) == -1 && gltf_find_anim(&m, "") == -1, "skinned: find_anim refuses empty names");
    CHECK(m.anims[0].ch[1].step == 1 && m.anims[0].ch[0].step == 0, "skinned: STEP flag");

    float trs[GLTF_NODES_MAX][10], world[GLTF_NODES_MAX][16], pal[GLTF_JOINTS_MAX][12], o[3];
    /* rest pose: the palette is identity, so vertices stay where they are */
    gltf_sample(&m, -1, 0, trs);
    gltf_world(&m, (const float (*)[10])trs, world);
    CHECK(gltf_palette(&m, (const float (*)[16])world, pal) == 2, "skinned: palette size");
    skin_vertex(&m, (const float (*)[12])pal, 2, o);
    CHECK(NEAR(o[0], 0) && NEAR(o[1], 0) && NEAR(o[2], -2), "skinned: rest pose keeps the tail vertex");
    CHECK(NEAR(m.bmin[2], -2) && NEAR(m.bmax[1], 1), "skinned: rest bounds");

    /* t = 0.5: tail rotated 45° about y; root translation still the first STEP key */
    gltf_sample(&m, 0, 0.5f, trs);
    CHECK(NEAR(trs[3][4], sinf(0.3926991f)) && NEAR(trs[3][6], cosf(0.3926991f)), "skinned: slerp halfway");
    CHECK(NEAR(trs[2][0], 0), "skinned: STEP holds the first key");
    gltf_world(&m, (const float (*)[10])trs, world);
    gltf_palette(&m, (const float (*)[16])world, pal);
    skin_vertex(&m, (const float (*)[12])pal, 2, o);
    CHECK(NEAR(o[0], -0.70710678f) && NEAR(o[1], 0) && NEAR(o[2], -1.70710678f), "skinned: tail vertex swings");
    skin_vertex(&m, (const float (*)[12])pal, 0, o);
    CHECK(NEAR(o[0], 0) && NEAR(o[2], 0), "skinned: head vertex stays");

    /* t = 0.75: STEP has jumped to the second key (0.6 s); t = 1.75 wraps to 0.75 */
    gltf_sample(&m, 0, 1.75f, trs);
    CHECK(NEAR(trs[2][0], 1), "skinned: STEP second key after wrapping");
    gltf_sample(&m, 0, -0.25f, trs);
    CHECK(NEAR(trs[2][0], 1), "skinned: negative time wraps");
    gltf_sample(&m, 0, NAN, trs);
    CHECK(NEAR(trs[2][0], 0) && NEAR(trs[3][7], 1), "skinned: NaN time is time 0");
    gltf_sample(&m, 7, 0.5f, trs);
    CHECK(NEAR(trs[3][6], 1) && NEAR(trs[3][2], -1), "skinned: unknown animation gives the rest pose");

    /* CUBICSPLINE: the in/out tangents are dropped, the values are played linearly */
    gltf_sample(&m, 1, 1.0f, trs);
    CHECK(NEAR(trs[2][1], 1) && NEAR(trs[2][0], 0), "skinned: cubic spline values");

    /* blend: half of Fast over Normal at their own times */
    gltf_sample_blend(&m, 0, 0.75f, 1, 1.0f, 0.5f, trs);
    CHECK(NEAR(trs[2][0], 0.5f) && NEAR(trs[2][1], 0.5f), "skinned: blend");
    gltf_sample_blend(&m, 0, 0.75f, 1, 1.0f, 7.0f, trs);
    CHECK(NEAR(trs[2][0], 0) && NEAR(trs[2][1], 1), "skinned: blend weight clamped");
    gltf_sample_blend(&m, 0, 0.75f, 1, 1.0f, NAN, trs);
    CHECK(NEAR(trs[2][0], 1), "skinned: NaN blend weight is a alone");
    gltf_free(&m);
}

static void test_textured(void) {
    Seed s; seed_textured(&s);
    GltfModel m; char err[160];
    int rc = parse_seed(&s, &m, err, sizeof err);
    if (rc) printf("  textured: %s\n", err);
    CHECK(rc == 0, "textured parses");
    if (rc) { gltf_free(&m); return; }
    CHECK(m.nimages == 1 && m.images[0].w == 2 && m.images[0].h == 2, "textured: one 2x2 image");
    const uint8_t *px = m.images[0].rgba;
    CHECK(px[0] == 255 && px[1] == 0 && px[5] == 255 && px[10] == 255 && px[12] == 255 && px[15] == 255, "textured: pixels");
    CHECK(m.nmats == 1 && m.mats[0].image == 0 && m.prims[0].material == 0, "textured: material → image");
    gltf_free(&m);
}

/* writes a float into the seed's BIN at accessor `acc` element `i` component `k` (accessors are packed f32) */
static void poke_f32(Seed *s, int view_off, int i, int k, int ncomp, float v) {
    memcpy(s->bin + view_off + 4 * (i * ncomp + k), &v, 4);
}

static void test_refusals(void) {
    /* the container */
    {
        Seed s; seed_triangle(&s);
        size_t n = seed_glb(&s, glb, sizeof glb);
        static uint8_t b[1 << 20];
        memcpy(b, glb, n); b[0] = 'x';                       refuse_bytes(b, n, "not a version 2", "bad magic");
        memcpy(b, glb, n); b[4] = 1;                         refuse_bytes(b, n, "not a version 2", "version 1");
        memcpy(b, glb, n);                                   refuse_bytes(b, n - 4, "header's length", "truncated");
        memcpy(b, glb, n); le32(b + 8, (uint32_t)n + 4);     memset(b + n, 0, 4); refuse_bytes(b, n + 4, "data after", "trailing bytes after BIN");
        memcpy(b, glb, n); le32(b + 12, 0x7fffffff);         refuse_bytes(b, n, "bad JSON chunk", "JSON chunk longer than the file");
        memcpy(b, glb, n); le32(b + 16, 0x004E4942u);        refuse_bytes(b, n, "bad JSON chunk", "BIN first");
        uint32_t jl = (uint32_t)b[12] | (uint32_t)b[13] << 8 | (uint32_t)b[14] << 16 | (uint32_t)b[15] << 24;
        memcpy(b, glb, n); le32(b + 20 + jl, 0x00ffffff);    refuse_bytes(b, n, "bad BIN chunk", "BIN chunk too long");
        memcpy(b, glb, n); le32(b + 24 + jl, 0x12345678);    refuse_bytes(b, n, "bad BIN chunk", "unknown second chunk");
        refuse_bytes(glb, 12, "size", "header only");
        refuse_bytes(NULL, 0, "size", "no buffer");
        refuse_bytes(glb, (size_t)GLTF_FILE_MAX + 1, "size", "file over 8 MB");
        /* JSON chunk without BIN, padded to 4 with something that is not a space */
        static const char tiny[] = "{\"asset\":{\"version\":\"2.0\"}}";
        size_t tn = glb_wrap(b, sizeof b, tiny, strlen(tiny), NULL, 0, 0);
        refuse_bytes(b, tn, "nodes", "no nodes");
        size_t tl = strlen(tiny);
        memcpy(b + 20 + tl, "xxxx", ((tl + 3) & ~3u) - tl);
        if (((tl + 3) & ~3u) != tl) refuse_bytes(b, tn, "json", "garbage padding");
    }
    /* JSON and structure */
    refuse(0, "\"version\":\"2.0\"", "\"version\":\"1.0\"", "asset.version", "glTF 1");
    refuse(0, "{\"asset\"", "{\"extensionsRequired\":[\"KHR_draco_mesh_compression\"],\"asset\"", "extensionsRequired", "required extension");
    refuse(0, "{\"asset\"", "{\"asset\":1,\"asset\"", "json", "duplicate key");
    refuse(0, "\"buffers\":[{", "\"buffers\":[{\"uri\":\"fish.bin\",", "uri", "buffer uri");
    refuse(0, "\"buffers\":[{", "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,AAAA\",", "uri", "buffer data: uri");
    refuse(0, "\"buffers\":[{\"byteLength\"", "\"buffers\":[{\"byteLength\":4},{\"byteLength\"", "exactly one", "two buffers");
    refuse(0, "\"buffers\":[{\"byteLength\":", "\"buffers\":[{\"byteLength\":9999", "longer than the BIN", "buffer longer than BIN");
    refuse(0, "\"byteOffset\":0,", "\"byteOffset\":4000,", "past the end", "view past the buffer");
    refuse(0, "\"byteOffset\":0,", "\"byteOffset\":-4,", "bufferViews[0]", "negative view offset");
    refuse(0, "\"byteOffset\":0,", "\"byteOffset\":0.5,", "bufferViews[0]", "fractional view offset");
    refuse(0, "\"byteOffset\":0,", "\"byteOffset\":0,\"byteStride\":2,", "bufferViews[0]", "stride below 4");
    refuse(0, "\"byteOffset\":0,", "\"byteOffset\":0,\"byteStride\":6,", "bufferViews[0]", "stride not a multiple of 4");
    refuse(0, "\"byteOffset\":0,", "\"byteOffset\":0,\"byteStride\":8,", "stride smaller", "stride below the element");
    refuse(0, "\"bufferView\":0,", "\"bufferView\":0,\"byteOffset\":4,", "past the end of its buffer view", "accessor past its view");
    refuse(0, "\"bufferView\":0,", "\"bufferView\":0,\"byteOffset\":2,", "aligned", "unaligned accessor");
    refuse(0, "\"bufferView\":0,", "\"bufferView\":9,", "valid bufferView", "accessor's view out of range");
    refuse(0, "\"bufferView\":0,", "", "valid bufferView", "accessor without a view");
    refuse(0, "\"bufferView\":0,", "\"sparse\":{},\"bufferView\":0,", "sparse", "sparse accessor");
    refuse(0, "\"componentType\":5126,\"count\":3", "\"componentType\":5124,\"count\":3", "accessors[0]", "componentType INT");
    refuse(0, "\"componentType\":5126,\"count\":3", "\"componentType\":5126,\"count\":0", "accessors[0]", "zero count");
    refuse(0, "\"componentType\":5126,\"count\":3", "\"componentType\":5126,\"count\":4294967299", "accessors[0]", "huge count");
    refuse(0, "\"type\":\"VEC3\"", "\"type\":\"MAT3\"", "accessors[0]", "MAT3");
    refuse(0, "\"type\":\"VEC3\"", "\"type\":\"VEC2\"", "components", "POSITION as VEC2");
    refuse(0, "\"componentType\":5126,\"count\":3", "\"componentType\":5123,\"count\":3", NULL, "POSITION as u16");
    refuse(0, "\"POSITION\":0", "\"NORMAL\":0", "no POSITION", "no POSITION");
    refuse(0, "\"POSITION\":0", "\"POSITION\":-1", "no POSITION", "negative accessor");
    refuse(0, "\"POSITION\":0", "\"POSITION\":2048", "no such accessor", "accessor out of range");
    refuse(0, "\"POSITION\":0", "\"POSITION\":\"0\"", "no POSITION", "accessor as text");
    refuse(0, "\"COLOR_0\":1", "\"COLOR_0\":1,\"NORMAL\":1", "components", "NORMAL of the wrong shape");
    refuse(0, "\"COLOR_0\":1", "\"COLOR_0\":0,\"TEXCOORD_0\":1", "components", "UV of the wrong shape");
    refuse(0, "\"attributes\"", "\"mode\":1,\"attributes\"", "triangles", "lines");
    refuse(0, "\"attributes\"", "\"material\":0,\"attributes\"", "bad material", "material out of range");
    refuse(0, "\"attributes\"", "\"indices\":0,\"attributes\"", "unsigned scalars", "float indices");
    refuse(0, "\"mesh\":0,\"children\"", "\"mesh\":5,\"children\"", "no such mesh", "mesh out of range");
    refuse(0, "\"mesh\":0,\"children\"", "\"mesh\":0,\"skin\":0,\"children\"", "skin that is not there", "skin without skins");
    refuse(0, "\"mesh\":0,\"children\"", "\"mesh\":0,\"skin\":1,\"children\"", "only skin 0", "second skin index");
    refuse(0, "\"children\":[1]", "\"children\":[0]", "children", "own child");
    refuse(0, "\"children\":[1]", "\"children\":[1,1]", "two parents", "child twice");
    refuse(0, "\"children\":[1]", "\"children\":[2]", "children", "child out of range");
    refuse(0, "\"children\":[1]", "\"children\":[1.5]", "children", "fractional child");
    refuse(0, "\"translation\":[2,0,0]", "\"translation\":[2,0,0],\"children\":[0]", "cycle", "cycle");
    refuse(0, "\"translation\":[2,0,0]", "\"translation\":[2,0]", "translation", "short translation");
    refuse(0, "\"translation\":[2,0,0]", "\"translation\":[2e7,0,0]", "translation", "translation too far");
    refuse(0, "\"translation\":[2,0,0]", "\"translation\":[1e999,0,0]", NULL, "infinite translation");
    refuse(0, "\"translation\":[2,0,0]", "\"matrix\":[2,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1]", "matrix", "non-identity matrix");
    refuse(0, "\"translation\":[2,0,0]", "\"scale\":[1,1,\"x\"]", "scale", "scale with text");
    refuse(0, "\"nodes\":[", "\"nodes\":[],\"x\":[", "nodes", "empty nodes");
    refuse(0, "\"meshes\":[{\"primitives\":[", "\"meshes\":[{\"primitives\":[],\"x\":[", "no primitives", "no primitives");
    /* materials */
    refuse(1, "\"alphaMode\":\"BLEND\"", "\"alphaMode\":\"ADD\"", "alphaMode", "unknown alpha mode");
    refuse(1, "\"alphaCutoff\":0.25", "\"alphaCutoff\":2", "alphaCutoff", "cutoff over 1");
    refuse(1, "\"doubleSided\":true", "\"doubleSided\":1", "doubleSided", "doubleSided as a number");
    refuse(1, "\"emissiveFactor\":[1,0.5,0]", "\"emissiveFactor\":[1,0.5]", "emissiveFactor", "short emissive");
    refuse(1, "[0.2,0.4,0.6,0.5]", "[0.2,0.4,0.6]", "baseColorFactor", "short base colour");
    refuse(1, "\"indices\":3", "\"indices\":2", "unsigned scalars", "UVs as indices");
    /* images */
    refuse(3, "\"mimeType\":\"image/png\"", "\"mimeType\":\"image/jpeg\"", "image/png", "JPEG");
    refuse(3, "\"bufferView\":2,\"mimeType\"", "\"uri\":\"fish.png\",\"mimeType\"", "uri", "image uri");
    refuse(3, "\"bufferView\":2,\"mimeType\"", "\"bufferView\":0,\"mimeType\"", "not a PNG", "image view is not a PNG");
    refuse(3, "\"source\":0", "\"source\":1", "source", "texture source out of range");
    refuse(3, "\"baseColorTexture\":{\"index\":0}", "\"baseColorTexture\":{\"index\":1}", "baseColorTexture", "texture index out of range");
    refuse(3, "\"baseColorTexture\":{\"index\":0}", "\"baseColorTexture\":{\"index\":0,\"texCoord\":1}", "baseColorTexture", "texCoord 1");
    refuse(3, "\"images\":[{", "\"images\":[{},{},{},{},{", "images", "five images");
    /* skin */
    refuse(2, "\"joints\":[2,3]", "\"joints\":[2,2]", "twice", "joint twice");
    refuse(2, "\"joints\":[2,3]", "\"joints\":[2,9]", "bad node", "joint out of range");
    refuse(2, "\"joints\":[2,3]", "\"joints\":[]", "joints", "no joints");
    refuse(2, "\"joints\":[2,3]", "\"joints\":[0,1,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,2,3]",
           "joints", "33 joints");
    refuse(2, "\"skins\":[{", "\"skins\":[{\"joints\":[2]},{", "only one skin", "two skins");
    refuse(2, "\"inverseBindMatrices\":4", "\"inverseBindMatrices\":0", "components", "IBM of the wrong shape");
    refuse(2, "\"inverseBindMatrices\":4", "\"inverseBindMatrices\":4.5", "inverseBindMatrices", "fractional IBM index");
    refuse(2, "\"JOINTS_0\":1,", "", "without JOINTS_0", "skinned without joints");
    refuse(2, "\"JOINTS_0\":1,", "\"JOINTS_0\":2,", "JOINTS_0", "float joints");
    /* animation */
    refuse(2, "\"interpolation\":\"STEP\"", "\"interpolation\":\"SMOOTH\"", "interpolation", "unknown interpolation");
    refuse(2, "\"path\":\"rotation\"", "\"path\":\"pointer\"", "unknown path", "unknown path");
    refuse(2, "\"target\":{\"node\":3,", "\"target\":{\"node\":4,", "bad node or sampler", "channel node out of range");
    refuse(2, "{\"sampler\":1,", "{\"sampler\":2,", "bad node or sampler", "sampler out of range");
    refuse(2, "{\"input\":5,\"output\":6}", "{\"input\":5,\"output\":8}", "components", "rotation from a VEC3");
    refuse(2, "{\"input\":5,\"output\":6}", "{\"input\":6,\"output\":6}", "components", "times from a VEC4");
    refuse(2, "{\"input\":7,\"output\":8,", "{\"input\":7,\"output\":10,", "elements", "values count mismatch");
    refuse(2, "\"samplers\":[{\"input\":9,\"output\":10,\"interpolation\":\"CUBICSPLINE\"}]",
           "\"samplers\":[{\"input\":9,\"output\":8,\"interpolation\":\"CUBICSPLINE\"}]", "elements", "cubic without tangents");
    refuse(2, "\"channels\":[{\"sampler\":0,", "\"x\":[{\"sampler\":0,", "channels and samplers", "no channels");

    /* binary data: floats that are not finite or too large, indices past the vertices, joints past the skin */
    {
        static Seed s;
        GltfModel m; char err[160]; int rc;
        seed_triangle(&s); poke_f32(&s, 0, 1, 0, 3, NAN);
        rc = parse_seed(&s, &m, err, sizeof err); CHECK(rc == -1 && strstr(err, "not finite"), "NaN position"); gltf_free(&m);
        seed_triangle(&s); poke_f32(&s, 0, 2, 1, 3, INFINITY);
        rc = parse_seed(&s, &m, err, sizeof err); CHECK(rc == -1 && strstr(err, "not finite"), "infinite position"); gltf_free(&m);
        seed_triangle(&s); poke_f32(&s, 0, 2, 1, 3, 3e6f);
        rc = parse_seed(&s, &m, err, sizeof err); CHECK(rc == -1, "position past GLTF_VALUE_MAX"); gltf_free(&m);
        seed_skinned(&s);
        uint16_t bad = 4; memcpy(s.bin + 128 + 2 * 5, &bad, 2);   /* indices view at 48 + 16 + 64 = 128 */
        rc = parse_seed(&s, &m, err, sizeof err); CHECK(rc == -1 && strstr(err, "past 4 vertices"), "index past the vertices"); gltf_free(&m);
        seed_skinned(&s);
        s.bin[48 + 4 * 2] = 2;                                     /* v2's joint (weight 1) → joint 2 of 2 */
        rc = parse_seed(&s, &m, err, sizeof err); CHECK(rc == -1 && strstr(err, "past the skin"), "joint past the skin"); gltf_free(&m);
        seed_skinned(&s);
        s.bin[48 + 4 * 1 + 1] = 200;                               /* v1's second joint, weight 0: ignored */
        rc = parse_seed(&s, &m, err, sizeof err); CHECK(rc == 0 && m.prims[0].jnt[5] == 0, "unused joint slot past the skin → 0"); gltf_free(&m);
        seed_skinned(&s);
        float t = -1; memcpy(s.bin + 268, &t, 4);                  /* first anim time (view 5 at 140 + 128 = 268) */
        rc = parse_seed(&s, &m, err, sizeof err); CHECK(rc == -1 && strstr(err, "key times"), "negative key time"); gltf_free(&m);
        seed_skinned(&s);
        t = 0.5f; memcpy(s.bin + 268, &t, 4); t = 0.25f; memcpy(s.bin + 272, &t, 4);
        rc = parse_seed(&s, &m, err, sizeof err); CHECK(rc == -1 && strstr(err, "key times"), "falling key times"); gltf_free(&m);
        seed_skinned(&s);
        t = 4000; memcpy(s.bin + 272, &t, 4);
        rc = parse_seed(&s, &m, err, sizeof err); CHECK(rc == -1 && strstr(err, "key times"), "key time over an hour"); gltf_free(&m);
        seed_skinned(&s);
        float w = -5; memcpy(s.bin + 64 + 16 * 3 + 4, &w, 4);   /* v3's second weight negative: clamped to 0 */
        rc = parse_seed(&s, &m, err, sizeof err); CHECK(rc == 0 && NEAR(m.prims[0].wgt[13], 0) && NEAR(m.prims[0].wgt[12], 1), "negative weight clamped"); gltf_free(&m);
        seed_skinned(&s);
        float z[4] = { 0, 0, 0, 0 }; memcpy(s.bin + 64, z, 16);   /* v0: all weights 0 → joint 0 with weight 1 */
        rc = parse_seed(&s, &m, err, sizeof err); CHECK(rc == 0 && NEAR(m.prims[0].wgt[0], 1), "zero weights → first joint"); gltf_free(&m);
        seed_textured(&s);
        /* the PNG's width (IHDR at 16) set to 4096: refused before decoding */
        uint8_t *p = NULL;
        for (size_t i = 0; i + 8 <= s.binlen; i++) if (!memcmp(s.bin + i, "\x89PNG", 4)) { p = s.bin + i; break; }
        CHECK(p != NULL, "the textured seed holds a PNG");
        if (p) {
            p[16] = 0; p[17] = 0; p[18] = 0x10; p[19] = 0;          /* width 4096 (the CRC is wrong too) */
            rc = parse_seed(&s, &m, err, sizeof err); CHECK(rc == -1 && strstr(err, "images[0]"), "image too wide"); gltf_free(&m);
        }
        seed_textured(&s);
        for (size_t i = 0; i + 8 <= s.binlen; i++) if (!memcmp(s.bin + i, "\x89PNG", 4)) { p = s.bin + i; break; }
        if (p) {
            p[40] ^= 0xff;                                            /* corrupt the compressed data */
            rc = parse_seed(&s, &m, err, sizeof err); CHECK(rc == -1 || rc == 0, "corrupt PNG: refused or decoded, never a crash"); gltf_free(&m);
        }
    }
    /* PNG chunk structure, checked before stb_image: an empty IDAT, a chunk past the view, no IEND, bytes after IEND */
    {
        int plen = 0;
        unsigned char *png = test_png(&plen);
        static uint8_t buf[4096];
        static Seed s;
        GltfModel m; char err[160]; int rc;
        size_t ih = 8 + 12 + 13;                                     /* signature + IHDR */
        static const uint8_t empty_idat[12] = { 0, 0, 0, 0, 'I', 'D', 'A', 'T', 0x35, 0xaf, 0x06, 0x1e };
        memcpy(buf, png, ih); memcpy(buf + ih, empty_idat, 12); memcpy(buf + ih + 12, png + ih, (size_t)plen - ih);
        seed_textured_png(&s, buf, (size_t)plen + 12);
        rc = parse_seed(&s, &m, err, sizeof err); CHECK(rc == -1 && strstr(err, "not a PNG"), "empty IDAT refused before stb"); gltf_free(&m);
        seed_textured_png(&s, png, (size_t)plen - 12);
        rc = parse_seed(&s, &m, err, sizeof err); CHECK(rc == -1 && strstr(err, "not a PNG"), "PNG without IEND"); gltf_free(&m);
        memcpy(buf, png, (size_t)plen); memset(buf + plen, 0, 4);
        seed_textured_png(&s, buf, (size_t)plen + 4);
        rc = parse_seed(&s, &m, err, sizeof err); CHECK(rc == -1 && strstr(err, "not a PNG"), "bytes after IEND"); gltf_free(&m);
        memcpy(buf, png, (size_t)plen); buf[ih + 3] = 0xff;           /* the IDAT claims 255+ bytes more */
        seed_textured_png(&s, buf, (size_t)plen);
        rc = parse_seed(&s, &m, err, sizeof err); CHECK(rc == -1 && strstr(err, "not a PNG"), "chunk past the view"); gltf_free(&m);
        seed_textured_png(&s, png, (size_t)plen);
        rc = parse_seed(&s, &m, err, sizeof err); CHECK(rc == 0 && m.nimages == 1, "the same PNG untouched is accepted"); gltf_free(&m);
        STBIW_FREE(png);
    }
    /* amplification: one big accessor drawn by many nodes hits the totals, not the memory */
    {
        static Seed s;
        memset(&s, 0, sizeof s);
        static float pos[3 * 60000];
        static uint32_t idx[3 * 60000];
        for (int i = 0; i < 60000; i++) { pos[3 * i] = (float)(i % 100); pos[3 * i + 1] = (float)(i / 100); pos[3 * i + 2] = 0; }
        for (int i = 0; i < 3 * 60000; i++) idx[i] = (uint32_t)(i % 60000);
        /* positions, indices: too big for seed's BIN, so build this one in a heap buffer */
        size_t binlen = sizeof pos + sizeof idx;
        uint8_t *bin = malloc(binlen);
        memcpy(bin, pos, sizeof pos); memcpy(bin + sizeof pos, idx, sizeof idx);
        char *json = malloc(65536);
        size_t o = (size_t)snprintf(json, 65536,
            "{\"asset\":{\"version\":\"2.0\"},\"buffers\":[{\"byteLength\":%zu}],"
            "\"bufferViews\":[{\"buffer\":0,\"byteLength\":%zu},{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu}],"
            "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":60000,\"type\":\"VEC3\"},"
            "{\"bufferView\":1,\"componentType\":5125,\"count\":180000,\"type\":\"SCALAR\"}],"
            "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1}]}],\"nodes\":[",
            binlen, sizeof pos, sizeof pos, sizeof idx);
        for (int i = 0; i < 40; i++) o += (size_t)snprintf(json + o, 65536 - o, "%s{\"mesh\":0}", i ? "," : "");
        o += (size_t)snprintf(json + o, 65536 - o, "]}");
        size_t cap = binlen + 70000;
        uint8_t *g = malloc(cap);
        size_t n = glb_wrap(g, cap, json, o, bin, binlen, 1);
        GltfModel m; char err[160];
        int rc = gltf_parse_glb(g, n, &m, err, sizeof err);
        CHECK(rc == -1 && (strstr(err, "vertices") || strstr(err, "indices")), "one accessor on 40 nodes hits the totals");
        gltf_free(&m);
        /* 4 nodes: within the totals, accepted */
        o = (size_t)(strstr(json, "\"nodes\":[") - json) + 9;
        o += (size_t)snprintf(json + o, 65536 - o, "{\"mesh\":0},{\"mesh\":0},{\"mesh\":0},{\"mesh\":0}]}");
        n = glb_wrap(g, cap, json, o, bin, binlen, 1);
        rc = gltf_parse_glb(g, n, &m, err, sizeof err);
        if (rc) printf("  4 instances: %s\n", err);
        CHECK(rc == 0 && m.nprims == 4 && m.nverts_total == 240000, "a big mesh on 4 nodes is accepted");
        gltf_free(&m);
        free(g); free(json); free(bin);
    }
    /* depth: a chain of 33 nodes is refused, 32 accepted */
    {
        static char json[8192];
        for (int depth = 32; depth <= 33; depth++) {
            size_t o = (size_t)snprintf(json, sizeof json, "{\"asset\":{\"version\":\"2.0\"},\"buffers\":[{\"byteLength\":36}],"
                "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
                "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
                "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}],\"nodes\":[");
            for (int i = 0; i < depth; i++) {
                if (i + 1 < depth) o += (size_t)snprintf(json + o, sizeof json - o, "%s{%s\"children\":[%d]}", i ? "," : "", i == 0 ? "\"mesh\":0," : "", i + 1);
                else o += (size_t)snprintf(json + o, sizeof json - o, ",{}");
            }
            o += (size_t)snprintf(json + o, sizeof json - o, "]}");
            float pos[9] = { 0, 0, 0, 1, 0, 0, 0, 1, 0 };
            static uint8_t g[16384];
            size_t n = glb_wrap(g, sizeof g, json, o, (const uint8_t *)pos, sizeof pos, 1);
            GltfModel m; char err[160];
            int rc = gltf_parse_glb(g, n, &m, err, sizeof err);
            if (depth == 32) { if (rc) printf("  depth 32: %s\n", err); CHECK(rc == 0 && m.nnodes == 32, "32 levels accepted"); }
            else CHECK(rc == -1 && strstr(err, "levels"), "33 levels refused");
            gltf_free(&m);
        }
    }
}

static void test_assets(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) { printf("real assets: skipped: needs %s (the converted fish)\n", dir); return; }
    struct dirent *e;
    int n = 0;
    static uint8_t buf[GLTF_FILE_MAX];
    while ((e = readdir(d))) {
        size_t l = strlen(e->d_name);
        if (l < 5 || strcmp(e->d_name + l - 4, ".glb")) continue;
        char path[4096];
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        size_t len = fread(buf, 1, sizeof buf, f);
        fclose(f);
        GltfModel m; char err[160];
        int rc = gltf_parse_glb(buf, len, &m, err, sizeof err);
        if (rc) printf("  %s: %s\n", e->d_name, err);
        else printf("  %-28s %2d nodes %2d prims %5d verts %5d tris %2d mats %d images %2d joints %d anims\n", e->d_name, m.nnodes,
                    m.nprims, m.nverts_total, m.ntris_total, m.nmats, m.nimages, m.skin.njoints, m.nanims);
        CHECK(rc == 0, "a converted asset parses");
        gltf_free(&m);
        n++;
    }
    closedir(d);
    printf("real assets: %d files in %s\n", n, dir);
}

int main(int argc, char **argv) {
    test_triangle();
    test_quad();
    test_skinned();
    test_textured();
    test_refusals();
    const char *dir = argc > 1 ? argv[1] : getenv("GLTF_ASSETS");
    test_assets(dir && *dir ? dir : "/var/tmp/lordos-cube/assets/glb");
    printf("gltf-test: %d passed, %d failed\n", pass, fail);
    return fail ? 1 : 0;
}
