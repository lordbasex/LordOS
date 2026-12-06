/* webrest_test.c — what a web app gives back while its window is out of sight (src/web/webrest.h), on a made-up clock:
 * shown is shown whatever else holds; hidden at once and nothing more without the app's switch; with it, discarded at
 * WEBREST_DISCARD_MS and not before, never on another site (a sign-in), while busy, playing audio or capturing;
 * webrest_next says when the tier changes by time alone; a clock that went back is not "out of sight for a negative
 * time".
 *
 *   make -C server build/webrest-test        (also in `make test`) */
#include "../src/web/webrest.h"

#include <stdio.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void) {
    const double t0 = 1000000;
    WebRestIn in = { .visible = 1, .hidden_since = t0, .discard = 1 };
    CHECK(webrest_tier(&in, t0 + 1e9) == WEBREST_SHOWN, "visible is shown, however long ago it was hidden");
    CHECK(webrest_next(&in, t0) < 0, "nothing to wait for while shown");
    CHECK(webrest_tier(NULL, t0) == WEBREST_SHOWN && webrest_next(NULL, t0) < 0, "no input: shown");

    in.visible = 0;
    in.discard = 0;
    CHECK(webrest_tier(&in, t0) == WEBREST_HIDDEN, "hidden at once");
    CHECK(webrest_tier(&in, t0 + 1e9) == WEBREST_HIDDEN, "and nothing more without the switch, however long");
    CHECK(webrest_next(&in, t0) < 0, "nothing to wait for without the switch");

    in.discard = 1;
    CHECK(webrest_tier(&in, t0 + WEBREST_DISCARD_MS - 1) == WEBREST_HIDDEN, "with the switch: hidden until the mark");
    CHECK(webrest_next(&in, t0 + 10) == t0 + WEBREST_DISCARD_MS, "the next change is the mark");
    CHECK(webrest_tier(&in, t0 + WEBREST_DISCARD_MS) == WEBREST_DISCARD, "discarded at the mark");
    CHECK(webrest_next(&in, t0 + WEBREST_DISCARD_MS) < 0, "nothing further after discarding");
    CHECK(webrest_tier(&in, t0 - 5000) == WEBREST_HIDDEN, "a clock before hidden_since: just hidden");

    in.outside = 1;
    CHECK(webrest_tier(&in, t0 + 1e9) == WEBREST_HIDDEN && webrest_next(&in, t0) < 0, "never discarded on another site (a sign-in)");
    in.outside = 0;
    in.busy = 1;
    CHECK(webrest_tier(&in, t0 + 1e9) == WEBREST_HIDDEN && webrest_next(&in, t0) < 0, "never discarded while busy (a download, a menu)");
    in.busy = 0;
    in.audio = 1;
    CHECK(webrest_tier(&in, t0 + 1e9) == WEBREST_HIDDEN && webrest_next(&in, t0) < 0, "never discarded while playing audio");
    in.audio = 0;
    in.capture = 1;
    CHECK(webrest_tier(&in, t0 + 1e9) == WEBREST_HIDDEN && webrest_next(&in, t0) < 0, "never discarded while capturing");
    in.capture = 0;
    CHECK(webrest_tier(&in, t0 + 1e9) == WEBREST_DISCARD, "discarded once nothing holds it");
    in.visible = 1;
    CHECK(webrest_tier(&in, t0 + 1e9) == WEBREST_SHOWN, "shown again: straight back from any tier");

    in.visible = 0;
    in.discard_ms = 2000;
    CHECK(webrest_tier(&in, t0 + 1999) == WEBREST_HIDDEN && webrest_tier(&in, t0 + 2000) == WEBREST_DISCARD && webrest_next(&in, t0) == t0 + 2000,
          "a shorter mark when given (the engine check)");
    in.discard_ms = 0;

    CHECK(!strcmp(webrest_name(WEBREST_HIDDEN), "hidden") && !strcmp(webrest_name(WEBREST_DISCARD), "discarded") && !strcmp(webrest_name(42), "?"),
          "names");

    printf("webrest-test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
