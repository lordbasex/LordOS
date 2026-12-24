/* busywatch_test.c — (0.8.10.5) when the session's log says the main thread stayed busy, and what (src/busywatch.h). */
#include "../src/busywatch.h"
#include <string.h>

static int checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #c); } } while (0)

int main(void) {
    BusyWatch w = { 0 };
    BusyTotals t = { 0 }, d;
    double ms = 0, now = 1000;
    char line[512];
    CHECK(!busy_due(&w, now, &t, &d, &ms));                     /* the first call only starts the window */
    t.cpu = 9000; CHECK(!busy_due(&w, now + 5000, &t, &d, &ms));  /* the window isn't over */
    t.cpu = 3000; now += 10000; CHECK(!busy_due(&w, now, &t, &d, &ms));     /* 30 % of a core: nothing to say */
    t.cpu += 7000; t.js += 1500; t.layout += 100; t.paint += 5000; t.frames += 600; t.painted += 590; t.mpx += 1200; t.apps += 580;
    now += 10000;
    CHECK(busy_due(&w, now, &t, &d, &ms));
    CHECK(ms == 10000 && d.cpu == 7000 && d.painted == 590);
    busy_line(line, sizeof line, &d, ms, "org.example.app 58 a second (a new size)");
    CHECK(strstr(line, "70 % of a core for 10 s: JavaScript 15, layout 1, paint 50;") != NULL);
    CHECK(strstr(line, "60 frames, 59 repainting the desktop (120.0 Mpx)") != NULL);
    CHECK(strstr(line, "58 app changes that repaint: org.example.app") != NULL);
    int said = 0;                                               /* still as busy: a line every five minutes */
    for (int i = 0; i < 60; i++) { now += 10000; t.cpu += 7000; said += busy_due(&w, now, &t, &d, &ms); }
    CHECK(said == 2);
    now += 3600e3; t.cpu += 3000e3; CHECK(!busy_due(&w, now, &t, &d, &ms));   /* back from a suspend */
    busy_line(line, sizeof line, &(BusyTotals){ .cpu = 5000 }, 10000, "");
    CHECK(strstr(line, "0 app changes that repaint") && line[strlen(line) - 1] == 't');
    CHECK(busy_line(line, 20, &d, ms, "x") > 20 && strlen(line) == 19);
    printf("busywatch-test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
