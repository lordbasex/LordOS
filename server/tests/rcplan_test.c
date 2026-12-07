/* rcplan_test.c — which app scopes are out of sight long enough for a reclaim (src/wl/rcplan.h), on a made-up clock: a
 * scope with a window in sight is never due; out of sight it is due after the mark, once, and again only after it was
 * in sight; a scope first met out of sight counts from then; one window in sight keeps the whole scope; a scope with
 * no window left stays known (closed into the background); a hold (audio, capture) counts as in sight; "again" makes
 * it due on a later pass; forgotten scopes go; a full table makes room.
 *
 *   make -C server build/rcplan-test        (also in `make test`) */
#include "../src/wl/rcplan.h"

#include <stdio.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static RcPlan p;
static const char *W = "app-lordos-lordos-web-chat.scope", *L = "app-lordos-featherpad.scope";

static void pass(double t, int w_visible, int w_second_visible, int l_present, int l_visible) {
    rcplan_begin(&p);
    rcplan_seen(&p, W, w_visible, t);
    if (w_second_visible >= 0) rcplan_seen(&p, W, w_second_visible, t);
    if (l_present) rcplan_seen(&p, L, l_visible, t);
}

int main(void) {
    const double H = 900;
    pass(0, 1, -1, 1, 1);
    CHECK(!rcplan_due(&p, 0, H), "in sight: nothing due");
    pass(10, 0, -1, 1, 0);
    CHECK(!rcplan_due(&p, H - 1, H), "out of sight since 0 (last seen at 0): not before the mark");
    pass(H + 5, 0, -1, 1, 0);
    const char *d1 = rcplan_due(&p, H + 5, H), *d2 = rcplan_due(&p, H + 5, H);
    CHECK(d1 && d2 && strcmp(d1, d2) && !rcplan_due(&p, H + 5, H), "both due once the mark passed, each once");
    pass(2 * H, 0, -1, 1, 0);
    CHECK(!rcplan_due(&p, 3 * H, H), "asked: not due again while still out of sight");
    pass(3 * H, 1, -1, 1, 0);
    CHECK(!rcplan_due(&p, 3 * H, H), "W back in sight");
    pass(4 * H + 1, 0, -1, 0, 0);       /* W hidden again since 3H; L's window gone (closed into the background) */
    const char *d = rcplan_due(&p, 4 * H + 1, H);
    CHECK(d && !strcmp(d, W) && !rcplan_due(&p, 4 * H + 1, H), "W due again after being in sight; L stays asked: %s", d ? d : "none");

    memset(&p, 0, sizeof p);
    pass(100, 0, 1, 0, 0);
    CHECK(!rcplan_due(&p, 100 + 2 * H, H), "one window of the scope in sight keeps it");
    pass(200, 0, 0, 0, 0);
    CHECK(!rcplan_due(&p, 100 + H - 1, H) && rcplan_due(&p, 100 + H, H), "counted from when it was last in sight (100)");

    memset(&p, 0, sizeof p);
    pass(50, 0, -1, 0, 0);
    CHECK(!rcplan_due(&p, 50 + H - 1, H), "first met out of sight: counts from then");
    pass(60, 0, -1, 0, 0);
    rcplan_hold(&p, W, 60);
    CHECK(!rcplan_due(&p, 60 + H, H), "a hold counts as in sight");
    rcplan_begin(&p);
    CHECK(!rcplan_due(&p, 60 + H - 1, H), "and the mark counts from the hold");
    const char *e = rcplan_due(&p, 60 + H, H);
    CHECK(e && !strcmp(e, W), "due a mark after the hold");
    rcplan_again(&p, W);
    CHECK(rcplan_due(&p, 60 + H, H) != NULL, "again: due on the next pass");
    rcplan_forget(&p, W);
    CHECK(p.n == 0 && !rcplan_due(&p, 1e9, H), "forgotten");
    rcplan_begin(&p);
    rcplan_hold(&p, L, 0);
    CHECK(p.n == 0 && !rcplan_due(&p, 1e9, H), "a hold alone (a sound stream of an app with no Wayland window, an X11 app) adds no scope");

    memset(&p, 0, sizeof p);
    char name[64];
    for (int i = 0; i < RCPLAN_MAX + 5; i++) {
        snprintf(name, sizeof name, "app-lordos-app%d.scope", i);
        rcplan_seen(&p, name, 1, i);
    }
    CHECK(p.n == RCPLAN_MAX, "the table stays at its size: %d", p.n);
    int has_last = 0, has_first = 0;
    for (int i = 0; i < p.n; i++) {
        if (!strcmp(p.s[i].name, "app-lordos-app68.scope")) has_last = 1;
        if (!strcmp(p.s[i].name, "app-lordos-app0.scope")) has_first = 1;
    }
    CHECK(has_last && !has_first, "the one seen longest ago made room");
    char longname[RCPLAN_NAME + 10];
    memset(longname, 'a', sizeof longname - 1);
    longname[sizeof longname - 1] = 0;
    int n0 = p.n;
    rcplan_seen(&p, longname, 0, 1);
    rcplan_seen(&p, "", 0, 1);
    CHECK(p.n == n0, "a name too long or empty is not kept");

    printf("rcplan-test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
