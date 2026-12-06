/* aquasim.c — the Cube aquarium's fish physics; see aquasim.h. */
#include "aquasim.h"

#include <math.h>
#include <string.h>

#define PI_F 3.14159265f

static float rnd(AqSim *s) {             /* xorshift32 → [0, 1) */
    uint32_t x = s->rng ? s->rng : 0x9e3779b9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    s->rng = x;
    return (float)(x >> 8) / 16777216.0f;
}
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float wrap_pi(float a) { while (a > PI_F) a -= 2 * PI_F; while (a < -PI_F) a += 2 * PI_F; return a; }

float aq_wall_dist(const AqTank *t, float x, float z, float n_out[2]) {
    if (t->nsides <= 2) {
        float dz = t->apothem - fabsf(z), dx = t->card_half_w - fabsf(x);
        if (dz < dx) { if (n_out) { n_out[0] = 0; n_out[1] = z >= 0 ? 1 : -1; } return dz; }
        if (n_out) { n_out[0] = x >= 0 ? 1 : -1; n_out[1] = 0; }
        return dx;
    }
    float best = 1e30f, bx = 0, bz = 1;
    for (int i = 0; i < t->nsides; i++) {
        float a = (float)i * 2 * PI_F / (float)t->nsides, nx = sinf(a), nz = cosf(a);
        float d = t->apothem - (x * nx + z * nz);
        if (d < best) { best = d; bx = nx; bz = nz; }
    }
    if (n_out) { n_out[0] = bx; n_out[1] = bz; }
    return best;
}

void aq_tank_point(const AqTank *t, float u, float v, float margin, float *x, float *z) {
    if (t->nsides <= 2) {
        *x = (u * 2 - 1) * fmaxf(0, t->card_half_w - margin);
        *z = (v * 2 - 1) * fmaxf(0, t->apothem - margin);
        return;
    }
    /* uniform in the inscribed circle shrunk by margin: always inside the polygon */
    float r = sqrtf(u) * fmaxf(0, t->apothem - margin), a = v * 2 * PI_F;
    *x = r * cosf(a); *z = r * sinf(a);
}

/* moves p inside the tank, keeping margin from every wall, the floor and the surface */
static void contain(const AqTank *t, float *p, float margin) {
    for (int it = 0; it < 4; it++) {
        float n[2], d = aq_wall_dist(t, p[0], p[2], n);
        if (d >= margin) break;
        p[0] -= n[0] * (margin - d);
        p[2] -= n[1] * (margin - d);
    }
    float lo = -t->half_h + margin * 0.6f, hi = t->half_h - margin;
    if (lo > hi) lo = hi = 0;
    p[1] = clampf(p[1], lo, hi);
}

static float fish_margin(const AqSim *s, const AqFish *f) { return s->sp[f->species].len * f->scale * 0.6f + 0.02f; }

void aq_sim_set_tank(AqSim *s, const AqTank *tank) {
    s->tank = *tank;
    for (int i = 0; i < s->nfish; i++) contain(&s->tank, s->fish[i].p, fish_margin(s, &s->fish[i]));
    if (s->tank.nsides > 2) {
        /* the aerator stone sits in the corner between face 0 and face 1, a bit inside */
        float a = PI_F / (float)s->tank.nsides, r = s->tank.apothem / cosf(a) * 0.72f;
        s->aerator[0] = r * sinf(a); s->aerator[2] = r * cosf(a);
    } else { s->aerator[0] = s->tank.card_half_w * 0.75f; s->aerator[2] = 0; }
    s->aerator[1] = -s->tank.half_h + 0.03f;
    for (int i = 0; i < s->nbub; i++) s->bub[i].p[0] = s->aerator[0], s->bub[i].p[2] = s->aerator[2];
}

void aq_sim_set_rocks(AqSim *s, const AqRock *r, int n) {
    s->nrocks = n < 0 ? 0 : n > AQ_ROCKS_MAX ? AQ_ROCKS_MAX : n;
    if (s->nrocks) memcpy(s->rocks, r, (size_t)s->nrocks * sizeof *r);
}

