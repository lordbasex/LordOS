/* physics.h — the cube's rotation (docs/CUBE.md). Pure, unit-tested by build/cube-test. */
#ifndef LORD_CUBE_PHYSICS_H
#define LORD_CUBE_PHYSICS_H

#include "prism.h"

/* The rotation: dragged by the person, then inertia and a critically damped spring to a face. Times in seconds. */
typedef struct {
    float yaw, vyaw;            /* radians, radians a second */
    float pitch, vpitch;
    float rest_pitch;           /* where pitch springs back to */
    float fill, fill_to;        /* zoom: how much of the width the front face fills */
    int   dragging;
    int   target;               /* the face it springs to (-1: none yet, coasting) */
    float target_yaw;
    float omega;                /* the spring's angular frequency (rad/s): ~14 normal, ~26 with reduced motion */
    float friction;             /* coasting's decay rate (1/s) */
} CubePhys;
#define CUBE_PITCH_MAX 0.61f    /* 35 degrees */
void cube_phys_init(CubePhys *ph, const CubePrism *p, int face, int s, int reduced);
/* the person's drag moved by (dyaw, dpitch) radians over dt seconds */
void cube_phys_drag(CubePhys *ph, float dyaw, float dpitch, float dt);
/* let go: it coasts and picks the face where the coast would end (the velocity's projection) */
void cube_phys_release(CubePhys *ph, const CubePrism *p, int s);
/* spring to that face (keys, digits, switch mode), the shortest way round */
void cube_phys_goto(CubePhys *ph, const CubePrism *p, int face, int s);
void cube_phys_step(CubePhys *ph, const CubePrism *p, int s, float dt);
/* resting on its target face (within a tenth of a degree, almost still) */
int  cube_phys_settled(const CubePhys *ph);

#endif
