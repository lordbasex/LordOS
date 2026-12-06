/* modelblob.h — the compact model lord-model hands lord-server (docs/CUBE.md "Community models"; AGENTS.md
 * "lord-model").
 *
 * A community theme's 3D models (fish, decor) are never parsed in lord-server. lord-model (cube/lordmodel.c) parses
 * the .glb with LordOS's own reader (cube/gltf.c) inside the helpers' sandbox and writes this blob to a pipe; lord-server
 * decodes it with modelblob_decode, which trusts nothing in it: every count is checked against the caps below before
 * anything is allocated, every length against the bytes that are there, every index against its array, every float
 * for finiteness and range, the node tree for cycles and depth, quaternions and normals for length, weights for sum.
 * The parent-first order, the animations' durations and the rest-pose bounds are computed again here, never read.
 * What comes out is a GltfModel with exactly the invariants gltf.h promises, so the aquarium draws it as it draws a
 * signed model.
 *
 * Layout: little-endian, every field 4 bytes (u32, i32 or IEEE-754 f32) except names (MODELBLOB_NAME bytes, NUL
 * padded) and the u8 runs (pixels, joint indices), which are padded to 4 bytes with zeros; u16 indices likewise.
 *   header   magic "LMB1", version 1, total length, nnodes, nprims, nmats, nimages, has_skin, njoints, nanims
 *   nodes    nnodes × { name, parent, mesh, t[3], r[4], s[3] }
 *   mats     nmats × { color[4], emissive[3], image, alpha, cutoff, double_sided, name }
 *   images   nimages × { w, h, w*h*4 RGBA bytes, rows top first }
 *   skin     when has_skin: joints[njoints], then ibm[njoints][16]
 *   prims    nprims × { nverts, nidx, material, node, flags (1 uv, 2 col, 4 skinned), pos[3n], nrm[3n], uv[2n]?, col[4n]?,
 *            jnt[4n] u8?, wgt[4n]?, idx[nidx] u16 }
 *   anims    nanims × { name, nch, nch × { node, path, step, nkeys, time[nkeys], val[nkeys × (path R ? 4 : 3)] } }
 * Nothing may follow the last section. An answer that is not a model: magic "LMBX", then a length and at most
 * MODELBLOB_WHY_MAX printable ASCII bytes saying why (logged after modelblob_why cleans it). */
#ifndef LORD_CUBE_MODELBLOB_H
#define LORD_CUBE_MODELBLOB_H

#include "gltf.h"

#include <stddef.h>
#include <stdint.h>

#define MODELBLOB_MAGIC        0x31424D4Cu   /* "LMB1" */
#define MODELBLOB_ERR_MAGIC    0x58424D4Cu   /* "LMBX" */
#define MODELBLOB_VERSION      1u
#define MODELBLOB_NAME         48            /* = GLTF_NAME_MAX */
#define MODELBLOB_WHY_MAX      120

/* Community models' caps: at most what gltf.h allows, and tighter where a community model has no reason for more. */
#define MODELBLOB_MAX          (16u << 20)   /* the whole blob */
#define MODELBLOB_NODES_MAX    GLTF_NODES_MAX
#define MODELBLOB_PRIMS_MAX    GLTF_PRIMS_MAX
#define MODELBLOB_MATS_MAX     GLTF_MATS_MAX
#define MODELBLOB_IMAGES_MAX   GLTF_IMAGES_MAX
#define MODELBLOB_IMAGE_SIDE   512           /* pixels a side: lord-model scales larger textures down */
#define MODELBLOB_JOINTS_MAX   GLTF_JOINTS_MAX
#define MODELBLOB_VERTS_MAX    GLTF_VERTS_MAX
#define MODELBLOB_VERTS_TOTAL  65536
#define MODELBLOB_INDICES_TOTAL (3 * 65536)
#define MODELBLOB_ANIMS_MAX    GLTF_ANIMS_MAX
#define MODELBLOB_CHANNELS_MAX GLTF_CHANNELS_MAX
#define MODELBLOB_KEYS_MAX     GLTF_KEYS_MAX
#define MODELBLOB_KEYS_TOTAL   65536

enum { MODELBLOB_UV = 1, MODELBLOB_COL = 2, MODELBLOB_SKIN = 4 };

/* lord-model: a parsed model (gltf_parse_glb's) that fits the caps above, with every image already at most
 * MODELBLOB_IMAGE_SIDE a side (modelblob_fit_images), into a new blob. 0 with *out (free it) and *len; -1 with err. */
int  modelblob_encode(const GltfModel *m, uint8_t **out, size_t *len, char *err, size_t errlen);
/* lord-model: scales every image larger than MODELBLOB_IMAGE_SIDE down (box filter, aspect kept). 0, or -1 (memory). */
int  modelblob_fit_images(GltfModel *m);
/* lord-model: the error answer for why (cleaned to printable ASCII, cut at MODELBLOB_WHY_MAX) into buf; its length. */
size_t modelblob_error(const char *why, uint8_t *buf, size_t cap);

/* lord-server: the blob (len bytes, untrusted) into out. 0 on success; -1 with err ("what: why"). out is zeroed first
 * and must be released with gltf_free in both cases; nothing in out points into buf. An "LMBX" answer is -1 with
 * err "lord-model: <its cleaned reason>". */
int  modelblob_decode(const uint8_t *buf, size_t len, GltfModel *out, char *err, size_t errlen);

#endif
