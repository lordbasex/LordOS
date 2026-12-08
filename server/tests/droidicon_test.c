/* droidicon_test.c — the plain checks of Android app icons (src/media/droidiconchk.c; AGENTS.md "Android app icons through
 * lord-media"): Android's package grammar, the structural gate of an exported icon (256 x 256 8-bit RGBA, IHDR first,
 * IDAT, IEND, every chunk inside the file, the byte cap) and a sync's count and byte caps. The scene
 * tests/android_ux_scene shows the rest with a real lord-media: org.example.broken's icon passes this gate, lord-media's
 * re-encode fails, and the app shows the generic icon. Run from server/: build/droidicon-test */
#include "media/droidiconchk.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, what) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s (line %d)\n", what, __LINE__); } } while (0)

static unsigned char *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    unsigned char *b = malloc(1 << 20);
    *n = b ? fread(b, 1, 1 << 20, f) : 0;
    fclose(f);
    return b;
}

static void put32(unsigned char *p, unsigned v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }

/* a minimal PNG: signature, IHDR (w, h, depth, type, interlace), one IDAT of idat bytes, IEND (CRCs left zero: the gate
 * doesn't read them, lord-media does) */
static size_t mkpng(unsigned char *b, unsigned w, unsigned h, int depth, int type, int interlace, size_t idat, int iend) {
    static const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    size_t o = 0;
    memcpy(b, sig, 8); o = 8;
    put32(b + o, 13); memcpy(b + o + 4, "IHDR", 4); put32(b + o + 8, w); put32(b + o + 12, h);
    b[o + 16] = (unsigned char)depth; b[o + 17] = (unsigned char)type; b[o + 18] = 0; b[o + 19] = 0; b[o + 20] = (unsigned char)interlace;
    put32(b + o + 21, 0); o += 25;
    put32(b + o, (unsigned)idat); memcpy(b + o + 4, "IDAT", 4); memset(b + o + 8, 0x55, idat); put32(b + o + 8 + idat, 0); o += 12 + idat;
    if (iend) { put32(b + o, 0); memcpy(b + o + 4, "IEND", 4); put32(b + o + 8, 0); o += 12; }
    return o;
}

