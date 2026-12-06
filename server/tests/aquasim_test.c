/* aquasim_test.c — the Cube aquarium's fish physics (src/cube/aquasim.c) and species mix (aquaspecies.c):
 * containment in every prism shape, no NaN, schools that hold together, separation, banking into turns, feeding,
 * determinism and the cost of a step. Prints the measured numbers. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "cube/aquasim.h"
#include "cube/aquagen.h"
#include "cube/aquaspecies.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static AqSpecies SP[64];
static void load_species(void) { for (int i = 0; i < aq_fish_nkinds; i++) SP[i] = aq_fish_kinds[i].sim; }

static AqTank tank(int n) {
    AqTank t = { n, n == 2 ? 0.12f : 1.0f, 0.56f, 1.0f };
    return t;
}

static void mk(AqSim *s, int nsides, int nfish, uint32_t seed) {
    int pick[64];
    int np = aq_species_mix(nfish, seed, pick, 64);
    AqTank t = tank(nsides);
    aq_sim_init(s, &t, SP, aq_fish_nkinds, pick, np, nfish, seed);
    aq_sim_set_bubbles(s, 120);
}

static double now(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec + ts.tv_nsec / 1e9; }

static void test_walls(void) {
    AqTank t4 = tank(4), t6 = tank(6), t2 = tank(2);
    float n[2];
    CHECK(fabsf(aq_wall_dist(&t4, 0, 0, n) - 1) < 1e-5f, "centre of a 4-prism is 1 from the walls");
    CHECK(fabsf(aq_wall_dist(&t4, 0, 0.9f, n) - 0.1f) < 1e-5f && fabsf(n[1] - 1) < 1e-5f, "near face 0 (+Z)");
    CHECK(fabsf(aq_wall_dist(&t6, 0, 0, n) - 1) < 1e-5f, "centre of a 6-prism");
    CHECK(aq_wall_dist(&t4, 1.2f, 0, n) < 0, "outside is negative");
    CHECK(fabsf(aq_wall_dist(&t2, 0, 0, n) - 0.12f) < 1e-5f, "card slab half-thickness");
    for (int i = 0; i < 1000; i++) {
        float x, z;
        aq_tank_point(&t6, (float)rand() / RAND_MAX * 0.999f, (float)rand() / RAND_MAX, 0.1f, &x, &z);
        CHECK(aq_wall_dist(&t6, x, z, NULL) >= 0.1f - 1e-5f, "aq_tank_point honours the margin");
    }
}

/* runs `secs` of simulation and checks every frame */
static void run_checked(AqSim *s, float secs, const char *what, float *min_sep_ratio, float *max_bank) {
    int steps = (int)(secs * 60);
    float msr = 1e9f, mb = 0;
    for (int k = 0; k < steps; k++) {
        aq_sim_step(s, 1.0f / 60);
        for (int i = 0; i < s->nfish; i++) {
            AqFish *f = &s->fish[i];
            for (int c = 0; c < 3; c++) if (!isfinite(f->p[c]) || !isfinite(f->v[c])) { CHECK(0, "%s: NaN at step %d", what, k); return; }
            float d = aq_wall_dist(&s->tank, f->p[0], f->p[2], NULL);
            if (d < 0.019f) { CHECK(0, "%s: fish %d %.4f from a wall at step %d", what, i, d, k); return; }
            if (f->p[1] < -s->tank.half_h || f->p[1] > s->tank.half_h) { CHECK(0, "%s: fish %d out in y (%.3f)", what, i, f->p[1]); return; }
            const AqSpecies *q = &s->sp[f->species];
            if (f->speed > q->cruise * 3.01f) { CHECK(0, "%s: fish %d too fast", what, i); return; }
            if (fabsf(f->bank) > mb) mb = fabsf(f->bank);
            for (int j = i + 1; j < s->nfish; j++) {
                AqFish *o = &s->fish[j];
                float dd = sqrtf((f->p[0] - o->p[0]) * (f->p[0] - o->p[0]) + (f->p[1] - o->p[1]) * (f->p[1] - o->p[1]) + (f->p[2] - o->p[2]) * (f->p[2] - o->p[2]));
                float r = dd / (0.5f * (q->len * f->scale + s->sp[o->species].len * o->scale));
                if (k > 120 && r < msr) msr = r;
            }
        }
        for (int b = 0; b < s->nbub; b++)
            if (s->bub[b].p[1] > s->tank.half_h || s->bub[b].p[1] < -s->tank.half_h) { CHECK(0, "%s: bubble out", what); return; }
    }
    if (min_sep_ratio) *min_sep_ratio = msr;
    if (max_bank) *max_bank = mb;
}

