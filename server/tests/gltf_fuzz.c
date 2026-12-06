/* gltf_fuzz.c — the Cube aquarium's glTF reader (src/cube/gltf.c) under random and mutated input, built with ASan
 * and UBSan (stb_image too, for PNGs inside the GLB). Starting from the hand-made seeds of tests/gltf_build.h (and
 * from mutants that were accepted, which grow a small corpus), each round mutates:
 *   - the JSON at token level (numbers swapped for edge values, strings for other glTF words, members inserted:
 *     uri, sparse, children, skin, matrix, byteStride, ...) and at byte level (flips, deletions, duplications);
 *   - the BIN chunk (bytes, aligned u16/u32/f32 edge values: NaN, infinities, huge counts, joint and vertex indices);
 *   - the container itself (header and chunk lengths, truncation, trailing bytes),
 * then rebuilds the GLB (or not, for container rounds) and parses it. A refusal must carry a reason. An accepted
 * model must keep every promise of gltf.h (indices in range, finite values, a forest with parents first, unit
 * quaternions, normalised weights, ...), and posing it at random times must not touch memory out of bounds.
 *
 *   build/gltf-fuzz [iterations [rng-seed [dir]]]   (make test runs 20000; the long local run uses millions; dir:
 *                                                   real .glb files split into JSON + BIN and added as seeds) */
#include "cube/gltf.h"
#include "gltf_build.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int pass, fail;
#define CHECK(cond, name) do { if (cond) pass++; else { fail++; if (fail < 50) printf("FAILED: %s (line %d)\n", name, __LINE__); } } while (0)

static uint64_t rs = 0x9e3779b97f4a7c15ull;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 11); }
static uint32_t below(uint32_t n) { return n ? rnd() % n : 0; }
static float frand(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xffffff) / (float)0x1000000; }

static const char *const NUMS[] = {
    "-1", "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "16", "31", "32", "33", "63", "64", "65",
    "255", "256", "4096", "65535", "65536", "196605", "262144", "2147483647", "4294967295", "4294967296",
    "9007199254740993", "1e999", "-1e999", "-0", "0.5", "1.5", "1e6", "1e7", "3600", "3601", "5120", "5121", "5122",
    "5123", "5124", "5125", "5126", "34962", "1e-40", "8388608", "8388609",
};
#define NNUMS ((int)(sizeof NUMS / sizeof NUMS[0]))
static const char *const STRS[] = {
    "\"SCALAR\"", "\"VEC2\"", "\"VEC3\"", "\"VEC4\"", "\"MAT2\"", "\"MAT4\"", "\"image/png\"", "\"image/jpeg\"",
    "\"translation\"", "\"rotation\"", "\"scale\"", "\"weights\"", "\"LINEAR\"", "\"STEP\"", "\"CUBICSPLINE\"",
    "\"BLEND\"", "\"MASK\"", "\"OPAQUE\"", "\"2.0\"", "\"1.0\"", "\"\"", "\"\\u00e9\\ud83d\\udc1f\"", "\"Swimming_Normal\"",
};
#define NSTRS ((int)(sizeof STRS / sizeof STRS[0]))
static const char *const MEMBERS[] = {
    "\"uri\":\"x.bin\",", "\"uri\":\"data:application/octet-stream;base64,AAAA\",", "\"sparse\":{\"count\":1},",
    "\"children\":[0],", "\"children\":[1],", "\"children\":[3,2],", "\"skin\":0,", "\"mesh\":0,", "\"mesh\":1,",
    "\"matrix\":[1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1],", "\"matrix\":[2,0,0,0,0,1,0,0,0,0,1,0,0,0,9,1],",
    "\"byteStride\":8,", "\"byteStride\":16,", "\"byteStride\":12,", "\"normalized\":true,", "\"indices\":0,",
    "\"indices\":3,", "\"material\":0,", "\"material\":1,", "\"JOINTS_0\":1,", "\"WEIGHTS_0\":2,", "\"NORMAL\":1,",
    "\"TEXCOORD_0\":1,", "\"COLOR_0\":0,", "\"mode\":0,", "\"inverseBindMatrices\":0,", "\"interpolation\":\"STEP\",",
    "\"rotation\":[0,0,0,0],", "\"scale\":[0,0,0],", "\"translation\":[1e6,-1e6,1e6],", "\"byteOffset\":4,",
    "\"alphaMode\":\"MASK\",", "\"doubleSided\":true,", "\"extensionsRequired\":[\"KHR_x\"],", "\"weights\":[1],",
};
#define NMEMBERS ((int)(sizeof MEMBERS / sizeof MEMBERS[0]))

