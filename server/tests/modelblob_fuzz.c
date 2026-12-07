/* modelblob_fuzz.c — lord-server's reading of lord-model's answer (src/cube/modelblob.c modelblob_decode) under
 * mutated input, built with ASan and UBSan. lord-model runs in a sandbox, but a community theme's model could still
 * take it over: then its answer is whatever the attacker wants, so lord-server's decoder is the boundary. Seeds: the
 * blobs of the hand-made models of tests/gltf_build.h (and an LMBX answer). Each round mutates a seed:
 *   - bit flips and random bytes; aligned u32 words set to edge values (0, -1, 1, caps ± 1, huge, NaN, ±inf, 1e7);
 *   - the header's counts and length (the length kept consistent half of the time, so the walk goes deep);
 *   - cuts, extensions, a block of words copied from one place to another, two seeds spliced;
 * then decodes. A refusal must carry a reason. An accepted model must keep gltf.h's promises (indices and joints in
 * range, finite values, unit normals and quaternions, weights summing to 1, parents first, bounded counts), and posing
 * it at random times must not touch memory out of bounds.
 *
 *   build/modelblob-fuzz [iterations [rng-seed]]   (make test runs 30000) */
#include "cube/gltf.h"
#include "cube/modelblob.h"
#include "gltf_build.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int pass, fail;
#define CHECK(cond, name) do { if (cond) pass++; else { fail++; if (fail < 50) printf("FAILED: %s (line %d)\n", name, __LINE__); } } while (0)

static uint64_t rs = 0x2545f4914f6cdd1dull;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 11); }
static uint32_t below(uint32_t n) { return n ? rnd() % n : 0; }

#define NSEED (NSEEDS + 1)
static uint8_t *seeds[NSEED];
static size_t seedlen[NSEED];

static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

static uint32_t edge(void) {
    static const uint32_t E[] = { 0, 1, 2, 3, 4, 0xffffffffu, 0x7fffffffu, 0x80000000u, 31, 32, 33, 47, 48, 63, 64, 65, 255, 256, 257,
                                  511, 512, 513, 4095, 4096, 4097, 65535, 65536, 65537, 196608, 196611, MODELBLOB_MAX, MODELBLOB_MAX + 4,
                                  0x7fc00000u /* NaN */, 0x7f800000u /* inf */, 0xff800000u, 0x4b189680u /* 1e7 */, 0x3f800000u /* 1.0 */,
                                  0xbf800000u, 0x45610000u /* 3600 */, 0x45611000u, 0x00000001u /* denormal */, 0x31424D4Cu, 0x58424D4Cu };
    return E[below(sizeof E / sizeof E[0])];
}

static void check_model(const GltfModel *m) {
    int ok = m->nnodes >= 1 && m->nnodes <= MODELBLOB_NODES_MAX && m->nprims >= 1 && m->nprims <= MODELBLOB_PRIMS_MAX &&
             m->nmats <= MODELBLOB_MATS_MAX && m->nimages <= MODELBLOB_IMAGES_MAX && m->nanims <= MODELBLOB_ANIMS_MAX &&
             m->nverts_total <= MODELBLOB_VERTS_TOTAL && (!m->has_skin || (m->skin.njoints >= 1 && m->skin.njoints <= MODELBLOB_JOINTS_MAX));
    CHECK(ok, "counts within the caps");
    if (!ok) return;
    char *seen = calloc((size_t)m->nnodes, 1);
    for (int i = 0; i < m->nnodes; i++) {
        int n = m->order[i];
        CHECK(n >= 0 && n < m->nnodes && !seen[n], "order is a permutation");
        if (n < 0 || n >= m->nnodes) break;
        seen[n] = 1;
        int p = m->nodes[n].parent;
        CHECK(p == -1 || (p >= 0 && p < m->nnodes && seen[p]), "parents first");
        const float *r = m->nodes[n].r;
        CHECK(fabsf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2] + r[3] * r[3] - 1) < 1e-3f, "unit rotation");
    }
    free(seen);
    for (int i = 0; i < m->nprims; i++) {
        const GltfPrim *p = &m->prims[i];
        CHECK(p->nverts >= 1 && p->nidx % 3 == 0 && p->idx && p->pos && p->nrm, "primitive arrays");
        CHECK(p->material >= -1 && p->material < m->nmats && p->node >= 0 && p->node < m->nnodes, "primitive refs");
        for (int k = 0; k < p->nidx; k++) if (p->idx[k] >= p->nverts) { CHECK(0, "index in range"); break; }
        for (int v = 0; v < p->nverts; v++) {
            const float *n = p->nrm + 3 * v;
            if (fabsf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2] - 1) > 1e-3f) { CHECK(0, "unit normal"); break; }
            for (int k = 0; k < 3; k++) if (!isfinite(p->pos[3 * v + k])) { CHECK(0, "finite position"); break; }
        }
        if (p->skinned) {
            CHECK(m->has_skin && p->jnt && p->wgt, "skinned needs a skin");
            for (int v = 0; v < p->nverts && m->has_skin; v++) {
                float s = 0;
                for (int k = 0; k < 4; k++) { if (p->jnt[4 * v + k] >= m->skin.njoints) CHECK(0, "joint in range"); s += p->wgt[4 * v + k]; }
                if (fabsf(s - 1) > 1e-3f) { CHECK(0, "weights sum to 1"); break; }
            }
        }
    }
    for (int i = 0; i < m->nmats; i++) CHECK(m->mats[i].image >= -1 && m->mats[i].image < m->nimages, "material image");
    for (int i = 0; i < m->nimages; i++)
        CHECK(m->images[i].w >= 1 && m->images[i].w <= MODELBLOB_IMAGE_SIDE && m->images[i].h >= 1 && m->images[i].h <= MODELBLOB_IMAGE_SIDE &&
              m->images[i].rgba, "image size");
    /* posing touches every array (ASan watches) */
    static float trs[GLTF_NODES_MAX][10], world[GLTF_NODES_MAX][16], pal[GLTF_JOINTS_MAX][12];
    for (int k = 0; k < 3; k++) {
        int a = m->nanims ? (int)below((uint32_t)m->nanims + 1) - 1 : -1;
        gltf_sample(m, a, (float)below(10000) / 1000.0f - 1, trs);
        gltf_world(m, (const float (*)[10])trs, world);
        gltf_palette(m, (const float (*)[16])world, pal);
    }
    if (m->nanims >= 2) gltf_sample_blend(m, 0, 0.3f, 1, 0.7f, 0.5f, trs);
}

