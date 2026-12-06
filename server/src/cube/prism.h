/* prism.h — the cube's math, with no GL (docs/CUBE.md): 4x4 matrices, the prism's geometry and picking the front
 * face. Pure functions, unit-tested by build/cube-test.
 *
 * Conventions: matrices are column-major float[16] (GL's), right-handed, Y up; m4_mul(o, a, b) is o = a * b, so a
 * point is transformed as P * V * M * p. The prism's axis is +Y through the origin; face i's outward normal points at
 * angle s * i * 2pi/n around +Y from +Z (s = +1 left to right, -1 right to left), so with yaw 0 face 0 faces the
 * camera (on +Z) and, left to right, face 1 waits on the right. */
#ifndef LORD_CUBE_PRISM_H
#define LORD_CUBE_PRISM_H

#define CUBE_FACES_MIN 2
#define CUBE_FACES_MAX 9
#define CUBE_PI 3.14159265358979323846f

void m4_identity(float m[16]);
void m4_mul(float o[16], const float a[16], const float b[16]);
void m4_perspective(float m[16], float fovy, float aspect, float znear, float zfar);
void m4_lookat(float m[16], const float eye[3], const float center[3], const float up[3]);
void m4_rot_x(float m[16], float a);
void m4_rot_y(float m[16], float a);
void m4_translate(float m[16], float x, float y, float z);
/* o = m * (x, y, z, 1) */
void m4_point(const float m[16], const float p[3], float o[4]);
int  m4_invert(float o[16], const float m[16]);     /* 0 ok, -1 singular */

/* The prism for n faces (2..9) on a display of aspect w/h. n = 2 is a card: two faces back to back. */
typedef struct {
    int n;
    float apothem;              /* distance of each face from the axis (1, a card's 0.03) */
    float circ;                 /* distance of each vertical edge from the axis */
    float half_w, half_h;       /* each face's half width and half height (the display's aspect) */
    float step;                 /* 2pi / n */
} CubePrism;
int  cube_prism(CubePrism *p, int n, float aspect);   /* 0 ok, -1 n or aspect out of range (p untouched) */
/* face i's corners, seen from outside: top-left, top-right, bottom-left, bottom-right; and its outward normal.
 * s = +1 or -1 (left to right or right to left). */
void cube_face_corners(const CubePrism *p, int i, int s, float c[4][3]);
void cube_face_normal(const CubePrism *p, int i, int s, float nrm[3]);
/* the yaw that puts face i in front (in [-pi, pi)) */
float cube_face_yaw(const CubePrism *p, int i, int s);
/* the face nearest the front for that yaw */
int  cube_front_face(const CubePrism *p, float yaw, int s);
/* a yaw brought to the same angle within pi of `near` (the shortest way from near to it) */
float cube_angle_near(float a, float near);
float cube_wrap_pi(float a);                         /* into [-pi, pi) */

/* The camera: the front face fills `fill` (0.3..0.95) of the display's width at the given vertical field of view;
 * returns the distance from the axis to the eye. */
float cube_camera_dist(const CubePrism *p, float fovy, float aspect, float fill);

/* Picking: is the display point (x, y) (pixels, top-left origin, display w x h) inside the projection of the quad
 * c[4] (TL, TR, BL, BR) by the matrix vp? 1 inside, 0 outside or behind the eye. */
int  cube_hit_quad(const float vp[16], const float c[4][3], float x, float y, int w, int h);

#endif
