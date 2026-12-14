/* input_resync_test.c — input_dispatch after the kernel's queue overflowed (SYN_DROPPED), over a pipe standing for the
 * device (its EVIOCGKEY fails: nothing is known down, so every key we delivered down gets its release). What reaches
 * the handler: never a made-up press; the events up to the drop's SYN_REPORT skipped; a release for each key held;
 * the key events read in the same batch after the resync (older than the kernel's answer) skipped; later, a release
 * or repeat of a key never delivered down goes no further; motion still passes. A tablet's pen and a clickpad get the
 * same: their drivers see the drop and its SYN_REPORT, then the releases (tip up and out of proximity, the click's
 * button up: no drag left going). */
#include "../src/input.h"
#include "../src/tablet.h"
#include "../src/tp/tp.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>

static struct input_event got[256];
static int ngot;
static TabFrame tfr[16][2];
static int ntfr, tbtn_up[3], tbtn_down[3];
static void tp_btn(void *ud, int button, int down) { (void)ud; if (button >= 0 && button < 3) (down ? tbtn_down : tbtn_up)[button]++; }
static void cb(void *ud, const InputDevice *d, const struct input_event *ev) {
    (void)ud;
    if (ngot < 256) got[ngot++] = *ev;
    if (d->tab) { TabFrame f[2]; int n = tablet_event(d->tab, ev, f, NULL); for (int i = 0; i < n && ntfr < 16; i++) tfr[ntfr++][0] = f[i]; }
    if (d->tp) tp_event(d->tp, ev);
}
static int fails;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s\n", __LINE__, #x); fails++; } } while (0)
static struct input_event E(int type, int code, int value) { struct input_event e; memset(&e, 0, sizeof e); e.type = (unsigned short)type; e.code = (unsigned short)code; e.value = value; return e; }
static int keys_got(int code, int value) { int n = 0; for (int i = 0; i < ngot; i++) n += got[i].type == EV_KEY && got[i].code == code && got[i].value == value; return n; }
static int presses_of_kind(int value) { int n = 0; for (int i = 0; i < ngot; i++) n += got[i].type == EV_KEY && got[i].value == value; return n; }

static Input in;
static int wfd;
static void put(const struct input_event *e, int n) { if (write(wfd, e, sizeof *e * (size_t)n) < 0) { perror("write"); fails++; } }
static void run(void) { ngot = 0; input_dispatch(&in, 0, cb, NULL); }