/* mean distance of each schooling fish to its species' centroid, in body lengths */
static float school_spread(const AqSim *s) {
    double sum = 0; int cnt = 0;
    for (int sp = 0; sp < s->nsp; sp++) {
        if (s->sp[sp].school <= 0.5f) continue;
        float c[3] = { 0, 0, 0 }; int n = 0;
        for (int i = 0; i < s->nfish; i++) if (s->fish[i].species == sp) { for (int k = 0; k < 3; k++) c[k] += s->fish[i].p[k]; n++; }
        if (n < 3) continue;
        for (int k = 0; k < 3; k++) c[k] /= n;
        for (int i = 0; i < s->nfish; i++) if (s->fish[i].species == sp) {
            const float *p = s->fish[i].p;
            sum += sqrtf((p[0] - c[0]) * (p[0] - c[0]) + (p[1] - c[1]) * (p[1] - c[1]) + (p[2] - c[2]) * (p[2] - c[2])) / s->sp[sp].len;
            cnt++;
        }
    }
    return cnt ? (float)(sum / cnt) : 0;
}

/* the procedural geometry: bounded, finite, inside the tank, for every face count and quality */
static void test_gen(void) {
    for (int n = 2; n <= 9; n++)
        for (int q = 0; q < 3; q++) {
            AqTank t = tank(n);
            AqMesh fl, dc;
            aq_mesh_init(&fl); aq_mesh_init(&dc);
            aq_gen_floor(&fl, &t, &aq_gen_levels[q], 77);
            float aer[3] = { 0, -t.half_h, 0 };
            AqRock rocks[AQ_ROCKS_MAX];
            int nr = aq_gen_decor(&dc, &t, &aq_gen_levels[q], 77, aer, rocks, AQ_ROCKS_MAX);
            CHECK(!fl.full && !dc.full, "%d faces q%d: fits in 16-bit indices", n, q);
            CHECK(fl.ni % 3 == 0 && dc.ni % 3 == 0 && fl.ni > 0 && dc.ni > 0, "%d faces q%d: triangles", n, q);
            const AqMesh *ms[2] = { &fl, &dc };
            for (int k = 0; k < 2; k++) {
                const AqMesh *m = ms[k];
                for (int i = 0; i < m->ni; i++) if (m->i[i] >= m->nv) { CHECK(0, "index past the vertices"); break; }
                float worst = 1e9f, top = -1e9f;
                for (int i = 0; i < m->nv; i++) {
                    const AqVtx *v = &m->v[i];
                    for (int c = 0; c < 3; c++) if (!isfinite(v->p[c]) || !isfinite(v->n[c])) { CHECK(0, "NaN in a vertex"); i = m->nv; break; }
                    float d = aq_wall_dist(&t, v->p[0], v->p[2], NULL);
                    if (d < worst) worst = d;
                    if (v->p[1] > top) top = v->p[1];
                }
                /* the floor reaches the glass (a hair past it); decor stays inside, a blade's sway is the shader's */
                CHECK(worst > (k == 0 ? -0.01f : -0.02f), "%d faces q%d: %s %.3f outside the glass", n, q, k ? "decor" : "floor", -worst);
                CHECK(top < t.half_h + 0.01f, "%d faces q%d: %s above the water (%.3f)", n, q, k ? "decor" : "floor", top);
            }
            for (int r = 0; r < nr; r++) CHECK(aq_wall_dist(&t, rocks[r].x, rocks[r].z, NULL) > 0, "rock inside");
            if (n == 6) printf("geometry, 6 faces, %s: floor %d tris, decor %d tris, %d rocks\n", q == 0 ? "low" : q == 1 ? "medium" : "high", fl.ni / 3, dc.ni / 3, nr);
            aq_mesh_free(&fl); aq_mesh_free(&dc);
        }
    AqFishMesh f;
    CHECK(aq_gen_fish(&f, 0.6f, 1) == 0 && f.ni % 3 == 0 && f.njoints == 3, "stand-in fish");
    for (int i = 0; i < f.nv; i++) {
        int sum = f.v[i].w[0] + f.v[i].w[1] + f.v[i].w[2] + f.v[i].w[3];
        if (sum != 255 || f.v[i].j[0] > 2 || f.v[i].j[1] > 2) { CHECK(0, "stand-in weights at %d (%d)", i, sum); break; }
    }
    aq_fishmesh_free(&f);
    /* the reef mix: every pick a real kind, no repeats, a big fish only from 30 fish up */
    for (int nf = 0; nf <= 60; nf += 10) {
        int pick[64], n = aq_species_mix(nf, 3, pick, 64), big = 0;
        for (int i = 0; i < n; i++) {
            CHECK(pick[i] >= 0 && pick[i] < aq_fish_nkinds, "pick in range");
            for (int j = 0; j < i; j++) CHECK(pick[i] != pick[j], "no species twice");
            big += !aq_fish_kinds[pick[i]].reef;
        }
        CHECK(big == (nf >= 30), "%d fish: %d big ones", nf, big);
    }
}

