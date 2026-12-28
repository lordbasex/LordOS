/* droidlink_test.c — what may open LordOS's Bluetooth settings from Android's Settings (src/droid/droidlink.h): each limit
 * refuses on its own. */
#include "../src/droid/droidlink.h"
#include <stdio.h>

static int bad, n;
#define EQ(a, b) do { int x = (a), y = (b); n++; if (x != y) { printf("FAIL line %d: %s is \"%s\", not \"%s\"\n", __LINE__, #a, dlnk_word(x), dlnk_word(y)); bad++; } } while (0)

static DlnkAsk good(uint32_t serial) { return (DlnkAsk){ .settings = 1, .focused = 1, .has_serial = 1, .serial = serial, .surf = 7 }; }

int main(void) {
    DroidLink l = { 0 };
    DlnkAsk q = good(100);
    double t = 1e6;

    EQ(dlnk_ask(&l, &q, t), DLNK_E_CLICK);                      /* nobody clicked */
    dlnk_click(&l, 100, 7, t);
    EQ(dlnk_ask(&l, &q, t + 50), DLNK_OPEN);
    EQ(dlnk_ask(&l, &q, t + 60), DLNK_E_CLICK);                 /* a click counts once */

    /* the click's age, the window it was in, its serial */
    t += 10000;
    dlnk_click(&l, 101, 7, t);
    q = good(101);
    EQ(dlnk_ask(&l, &q, t + DLNK_CLICK_MS + 1), DLNK_E_CLICK);
    dlnk_click(&l, 102, 8, t);                                  /* another Android window */
    q = good(102);
    EQ(dlnk_ask(&l, &q, t + 10), DLNK_E_CLICK);
    dlnk_click(&l, 103, 7, t);
    q = good(104);                                              /* a serial that was no click (a focus change, a guess) */
    EQ(dlnk_ask(&l, &q, t + 10), DLNK_E_CLICK);
    q = good(103);
    EQ(dlnk_ask(&l, &q, t - 10), DLNK_E_CLICK);                 /* a click from later on */
    q.has_serial = 0;
    EQ(dlnk_ask(&l, &q, t + 10), DLNK_E_CLICK);
    q = good(103);
    EQ(dlnk_ask(&l, &q, t + DLNK_CLICK_MS), DLNK_OPEN);         /* the last moment */

    /* who asks: each refusal with everything else right; the click is used up */
    t += 10000;
    dlnk_click(&l, 110, 7, t);
    q = good(110); q.settings = 0;
    EQ(dlnk_ask(&l, &q, t), DLNK_E_WINDOW);
    q = good(110); q.surf = 0;
    EQ(dlnk_ask(&l, &q, t), DLNK_E_WINDOW);
    q = good(110); q.focused = 0;
    EQ(dlnk_ask(&l, &q, t), DLNK_E_FOCUS);
    q = good(110);
    EQ(dlnk_ask(&l, &q, t), DLNK_E_CLICK);
    dlnk_click(&l, 111, 7, t);
    q = good(111); q.agent = 1;
    EQ(dlnk_ask(&l, &q, t), DLNK_E_AGENT);
    q.agent = 0;
    EQ(dlnk_ask(&l, &q, t), DLNK_E_CLICK);

    /* the composer's question whether this LordOS knows the link: no serial, no window; nothing is used up */
    dlnk_click(&l, 120, 7, t);
    q = (DlnkAsk){ 0 };
    EQ(dlnk_ask(&l, &q, t), DLNK_E_PROBE);
    q = good(120);
    EQ(dlnk_ask(&l, &q, t), DLNK_OPEN);

    /* one click has a serial for each wl_pointer: it still opens once */
    t += 10000;
    dlnk_click(&l, 130, 7, t);
    dlnk_click(&l, 131, 7, t);
    q = good(130);
    EQ(dlnk_ask(&l, &q, t), DLNK_OPEN);
    q = good(131);
    EQ(dlnk_ask(&l, &q, t + DLNK_GAP_MS - 1), DLNK_E_CLICK);

    /* once every 3 s, five a minute, with a real click each time */
    DroidLink r = { 0 };
    double t0 = 5e6;
    uint32_t s = 200;
#define TRY(at, want) do { dlnk_click(&r, ++s, 7, at); q = good(s); EQ(dlnk_ask(&r, &q, at), want); } while (0)
    TRY(t0, DLNK_OPEN);
    TRY(t0 + DLNK_GAP_MS - 1, DLNK_E_RATE);
    TRY(t0 + DLNK_GAP_MS, DLNK_OPEN);
    TRY(t0 + 2 * DLNK_GAP_MS, DLNK_OPEN);
    TRY(t0 + 3 * DLNK_GAP_MS, DLNK_OPEN);
    TRY(t0 + 4 * DLNK_GAP_MS, DLNK_OPEN);
    TRY(t0 + 5 * DLNK_GAP_MS, DLNK_E_RATE);
    TRY(t0 + DLNK_WINDOW_MS - 1, DLNK_E_RATE);
    TRY(t0 + DLNK_WINDOW_MS, DLNK_OPEN);                        /* the first one is a minute old */
    TRY(t0 + DLNK_WINDOW_MS + DLNK_GAP_MS - 1, DLNK_E_RATE);
    int open = 0;                                               /* a click every 100 ms for ten minutes */
    DroidLink f = { 0 };
    for (double a = 0; a < 600000; a += 100) { dlnk_click(&f, ++s, 7, 1e7 + a); q = good(s); open += dlnk_ask(&f, &q, 1e7 + a) == DLNK_OPEN; }
    n++;
    if (open != 50) { printf("FAIL: %d openings in ten minutes, not 50\n", open); bad++; }

    printf("droidlink-test: %d checks, %d failed\n", n, bad);
    return bad != 0;
}
