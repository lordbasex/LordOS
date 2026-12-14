/* input_resync_test.c — input_dispatch after the kernel's queue overflowed (SYN_DROPPED), over a pipe standing for the
 * device (its EVIOCGKEY fails: nothing is known down, so every key we delivered down gets its release). What reaches
 * the handler: never a made-up press; the events up to the drop's SYN_REPORT skipped; a release for each key held;
 * the key events read in the same batch after the resync (older than the kernel's answer) skipped; later, a release
 * or repeat of a key never delivered down goes no further; motion still passes. */
#include "../src/input.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>

static struct input_event got[256];
static int ngot;
static void cb(void *ud, const InputDevice *d, const struct input_event *ev) { (void)ud; (void)d; if (ngot < 256) got[ngot++] = *ev; }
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
    puts(fails ? "input-resync-test: FAILED" : "input-resync-test: ok");
    return fails != 0;
}