int main(void) {
    /* packages */
    CHECK(droidicon_pkg_ok("org.example.melody"), "a package");
    CHECK(droidicon_pkg_ok("a.b"), "two segments");
    CHECK(droidicon_pkg_ok("A1_.b_2"), "digits and underscores after the first letter");
    const char *bad[] = { "", "nodot", ".a.b", "a.b.", "a..b", "1a.b", "a.1b", "a/b.c", "../a.b", "a.b/../c", "a.b c", "a.b\n",
                          "a.b-c", "a._b", NULL };
    for (int i = 0; bad[i]; i++) CHECK(!droidicon_pkg_ok(bad[i]), bad[i]);
    CHECK(!droidicon_pkg_ok(NULL), "NULL");
    char longp[DROIDICON_PKG_MAX + 8];
    memset(longp, 'a', sizeof longp - 1); longp[sizeof longp - 1] = 0; longp[1] = '.';
    CHECK(!droidicon_pkg_ok(longp), "too long");
    longp[DROIDICON_PKG_MAX] = 0;
    CHECK(droidicon_pkg_ok(longp), "exactly the cap");

    /* the fixtures of the scene: real exported-style icons, and the broken one that still passes the gate */
    size_t n;
    unsigned char *b = slurp("tests/android_ux_scene/icons/org.example.melody.png", &n);
    CHECK(b && droidicon_check(b, n) == NULL, "a 256 x 256 RGBA icon passes");
    free(b);
    b = slurp("tests/android_ux_scene/icons/org.example.broken.png", &n);
    CHECK(b && droidicon_check(b, n) == NULL, "the broken icon passes the gate (lord-media must refuse it)");
    free(b);

    /* made-up ones */
    unsigned char *p = calloc(1, DROIDICON_MAX_BYTES + 4096);
    size_t l = mkpng(p, 256, 256, 8, 6, 0, 64, 1);
    CHECK(droidicon_check(p, l) == NULL, "minimal good");
    CHECK(droidicon_check(p, l - 12) != NULL, "no IEND");
    CHECK(droidicon_check(p, 20) != NULL, "too short");
    CHECK(droidicon_check(NULL, 100) != NULL, "NULL");
    l = mkpng(p, 255, 256, 8, 6, 0, 64, 1); CHECK(droidicon_check(p, l) != NULL, "width 255");
    l = mkpng(p, 256, 512, 8, 6, 0, 64, 1); CHECK(droidicon_check(p, l) != NULL, "height 512");
    l = mkpng(p, 512, 512, 8, 6, 0, 64, 1); CHECK(droidicon_check(p, l) != NULL, "512 square");
    l = mkpng(p, 256, 256, 16, 6, 0, 64, 1); CHECK(droidicon_check(p, l) != NULL, "16-bit");
    l = mkpng(p, 256, 256, 8, 2, 0, 64, 1); CHECK(droidicon_check(p, l) != NULL, "RGB");
    l = mkpng(p, 256, 256, 8, 3, 0, 64, 1); CHECK(droidicon_check(p, l) != NULL, "palette");
    l = mkpng(p, 256, 256, 8, 6, 1, 64, 1); CHECK(droidicon_check(p, l) != NULL, "interlaced");
    l = mkpng(p, 256, 256, 8, 6, 0, 64, 1); p[8 + 8 + 10] = 1; CHECK(droidicon_check(p, l) != NULL, "compression 1");
    l = mkpng(p, 256, 256, 8, 6, 0, 64, 1); p[0] = 'X'; CHECK(droidicon_check(p, l) != NULL, "signature");
    l = mkpng(p, 256, 256, 8, 6, 0, 64, 1); memcpy(p + 12, "IHDX", 4); CHECK(droidicon_check(p, l) != NULL, "IHDR not first");
    l = mkpng(p, 256, 256, 8, 6, 0, 64, 1); put32(p + 33, 0x7fffffff); CHECK(droidicon_check(p, l) != NULL, "IDAT past the end");
    l = mkpng(p, 256, 256, 8, 6, 0, 64, 1); put32(p + 33, 0xffffffffu); CHECK(droidicon_check(p, l) != NULL, "IDAT length wraps");
    l = mkpng(p, 256, 256, 8, 6, 0, 0, 1); memcpy(p + 37, "tEXt", 4); CHECK(droidicon_check(p, l) != NULL, "no IDAT");
    l = mkpng(p, 256, 256, 8, 6, 0, DROIDICON_MAX_BYTES, 1); CHECK(droidicon_check(p, l) != NULL, "over the byte cap");
    l = mkpng(p, 256, 256, 8, 6, 0, DROIDICON_MAX_BYTES - 8 - 25 - 12 - 12, 1);
    CHECK(l == DROIDICON_MAX_BYTES && droidicon_check(p, l) == NULL, "exactly the byte cap");
    free(p);

    /* a sync's caps: count, bytes, the window */
    DroidBudget bg = { 0, 0, 0 };
    int took = 0;
    for (int i = 0; i < DROIDICON_COUNT_CAP + 5; i++) took += droidicon_budget_take(&bg, 1000, 100) == 0;
    CHECK(took == DROIDICON_COUNT_CAP, "the count cap");
    CHECK(droidicon_budget_take(&bg, 1000 + DROIDICON_WINDOW_MS - 1, 100) != 0, "still the same window");
    CHECK(droidicon_budget_take(&bg, 1000 + DROIDICON_WINDOW_MS, 100) == 0, "a new window");
    DroidBudget bb = { 0, 0, 0 };
    took = 0;
    for (int i = 0; i < 64; i++) took += droidicon_budget_take(&bb, 5, DROIDICON_MAX_BYTES) == 0;
    CHECK((size_t)took == DROIDICON_BYTES_CAP / DROIDICON_MAX_BYTES, "the byte cap");
    CHECK(droidicon_budget_take(&bb, 4, 1) == 0, "a clock that went back starts a new window");
    CHECK(droidicon_budget_take(NULL, 0, 1) != 0, "no budget");

    /* the cache key's hash */
    CHECK(droidicon_hash((const unsigned char *)"a", 1) != droidicon_hash((const unsigned char *)"b", 1), "hash");

    printf("droidicon-test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
