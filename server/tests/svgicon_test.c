/* svgicon_test.c — an SVG icon that lord-media didn't answer for is asked again, and what limits it. The real
 * src/media/svgicon.c and image cache; media_job only writes down what was asked, and the clock is the test's. */
#include "../src/media/svgicon.h"
#include "../src/media/media_int.h"
#include "../src/iconfind.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

Ui ui;
void node_invalidate(Node *n) { (void)n; }
void canvas_blit(Canvas *c, const uint32_t *src, int sw, int sh, int x, int y, float r, float opacity, int opaque) { (void)c; (void)src; (void)sw; (void)sh; (void)x; (void)y; (void)r; (void)opacity; (void)opaque; }
int iconfind_svg_allowed(const char *real, const char *home) { (void)home; size_t n = strlen(real); return n > 4 && !strcmp(real + n - 4, ".svg"); }

static int jobs, full;
static char last[8192];
int media_job(int bg, int kind, int purpose, const int *fds, int nfds, int64_t a, int64_t b, const char *params, const char *tmp, const char *dst, int src) {
    (void)bg; (void)kind; (void)purpose; (void)a; (void)b; (void)tmp; (void)dst; (void)src;
    for (int i = 0; i < nfds; i++) close(fds[i]);
    if (full) return -1;
    snprintf(last, sizeof last, "%s", params);
    return ++jobs;
}

static int bad, good;
static void ok(int c, const char *what) { if (c) good++; else { bad++; printf("FAIL: %s\n", what); } }
static int shown(Image *i) { int w, h; return image_ready_px(i, &w, &h) != NULL; }
static const uint32_t px[4] = { 0xff000000, 0xffffffff, 0, 0 };

/* every job from `from` on gets no answer until nothing more is asked for in an hour; how many there were */
static int hang(double *t) {
    int n = 0;
    double end = *t + 3600e3;
    while (*t < end) {
        double d = svgicon_timeout(*t, 0);
        if (d < 0) break;
        *t += d > 0 ? d : 0;
        int j = jobs;
        svgicon_tick(*t, 0);
        if (jobs == j) { if (d <= 0) { ok(0, "a timeout of 0 with nothing to ask: the loop would spin"); break; } continue; }
        n++;
        *t += 3000;
        svgicon_late(last, *t);
    }
    return n;
}

