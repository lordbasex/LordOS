/* viewerinput_test.c — whose the click or the key is (sec/viewerinput.c): the person's at this computer, or a viewer's. */
#include "../src/sec/viewerinput.h"
#include <stdio.h>
static int ok, bad;
#define CHECK(c) do { if (c) ok++; else { bad++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
int main(void) {
    CHECK(!viewer_owns_input());                                /* nobody touched anything yet: what the shell does by itself */
    viewer_press(1);
    CHECK(viewer_owns_input());                                 /* and what its handler leaves for later */
    viewer_press(0);
    CHECK(!viewer_owns_input());
    /* a viewer's click waits its turn while a key of this computer goes down: it is still the viewer's */
    viewer_press(1); viewer_press(0);
    viewer_deliver(1);
    CHECK(viewer_owns_input());
    viewer_deliver(0);
    CHECK(!viewer_owns_input());
    /* a click of this computer handed over after a viewer's press: refused too, the person clicks again */
    viewer_press(0); viewer_press(1);
    viewer_deliver(0);
    CHECK(viewer_owns_input());
    printf("viewerinput-test: %d/%d\n", ok, ok + bad);
    return bad != 0;
}
