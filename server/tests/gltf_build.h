/* gltf_build.h — tiny hand-made GLB files for tests/gltf_test.c and tests/gltf_fuzz.c (src/cube/gltf.c).
 *
 * A seed is a JSON text plus a BIN chunk, kept apart so that tests can edit the JSON (and the fuzzer can mutate each
 * part) and then wrap them again into a well-formed GLB container with glb_wrap. Each accessor gets its own buffer
 * view with the same index, which keeps the JSON short. Every model here is drawn by hand for these tests. */
#ifndef LORD_TEST_GLTF_BUILD_H
#define LORD_TEST_GLTF_BUILD_H

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#define SEED_JSON_CAP 32768
#define SEED_BIN_CAP  (384 << 10)   /* the converted fish are 70–200 KB */

typedef struct {
    char json[SEED_JSON_CAP];
    uint8_t bin[SEED_BIN_CAP];
    size_t binlen;
    /* accessors being built */
    int nacc;
    char accs[8192];
    char views[8192];
} Seed;

static void le32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

/* The GLB container around json and bin (bin may be NULL: no BIN chunk). Returns the size, 0 if cap is too small. */
static size_t glb_wrap(uint8_t *out, size_t cap, const char *json, size_t jlen, const uint8_t *bin, size_t binlen, int with_bin) {
    size_t jpad = (jlen + 3) & ~(size_t)3, bpad = (binlen + 3) & ~(size_t)3;
    size_t total = 12 + 8 + jpad + (with_bin ? 8 + bpad : 0);
    if (total > cap || total > 0xffffffffu) return 0;
    le32(out, 0x46546C67u); le32(out + 4, 2); le32(out + 8, (uint32_t)total);
    le32(out + 12, (uint32_t)jpad); le32(out + 16, 0x4E4F534Au);
    memcpy(out + 20, json, jlen);
    memset(out + 20 + jlen, ' ', jpad - jlen);
    if (with_bin) {
        uint8_t *b = out + 20 + jpad;
        le32(b, (uint32_t)bpad); le32(b + 4, 0x004E4942u);
        if (binlen) memcpy(b + 8, bin, binlen);
        memset(b + 8 + binlen, 0, bpad - binlen);
    }
    return total;
}

static size_t seed_glb(const Seed *s, uint8_t *out, size_t cap) {
    return glb_wrap(out, cap, s->json, strlen(s->json), s->bin, s->binlen, s->binlen > 0);
}

/* appends data to BIN (4-byte aligned) and declares a view + accessor over it; returns the accessor index */
static int seed_acc(Seed *s, const void *data, size_t len, int ct, int count, const char *type, int norm) {
    s->binlen = (s->binlen + 3) & ~(size_t)3;
    if (s->binlen + len > SEED_BIN_CAP) { fprintf(stderr, "gltf_build: BIN too small\n"); exit(2); }
    memcpy(s->bin + s->binlen, data, len);
    size_t vl = strlen(s->views), al = strlen(s->accs);
    snprintf(s->views + vl, sizeof s->views - vl, "%s{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu}", s->nacc ? "," : "", s->binlen, len);
    snprintf(s->accs + al, sizeof s->accs - al, "%s{\"bufferView\":%d,\"componentType\":%d,\"count\":%d,\"type\":\"%s\"%s}",
             s->nacc ? "," : "", s->nacc, ct, count, type, norm ? ",\"normalized\":true" : "");
    s->binlen += len;
    return s->nacc++;
}

/* a raw view without an accessor (images) — must come after every seed_acc so view indices stay aligned */
static int seed_view(Seed *s, const void *data, size_t len) {
    s->binlen = (s->binlen + 3) & ~(size_t)3;
    if (s->binlen + len > SEED_BIN_CAP) { fprintf(stderr, "gltf_build: BIN too small\n"); exit(2); }
    memcpy(s->bin + s->binlen, data, len);
    size_t vl = strlen(s->views);
    snprintf(s->views + vl, sizeof s->views - vl, ",{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu}", s->binlen, len);
    s->binlen += len;
    return s->nacc;   /* the view index (one past the last accessor's view) */
}

/* the final JSON: head is everything but asset/buffers/bufferViews/accessors, without braces */
static void seed_finish(Seed *s, const char *head) {
    snprintf(s->json, sizeof s->json,
             "{\"asset\":{\"version\":\"2.0\",\"generator\":\"LordOS tests\"},%s,"
             "\"buffers\":[{\"byteLength\":%zu}],\"bufferViews\":[%s],\"accessors\":[%s]}",
             head, s->binlen, s->views, s->accs);
}

enum { F32 = 5126, U8 = 5121, U16 = 5123, U32 = 5125, I8 = 5120, I16 = 5122 };

