/* prism.c — the cube's matrices, prism geometry and picking (prism.h). No GL, no allocation. */
#include "prism.h"

#include <math.h>
#include <string.h>

void m4_identity(float m[16]) {
    memset(m, 0, 16 * sizeof *m);
    m[0] = m[5] = m[10] = m[15] = 1;
}

void m4_mul(float o[16], const float a[16], const float b[16]) {
    float r[16];
    for (int c = 0; c < 4; c++)
        for (int row = 0; row < 4; row++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a[k * 4 + row] * b[c * 4 + k];
            r[c * 4 + row] = s;
        }
    memcpy(o, r, sizeof r);
}

void m4_perspective(float m[16], float fovy, float aspect, float zn, float zf) {
    float f = 1.0f / tanf(fovy / 2);
    memset(m, 0, 16 * sizeof *m);
    m[0] = f / aspect;
    m[5] = f;
    m[10] = (zf + zn) / (zn - zf);
    m[11] = -1;
    m[14] = 2 * zf * zn / (zn - zf);
}

static void v3_sub(float o[3], const float a[3], const float b[3]) { o[0] = a[0] - b[0]; o[1] = a[1] - b[1]; o[2] = a[2] - b[2]; }
static void v3_cross(float o[3], const float a[3], const float b[3]) {
    float r[3] = { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
    memcpy(o, r, sizeof r);
}
static void v3_norm(float v[3]) {
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l > 0) { v[0] /= l; v[1] /= l; v[2] /= l; }
}
static float v3_dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

void m4_lookat(float m[16], const float eye[3], const float center[3], const float up[3]) {
    float f[3], s[3], u[3];
    v3_sub(f, center, eye);
    v3_norm(f);
    v3_cross(s, f, up);
    v3_norm(s);
    v3_cross(u, s, f);
    m4_identity(m);
    m[0] = s[0]; m[4] = s[1]; m[8] = s[2];
    m[1] = u[0]; m[5] = u[1]; m[9] = u[2];
    m[2] = -f[0]; m[6] = -f[1]; m[10] = -f[2];
    m[12] = -v3_dot(s, eye);
    m[13] = -v3_dot(u, eye);
    m[14] = v3_dot(f, eye);
}

void m4_rot_x(float m[16], float a) {
    float c = cosf(a), s = sinf(a);
    m4_identity(m);
    m[5] = c; m[6] = s;
    m[9] = -s; m[10] = c;
}

void m4_rot_y(float m[16], float a) {
    float c = cosf(a), s = sinf(a);
    m4_identity(m);
    m[0] = c; m[2] = -s;
    m[8] = s; m[10] = c;
}

void m4_translate(float m[16], float x, float y, float z) {
    m4_identity(m);
    m[12] = x; m[13] = y; m[14] = z;
}

void m4_point(const float m[16], const float p[3], float o[4]) {
    for (int r = 0; r < 4; r++) o[r] = m[r] * p[0] + m[4 + r] * p[1] + m[8 + r] * p[2] + m[12 + r];
}

int m4_invert(float o[16], const float m[16]) {
    float inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    if (fabsf(det) < 1e-12f) return -1;
    for (int i = 0; i < 16; i++) o[i] = inv[i] / det;
    return 0;
}

/* ---- the prism ---- */

int cube_prism(CubePrism *p, int n, float aspect) {
    if (n < CUBE_FACES_MIN || n > CUBE_FACES_MAX || !(aspect >= 0.2f && aspect <= 6.0f)) return -1;
    p->n = n;
    p->step = 2 * CUBE_PI / (float)n;
    if (n == 2) {
        p->apothem = 0.03f;
        p->half_w = 1.0f;
        p->circ = sqrtf(p->apothem * p->apothem + 1.0f);
    } else {
        p->apothem = 1.0f;
        p->half_w = tanf(CUBE_PI / (float)n);
        p->circ = 1.0f / cosf(CUBE_PI / (float)n);
    }
    p->half_h = p->half_w / aspect;
    return 0;
}