static void bubble_reset(AqSim *s, AqBubble *b, int anywhere) {
    b->p[0] = s->aerator[0] + (rnd(s) - 0.5f) * 0.03f;
    b->p[2] = s->aerator[2] + (rnd(s) - 0.5f) * 0.03f;
    b->p[1] = anywhere ? s->aerator[1] + rnd(s) * (s->tank.half_h - s->aerator[1]) : s->aerator[1];
    b->r = 0.004f + rnd(s) * 0.007f;
    b->speed = 0.16f + rnd(s) * 0.14f + b->r * 10;
    b->wob = rnd(s) * 6.28f;
}

void aq_sim_set_bubbles(AqSim *s, int n) {
    n = n < 0 ? 0 : n > AQ_BUBBLES_MAX ? AQ_BUBBLES_MAX : n;
    for (int i = s->nbub; i < n; i++) bubble_reset(s, &s->bub[i], 1);
    s->nbub = n;
}

void aq_sim_init(AqSim *s, const AqTank *tank, const AqSpecies *sp, int nsp, const int *pick, int npick, int nfish, uint32_t seed) {
    memset(s, 0, sizeof *s);
    s->rng = seed ? seed : 1;
    s->sp = sp; s->nsp = nsp;
    s->tank = *tank;
    if (nfish > AQ_FISH_MAX) nfish = AQ_FISH_MAX;
    if (nfish < 0 || nsp <= 0 || npick <= 0) nfish = 0;
    /* groups: a schooling species gets 4..8 fish, a loner 1..2, cycling through the picked species */
    int k = 0, g = 0;
    while (k < nfish) {
        int spi = pick[g % npick];
        if (spi < 0 || spi >= nsp) spi = 0;
        g++;
        const AqSpecies *q = &sp[spi];
        int group = q->school > 0.5f ? 4 + (int)(rnd(s) * 5) : 1 + (rnd(s) < 0.3f);
        float cx, cz;
        float u0 = rnd(s), v0 = rnd(s);
        aq_tank_point(tank, u0, v0, q->len + 0.1f, &cx, &cz);
        float cy = clampf(q->depth * tank->half_h * 0.7f, -tank->half_h * 0.8f, tank->half_h * 0.8f);
        float dir = rnd(s) * 2 * PI_F;
        for (int j = 0; j < group && k < nfish; j++, k++) {
            AqFish *f = &s->fish[k];
            f->species = spi;
            f->alive = 1;
            f->scale = 0.85f + rnd(s) * 0.3f;
            f->phase = rnd(s) * 100;
            f->p[0] = cx + (rnd(s) - 0.5f) * 0.2f;
            f->p[1] = cy + (rnd(s) - 0.5f) * 0.1f;
            f->p[2] = cz + (rnd(s) - 0.5f) * 0.2f;
            float a = dir + (rnd(s) - 0.5f) * 0.6f;
            f->v[0] = cosf(a) * q->cruise; f->v[2] = -sinf(a) * q->cruise; f->v[1] = 0;
            f->speed = q->cruise;
            f->heading = a;
            f->anim_t = rnd(s) * 2;
            contain(tank, f->p, fish_margin(s, f));
        }
    }
    s->nfish = k;
    aq_sim_set_tank(s, tank);
}

int aq_sim_feed(AqSim *s, float x, float z, int n) {
    int dropped = 0;
    for (int i = 0; i < AQ_FOOD_MAX && dropped < n; i++) {
        AqFood *f = &s->food[i];
        if (f->alive) continue;
        f->alive = 1;
        f->p[0] = x + (rnd(s) - 0.5f) * 0.25f;
        f->p[2] = z + (rnd(s) - 0.5f) * 0.25f;
        f->p[1] = s->tank.half_h - 0.03f - rnd(s) * 0.04f;
        contain(&s->tank, f->p, 0.04f);
        f->vy = -(0.05f + rnd(s) * 0.05f);
        f->spin = (rnd(s) - 0.5f) * 4;
        f->life = 25;
        dropped++;
    }
    return dropped;
}