/* 1. one triangle in the XY plane, counter-clockwise, no normals (computed), COLOR_0 as normalized u8, no indices;
 *    the mesh is drawn by two nodes (instancing), the second moved by +2 on x and parented under the first */
static void seed_triangle(Seed *s) {
    memset(s, 0, sizeof *s);
    float pos[] = { 0, 0, 0, 1, 0, 0, 0, 1, 0 };
    uint8_t col[] = { 255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 128 };
    int a0 = seed_acc(s, pos, sizeof pos, F32, 3, "VEC3", 0);
    int a1 = seed_acc(s, col, sizeof col, U8, 3, "VEC4", 1);
    char head[1024];
    snprintf(head, sizeof head,
             "\"nodes\":[{\"name\":\"tri\",\"mesh\":0,\"children\":[1]},{\"name\":\"copy\",\"mesh\":0,\"translation\":[2,0,0]}],"
             "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":%d,\"COLOR_0\":%d}}]}]", a0, a1);
    seed_finish(s, head);
}

/* 2. an indexed quad (u32 indices) with normals and UVs, then the same quad with u16 indices; two materials */
static void seed_quad(Seed *s) {
    memset(s, 0, sizeof *s);
    float pos[] = { -1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0 };
    float nrm[] = { 0, 0, 2, 0, 0, 2, 0, 0, 2, 0, 0, 2 };   /* not unit on purpose: the reader normalises */
    float uv[] = { 0, 1, 1, 1, 1, 0, 0, 0 };
    uint32_t i32[] = { 0, 1, 2, 0, 2, 3 };
    uint16_t i16[] = { 0, 1, 2, 0, 2, 3 };
    int ap = seed_acc(s, pos, sizeof pos, F32, 4, "VEC3", 0);
    int an = seed_acc(s, nrm, sizeof nrm, F32, 4, "VEC3", 0);
    int au = seed_acc(s, uv, sizeof uv, F32, 4, "VEC2", 0);
    int ai = seed_acc(s, i32, sizeof i32, U32, 6, "SCALAR", 0);
    int aj = seed_acc(s, i16, sizeof i16, U16, 6, "SCALAR", 0);
    char head[2048];
    snprintf(head, sizeof head,
             "\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
             "\"nodes\":[{\"name\":\"quad\",\"mesh\":0,\"rotation\":[0,0,0,2],\"scale\":[2,2,2]}],"
             "\"materials\":[{\"name\":\"Glass\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.2,0.4,0.6,0.5]},"
             "\"alphaMode\":\"BLEND\",\"doubleSided\":true,\"emissiveFactor\":[1,0.5,0]},"
             "{\"name\":\"Fin\",\"alphaMode\":\"MASK\",\"alphaCutoff\":0.25}],"
             "\"meshes\":[{\"name\":\"q\",\"primitives\":["
             "{\"attributes\":{\"POSITION\":%d,\"NORMAL\":%d,\"TEXCOORD_0\":%d},\"indices\":%d,\"material\":0,\"mode\":4},"
             "{\"attributes\":{\"POSITION\":%d,\"NORMAL\":%d},\"indices\":%d,\"material\":1}]}]",
             ap, an, au, ai, ap, an, aj);
    seed_finish(s, head);
}

/* 3. a two-bone "fish": a strip along -z, the head on joint 0 (node 2, at the origin) and the tail on joint 1
 *    (node 3, at z = -1). Animations: "Swimming_Normal" (tail rotation LINEAR 0→90° about y over 1 s; root
 *    translation STEP (0,0,0) then (1,0,0) at 0.6 s; a weights channel that is skipped) and "Swimming_Fast"
 *    (root translation CUBICSPLINE (0,0,0) → (0,2,0) over 2 s). */
