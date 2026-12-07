/* aquacomm_test.c — a community theme's own aquarium models, read only through lord-model (src/cube/aquacomm.c;
 * docs/CUBE.md "Community models"; AGENTS.md "lord-model"). With the real build/lord-model:
 *   - a theme that supports the cube: its good models come back as gltf.c parses them in-process; each name taken once;
 *   - hostile files are skipped (logged), never crash and never stop the others: garbage after a valid header, a lying
 *     JSON, a truncated file, a link (to a good model), a FIFO, a folder, an oversize sparse file, a link for the
 *     assets/ or aquarium/ folder, a name the aquarium doesn't read;
 *   - a theme without "cube" in "supports", an unknown id, a bad id, a themes folder writable by others: no models;
 *   - the budget: a helper that hangs costs at most the budget, all of it together, and nothing is used;
 *   - generations: every theme start empties the cache; an official theme after an official one changes nothing.
 *   build/aquacomm-test build/lord-model */
#include "cube/aquacomm.h"
#include "cube/gltf.h"
#include "cube/modelblob.h"
#include "cube/modelhost.h"
#include "ui/themestore.h"
#include "gltf_build.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int pass, fail;
#define CHECK(cond, name) do { if (cond) pass++; else { fail++; printf("FAILED: %s (line %d)\n", name, __LINE__); } } while (0)

static uint8_t glb[1 << 20];

static double mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static void put_file(const char *path, const void *b, size_t n) {
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(2); }
    if (n) fwrite(b, 1, n, f);
    fclose(f);
}

static void mk(const char *root, const char *rel) {
    char p[1024];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    mkdir(p, 0700);
}

static const char *const NAMES[] = { "Clownfish", "Shark", "Tuna", "Koi", "Goldfish", "Betta", "Boat", "Worm", "Puffer",
                                     "Tang", "Lionfish", "Cowfish" };
#define NN ((int)(sizeof NAMES / sizeof NAMES[0]))

static void theme_json(const char *root, const char *id, int cube) {
    char p[1024];
    snprintf(p, sizeof p, "%s/%s/theme.json", root, id);
    const char *t = cube ? "{\"name\":\"T\",\"community\":true,\"supports\":[\"accent\",\"cube\"]}"
                         : "{\"name\":\"T\",\"community\":true,\"supports\":[\"accent\"]}";
    put_file(p, t, strlen(t));
}

static void model(const char *root, const char *id, const char *name, const uint8_t *b, size_t n) {
    char p[1024];
    snprintf(p, sizeof p, "%s/%s/assets/aquarium/%s.glb", root, id, name);
    put_file(p, b, n);
}

static int same(const GltfModel *a, const GltfModel *b) {
    return a->nprims == b->nprims && a->nverts_total == b->nverts_total && a->ntris_total == b->ntris_total &&
           a->has_skin == b->has_skin && a->nanims == b->nanims;
}

