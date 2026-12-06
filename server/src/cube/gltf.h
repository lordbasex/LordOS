/* gltf.h — LordOS's own minimal glTF 2.0 reader, binary form (.glb) only (docs/CUBE.md, "Aquarium").
 *
 * It reads the Cube aquarium's fish: Quaternius's "Animated Cute Fish Pack" (CC0), converted offline to GLB (the
 * converter is never shipped) and listed with its SHA-256 in the signed code manifest. lord-server hands this parser
 * only bytes that codesig_load returned, so they are bytes the LordOS release key signed. The parser is strict
 * anyway, as if they were hostile (tests/gltf_test.c, tests/gltf_fuzz.c under ASan and UBSan):
 *
 *   - GLB container only: magic, version 2, exact length, a JSON chunk then at most one BIN chunk and nothing after
 *     it. One buffer, which is the BIN chunk: no URIs of any kind (no files, no data: URIs, no network), no sparse
 *     accessors, no required extensions.
 *   - Every index is checked against its array, every accessor's span against its buffer view and every view against
 *     the buffer, in 64-bit arithmetic that cannot wrap. Every number used as an index or a count must be an exact
 *     integer in range. Floats must be finite and within ±GLTF_VALUE_MAX. Vertex indices must be below the
 *     primitive's vertex count, joint indices below the skin's joint count. The node tree must be a forest (one
 *     parent each, no cycles) at most GLTF_DEPTH_MAX deep.
 *   - Sizes are capped (below): file, JSON, nodes, meshes, primitives, vertices, indices, joints, animations, keys,
 *     images and their decoded pixels. Caps hold totals too, so one accessor used by many primitives or channels
 *     cannot multiply the memory it costs.
 *   - Images: PNG only, from a buffer view, at most GLTF_IMAGE_MAX pixels a side, decoded by the stb_image that
 *     lord-server already links (src/ui/stb.c) and already uses for theme images.
 *   - What it reads: triangle meshes (POSITION, NORMAL, TEXCOORD_0, COLOR_0, JOINTS_0, WEIGHTS_0; indices u8, u16 or
 *     u32, stored as u16), one skin of at most GLTF_JOINTS_MAX joints (a GLES2 vertex shader's uniform budget), the
 *     node tree as translation/rotation/scale (an identity "matrix" is accepted, any other is refused), materials'
 *     base colour factor and texture, emissive factor, alpha mode and double-sidedness, and animation channels on
 *     translation, rotation and scale with LINEAR or STEP interpolation (CUBICSPLINE keeps the key values and is
 *     played linearly; "weights" channels are skipped). Everything else (cameras, lights, morph targets,
 *     metallic/roughness, scenes) is ignored.
 *
 * Pure C, no GL, no I/O: the renderer (the aquarium) uploads what this returns. Not thread-safe per model; separate
 * models may be parsed on separate threads. */
#ifndef LORD_CUBE_GLTF_H
#define LORD_CUBE_GLTF_H

#include <stddef.h>
#include <stdint.h>

#define GLTF_FILE_MAX        (8u << 20)   /* one .glb */
#define GLTF_JSON_MAX        (512u << 10)
#define GLTF_NODES_MAX       256
#define GLTF_DEPTH_MAX       32           /* a root is depth 1 */
#define GLTF_MESHES_MAX      256
#define GLTF_PRIMS_MAX       64           /* primitives, after instancing meshes on their nodes */
#define GLTF_MATS_MAX        64
#define GLTF_IMAGES_MAX      4
#define GLTF_IMAGE_MAX       2048         /* pixels a side */
#define GLTF_IMAGE_PIXELS    (4u << 20)   /* all images together: 16 MB of RGBA at most */
#define GLTF_VERTS_MAX       65535        /* per primitive: GLES2 indices are 16-bit */
#define GLTF_VERTS_TOTAL     262144
#define GLTF_INDICES_MAX     (3 * 65535)  /* per primitive */
#define GLTF_INDICES_TOTAL   (3 * 262144)
#define GLTF_JOINTS_MAX      32           /* 3 vec4 uniforms each: 96 of GLES2's guaranteed 128 */
#define GLTF_ANIMS_MAX       16
#define GLTF_CHANNELS_MAX    256          /* per animation */
#define GLTF_KEYS_MAX        4096         /* per channel */
#define GLTF_KEYS_TOTAL      (1 << 17)
#define GLTF_ACCESSORS_MAX   2048
#define GLTF_VIEWS_MAX       2048
#define GLTF_TIME_MAX        3600.0f      /* seconds: the last key of any animation */
#define GLTF_VALUE_MAX       1e6f         /* every float read: positions, offsets, scales, matrices, UVs */
#define GLTF_NAME_MAX        48           /* bytes with the NUL; printable ASCII, anything else becomes '_' */