void cube_face_normal(const CubePrism *p, int i, int s, float nrm[3]) {
    float t = (float)s * (float)i * p->step;
    nrm[0] = sinf(t);
    nrm[1] = 0;
    nrm[2] = cosf(t);
}

void cube_face_corners(const CubePrism *p, int i, int s, float c[4][3]) {
    float t = (float)s * (float)i * p->step;
    float nx = sinf(t), nz = cosf(t), rx = cosf(t), rz = -sinf(t);     /* outward normal; right as seen from outside */
    float cx = p->apothem * nx, cz = p->apothem * nz;
    float w = p->half_w, h = p->half_h;
    float v[4][3] = { { cx - w * rx, h, cz - w * rz }, { cx + w * rx, h, cz + w * rz },
                      { cx - w * rx, -h, cz - w * rz }, { cx + w * rx, -h, cz + w * rz } };
    memcpy(c, v, sizeof v);
}

float cube_wrap_pi(float a) {
    a = fmodf(a + CUBE_PI, 2 * CUBE_PI);
    if (a < 0) a += 2 * CUBE_PI;
    return a - CUBE_PI;
}

float cube_face_yaw(const CubePrism *p, int i, int s) { return cube_wrap_pi(-(float)s * (float)i * p->step); }

int cube_front_face(const CubePrism *p, float yaw, int s) {
    float k = -yaw / ((float)s * p->step);
    long i = lroundf(k) % p->n;
    if (i < 0) i += p->n;
    return (int)i;
}

float cube_angle_near(float a, float near) { return near + cube_wrap_pi(a - near); }

float cube_camera_dist(const CubePrism *p, float fovy, float aspect, float fill) {
    if (fill < 0.3f) fill = 0.3f;
    if (fill > 0.95f) fill = 0.95f;
    float tx = tanf(fovy / 2) * aspect;
    float d = p->apothem + p->half_w / (fill * tx);
    float ty = tanf(fovy / 2);
    float dy = p->apothem + p->half_h / (0.92f * ty);       /* and never taller than the display */
    if (dy > d) d = dy;
    if (d < p->circ + 0.2f) d = p->circ + 0.2f;             /* the nearest edge stays in front of the near plane */
    /* five faces and more: the prism is much wider than its front face, and at the fill the switch uses (0.8) its side
     * edges ran past the display. Every vertical edge, at any yaw, stays inside 95 % of the width: an edge at angle a on
     * the circle of radius c projects to c sin a / (d - c cos a) of the half-width, at most 1 / sqrt((d/c)^2 - 1). */
    if (p->n >= 5) {
        float k = 0.95f * tx, dfit = p->circ * sqrtf(1.0f + 1.0f / (k * k));
        if (dfit > d) d = dfit;
    }
    return d;
}

/* ---- picking ---- */

int cube_hit_quad(const float vp[16], const float c[4][3], float x, float y, int w, int h) {
    float sx[4], sy[4];
    for (int i = 0; i < 4; i++) {
        float o[4];
        m4_point(vp, c[i], o);
        if (o[3] <= 1e-6f) return 0;
        sx[i] = (o[0] / o[3] + 1) * 0.5f * (float)w;
        sy[i] = (1 - o[1] / o[3]) * 0.5f * (float)h;
    }
    static const int ring[4] = { 0, 1, 3, 2 };            /* TL, TR, BR, BL around the quad */
    int pos = 0, neg = 0;
    for (int k = 0; k < 4; k++) {
        int a = ring[k], b = ring[(k + 1) % 4];
        float cr = (sx[b] - sx[a]) * (y - sy[a]) - (sy[b] - sy[a]) * (x - sx[a]);
        if (cr > 0) pos++;
        else if (cr < 0) neg++;
    }
    return !(pos && neg);
}
