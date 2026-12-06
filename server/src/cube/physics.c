/* physics.c — the cube's rotation: drag, inertia and a critically damped spring to a face (physics.h). */
#include "physics.h"

#include <math.h>
#include <string.h>

/* ---- physics ---- */

void cube_phys_init(CubePhys *ph, const CubePrism *p, int face, int s, int reduced) {
    memset(ph, 0, sizeof *ph);
    ph->yaw = ph->target_yaw = cube_face_yaw(p, face, s);
    ph->target = face;
    ph->rest_pitch = 0.10f;
    ph->pitch = 0;
    ph->fill = 0.9f;                /* opens from almost the whole display */
    ph->fill_to = 0.62f;
    ph->omega = reduced ? 26.0f : 14.0f;
    ph->friction = 4.0f;
}

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

void cube_phys_drag(CubePhys *ph, float dyaw, float dpitch, float dt) {
    ph->dragging = 1;
    ph->target = -1;
    ph->yaw += dyaw;
    ph->pitch = clampf(ph->pitch + dpitch, -CUBE_PITCH_MAX, CUBE_PITCH_MAX);
    if (dt > 0.0005f) {
        float v = clampf(dyaw / dt, -40.0f, 40.0f), vp = clampf(dpitch / dt, -20.0f, 20.0f);
        ph->vyaw = 0.5f * ph->vyaw + 0.5f * v;
        ph->vpitch = 0.5f * ph->vpitch + 0.5f * vp;
    }
}

void cube_phys_release(CubePhys *ph, const CubePrism *p, int s) {
    ph->dragging = 0;
    float end = ph->yaw + ph->vyaw / ph->friction;          /* where a free coast would stop */
    int f = cube_front_face(p, end, s);
    ph->target = f;
    ph->target_yaw = cube_angle_near(cube_face_yaw(p, f, s), end);
    ph->vpitch = 0;
}

void cube_phys_goto(CubePhys *ph, const CubePrism *p, int face, int s) {
    if (face < 0 || face >= p->n) return;
    ph->dragging = 0;
    float from = ph->target >= 0 ? ph->target_yaw : ph->yaw;
    ph->target = face;
    ph->target_yaw = cube_angle_near(cube_face_yaw(p, face, s), from);
}

void cube_phys_step(CubePhys *ph, const CubePrism *p, int s, float dt) {
    (void)p; (void)s;
    if (!(dt > 0)) return;
    if (dt > 0.1f) dt = 0.1f;
    int steps = (int)ceilf(dt * 480.0f);
    float h = dt / (float)steps, w = ph->omega;
    for (int k = 0; k < steps; k++) {
        if (!ph->dragging) {
            if (ph->target >= 0) {
                float a = -w * w * (ph->yaw - ph->target_yaw) - 2 * w * ph->vyaw;
                ph->vyaw += a * h;
            } else ph->vyaw *= expf(-ph->friction * h);
            ph->yaw += ph->vyaw * h;
            float ap = -w * w * 0.5f * (ph->pitch - ph->rest_pitch) - 2 * w * 0.7f * ph->vpitch;
            ph->vpitch += ap * h;
            ph->pitch = clampf(ph->pitch + ph->vpitch * h, -CUBE_PITCH_MAX, CUBE_PITCH_MAX);
        }
        ph->fill += (ph->fill_to - ph->fill) * (1 - expf(-w * 0.8f * h));
    }
    /* keep the numbers small: both moved together by whole turns */
    if (ph->yaw > 4 * CUBE_PI || ph->yaw < -4 * CUBE_PI) {
        float k = 2 * CUBE_PI * floorf(ph->yaw / (2 * CUBE_PI));
        ph->yaw -= k;
        ph->target_yaw -= k;
    }
}

int cube_phys_settled(const CubePhys *ph) {
    return !ph->dragging && ph->target >= 0 && fabsf(ph->yaw - ph->target_yaw) < 2e-3f && fabsf(ph->vyaw) < 0.05f;
}