/* ---- the corpus: the seeds, then accepted mutants (at most CORPUS_MAX) ---- */
#define CORPUS_MAX 48
static Seed *corpus[CORPUS_MAX];
static int ncorpus;

static Seed work;
static uint8_t glb[SEED_JSON_CAP + SEED_BIN_CAP + 64];

/* ---- JSON mutations ---- */
static void json_replace(char *j, size_t at, size_t len, const char *with) {
    size_t n = strlen(j), wl = strlen(with);
    if (at + len > n || n - len + wl + 1 > SEED_JSON_CAP) return;
    memmove(j + at + wl, j + at + len, n - at - len + 1);
    memcpy(j + at, with, wl);
}

static void mutate_json(char *j) {
    size_t n = strlen(j);
    if (!n) return;
    switch (below(8)) {
    case 0: case 1: case 2: {   /* a number for an edge value */
        size_t at = below((uint32_t)n);
        while (at < n && !(j[at] >= '0' && j[at] <= '9')) at++;
        if (at >= n) return;
        while (at > 0 && ((j[at - 1] >= '0' && j[at - 1] <= '9') || j[at - 1] == '-' || j[at - 1] == '.')) at--;
        size_t e = at;
        while (e < n && ((j[e] >= '0' && j[e] <= '9') || j[e] == '-' || j[e] == '.' || j[e] == 'e' || j[e] == '+')) e++;
        char buf[32];
        if (below(3)) snprintf(buf, sizeof buf, "%s", NUMS[below(NNUMS)]);
        else snprintf(buf, sizeof buf, "%d", (int)below(40) - 2);
        json_replace(j, at, e - at, buf);
        break;
    }
    case 3: {   /* a string value for another glTF word (only values: after ':') */
        size_t at = below((uint32_t)n);
        char *q = strstr(j + at, ":\"");
        if (!q) return;
        size_t s0 = (size_t)(q - j) + 1, e = s0 + 1;
        while (e < n && j[e] != '"') { if (j[e] == '\\') e++; e++; }
        if (e >= n) return;
        json_replace(j, s0, e + 1 - s0, STRS[below(NSTRS)]);
        break;
    }
    case 4: {   /* a member inserted after a '{' */
        size_t at = below((uint32_t)n);
        char *q = strchr(j + at, '{');
        if (!q || q[1] == '}') return;
        json_replace(j, (size_t)(q - j) + 1, 0, MEMBERS[below(NMEMBERS)]);
        break;
    }
    case 5: {   /* an array element duplicated or removed */
        size_t at = below((uint32_t)n);
        char *q = strchr(j + at, ',');
        if (!q) return;
        size_t s0 = (size_t)(q - j);
        size_t e = s0 + 1;
        int depth = 0;
        while (e < n) {
            char ch = j[e];
            if (ch == '[' || ch == '{') depth++;
            else if (ch == ']' || ch == '}') { if (!depth) break; depth--; }
            else if (ch == ',' && !depth) break;
            e++;
        }
        if (below(2)) json_replace(j, s0, e - s0, "");
        else {
            char tmp[512];
            size_t l = e - s0;
            if (l >= sizeof tmp) return;
            memcpy(tmp, j + s0, l); tmp[l] = 0;
            json_replace(j, e, 0, tmp);
        }
        break;
    }
    case 6: {   /* raw bytes */
        int k = 1 + (int)below(4);
        while (k--) j[below((uint32_t)n)] = (char)(below(4) ? "{}[],:\"0-.e \\"[below(13)] : (char)below(256));
        if (strlen(j) == 0) j[0] = ' ';
        break;
    }
    default: {   /* a truncation or a span deleted */
        size_t a = below((uint32_t)n), b = a + below(16);
        if (b > n) b = n;
        if (below(4) == 0) j[a] = 0; else json_replace(j, a, b - a, "");
        break;
    }
    }
}