int main(void) {
    int p[2];
    if (pipe(p)) return 1;
    fcntl(p[0], F_SETFL, O_NONBLOCK);
    wfd = p[1];
    in.count = 1;
    in.dev[0].fd = p[0];
    in.dev[0].keyboard = 1;
    snprintf(in.dev[0].name, sizeof in.dev[0].name, "test keyboard");

    /* Shift held and "o" typed, then the queue overflows while R is down and the mouse button is down */
    struct input_event a[] = { E(EV_KEY, KEY_LEFTSHIFT, 1), E(EV_SYN, SYN_REPORT, 0), E(EV_KEY, KEY_O, 1), E(EV_SYN, SYN_REPORT, 0),
                               E(EV_KEY, KEY_O, 0), E(EV_SYN, SYN_REPORT, 0), E(EV_KEY, KEY_R, 1), E(EV_SYN, SYN_REPORT, 0),
                               E(EV_KEY, KEY_R, 2), E(EV_SYN, SYN_REPORT, 0), E(EV_KEY, BTN_LEFT, 1), E(EV_SYN, SYN_REPORT, 0) };
    put(a, (int)(sizeof a / sizeof a[0]));
    run();
    CHECK(keys_got(KEY_LEFTSHIFT, 1) == 1 && keys_got(KEY_R, 2) == 1 && keys_got(BTN_LEFT, 1) == 1);
    /* the drop: what follows up to its SYN_REPORT is half a report; then, in the same batch, key events older than the
     * kernel's answer (V pressed: its release may have been flushed) and motion */
    struct input_event b[] = { E(EV_SYN, SYN_DROPPED, 0), E(EV_KEY, KEY_G, 1), E(EV_KEY, KEY_LEFTSHIFT, 0), E(EV_SYN, SYN_REPORT, 0),
                               E(EV_KEY, KEY_V, 1), E(EV_SYN, SYN_REPORT, 0), E(EV_REL, REL_X, 5), E(EV_SYN, SYN_REPORT, 0) };
    put(b, (int)(sizeof b / sizeof b[0]));
    run();
    CHECK(presses_of_kind(1) == 0 && presses_of_kind(2) == 0);            /* nothing made up or stale is a press */
    CHECK(keys_got(KEY_LEFTSHIFT, 0) == 1 && keys_got(KEY_R, 0) == 1 && keys_got(BTN_LEFT, 0) == 1);   /* each released once */
    CHECK(keys_got(KEY_G, 1) == 0 && keys_got(KEY_V, 1) == 0 && keys_got(KEY_O, 0) == 0);
    int rel = 0; for (int i = 0; i < ngot; i++) rel += got[i].type == EV_REL && got[i].code == REL_X && got[i].value == 5;
    CHECK(rel == 1);                                                       /* the mouse's motion still goes */
    /* the real releases arriving later (already made up, or of a press never delivered): no further; new keys work */
    struct input_event c[] = { E(EV_KEY, KEY_R, 0), E(EV_SYN, SYN_REPORT, 0), E(EV_KEY, KEY_V, 0), E(EV_KEY, KEY_V, 2), E(EV_SYN, SYN_REPORT, 0),
                               E(EV_KEY, KEY_L, 1), E(EV_SYN, SYN_REPORT, 0), E(EV_KEY, KEY_L, 2), E(EV_KEY, KEY_L, 0), E(EV_SYN, SYN_REPORT, 0) };
    put(c, (int)(sizeof c / sizeof c[0]));
    run();
    CHECK(keys_got(KEY_R, 0) == 0 && keys_got(KEY_V, 0) == 0 && keys_got(KEY_V, 2) == 0);
    CHECK(keys_got(KEY_L, 1) == 1 && keys_got(KEY_L, 2) == 1 && keys_got(KEY_L, 0) == 1);
    /* a drop whose SYN_REPORT comes in a later read (more than one batch): still skipped up to it, then resynced */
    struct input_event d1[] = { E(EV_KEY, KEY_K, 1), E(EV_SYN, SYN_REPORT, 0), E(EV_SYN, SYN_DROPPED, 0), E(EV_KEY, KEY_J, 1) };
    put(d1, 4);
    run();
    CHECK(keys_got(KEY_K, 1) == 1 && keys_got(KEY_J, 1) == 0 && keys_got(KEY_K, 0) == 0);
    struct input_event d2[] = { E(EV_KEY, KEY_J, 0), E(EV_SYN, SYN_REPORT, 0), E(EV_KEY, KEY_M, 1), E(EV_SYN, SYN_REPORT, 0) };
    put(d2, 4);
    run();
    CHECK(keys_got(KEY_K, 0) == 1 && keys_got(KEY_J, 0) == 0 && keys_got(KEY_M, 1) == 0 && presses_of_kind(1) == 0);
    /* a flood: one call reads at most 4 batches of 64, the rest at the next */
    struct input_event fl[600];
    for (int i = 0; i < 600; i++) fl[i] = E(EV_REL, REL_X, 1);
    put(fl, 600);
    run();
    CHECK(ngot == 256);
    run(); run();
    /* the device gone in the middle (read fails, the ioctl fails): nothing more, nothing made up twice */
    close(p[1]);
    run();
    CHECK(ngot == 0);
    close(p[0]);


    /* a tablet's pen drawing with its lower button held, then a drop: tip up, button up, out of proximity */
    if (pipe(p)) return 1;
    fcntl(p[0], F_SETFL, O_NONBLOCK);
    wfd = p[1];
    memset(&in, 0, sizeof in);
    in.count = 1;
    in.dev[0].fd = p[0];
    snprintf(in.dev[0].name, sizeof in.dev[0].name, "test pen");
    TabCaps tc;
    memset(&tc, 0, sizeof tc);
    tc.kind = TAB_KIND_PEN;
    tc.x = (struct input_absinfo){ .minimum = 0, .maximum = 1000 };
    tc.y = (struct input_absinfo){ .minimum = 0, .maximum = 1000 };
    tc.tools = TAB_TOOL_BIT(BTN_TOOL_PEN);
    tc.has_touch = 1;
    in.dev[0].tab = tablet_new(&tc);
    struct input_event t1[] = { E(EV_ABS, ABS_X, 500), E(EV_ABS, ABS_Y, 500), E(EV_KEY, BTN_TOOL_PEN, 1), E(EV_SYN, SYN_REPORT, 0),
                                E(EV_KEY, BTN_TOUCH, 1), E(EV_KEY, BTN_STYLUS, 1), E(EV_SYN, SYN_REPORT, 0) };
    put(t1, (int)(sizeof t1 / sizeof t1[0]));
    ntfr = 0; run();
    CHECK(ntfr == 2 && tfr[0][0].flags & TF_PROX_IN && tfr[1][0].flags & TF_DOWN && tfr[1][0].down);
    struct input_event t2[] = { E(EV_SYN, SYN_DROPPED, 0), E(EV_KEY, BTN_TOUCH, 0), E(EV_SYN, SYN_REPORT, 0),
                                E(EV_KEY, BTN_TOUCH, 1), E(EV_SYN, SYN_REPORT, 0) };
    put(t2, (int)(sizeof t2 / sizeof t2[0]));
    ntfr = 0; run();
    CHECK(presses_of_kind(1) == 0);
    CHECK(keys_got(BTN_TOUCH, 0) == 1 && keys_got(BTN_STYLUS, 0) == 1 && keys_got(BTN_TOOL_PEN, 0) == 1);
    int up = 0, out = 0, sty = 0, down_again = 0;
    for (int i = 0; i < ntfr; i++) {
        up |= (tfr[i][0].flags & TF_UP) != 0;
        out |= (tfr[i][0].flags & TF_PROX_OUT) != 0;
        down_again |= (tfr[i][0].flags & TF_DOWN) != 0;
        for (int b = 0; b < tfr[i][0].nbtn; b++) sty |= tfr[i][0].btn[b].code == BTN_STYLUS && !tfr[i][0].btn[b].down;
    }
    CHECK(up && out && sty && !down_again);
    tablet_free(in.dev[0].tab);
    close(p[1]); close(p[0]);

    /* a clickpad clicked and held (a drag), then a drop: the click's button goes up */
    if (pipe(p)) return 1;
    fcntl(p[0], F_SETFL, O_NONBLOCK);
    wfd = p[1];
    memset(&in, 0, sizeof in);
    in.count = 1;
    in.dev[0].fd = p[0];
    snprintf(in.dev[0].name, sizeof in.dev[0].name, "test touchpad");
    TpSink sink;
    memset(&sink, 0, sizeof sink);
    sink.button = tp_btn;
    tp_set_sink(&sink, NULL);
    TpCaps pc;
    memset(&pc, 0, sizeof pc);
    pc.kind = TP_KIND_TOUCHPAD;
    pc.clickpad = 1;
    pc.nslots = 2;
    pc.max_fingers = 3;
    pc.x = (struct input_absinfo){ .minimum = 0, .maximum = 3000, .resolution = 30 };
    pc.y = (struct input_absinfo){ .minimum = 0, .maximum = 2000, .resolution = 30 };
    in.dev[0].tp = tp_new(&pc);
    struct input_event c1[] = { E(EV_ABS, ABS_MT_SLOT, 0), E(EV_ABS, ABS_MT_TRACKING_ID, 7), E(EV_ABS, ABS_MT_POSITION_X, 1000),
                                E(EV_ABS, ABS_MT_POSITION_Y, 1000), E(EV_KEY, BTN_TOUCH, 1), E(EV_KEY, BTN_TOOL_FINGER, 1),
                                E(EV_SYN, SYN_REPORT, 0), E(EV_KEY, BTN_LEFT, 1), E(EV_SYN, SYN_REPORT, 0) };
    put(c1, (int)(sizeof c1 / sizeof c1[0]));
    run();
    int downs = tbtn_down[0] + tbtn_down[1] + tbtn_down[2];
    CHECK(downs == 1 && tbtn_up[0] + tbtn_up[1] + tbtn_up[2] == 0);
    struct input_event c2[] = { E(EV_SYN, SYN_DROPPED, 0), E(EV_KEY, BTN_LEFT, 0), E(EV_SYN, SYN_REPORT, 0),
                                E(EV_ABS, ABS_MT_POSITION_X, 1010), E(EV_SYN, SYN_REPORT, 0) };
    put(c2, (int)(sizeof c2 / sizeof c2[0]));
    run();
    CHECK(keys_got(BTN_LEFT, 0) == 1 && presses_of_kind(1) == 0);
    CHECK(tbtn_up[0] + tbtn_up[1] + tbtn_up[2] == 1 && tbtn_down[0] + tbtn_down[1] + tbtn_down[2] == downs);
    tp_free(in.dev[0].tp);
    close(p[1]); close(p[0]);

    puts(fails ? "input-resync-test: FAILED" : "input-resync-test: ok");
    return fails != 0;
}