int main(void) {
    load_species();
    printf("species: %d fish kinds, %d props\n", aq_fish_nkinds, aq_prop_nkinds);
    CHECK(aq_fish_nkinds == 35 && aq_prop_nkinds == 17, "all 52 models of the pack are listed");
    test_walls();
    test_gen();

    static AqSim s, s2;
    for (int n = 3; n <= 9; n++) {
        char what[32]; snprintf(what, sizeof what, "%d faces", n);
        mk(&s, n, 60, 1234 + n);
        float msr = 0, mb = 0;
        run_checked(&s, 40, what, &msr, &mb);
        printf("%s: 60 fish × 40 s, min centre distance %.2f body lengths, max bank %.2f rad, spread %.1f lengths\n", what, msr, mb, school_spread(&s));
        CHECK(msr > 0.35f, "%s: fish overlap (%.2f)", what, msr);
        CHECK(mb <= 0.6f + 1e-4f && mb > 0.05f, "%s: banking %.3f", what, mb);
    }
    /* a card: few fish in a thin slab */
    mk(&s, 2, 8, 99);
    run_checked(&s, 20, "card", NULL, NULL);

    /* schools hold together: spread after 60 s against fish that never school */
    mk(&s, 6, 40, 7);
    run_checked(&s, 60, "schools", NULL, NULL);
    float spread = school_spread(&s);
    static AqSpecies loners[64];
    memcpy(loners, SP, sizeof loners);
    for (int i = 0; i < aq_fish_nkinds; i++) loners[i].school = 0;
    int pick[64], np = aq_species_mix(40, 7, pick, 64);
    AqTank t6 = tank(6);
    aq_sim_init(&s2, &t6, loners, aq_fish_nkinds, pick, np, 40, 7);
    run_checked(&s2, 60, "loners", NULL, NULL);
    float spread_l = school_spread(&s);
    { /* spread of the same species ids in the loner run, measured with the schooling table */
        AqSim tmp = s2; tmp.sp = SP; spread_l = school_spread(&tmp);
    }
    printf("schools: spread %.1f body lengths with schooling, %.1f without\n", spread, spread_l);
    CHECK(spread < spread_l * 0.7f, "schooling keeps schools tighter (%.1f vs %.1f)", spread, spread_l);

    /* banking: a fish that turns rolls into the turn */
    mk(&s, 4, 1, 5);
    s.fish[0].p[0] = 0; s.fish[0].p[2] = 0.85f; s.fish[0].v[0] = s.sp[s.fish[0].species].cruise; s.fish[0].v[2] = 0;
    float bmax = 0;
    for (int k = 0; k < 120; k++) { aq_sim_step(&s, 1.0f / 60); if (fabsf(s.fish[0].bank) > bmax) bmax = fabsf(s.fish[0].bank); }
    printf("banking at a wall: max %.2f rad\n", bmax);
    CHECK(bmax > 0.08f, "a fish turning at the wall banks (%.3f)", bmax);

    /* feeding */
    mk(&s, 4, 30, 11);
    run_checked(&s, 5, "pre-feed", NULL, NULL);
    int dropped = aq_sim_feed(&s, 0, 0, 12);
    float tt = 0;
    while (s.eaten < dropped && tt < 30) { aq_sim_step(&s, 1.0f / 60); tt += 1.0f / 60; }
    printf("feeding: %d dropped, %d eaten in %.1f s\n", dropped, s.eaten, tt);
    CHECK(dropped == 12 && s.eaten >= 10, "fish eat the food (%d of %d)", s.eaten, dropped);
    int bites = 0;
    for (int i = 0; i < s.nfish; i++) bites += s.fish[i].bite > -1;
    CHECK(bites > 0, "a fish that ate played the bite");
    CHECK(aq_sim_feed(&s, 5, 5, 100) <= AQ_FOOD_MAX, "food is capped");
    for (int i = 0; i < AQ_FOOD_MAX; i++) if (s.food[i].alive) CHECK(aq_wall_dist(&s.tank, s.food[i].p[0], s.food[i].p[2], NULL) >= 0.039f, "food dropped outside is clamped in");

    /* scare: fish near a tap dart away */
    mk(&s, 4, 30, 13);
    float tap[3] = { s.fish[0].p[0], s.fish[0].p[1], s.fish[0].p[2] + 0.05f };
    aq_sim_scare(&s, tap, 0.3f);
    CHECK(s.fish[0].burst > 0, "a scared fish bursts");
    run_checked(&s, 3, "scare", NULL, NULL);

    /* changing the number of faces keeps everything inside */
    mk(&s, 9, 60, 17);
    run_checked(&s, 5, "9 faces", NULL, NULL);
    AqTank t3 = tank(3);
    aq_sim_set_tank(&s, &t3);
    for (int i = 0; i < s.nfish; i++) CHECK(aq_wall_dist(&s.tank, s.fish[i].p[0], s.fish[i].p[2], NULL) > 0.019f, "fish %d moved in on 9→3", i);
    run_checked(&s, 10, "9→3 faces", NULL, NULL);

    /* determinism */
    mk(&s, 5, 50, 21); mk(&s2, 5, 50, 21);
    for (int k = 0; k < 600; k++) { aq_sim_step(&s, 1.0f / 60); aq_sim_step(&s2, 1.0f / 60); }
    CHECK(!memcmp(s.fish, s2.fish, sizeof s.fish), "same seed, same fish");

    /* odd steps: zero, negative, huge */
    aq_sim_step(&s, 0); aq_sim_step(&s, -1); aq_sim_step(&s, 1e9f); aq_sim_step(&s, NAN);
    for (int i = 0; i < s.nfish; i++) CHECK(isfinite(s.fish[i].p[0]), "odd dt keeps fish finite");

    /* cost: 60 fish, one 60 Hz step */
    mk(&s, 6, 60, 31);
    double t0 = now();
    int N = 3000;
    for (int k = 0; k < N; k++) aq_sim_step(&s, 1.0f / 60);
    double us = (now() - t0) / N * 1e6;
    printf("cost: %.1f us per 60 Hz step with 60 fish and 120 bubbles\n", us);
    CHECK(us < 2000, "a step is far below a frame (%.0f us)", us);

    printf(fails ? "aquasim-test: %d FAILED\n" : "aquasim-test: ok\n", fails);
    return fails != 0;
}