int main(void) {
    char dir[] = "/tmp/svgicon-test-XXXXXX", p[8][64];
    if (!mkdtemp(dir)) return 1;
    for (int i = 0; i < 8; i++) {
        snprintf(p[i], sizeof p[i], i == 1 ? "%s/a:b c%d.svg" : "%s/i%d.svg", dir, i);
        FILE *f = fopen(p[i], "w");
        if (!f) return 1;
        fputs("<svg/>", f);
        fclose(f);
    }
    svgicon_enable();
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    double t = ts.tv_sec * 1e3;

    /* no answer the first time, one the second: it's drawn, by itself, without anybody showing it again */
    Image *a = svgicon_get(p[0], 24, 0xff8000);
    ok(jobs == 1 && svgicon_timeout(t, 0) < 0, "asked once, nothing waits");
    svgicon_late(last, t);
    ok(svgicon_timeout(t, 0) > 0, "no answer: it waits for its turn");
    svgicon_tick(t + 100, 0);
    ok(jobs == 1, "not asked again at once");
    double d = svgicon_timeout(t, 0);
    svgicon_tick(t + d, 1);
    ok(jobs == 1 && svgicon_timeout(t + d, 1) < 0, "not while lord-media is busy with something else, and without waking for it");
    svgicon_tick(t + d, 0);
    ok(jobs == 2, "asked again when its wait is over");
    svgicon_tick(t + d, 0);
    ok(jobs == 2, "once");
    svgicon_done(last, 2, 2, px);
    ok(shown(a) && svgicon_timeout(t + d, 0) < 0, "and drawn");
    image_release(a);

    /* lord-media refused the file: never again */
    t += 60e3;
    a = svgicon_get(p[1], 48, -1);
    int j = jobs;
    svgicon_done(last, 0, 0, NULL);
    ok(svgicon_timeout(t, 0) < 0, "a refused file waits for nothing");
    svgicon_tick(t + 1e7, 0);
    Image *b = svgicon_get(p[1], 48, -1);
    ok(jobs == j && b == a && !shown(a), "and isn't asked for again, shown again or not");
    image_release(a); image_release(b);

    /* a file that always hangs it: a few tries, further and further apart, and then none, however often it's shown */
    a = svgicon_get(p[2], 48, -1);
    double t0 = t;
    svgicon_late(last, t);
    int n = hang(&t);
    ok(n == 4, "a file that always hangs it: four more tries");
    ok(t - t0 > 360e3, "over more than six minutes");
    j = jobs;
    for (int i = 0; i < 50; i++) { b = svgicon_get(p[2], 48, -1); image_release(a); a = b; svgicon_tick(t += 60e3, 0); }
    ok(jobs == j && svgicon_timeout(t, 0) < 0, "none after, shown again fifty times");
    image_release(a);

    /* shown and hidden over and over while it's being made: one job, and its tries still count */
    j = jobs;
    for (int i = 0; i < 50; i++) image_release(svgicon_get(p[3], 48, -1));
    ok(jobs == j + 1, "shown and hidden fifty times before the answer: one job");
    svgicon_late(last, t);
    ok(svgicon_timeout(t, 0) < 0, "nobody shows it: it isn't asked for");
    svgicon_tick(t += 1e6, 0);
    ok(jobs == j + 1, "nor by a later pass");
    a = svgicon_get(p[3], 48, -1);
    ok(svgicon_timeout(t, 0) == 0, "shown again after its wait: asked for at once");
    n = hang(&t);
    ok(n == 4, "with the tries it had left");
    image_release(a);
    a = svgicon_get(p[3], 64, -1);
    svgicon_done(last, 2, 2, px);
    ok(shown(a), "another size is another picture");
    image_release(a);
    a = svgicon_get(p[7], 48, -1);
    image_release(a);
    svgicon_done(last, 2, 2, px);
    j = jobs;
    a = svgicon_get(p[7], 48, -1);
    ok(jobs == j && shown(a), "hidden before the answer: it's there when shown again");
    image_release(a);

    /* several at once: one try at a time, rested after a silent one, so new icons are never behind a row of retries */
    Image *im[3];
    for (int i = 0; i < 3; i++) { im[i] = svgicon_get(p[4 + i], 48, -1); svgicon_late(last, t); }
    j = jobs;
    t += 20e3;
    svgicon_tick(t, 0);
    ok(jobs == j + 1, "three waiting: one is asked for");
    t += 3000;
    svgicon_late(last, t);
    svgicon_tick(t, 0);
    ok(jobs == j + 1 && svgicon_timeout(t, 0) >= 3000, "no answer: the others rest too, longer than it took");
    t += svgicon_timeout(t, 0);
    svgicon_tick(t, 0);
    svgicon_done(last, 2, 2, px);
    svgicon_tick(t, 0);
    ok(jobs == j + 3, "one that answers: the next follows");
    svgicon_done(last, 2, 2, px);

    for (int i = 0; i < 3; i++) image_release(im[i]);

    /* what is asked for again is looked at again */
    t += 60e3;
    a = svgicon_get(p[4], 32, -1);
    svgicon_late(last, t);
    char away[96];
    snprintf(away, sizeof away, "%s/moved", dir);
    rename(p[4], away);
    ok(!symlink(away, p[4]), "a link in its place");
    j = jobs;
    t += 20e3;
    svgicon_tick(t, 0);
    ok(jobs == j, "a link put in its place isn't followed");
    ok(svgicon_timeout(t, 0) < 0, "nor waited for");
    image_release(a);

    /* the queue is full: that says nothing of the file */
    full = 1;
    a = svgicon_get(p[5], 40, -1);
    clock_gettime(CLOCK_MONOTONIC, &ts);
    t = ts.tv_sec * 1e3 + 1000;
    ok(svgicon_timeout(t, 0) > 0, "no room in the queue: asked for later");
    full = 0;
    image_release(a);

    unlink(away);
    for (int i = 0; i < 8; i++) unlink(p[i]);
    rmdir(dir);
    printf("svgicon-test: %d passed, %d failed\n", good, bad);
    return bad != 0;
}
