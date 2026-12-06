/* aquagen.h — the Cube aquarium's procedural geometry (docs/CUBE.md, "Aquarium"): the sand floor fitted to the
 * prism's polygon, low-poly rocks, swaying seagrass and kelp, coral, the aerator stone, and a stand-in fish used
 * while a fish model is missing. Pure C, deterministic for a seed, every buffer bounded (16-bit indices). */
#ifndef LORD_CUBE_AQUAGEN_H
#define LORD_CUBE_AQUAGEN_H

#include <stdint.h>

#include "aquasim.h"

#define AQ_MESH_VERTS_MAX 65535
#define AQ_MESH_IDX_MAX   (3 * 65535)

/* static scene vertex: 32 bytes */
typedef struct {
    float p[3];
    float n[3];
    uint8_t c[4];       /* sRGB colour, alpha = how much caustic light it catches (255 = full) */
    float sway;         /* 0 = rigid … 1 = the tip of a blade (moved by the water in the vertex shader) */
} AqVtx;

/* skinned fish vertex: 36 bytes */
typedef struct {
    float p[3];
    float n[3];
    uint8_t c[4];       /* sRGB colour */
    uint8_t j[4];       /* joint indices */
    uint8_t w[4];       /* weights, sum 255 */
} AqFishVtx;

typedef struct {
    AqVtx *v; int nv, capv;
    uint16_t *i; int ni, capi;
    int full;           /* 1 once something did not fit (the rest was dropped) */
} AqMesh;

typedef struct {
    AqFishVtx *v; int nv;
    uint16_t *i; int ni;
    int njoints;
    float joint_x[4];   /* stand-in: each joint's pivot along +X */
} AqFishMesh;

void aq_mesh_init(AqMesh *m);
void aq_mesh_free(AqMesh *m);
/* reserves room for nv vertices and ni indices; returns the first vertex index or -1 (m->full set) */
int  aq_mesh_reserve(AqMesh *m, int nv, int ni);

typedef struct {
    int floor_rings, floor_sectors_per_face;   /* sand resolution */
    int rocks, plants, corals;                 /* how many of each */
} AqGenLevel;

/* The levels for CUBE_SQ_LOW/MEDIUM/HIGH. */
extern const AqGenLevel aq_gen_levels[3];

/* Sand floor at y = -half_h (+ dunes up to AQ_DUNE_H). */
#define AQ_DUNE_H 0.03f
void  aq_gen_floor(AqMesh *m, const AqTank *t, const AqGenLevel *lv, uint32_t seed);
float aq_floor_height(const AqTank *t, float x, float z);   /* the sand's y at (x, z) */
/* Rocks (also returned as obstacles for the fish), plants, coral and the aerator stone. Returns the rock count. */
int   aq_gen_decor(AqMesh *m, const AqTank *t, const AqGenLevel *lv, uint32_t seed, const float aerator[3],
                   AqRock *rocks, int maxrocks);
/* A stand-in fish: body along +X from -0.5 to 0.5 (unit length), 3 joints, coloured from a hue. Free with
 * aq_fishmesh_free. 0 ok. */
int   aq_gen_fish(AqFishMesh *f, float hue, int stripes);
void  aq_fishmesh_free(AqFishMesh *f);

#endif