/* ---- BIN mutations ---- */
static void mutate_bin(uint8_t *b, size_t n) {
    if (!n) return;
    int k = 1 + (int)below(3);
    while (k--) {
        size_t at = below((uint32_t)n) & ~(size_t)3;
        if (at + 4 > n) continue;
        switch (below(6)) {
        case 0: b[below((uint32_t)n)] ^= (uint8_t)(1u << below(8)); break;
        case 1: { float f = below(2) ? NAN : (below(2) ? INFINITY : -INFINITY); memcpy(b + at, &f, 4); break; }
        case 2: { float f = below(2) ? frand(-2e6f, 2e6f) : frand(-2, 2); memcpy(b + at, &f, 4); break; }
        case 3: { static const uint32_t E[] = { 0, 1, 2, 3, 4, 31, 32, 255, 65535, 65536, 0x7fffffff, 0xffffffff };
                  uint32_t v = E[below(12)]; memcpy(b + at, &v, 4); break; }
        case 4: { uint16_t v = (uint16_t)(below(2) ? below(8) : 0xffff); memcpy(b + at + 2 * below(2), &v, 2); break; }
        default: b[at + below(4)] = (uint8_t)below(256); break;
        }
    }
}

/* ---- container mutations (on the built GLB) ---- */
static size_t mutate_container(uint8_t *g, size_t n, size_t cap) {
    switch (below(6)) {
    case 0: return n > 1 ? below((uint32_t)n) : n;                                 /* truncated */
    case 1:
        if (n + 4 <= cap) { memset(g + n, below(2) ? 0 : ' ', 4); n += 4; le32(g + 8, (uint32_t)n); }
        return n;
    case 2: le32(g + 12, (uint32_t)below(2) ? (uint32_t)rnd() : (uint32_t)(rnd() % (n + 8))); return n;
    case 3: {
        size_t jl = (size_t)g[12] | (size_t)g[13] << 8 | (size_t)g[14] << 16 | (size_t)g[15] << 24;
        if (20 + jl + 8 <= n) le32(g + 20 + jl, below(2) ? (uint32_t)rnd() : (uint32_t)below((uint32_t)n));
        return n;
    }
    case 4: g[below(20)] ^= (uint8_t)(1u << below(8)); return n;
    default: for (int k = 0; k < 4; k++) g[below((uint32_t)n)] = (uint8_t)rnd(); return n;
    }
}

/* ---- every promise of gltf.h, on an accepted model ---- */
static int fin(float f) { return isfinite(f) && fabsf(f) <= GLTF_VALUE_MAX * 1.0001f; }