typedef struct {
    int nverts, nidx;
    float *pos;          /* 3 per vertex */
    float *nrm;          /* 3 per vertex, unit length (computed from the triangles when the file has none) */
    float *uv;           /* 2 per vertex, or NULL */
    float *col;          /* 4 per vertex (RGBA in 0..1, as stored: glTF says linear), or NULL */
    uint8_t *jnt;        /* 4 per vertex: indices into skin.joints (always < skin.njoints), or NULL */
    float *wgt;          /* 4 per vertex, each >= 0, summing to 1, or NULL (both set exactly when skinned) */
    uint16_t *idx;       /* nidx, a multiple of 3, each < nverts */
    int material;        /* index into mats, -1: plain white */
    int node;            /* the node that draws it: its world matrix places it when not skinned */
    int skinned;         /* 1: drawn with the skin's joint palette only (glTF ignores the node's own transform) */
} GltfPrim;

enum { GLTF_ALPHA_OPAQUE = 0, GLTF_ALPHA_MASK = 1, GLTF_ALPHA_BLEND = 2 };

typedef struct {
    float color[4];      /* base colour factor, RGBA in 0..1 */
    float emissive[3];   /* emissive factor, 0..1 each (the anglerfish's lure) */
    int image;           /* base colour texture's image (index into images), -1 without */
    int alpha;           /* GLTF_ALPHA_* */
    float cutoff;        /* GLTF_ALPHA_MASK's threshold, 0..1 (0.5 by default) */
    int double_sided;    /* 1: draw both faces (fins) */
    char name[GLTF_NAME_MAX];
} GltfMaterial;

typedef struct { int w, h; uint8_t *rgba; } GltfImage;   /* w*h*4 bytes, rows top first */

typedef struct {
    char name[GLTF_NAME_MAX];
    int parent;          /* -1 for a root */
    int mesh;            /* -1 without */
    float t[3], r[4], s[3];   /* rest pose; r is a unit quaternion x, y, z, w */
} GltfNode;

typedef struct {
    int njoints;
    int joints[GLTF_JOINTS_MAX];      /* node indices, distinct */
    float ibm[GLTF_JOINTS_MAX][16];   /* inverse bind matrices, column-major */
} GltfSkin;

enum { GLTF_PATH_T = 0, GLTF_PATH_R = 1, GLTF_PATH_S = 2 };

typedef struct {
    int node, path, step;   /* step: 1 for STEP interpolation */
    int nkeys;              /* >= 1 */
    float *time;            /* nkeys, non-decreasing, in 0..GLTF_TIME_MAX */
    float *val;             /* nkeys × 3 (T, S) or × 4 (R, unit quaternions) */
} GltfChannel;

typedef struct {
    char name[GLTF_NAME_MAX];
    float duration;         /* the last key's time */
    int nch;
    GltfChannel *ch;
} GltfAnim;

typedef struct {
    int nnodes;   GltfNode *nodes;
    int *order;               /* nnodes: every parent before its children */
    int nprims;   GltfPrim *prims;
    int nmats;    GltfMaterial *mats;
    int nimages;  GltfImage *images;
    int has_skin; GltfSkin skin;
    int nanims;   GltfAnim *anims;
    float bmin[3], bmax[3];   /* bounds of the rest pose, model space */
    int nverts_total, ntris_total;
} GltfModel;

/* Parses a .glb held in memory (the bytes codesig_load returned). 0 on success; -1 with err filled ("what: why").
 * out is zeroed first and must be released with gltf_free in both cases. Nothing in out points into buf. */
int  gltf_parse_glb(const uint8_t *buf, size_t len, GltfModel *out, char *err, size_t errlen);
void gltf_free(GltfModel *m);

/* The animation named name (exact), else the first whose name contains it, else -1. */
int  gltf_find_anim(const GltfModel *m, const char *name);

/* Pose: 10 floats per node (t[3], r[4], s[3]); trs holds m->nnodes entries. gltf_sample starts from the rest pose
 * and applies animation anim at time t (wrapped to its duration; anim < 0 or t not finite: rest pose / time 0). */
void gltf_sample(const GltfModel *m, int anim, float t, float (*trs)[10]);
/* Two animations blended: weight w (clamped to 0..1) of b over a (0 → a alone). */
void gltf_sample_blend(const GltfModel *m, int a, float ta, int b, float tb, float w, float (*trs)[10]);
/* World matrices (column-major) of every node for a pose; world holds m->nnodes entries. */
void gltf_world(const GltfModel *m, const float (*trs)[10], float (*world)[16]);
/* The skin's joint palette for a pose, as 3 rows of a 3×4 matrix each (12 floats per joint): what a GLES2 vertex
 * shader multiplies a vec4(position, 1) with. pal holds GLTF_JOINTS_MAX entries. Returns the joint count (0 without
 * a skin). Poses are plain float math: a valid file can still animate to extreme values, never to a memory error. */
int  gltf_palette(const GltfModel *m, const float (*world)[16], float (*pal)[12]);

#endif
