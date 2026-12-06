/* aquasim.h — the Cube aquarium's fish physics (docs/CUBE.md, "Aquarium"). Pure C, no GL, deterministic.
 *
 * Our own model, not a port of anything: each fish is a point with a velocity that steers like a boid
 * (separation from every fish, alignment and cohesion only with its own species' school), wanders on smooth
 * per-fish noise, keeps a margin from the prism's walls (looking ahead along its velocity and turning along the
 * wall rather than bouncing), from the sand, the rocks and the water surface, holds its species' depth band,
 * and swims to food. The renderer reads back the orientation (heading, pitch, bank into turns) and the
 * animation state (swim clip time advanced by speed, the fast/normal blend, the bite).
 *
 * Units are the engine's (api.md): the prism's axis is +Y, the faces at distance `apothem` (1.0) from it, face i's
 * outward normal at angle i·2π/n around +Y (face 0 at +Z), y in [-half_h, half_h]. A card (n = 2) is a slab
 * |z| ≤ apothem, |x| ≤ card_half_w. */
#ifndef LORD_CUBE_AQUASIM_H
#define LORD_CUBE_AQUASIM_H

#include <stdint.h>

#define AQ_FISH_MAX     60
#define AQ_FOOD_MAX     24
#define AQ_BUBBLES_MAX  160
#define AQ_ROCKS_MAX    12
#define AQ_SPECIES_MAX  48

typedef struct {
    float len;          /* body length, tank units */
    float cruise;       /* cruising speed, tank units / s */
    float school;       /* 0 = loner … 1 = tight school */
    float depth;        /* preferred height in the tank, -1 floor … 1 surface */
    float band;         /* how far from that height it roams, 0..2 */
    float agility;      /* turn rate scale (0.5 slow, big fish; 1.5 darting) */
    int   bottom;       /* 1: rests near the sand (flatfish, catfish) */
} AqSpecies;

typedef struct {
    float p[3], v[3];
    float heading;      /* yaw of the body around +Y: the body's +X axis points at (cos h, 0, -sin h) */
    float pitch, bank;  /* radians, smoothed */
    float speed;        /* |v| */
    float anim_t;       /* swim clip time (s), advanced by speed */
    float fast;         /* 0..1: blend from the normal swim clip to the fast one */
    float bite;         /* > 0 while the bite (Attack) plays, counts down */
    float burst;        /* > 0 while darting after food or a scare */
    float phase;        /* per-fish noise phase */
    float scale;        /* individual size factor, 0.85..1.15 */
    int   species;
    int   alive;
} AqFish;

typedef struct { float p[3]; float vy, spin, life; int alive; } AqFood;
typedef struct { float p[3]; float r, speed, wob; } AqBubble;
typedef struct { float x, z, r, h; } AqRock;      /* a rock as an obstacle: centre on the floor, radius, height */

typedef struct {
    int   nsides;
    float apothem, half_h;
    float card_half_w;  /* n = 2 only */
} AqTank;

typedef struct {
    AqTank tank;
    const AqSpecies *sp; int nsp;
    int nfish; AqFish fish[AQ_FISH_MAX];
    AqFood food[AQ_FOOD_MAX];
    int nbub; AqBubble bub[AQ_BUBBLES_MAX];
    float aerator[3];
    int nrocks; AqRock rocks[AQ_ROCKS_MAX];
    double t;
    uint32_t rng;
    int eaten;          /* food eaten since init (tests, stats) */
} AqSim;

/* The tank's inside as a signed distance: > 0 inside, the distance to the nearest wall in the XZ plane; n_out gets
 * that wall's outward normal. */
float aq_wall_dist(const AqTank *t, float x, float z, float n_out[2]);
/* A point inside the tank's floor polygon, shrunk by margin, from two uniform numbers in [0, 1). */
void  aq_tank_point(const AqTank *t, float u, float v, float margin, float *x, float *z);

/* Fills the population: nfish fish over the species list (schools of the schooling species, single loners),
 * deterministic for a seed. */
void aq_sim_init(AqSim *s, const AqTank *tank, const AqSpecies *sp, int nsp, const int *pick, int npick, int nfish, uint32_t seed);
/* The tank changed (number of faces): fish outside are moved in, the aerator and rocks are kept inside. */
void aq_sim_set_tank(AqSim *s, const AqTank *tank);
void aq_sim_set_rocks(AqSim *s, const AqRock *r, int n);
void aq_sim_set_bubbles(AqSim *s, int n);
/* One step; dt is clamped to [0, 0.05] and split into sub-steps of at most 1/60 s. */
void aq_sim_step(AqSim *s, float dt);
/* Drops a pinch of food at (x, z) under the surface (clamped inside). Returns how many pieces fell. */
int  aq_sim_feed(AqSim *s, float x, float z, int n);
/* Startles fish near (x, y, z) (a tap on the glass): they dart away. */
void aq_sim_scare(AqSim *s, const float p[3], float radius);

#endif