static void check_model(const GltfModel *m) {
    int ok = m->nnodes >= 1 && m->nnodes <= GLTF_NODES_MAX && m->nodes && m->order;
    CHECK(ok, "nodes present");
    if (!ok) return;
    static int seen[GLTF_NODES_MAX], at[GLTF_NODES_MAX];
    memset(seen, 0, sizeof seen);
    int order_ok = 1;
    for (int i = 0; i < m->nnodes; i++) {
        int o = m->order[i];
        if (o < 0 || o >= m->nnodes || seen[o]) { order_ok = 0; break; }
        seen[o] = 1; at[o] = i;
    }
    CHECK(order_ok, "order is a permutation");
    for (int i = 0; order_ok && i < m->nnodes; i++) {
        const GltfNode *nd = &m->nodes[i];
        CHECK(nd->parent >= -1 && nd->parent < m->nnodes && nd->parent != i, "parent in range");
        if (nd->parent >= 0) CHECK(at[nd->parent] < at[i], "parent before child");
        float ql = nd->r[0] * nd->r[0] + nd->r[1] * nd->r[1] + nd->r[2] * nd->r[2] + nd->r[3] * nd->r[3];
        CHECK(fabsf(ql - 1) < 1e-3f, "rest rotation unit");
        int f = 1;
        for (int k = 0; k < 3; k++) f &= fin(nd->t[k]) && fin(nd->s[k]);
        CHECK(f, "rest pose finite");
        CHECK(memchr(nd->name, 0, GLTF_NAME_MAX) != NULL, "node name terminated");
    }
    CHECK(m->nprims >= 1 && m->nprims <= GLTF_PRIMS_MAX, "primitive count");
    int vt = 0, tt = 0;
    for (int pi = 0; pi < m->nprims; pi++) {
        const GltfPrim *p = &m->prims[pi];
        CHECK(p->nverts >= 1 && p->nverts <= GLTF_VERTS_MAX && p->nidx >= 3 && p->nidx % 3 == 0 && p->nidx <= GLTF_INDICES_MAX, "primitive sizes");
        CHECK(p->pos && p->nrm && p->idx, "primitive arrays");
        CHECK(p->material >= -1 && p->material < m->nmats, "material in range");
        CHECK(p->node >= 0 && p->node < m->nnodes, "primitive node in range");
        vt += p->nverts; tt += p->nidx / 3;
        int ib = 1;
        for (int i = 0; i < p->nidx; i++) ib &= p->idx[i] < p->nverts;
        CHECK(ib, "indices below the vertex count");
        int f = 1;
        for (int i = 0; i < 3 * p->nverts; i++) f &= fin(p->pos[i]) && isfinite(p->nrm[i]);
        if (p->uv) for (int i = 0; i < 2 * p->nverts; i++) f &= fin(p->uv[i]);
        if (p->col) for (int i = 0; i < 4 * p->nverts; i++) f &= p->col[i] >= 0 && p->col[i] <= 1;
        CHECK(f, "vertex data finite");
        if (p->skinned) {
            CHECK(m->has_skin && p->jnt && p->wgt, "skinned arrays");
            if (!(p->jnt && p->wgt)) continue;
            int sk = 1;
            for (int i = 0; i < p->nverts; i++) {
                float s = 0;
                for (int k = 0; k < 4; k++) { sk &= p->jnt[4 * i + k] < m->skin.njoints && p->wgt[4 * i + k] >= 0; s += p->wgt[4 * i + k]; }
                sk &= fabsf(s - 1) < 1e-3f;
            }
            CHECK(sk, "joints below the skin, weights normalised");
        } else CHECK(!p->jnt && !p->wgt, "unskinned has no joints");
    }
    CHECK(vt == m->nverts_total && vt <= GLTF_VERTS_TOTAL && tt == m->ntris_total && 3 * tt <= GLTF_INDICES_TOTAL, "totals");
    for (int i = 0; i < m->nmats; i++) {
        const GltfMaterial *mt = &m->mats[i];
        CHECK(mt->image >= -1 && mt->image < m->nimages && mt->alpha >= 0 && mt->alpha <= 2, "material fields");
        int f = 1;
        for (int k = 0; k < 4; k++) f &= mt->color[k] >= 0 && mt->color[k] <= 1;
        for (int k = 0; k < 3; k++) f &= mt->emissive[k] >= 0 && mt->emissive[k] <= 1;
        CHECK(f && mt->cutoff >= 0 && mt->cutoff <= 1, "material colours in range");
    }
    size_t pixels = 0;
    for (int i = 0; i < m->nimages; i++) {
        const GltfImage *im = &m->images[i];
        CHECK(im->rgba && im->w >= 1 && im->h >= 1 && im->w <= GLTF_IMAGE_MAX && im->h <= GLTF_IMAGE_MAX, "image size");
        if (im->rgba) { volatile uint8_t last = im->rgba[(size_t)im->w * im->h * 4 - 1]; (void)last; }
        pixels += (size_t)im->w * (size_t)im->h;
    }
    CHECK(pixels <= GLTF_IMAGE_PIXELS, "image pixels total");
    if (m->has_skin) {
        int sk = m->skin.njoints >= 1 && m->skin.njoints <= GLTF_JOINTS_MAX;
        for (int j = 0; sk && j < m->skin.njoints; j++) {
            sk &= m->skin.joints[j] >= 0 && m->skin.joints[j] < m->nnodes;
            for (int k = 0; k < j; k++) sk &= m->skin.joints[k] != m->skin.joints[j];
            for (int k = 0; k < 16; k++) sk &= fin(m->skin.ibm[j][k]);
        }
        CHECK(sk, "skin joints");
    }
    CHECK(m->nanims >= 0 && m->nanims <= GLTF_ANIMS_MAX, "animation count");
    for (int a = 0; a < m->nanims; a++) {
        const GltfAnim *an = &m->anims[a];
        CHECK(an->nch >= 0 && an->nch <= GLTF_CHANNELS_MAX && an->duration >= 0 && an->duration <= GLTF_TIME_MAX, "animation fields");
        for (int c = 0; c < an->nch; c++) {
            const GltfChannel *ch = &an->ch[c];
            int ok2 = ch->node >= 0 && ch->node < m->nnodes && ch->path >= 0 && ch->path <= 2 && ch->nkeys >= 1 && ch->time && ch->val;
            CHECK(ok2, "channel fields");
            if (!ok2) continue;
            int t = 1, nc = ch->path == GLTF_PATH_R ? 4 : 3;
            for (int k = 0; k < ch->nkeys; k++) {
                t &= ch->time[k] >= 0 && ch->time[k] <= GLTF_TIME_MAX && (!k || ch->time[k] >= ch->time[k - 1]);
                for (int i = 0; i < nc; i++) t &= fin(ch->val[k * nc + i]);
                if (nc == 4) {
                    const float *q = ch->val + 4 * k;
                    t &= fabsf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3] - 1) < 1e-3f;
                }
            }
            CHECK(t, "keys in order, values finite, quaternions unit");
        }
    }
    for (int k = 0; k < 3; k++) CHECK(isfinite(m->bmin[k]) && isfinite(m->bmax[k]) && m->bmin[k] <= m->bmax[k], "bounds");
    /* posing never reads or writes out of bounds (ASan watches); the arrays are sized exactly */
    float (*trs)[10] = malloc((size_t)m->nnodes * sizeof *trs);
    float (*world)[16] = malloc((size_t)m->nnodes * sizeof *world);
    float (*pal)[12] = malloc(GLTF_JOINTS_MAX * sizeof *pal);
    if (!trs || !world || !pal) { free(trs); free(world); free(pal); return; }
    for (int r = 0; r < 3; r++) {
        int a = (int)below((uint32_t)m->nanims + 2) - 1;
        float t = r == 2 ? frand(-1e4f, 1e4f) : frand(-1, 5);
        if (below(3)) gltf_sample(m, a, t, trs);
        else gltf_sample_blend(m, a, t, (int)below((uint32_t)m->nanims + 1), frand(0, 3), frand(-0.5f, 1.5f), trs);
        gltf_world(m, (const float (*)[10])trs, world);
        int nj = gltf_palette(m, (const float (*)[16])world, pal);
        CHECK(nj == (m->has_skin ? m->skin.njoints : 0), "palette size");
    }
    gltf_find_anim(m, "Swimming");
    free(trs); free(world); free(pal);
}