int main(int argc, char **argv) {
    const char *bin = argc > 1 ? argv[1] : "build/lord-model";
    char real[1024];
    if (!realpath(bin, real)) { printf("FAILED: no %s\n", bin); return 1; }
    lordmodel_set_bin(real);
    char root[] = "/tmp/aquacomm-test-XXXXXX";
    if (!mkdtemp(root)) return 1;
    chmod(root, 0700);
    char p[1024], q[1024];

    /* ---- a theme with good and hostile models ---- */
    mk(root, "ct"); mk(root, "ct/assets"); mk(root, "ct/assets/aquarium");
    theme_json(root, "ct", 1);
    static Seed s;
    seed_make(&s, 2);                                   /* skinned, with clips */
    size_t good_n = seed_glb(&s, glb, sizeof glb);
    static uint8_t good[1 << 20];
    memcpy(good, glb, good_n);
    model(root, "ct", "Clownfish", good, good_n);
    seed_make(&s, 3);                                   /* textured */
    size_t tex_n = seed_glb(&s, glb, sizeof glb);
    model(root, "ct", "Boat", glb, tex_n);
    GltfModel boat_ref;
    char err[200];
    CHECK(gltf_parse_glb(glb, tex_n, &boat_ref, err, sizeof err) == 0 && modelblob_fit_images(&boat_ref) == 0, "in-process parse of the textured model");
    /* garbage after a header that the installer accepts (ts_glb_header_ok) */
    uint8_t junk[4096];
    for (size_t i = 0; i < sizeof junk; i++) junk[i] = (uint8_t)(i * 131 + 7);
    memcpy(junk, "glTF", 4); junk[4] = 2; junk[5] = junk[6] = junk[7] = 0;
    junk[8] = sizeof junk & 255; junk[9] = (sizeof junk >> 8) & 255; junk[10] = junk[11] = 0;
    CHECK(ts_glb_header_ok(junk, sizeof junk), "the junk passes the installer's header check (only lord-model reads further)");
    model(root, "ct", "Shark", junk, sizeof junk);
    /* a JSON that lies about its buffer */
    seed_make(&s, 1);
    char *lie = strstr(s.json, "\"byteLength\":");
    if (lie) memcpy(lie, "\"byteLengtx\":", 13);
    size_t lie_n = seed_glb(&s, glb, sizeof glb);
    model(root, "ct", "Tuna", glb, lie_n);
    model(root, "ct", "Koi", good, 12);                 /* truncated */
    /* a link to a good model (outside the theme) */
    snprintf(p, sizeof p, "%s/outside.glb", root);
    put_file(p, good, good_n);
    snprintf(q, sizeof q, "%s/ct/assets/aquarium/Goldfish.glb", root);
    CHECK(symlink(p, q) == 0, "symlink");
    snprintf(q, sizeof q, "%s/ct/assets/aquarium/Betta.glb", root);
    CHECK(mkfifo(q, 0600) == 0, "fifo");
    snprintf(q, sizeof q, "%s/ct/assets/aquarium/Worm.glb", root);
    mkdir(q, 0700);                                     /* a folder */
    snprintf(q, sizeof q, "%s/ct/assets/aquarium/Puffer.glb", root);
    int fd = open(q, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    CHECK(fd >= 0 && ftruncate(fd, (off_t)TS_FILE_MAX + 1) == 0, "sparse oversize file");
    if (fd >= 0) { if (pwrite(fd, good, 12, 0) != 12) CHECK(0, "pwrite"); close(fd); }
    model(root, "ct", "NotAKind", good, good_n);        /* never asked for */

    unsigned g0 = aquacomm_generation();
    aquacomm_set_theme(root, "ct");
    CHECK(aquacomm_active() && aquacomm_generation() != g0, "a community theme that supports the cube is active");
    double t0 = mono_ms();
    int ready = aquacomm_prefetch(NAMES, NN, AQUACOMM_BUDGET_MS);
    double el = mono_ms() - t0;
    AquaCommStats st;
    aquacomm_stats(&st);
    printf("  prefetch: %d ready in %.0f ms (shipped %d, ok %d, refused %d, skipped %d)\n", ready, el, st.shipped, st.ok, st.refused, st.skipped);
    CHECK(ready == 2 && st.ok == 2, "the two good models are read through lord-model");
    CHECK(st.refused == 7 && st.skipped == 0, "seven hostile files refused, none skipped");
    CHECK(aquacomm_prefetch(NAMES, NN, AQUACOMM_BUDGET_MS) == 2, "a second prefetch in the same generation does nothing");
    GltfModel m, ref;
    CHECK(gltf_parse_glb(good, good_n, &ref, err, sizeof err) == 0 && modelblob_fit_images(&ref) == 0, "in-process parse");
    CHECK(aquacomm_take("Clownfish", &m) == 0 && same(&m, &ref) && m.has_skin, "Clownfish: lord-model's model is the in-process one");
    gltf_free(&m);
    gltf_free(&ref);
    CHECK(aquacomm_take("Clownfish", &m) == -1 && m.nprims == 0, "a model is taken once");
    CHECK(aquacomm_take("Boat", &m) == 0 && same(&m, &boat_ref) && m.nimages == boat_ref.nimages, "Boat (textured) through lord-model");
    gltf_free(&m);
    gltf_free(&boat_ref);
    static const char *const refused[] = { "Shark", "Tuna", "Koi", "Goldfish", "Betta", "Worm", "Puffer", "Tang", "NotAKind", "../ct/theme", NULL };
    for (int i = 0; refused[i]; i++) {
        char what[96];
        snprintf(what, sizeof what, "%s: no community model (the official one is drawn)", refused[i]);
        CHECK(aquacomm_take(refused[i], &m) == -1, what);
        gltf_free(&m);
    }
    CHECK(aquacomm_take(NULL, &m) == -1, "NULL name");

    /* ---- names that would leave the folder are never opened ---- */
    {
        const char *bad[] = { "../../outside", "a/b", "", "x.glb", NULL };
        aquacomm_set_theme(root, "ct");
        int r = aquacomm_prefetch(bad, 4, 1000);
        aquacomm_stats(&st);
        CHECK(r == 0 && st.ok == 0, "names with \"/\", \"..\" or an extension read nothing");
    }

    /* ---- a link for a folder of the theme ---- */
    mk(root, "lk"); theme_json(root, "lk", 1);
    snprintf(p, sizeof p, "%s/ct/assets", root);
    snprintf(q, sizeof q, "%s/lk/assets", root);
    CHECK(symlink(p, q) == 0, "symlink folder");
    aquacomm_set_theme(root, "lk");
    CHECK(aquacomm_active(), "lk active");
    aquacomm_prefetch(NAMES, NN, 1000);
    aquacomm_stats(&st);
    CHECK(st.ok == 0, "assets/ as a link: nothing is read through it");
    mk(root, "lk2"); mk(root, "lk2/assets"); theme_json(root, "lk2", 1);
    snprintf(p, sizeof p, "%s/ct/assets/aquarium", root);
    snprintf(q, sizeof q, "%s/lk2/assets/aquarium", root);
    CHECK(symlink(p, q) == 0, "symlink folder 2");
    aquacomm_set_theme(root, "lk2");
    aquacomm_prefetch(NAMES, NN, 1000);
    aquacomm_stats(&st);
    CHECK(st.ok == 0, "assets/aquarium/ as a link: nothing is read through it");

    /* ---- no "cube" in "supports", a missing or bad id, the theme folder itself a link ---- */
    mk(root, "nc"); mk(root, "nc/assets"); mk(root, "nc/assets/aquarium");
    theme_json(root, "nc", 0);
    model(root, "nc", "Clownfish", good, good_n);
    aquacomm_set_theme(root, "nc");
    CHECK(!aquacomm_active() && aquacomm_prefetch(NAMES, NN, 1000) == 0 && aquacomm_take("Clownfish", &m) == -1,
          "a theme without \"cube\" in \"supports\": its models are never read");
    aquacomm_set_theme(root, "nope");
    CHECK(!aquacomm_active(), "an id not installed");
    aquacomm_set_theme(root, "../ct");
    CHECK(!aquacomm_active(), "a bad id");
    aquacomm_set_theme("relative/root", "ct");
    CHECK(!aquacomm_active(), "a relative themes folder");
    snprintf(p, sizeof p, "%s/ct", root);
    snprintf(q, sizeof q, "%s/ctlink", root);
    CHECK(symlink(p, q) == 0, "symlink theme");
    aquacomm_set_theme(root, "ctlink");
    CHECK(!aquacomm_active(), "the theme's folder as a link");
    chmod(root, 0777);
    aquacomm_set_theme(root, "ct");
    CHECK(!aquacomm_active() || aquacomm_prefetch(NAMES, NN, 1000) == 0, "a themes folder writable by others: nothing read");
    chmod(root, 0700);

    /* ---- the budget: a helper that hangs ---- */
    snprintf(p, sizeof p, "%s/hang.sh", root);
    {
        const char *body = "#!/bin/sh\nexec /bin/sleep 30\n";
        put_file(p, body, strlen(body));
        chmod(p, 0755);
    }
    for (int i = 0; i < NN; i++) {
        snprintf(q, sizeof q, "%s/ct/assets/aquarium/%s.glb", root, NAMES[i]);
        if (unlink(q) && errno == EISDIR) rmdir(q);
        rmdir(q);
        model(root, "ct", NAMES[i], good, good_n);
    }
    lordmodel_set_bin(p);
    aquacomm_set_theme(root, "ct");
    t0 = mono_ms();
    ready = aquacomm_prefetch(NAMES, NN, 600);
    el = mono_ms() - t0;
    aquacomm_stats(&st);
    printf("  hung helper: %.0f ms, skipped %d, refused %d\n", el, st.skipped, st.refused);
    CHECK(ready == 0 && el < 1500, "a hung helper costs at most the budget for all the models together");
    CHECK(st.skipped + st.refused == st.shipped && st.skipped >= LORDMODEL_JOBS_MAX, "every model skipped, the running ones killed");
    lordmodel_set_bin(real);

    /* ---- generations ---- */
    unsigned g1 = aquacomm_generation();
    aquacomm_set_theme(NULL, NULL);
    unsigned g2 = aquacomm_generation();
    aquacomm_set_theme(NULL, NULL);
    CHECK(g2 != g1 && aquacomm_generation() == g2 && !aquacomm_active(), "back to an official theme: a new generation once, then none");
    aquacomm_set_theme(root, "ct");
    CHECK(aquacomm_generation() != g2 && aquacomm_prefetch(NAMES, NN, AQUACOMM_BUDGET_MS) == NN, "the same theme started again: read again (all good now)");
    aquacomm_set_theme(NULL, NULL);                     /* frees what was not taken */

    char cmd[1200];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
    if (system(cmd)) {}
    printf("%s: %d passed, %d failed\n", fail ? "FAILED" : "ok", pass, fail);
    return fail ? 1 : 0;
}
