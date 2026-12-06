/* aquarium.h — the Cube's interior scene (docs/CUBE.md, "Aquarium"; the hook is cube/scene.h, api.md §1).
 *
 * A reef tank inside the prism: Quaternius's "Animated Cute Fish Pack" (CC0) fish, skinned on the GPU (GLES2: the
 * joint palette in uniforms, at most AQUA_JOINTS_MAX joints) and moved by our own physics (aquasim.c); sand with
 * caustics, light rays, swaying plants, rocks, coral, bubbles from an aerator, the water surface; the pack's
 * lures and fishing rod resting on the sand, its toy boat floating on the surface, a small sunken pier at high
 * quality, its worm as the food. Three quality levels. Every shader is our own static GLSL.
 *
 * Models are read only through codesig_load (lordos-themes' signed manifest lists every themes/cube/assets/aquarium/<name>.glb), parsed by
 * our glTF reader (gltf.c). A missing or refused model is drawn as a procedural stand-in fish (aquagen.c), so the
 * scene never depends on the assets package being installed. */
#ifndef LORD_CUBE_AQUARIUM_H
#define LORD_CUBE_AQUARIUM_H

#include <stddef.h>

#include "cube/scene.h"

#define AQUA_JOINTS_MAX 32      /* 3 vec4 each: 96 of GLES2's guaranteed 128 vertex uniform vectors */
/* the Cube theme's own models, in the lordos-themes package (approved by the maintainer on 2026-12-06): listed with
 * their size and SHA-256 in code-manifest.d/lordos-themes.json (tools/code-manifest.mjs) */
#define AQUA_DIR "themes/cube/assets/aquarium"

/* Registers the scene with the engine (cube_scene_set). Nothing runs until the cube first opens. */
void aquarium_register(void);
const CubeScene *aquarium_scene(void);

/* Reads one model file; rel is AQUA_DIR "/<name>.glb". Returns a malloc'd buffer or NULL with why filled.
 * lord-server reads through codesig_load under codesig_root(); test builds (AQUA_NO_CODESIG) set their own. */
typedef char *(*AquaLoadFn)(const char *rel, size_t max, size_t *len, char *why, size_t whylen);
#ifdef AQUA_NO_CODESIG
void aquarium_set_loader(AquaLoadFn fn);        /* tests only: lord-server reads models through codesig_load alone */
#endif

/* Food: a pinch dropped where a ray (prism-local coordinates) meets the water surface, or at (x, z). For the engine:
 * a click on the top cap, or a key. Returns the pieces dropped. */
int  aquarium_feed_ray(const float origin[3], const float dir[3]);
int  aquarium_feed(float x, float z);
/* A tap on the glass at a prism-local point: nearby fish dart away. */
void aquarium_tap(const float p[3]);

/* Converts every model of the pack the way the scene does (no GL needed). 0 when all 35 fish and 17 props pass. */
int  aquarium_check_models(int *fish_ok, int *props_ok, int verbose);

/* Advances the fish without drawing (stills: let the schools form first). */
void aquarium_warm(float seconds);

typedef struct {
    int models_loaded, models_refused, standins;    /* fish species drawn from a model / refused / stand-ins */
    int props;                                      /* pack props placed */
    int fish, draws, tris;                          /* last frame */
    float sim_ms, pose_ms, cpu_ms;                  /* last frame: physics, the fish poses (animation sampling and joint
                                                     * palettes), and the whole draw call on the CPU side (with llvmpipe
                                                     * that includes its vertex shading) */
} AquaStats;
void aquarium_stats(AquaStats *s);

#endif