/* a real GLB split back into a seed (JSON text + BIN); 0 if it does not fit a seed */
static int seed_from_glb(Seed *s, const uint8_t *g, size_t n) {
    memset(s, 0, sizeof *s);
    if (n < 28) return 0;
    size_t jl = (size_t)g[12] | (size_t)g[13] << 8 | (size_t)g[14] << 16 | (size_t)g[15] << 24;
    if (jl >= SEED_JSON_CAP || 20 + jl + 8 > n) return 0;
    memcpy(s->json, g + 20, jl);
    while (jl && s->json[jl - 1] == ' ') jl--;
    s->json[jl] = 0;
    const uint8_t *b = g + 20 + ((jl + 3) & ~(size_t)3);
    size_t bl = (size_t)b[0] | (size_t)b[1] << 8 | (size_t)b[2] << 16 | (size_t)b[3] << 24;
    if (bl > SEED_BIN_CAP || (size_t)(b + 8 - g) + bl > n) return 0;
    memcpy(s->bin, b + 8, bl);
    s->binlen = bl;
    return 1;
}

static void add_dir(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) { printf("gltf-fuzz: no %s, hand-made seeds only\n", dir); return; }
    struct dirent *e;
    static uint8_t buf[GLTF_FILE_MAX];
    int added = 0;
    while ((e = readdir(d)) && ncorpus < CORPUS_MAX - 8) {
        size_t l = strlen(e->d_name);
        if (l < 5 || strcmp(e->d_name + l - 4, ".glb")) continue;
        char path[4096];
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        size_t n = fread(buf, 1, sizeof buf, f);
        fclose(f);
        Seed *s = malloc(sizeof *s);
        if (s && seed_from_glb(s, buf, n)) { corpus[ncorpus++] = s; added++; } else free(s);
    }
    closedir(d);
    printf("gltf-fuzz: %d real seeds from %s\n", added, dir);
}