void aq_sim_scare(AqSim *s, const float p[3], float radius) {
    for (int i = 0; i < s->nfish; i++) {
        AqFish *f = &s->fish[i];
        float d[3] = { f->p[0] - p[0], f->p[1] - p[1], f->p[2] - p[2] };
        float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (l > radius || l < 1e-5f) continue;
        float k = s->sp[f->species].cruise * 3 / l;
        f->v[0] += d[0] * k; f->v[1] += d[1] * k * 0.5f; f->v[2] += d[2] * k;
        f->burst = 1.2f;
    }
}

static void step(AqSim *s, float dt) {
    const AqTank *T = &s->tank;
    float t = (float)s->t;
    for (int i = 0; i < s->nfish; i++) {
        AqFish *f = &s->fish[i];
        const AqSpecies *q = &s->sp[f->species];
        float L = q->len * f->scale;
        float acc[3] = { 0, 0, 0 }, ali[3] = { 0, 0, 0 }, coh[3] = { 0, 0, 0 }, sep[3] = { 0, 0, 0 };
        int n = 0;
        float school_r = 0.18f + 3 * L;
        for (int j = 0; j < s->nfish; j++) {
            if (j == i) continue;
            const AqFish *o = &s->fish[j];
            float d[3] = { f->p[0] - o->p[0], f->p[1] - o->p[1], f->p[2] - o->p[2] };
            float d2 = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
            float lo = s->sp[o->species].len * o->scale;
            float sr = 0.9f * (L + lo) + 0.02f;
            if (d2 < sr * sr) {
                float dl = sqrtf(d2) + 1e-4f, w = (sr - dl) / sr;
                for (int k = 0; k < 3; k++) sep[k] += d[k] / dl * w * w;
            }
            if (o->species == f->species && d2 < school_r * school_r) {
                for (int k = 0; k < 3; k++) { ali[k] += o->v[k]; coh[k] += o->p[k]; }
                n++;
            }
        }
        if (n && q->school > 0) {
            for (int k = 0; k < 3; k++) {
                acc[k] += (ali[k] / n - f->v[k]) * 1.2f * q->school;
                coh[k] = coh[k] / n - f->p[k];
            }
            /* cohesion only beyond a comfortable distance from the school's centre */
            float cl = sqrtf(coh[0] * coh[0] + coh[1] * coh[1] + coh[2] * coh[2]), comfort = 1.6f * L;
            if (cl > comfort) for (int k = 0; k < 3; k++) acc[k] += coh[k] / cl * (cl - comfort) * 1.2f * q->school;
        }
        for (int k = 0; k < 3; k++) acc[k] += sep[k] * 14 * q->cruise;
        /* wander: smooth, per fish */
        float ph = f->phase;
        acc[0] += sinf(t * 0.37f + ph) * 0.12f * q->cruise / 0.1f * 0.1f;
        acc[2] += cosf(t * 0.29f + ph * 1.3f) * 0.12f * q->cruise / 0.1f * 0.1f;
        acc[1] += sinf(t * 0.53f + ph * 2.1f) * 0.03f;
        /* depth band */
        float want_y = q->depth * T->half_h * 0.75f, band = q->band * T->half_h * 0.5f + 0.02f;
        float dy = f->p[1] - want_y;
        if (fabsf(dy) > band) acc[1] -= (dy - (dy > 0 ? band : -band)) * 1.5f;
        /* walls: look ahead along the velocity, push in and steer along the wall */
        float margin = 0.12f + L * 1.2f, look = 0.6f;
        float ahead[2] = { f->p[0] + f->v[0] * look, f->p[2] + f->v[2] * look };
        float nw[2], dw = aq_wall_dist(T, ahead[0], ahead[1], nw);
        float dn[2], dnow = aq_wall_dist(T, f->p[0], f->p[2], dn);
        if (dw < margin) {
            float k = (margin - dw) / margin;
            k = k * k * 4 * q->agility;
            acc[0] -= nw[0] * k; acc[2] -= nw[1] * k;
            /* tangential turn: keep circling the same way the fish already goes */
            float tx = -nw[1], tz = nw[0];
            if (tx * f->v[0] + tz * f->v[2] < 0) { tx = -tx; tz = -tz; }
            acc[0] += tx * k * 0.5f; acc[2] += tz * k * 0.5f;
        }
        if (dnow < margin * 0.5f) { float k = (margin * 0.5f - dnow) * 20; acc[0] -= dn[0] * k; acc[2] -= dn[1] * k; }
        /* floor and surface */
        float floor_y = -T->half_h + (q->bottom ? 0.03f : 0.08f) + L * 0.3f, top_y = T->half_h - 0.07f - L * 0.3f;
        float fy = f->p[1] + f->v[1] * look;
        if (fy < floor_y + 0.05f) acc[1] += (floor_y + 0.05f - fy) * 8;
        if (fy > top_y - 0.05f) acc[1] -= (fy - top_y + 0.05f) * 8;
        /* rocks */
        for (int r = 0; r < s->nrocks; r++) {
            const AqRock *rk = &s->rocks[r];
            float top = -T->half_h + rk->h;
            if (f->p[1] > top + L) continue;
            float dx = f->p[0] - rk->x, dz = f->p[2] - rk->z, dl = sqrtf(dx * dx + dz * dz) + 1e-4f;
            float rr = rk->r + L;
            if (dl < rr) { float k = (rr - dl) / rr * 3; acc[0] += dx / dl * k; acc[2] += dz / dl * k; acc[1] += k * 0.4f; }
        }
        /* food */
        int near = -1; float best = 0.9f;
        for (int k = 0; k < AQ_FOOD_MAX; k++) {
            if (!s->food[k].alive) continue;
            float d[3] = { s->food[k].p[0] - f->p[0], s->food[k].p[1] - f->p[1], s->food[k].p[2] - f->p[2] };
            float dl = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (dl < best) { best = dl; near = k; }
        }
        float want = q->cruise;
        if (near >= 0) {
            AqFood *fd = &s->food[near];
            float d[3] = { fd->p[0] - f->p[0], fd->p[1] - f->p[1], fd->p[2] - f->p[2] };
            float dl = best + 1e-4f;
            for (int k = 0; k < 3; k++) acc[k] += d[k] / dl * 1.4f * q->agility;
            want = q->cruise * 1.9f;
            if (dl < L * 0.6f + 0.02f) { fd->alive = 0; f->bite = 0.6f; s->eaten++; }
        }
        if (f->burst > 0) { want = q->cruise * 2.4f; f->burst -= dt; }
        /* integrate */
        for (int k = 0; k < 3; k++) f->v[k] += acc[k] * dt;
        float sp = sqrtf(f->v[0] * f->v[0] + f->v[1] * f->v[1] + f->v[2] * f->v[2]);
        if (sp < 1e-5f) { f->v[0] = cosf(f->heading) * 1e-3f; f->v[2] = -sinf(f->heading) * 1e-3f; sp = 1e-3f; }
        float ns = sp + (want - sp) * fminf(1, dt * 1.6f);
        ns = clampf(ns, q->cruise * 0.25f, q->cruise * 3.0f);
        for (int k = 0; k < 3; k++) f->v[k] *= ns / sp;
        /* fish swim mostly level: vertical speed is limited to a share of the horizontal one */
        float hs = sqrtf(f->v[0] * f->v[0] + f->v[2] * f->v[2]);
        float vmax = fmaxf(hs * 0.6f, q->cruise * 0.15f);
        f->v[1] = clampf(f->v[1], -vmax, vmax);
        for (int k = 0; k < 3; k++) f->p[k] += f->v[k] * dt;
        contain(T, f->p, fish_margin(s, f));
        /* orientation: heading follows the velocity at a limited turn rate; bank into the turn; pitch with the climb */
        f->speed = sqrtf(f->v[0] * f->v[0] + f->v[1] * f->v[1] + f->v[2] * f->v[2]);
        if (hs > 1e-4f) {
            float target = atan2f(-f->v[2], f->v[0]);
            float turn = wrap_pi(target - f->heading);
            float maxrate = 3.2f * q->agility * dt;
            float d = clampf(turn, -maxrate, maxrate);
            f->heading = wrap_pi(f->heading + d);
            float rate = dt > 0 ? d / dt : 0;
            float bank_t = clampf(-rate * 0.22f, -0.6f, 0.6f);
            f->bank += (bank_t - f->bank) * fminf(1, dt * 4);
        }
        float pitch_t = clampf(atan2f(f->v[1], hs + 1e-5f), -0.55f, 0.55f);
        f->pitch += (pitch_t - f->pitch) * fminf(1, dt * 5);
        /* animation: the tail beats faster with speed; above cruise blend into the fast clip */
        float rel = f->speed / q->cruise;
        f->anim_t += dt * clampf(0.6f + 0.55f * rel, 0.4f, 2.6f);
        float fast_t = clampf((rel - 1.1f) / 0.8f, 0, 1);
        f->fast += (fast_t - f->fast) * fminf(1, dt * 3);
        if (f->bite > 0) f->bite -= dt;
    }
    /* no two fish in the same place: pairs closer than 0.7 of their mean length are pushed apart, then kept in */
    for (int i = 0; i < s->nfish; i++)
        for (int j = i + 1; j < s->nfish; j++) {
            AqFish *a = &s->fish[i], *b = &s->fish[j];
            float d[3] = { a->p[0] - b->p[0], a->p[1] - b->p[1], a->p[2] - b->p[2] };
            float dl = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            float mn = 0.35f * (s->sp[a->species].len * a->scale + s->sp[b->species].len * b->scale);
            if (dl >= mn) continue;
            if (dl < 1e-5f) { d[0] = 1; d[1] = 0; d[2] = 0; dl = 1; mn = 0.0f + mn; a->p[0] += mn * 0.5f; b->p[0] -= mn * 0.5f; }
            else { float k = (mn - dl) * 0.5f / dl; for (int c = 0; c < 3; c++) { a->p[c] += d[c] * k; b->p[c] -= d[c] * k; } }
            contain(T, a->p, fish_margin(s, a));
            contain(T, b->p, fish_margin(s, b));
        }
    /* food sinks with a little drift, rests on the sand, then dissolves */
    for (int k = 0; k < AQ_FOOD_MAX; k++) {
        AqFood *fd = &s->food[k];
        if (!fd->alive) continue;
        float floor_y = -T->half_h + 0.012f;
        if (fd->p[1] > floor_y) {
            fd->p[1] += fd->vy * dt;
            fd->p[0] += sinf(t * 1.3f + (float)k) * 0.01f * dt;
            if (fd->p[1] < floor_y) fd->p[1] = floor_y;
        }
        fd->life -= dt;
        if (fd->life <= 0) fd->alive = 0;
    }
    /* bubbles rise from the aerator, wobble, grow a little and restart at the surface */
    for (int k = 0; k < s->nbub; k++) {
        AqBubble *b = &s->bub[k];
        b->p[1] += b->speed * dt;
        b->p[0] += sinf(t * 5 + b->wob) * 0.015f * dt;
        b->p[2] += cosf(t * 4 + b->wob) * 0.015f * dt;
        b->r *= 1 + 0.04f * dt;
        if (b->p[1] > T->half_h - 0.01f) bubble_reset(s, b, 0);
    }
}

void aq_sim_step(AqSim *s, float dt) {
    if (!(dt > 0)) return;
    if (dt > 0.05f) dt = 0.05f;
    int n = (int)ceilf(dt * 60);
    if (n < 1) n = 1;
    float h = dt / (float)n;
    for (int i = 0; i < n; i++) { step(s, h); s->t += h; }
}