static uint8_t work[MODELBLOB_MAX / 8];

int main(int argc, char **argv) {
    long iters = argc > 1 ? atol(argv[1]) : 30000;
    if (argc > 2) rs = (uint64_t)strtoull(argv[2], NULL, 0) | 1;
    static Seed s;
    static uint8_t glb[1 << 20];
    for (int w = 0; w < NSEEDS; w++) {
        seed_make(&s, w);
        size_t n = seed_glb(&s, glb, sizeof glb);
        GltfModel m;
        char err[160];
        if (gltf_parse_glb(glb, n, &m, err, sizeof err) || modelblob_fit_images(&m) || modelblob_encode(&m, &seeds[w], &seedlen[w], err, sizeof err)) {
            printf("seed %d: %s\n", w, err);
            return 2;
        }
        gltf_free(&m);
    }
    seeds[NSEEDS] = malloc(256);
    seedlen[NSEEDS] = modelblob_error("glb: refused", seeds[NSEEDS], 256);
    long accepted = 0, refused = 0;
    for (long it = 0; it < iters; it++) {
        int w = (int)below(NSEED);
        size_t n = seedlen[w];
        memcpy(work, seeds[w], n);
        int rounds = 1 + (int)below(4);
        for (int r = 0; r < rounds; r++) {
            uint32_t words = (uint32_t)(n / 4);
            switch (below(9)) {
            case 0: if (n) work[below((uint32_t)n)] ^= (uint8_t)(1u << below(8)); break;
            case 1: if (n) work[below((uint32_t)n)] = (uint8_t)rnd(); break;
            case 2: if (words) put32(work + 4 * below(words), edge()); break;
            case 3: if (n >= 40) put32(work + 4 * (3 + below(7)), edge()); break;                     /* a header count */
            case 4: n = n ? below((uint32_t)n + 1) : 0; break;                                           /* cut */
            case 5: { size_t add = 4 * (1 + below(64)); if (n + add <= sizeof work) { for (size_t k = 0; k < add; k++) work[n + k] = (uint8_t)rnd(); n += add; } break; }
            case 6: if (words > 8) { uint32_t a = below(words - 4), b = below(words - 4), l = 1 + below(4);
                                     memmove(work + 4 * b, work + 4 * a, 4 * l); } break;                 /* copy a block of words */
            case 7: { int o = (int)below(NSEED); size_t cut = n ? below((uint32_t)n) & ~3u : 0, from = seedlen[o] ? below((uint32_t)seedlen[o]) & ~3u : 0;
                      size_t take = seedlen[o] - from; if (cut + take <= sizeof work) { memcpy(work + cut, seeds[o] + from, take); n = cut + take; } break; }
            default: if (words) { uint32_t at = 10 + below(words > 10 ? words - 10 : 1); if (at < words) put32(work + 4 * at, rnd()); } break;
            }
        }
        /* half of the time the header's length agrees with the bytes, so the walk gets past it */
        if (n >= 12 && (rnd() & 1)) put32(work + 8, (uint32_t)n);
        GltfModel m;
        char err[160];
        int rc = modelblob_decode(work, n, &m, err, sizeof err);
        if (rc == 0) { accepted++; check_model(&m); }
        else { refused++; CHECK(err[0] != 0, "a refusal has a reason"); }
        gltf_free(&m);
    }
    for (int w = 0; w < NSEED; w++) free(seeds[w]);
    printf("modelblob-fuzz: %ld rounds, %ld accepted, %ld refused; %d checks passed, %d failed\n", iters, accepted, refused, pass, fail);
    return fail ? 1 : 0;
}