int main(int argc, char **argv) {
    long iters = argc > 1 ? atol(argv[1]) : 20000;
    if (argc > 2) rs = strtoull(argv[2], NULL, 0) | 1;
    for (int i = 0; i < NSEEDS; i++) {
        corpus[ncorpus] = malloc(sizeof(Seed));
        seed_make(corpus[ncorpus++], i);
    }
    if (argc > 3) add_dir(argv[3]);
    int nbase = ncorpus;
    long accepted = 0, refused = 0;
    char err[160];
    for (long it = 0; it < iters; it++) {
        const Seed *base = corpus[below(4) ? below((uint32_t)ncorpus) : below((uint32_t)nbase)];
        strcpy(work.json, base->json);                       /* only what is used: a seed is ~420 KB */
        memcpy(work.bin, base->bin, base->binlen);
        work.binlen = base->binlen;
        int what = (int)below(10);
        int rounds = 1 + (int)below(3);
        if (what < 5) while (rounds--) mutate_json(work.json);
        else if (what < 8) while (rounds--) mutate_bin(work.bin, work.binlen);
        else if (what < 9) { mutate_json(work.json); mutate_bin(work.bin, work.binlen); }
        size_t n = glb_wrap(glb, sizeof glb, work.json, strlen(work.json), work.bin, work.binlen, work.binlen > 0 || below(8) == 0);
        if (!n) continue;
        if (what == 9 || below(16) == 0) n = mutate_container(glb, n, sizeof glb);
        /* the parser must not depend on the buffer being larger than len: copy into an exact allocation */
        uint8_t *exact = malloc(n ? n : 1);
        if (!exact) return 2;
        memcpy(exact, glb, n);
        GltfModel m;
        err[0] = 'x'; err[1] = 0;
        int rc = gltf_parse_glb(exact, n, &m, err, sizeof err);
        if (rc == 0) {
            accepted++;
            check_model(&m);
            /* grow the corpus with accepted mutants that came from JSON or BIN edits */
            if (what < 9 && n == seed_glb(&work, glb, sizeof glb)) {
                int slot = ncorpus < CORPUS_MAX ? ncorpus++ : nbase + (int)below((uint32_t)(CORPUS_MAX - nbase));
                if (!corpus[slot]) corpus[slot] = malloc(sizeof(Seed));
                if (corpus[slot]) {
                    strcpy(corpus[slot]->json, work.json);
                    memcpy(corpus[slot]->bin, work.bin, work.binlen);
                    corpus[slot]->binlen = work.binlen;
                }
            }
        } else {
            refused++;
            CHECK(rc == -1 && err[0] && strcmp(err, "x"), "a refusal has a reason");
        }
        gltf_free(&m);
        CHECK(m.nodes == NULL && m.prims == NULL && m.nnodes == 0, "gltf_free zeroes the model");
        free(exact);
        if (iters >= 1000000 && it % 1000000 == 0 && it) {
            printf("  %ld rounds: %ld accepted, %ld refused, corpus %d\n", it, accepted, refused, ncorpus);
            fflush(stdout);
        }
    }
    /* the error buffer: tiny, NULL and zero sizes are safe */
    {
        Seed *s = corpus[0];
        size_t n = seed_glb(s, glb, sizeof glb);
        GltfModel m; char e1[1];
        glb[0] ^= 1;
        CHECK(gltf_parse_glb(glb, n, &m, e1, sizeof e1) == -1 && e1[0] == 0, "1-byte error buffer");
        gltf_free(&m);
        CHECK(gltf_parse_glb(glb, n, &m, NULL, 0) == -1, "no error buffer");
        gltf_free(&m);
    }
    for (int i = 0; i < CORPUS_MAX; i++) free(corpus[i]);
    printf("gltf-fuzz: %ld rounds, %ld accepted, %ld refused; %d checks passed, %d failed\n", iters, accepted, refused, pass, fail);
    return fail ? 1 : 0;
}