static void seed_skinned(Seed *s) {
    memset(s, 0, sizeof *s);
    float pos[] = { 0, 0, 0, 0, 1, 0, 0, 0, -2, 0, 1, -2 };
    uint8_t jn[] = { 0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };   /* v1: joint 1 with weight 0 */
    float wg[] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0 };     /* v3 sums to 2: the reader normalises */
    uint16_t idx[] = { 0, 2, 1, 1, 2, 3 };
    float ibm[32] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1,
                      1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 1, 1 };   /* joint 1: translate(0,0,+1) */
    float t1[] = { 0, 1 };
    float r1[] = { 0, 0, 0, 1, 0, 0.70710678f, 0, 0.70710678f };
    float t2[] = { 0, 0.6f };
    float v2[] = { 0, 0, 0, 1, 0, 0 };
    float t3[] = { 0, 2 };
    float v3[] = { 9, 9, 9, 0, 0, 0, 9, 9, 9, 9, 9, 9, 0, 2, 0, 9, 9, 9 };   /* in-tangent, value, out-tangent */
    int ap = seed_acc(s, pos, sizeof pos, F32, 4, "VEC3", 0);
    int aj = seed_acc(s, jn, sizeof jn, U8, 4, "VEC4", 0);
    int aw = seed_acc(s, wg, sizeof wg, F32, 4, "VEC4", 0);
    int ai = seed_acc(s, idx, sizeof idx, U16, 6, "SCALAR", 0);
    int ab = seed_acc(s, ibm, sizeof ibm, F32, 2, "MAT4", 0);
    int at1 = seed_acc(s, t1, sizeof t1, F32, 2, "SCALAR", 0);
    int ar1 = seed_acc(s, r1, sizeof r1, F32, 2, "VEC4", 0);
    int at2 = seed_acc(s, t2, sizeof t2, F32, 2, "SCALAR", 0);
    int av2 = seed_acc(s, v2, sizeof v2, F32, 2, "VEC3", 0);
    int at3 = seed_acc(s, t3, sizeof t3, F32, 2, "SCALAR", 0);
    int av3 = seed_acc(s, v3, sizeof v3, F32, 6, "VEC3", 0);
    char head[4096];
    snprintf(head, sizeof head,
             "\"nodes\":[{\"name\":\"Fish\",\"mesh\":0,\"skin\":0},"
             "{\"name\":\"Fish_Armature\",\"children\":[0,2]},"
             "{\"name\":\"Root\",\"children\":[3]},"
             "{\"name\":\"Tail\",\"translation\":[0,0,-1],\"matrix\":[1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1]}],"
             "\"skins\":[{\"joints\":[2,3],\"inverseBindMatrices\":%d,\"skeleton\":2}],"
             "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":%d,\"JOINTS_0\":%d,\"WEIGHTS_0\":%d},\"indices\":%d}]}],"
             "\"animations\":["
             "{\"name\":\"Swimming_Normal\",\"channels\":[{\"sampler\":0,\"target\":{\"node\":3,\"path\":\"rotation\"}},"
             "{\"sampler\":1,\"target\":{\"node\":2,\"path\":\"translation\"}},{\"sampler\":0,\"target\":{\"node\":0,\"path\":\"weights\"}}],"
             "\"samplers\":[{\"input\":%d,\"output\":%d},{\"input\":%d,\"output\":%d,\"interpolation\":\"STEP\"}]},"
             "{\"name\":\"Swimming_Fast\",\"channels\":[{\"sampler\":0,\"target\":{\"node\":2,\"path\":\"translation\"}}],"
             "\"samplers\":[{\"input\":%d,\"output\":%d,\"interpolation\":\"CUBICSPLINE\"}]}]",
             ab, ap, aj, aw, ai, at1, ar1, at2, av2, at3, av3);
    seed_finish(s, head);
}

/* the 2×2 test PNG (red, green / blue, white); free with STBIW_FREE */
static unsigned char *test_png(int *plen) {
    uint8_t px[16] = { 255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255 };
    unsigned char *png = stbi_write_png_to_mem(px, 8, 2, 2, 4, plen);
    if (!png) { fprintf(stderr, "gltf_build: PNG\n"); exit(2); }
    return png;
}

/* 4. a textured triangle: an image (the test PNG when png is NULL) inside the BIN chunk */
static void seed_textured_png(Seed *s, const uint8_t *img, size_t ilen) {
    memset(s, 0, sizeof *s);
    float pos[] = { 0, 0, 0, 1, 0, 0, 0, 1, 0 };
    float uv[] = { 0, 1, 1, 1, 0, 0 };
    int ap = seed_acc(s, pos, sizeof pos, F32, 3, "VEC3", 0);
    int au = seed_acc(s, uv, sizeof uv, F32, 3, "VEC2", 0);
    int iv;
    if (img) iv = seed_view(s, img, ilen);
    else {
        int plen = 0;
        unsigned char *png = test_png(&plen);
        iv = seed_view(s, png, (size_t)plen);
        STBIW_FREE(png);
    }
    char head[2048];
    snprintf(head, sizeof head,
             "\"nodes\":[{\"mesh\":0}],"
             "\"images\":[{\"bufferView\":%d,\"mimeType\":\"image/png\",\"name\":\"Texture\"}],"
             "\"samplers\":[{\"magFilter\":9729}],"
             "\"textures\":[{\"source\":0,\"sampler\":0}],"
             "\"materials\":[{\"name\":\"Main\",\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0}}}],"
             "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":%d,\"TEXCOORD_0\":%d},\"material\":0}]}]",
             iv, ap, au);
    seed_finish(s, head);
}
static void seed_textured(Seed *s) { seed_textured_png(s, NULL, 0); }

#define NSEEDS 4
static void seed_make(Seed *s, int which) {
    switch (which) {
    case 0: seed_triangle(s); break;
    case 1: seed_quad(s); break;
    case 2: seed_skinned(s); break;
    default: seed_textured(s); break;
    }
}

#endif
