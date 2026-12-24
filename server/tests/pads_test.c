/* pads_test.c — game controllers for Android games (src/droid/pads.c), against an imitation of Android's input reader: it reads
 * the line with the same checks (padproto.h) and keeps what a game would see. No device and no Android are touched. */
#include "../src/droid/pads.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
static int fails;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s\n", __LINE__, #x); fails++; } } while (0)

/* ---- Android ---- */
static int peer = -1;
static struct { int here; PadAdd d; int key[PAD_KEYS], ax[PAD_AXES], presses[PAD_KEYS]; } a[PAD_MAX];
static int hello, frames, bad, gone;
static void android_forget(void) { memset(a, 0, sizeof a); hello = frames = bad = gone = 0; }
static void android_read(void) {
    unsigned char b[2048];
    ssize_t n;
    while ((n = recv(peer, b, sizeof b, MSG_DONTWAIT)) > 0) {
        PadAdd d; PadFrame f; int s = 0;
        if (pad_hello_ok(b, (size_t)n)) hello++;
        else if (pad_add_ok(b, (size_t)n, &d)) { memset(&a[d.slot], 0, sizeof a[0]); a[d.slot].here = 1; a[d.slot].d = d; for (int i = 0; i < PAD_AXES; i++) a[d.slot].ax[i] = pads_neutral(&d, i); }
        else if (pad_gone_ok(b, (size_t)n, &s)) { a[s].here = 0; gone++; }
        else if (n > 1 && b[1] < PAD_MAX && a[b[1]].here && pad_frame_ok(b, (size_t)n, &a[b[1]].d, &f)) {
            frames++;
            for (int i = 0; i < f.n; i++) {
                if (f.c[i].kind == EV_KEY) { a[f.slot].key[f.c[i].index] = f.c[i].value; a[f.slot].presses[f.c[i].index] += f.c[i].value; }
                else a[f.slot].ax[f.c[i].index] = f.c[i].value;
            }
        } else bad++;
    }
}
#define KEY(s, c) (android_read(), a[s].key[pad_key_index(c)])
#define PRESSES(s, c) (android_read(), a[s].presses[pad_key_index(c)])
#define AX(s, c) (android_read(), a[s].ax[pad_axis_index(c)])
static int at_rest(int s) {
    android_read();
    for (int i = 0; i < PAD_KEYS; i++) if (a[s].key[i]) return 0;
    for (int i = 0; i < PAD_AXES; i++) if (a[s].d.axes >> i & 1 && a[s].ax[i] != pads_neutral(&a[s].d, i)) return 0;
    return 1;
}
static void ask_rumble(int slot, int strong, int weak, int ms) { PadRumble r = { PAD_RUMBLE, (uint8_t)slot, (uint16_t)strong, (uint16_t)weak, (uint16_t)ms }; CHECK(send(peer, &r, sizeof r, 0) == sizeof r); }

/* ---- LordOS ---- */
static int asked = -1, asks, used;
static void ask(int on) { asked = on; asks++; }
static void active(void) { used++; }
static int no(void) { return 0; }
static double T = 100000;
static void turn(int want, int gate) { T += 1; pads_tick(T, want, gate); }
static void deliver(void) { struct pollfd f[PADS_POLL]; int n = pads_pollfds(f, PADS_POLL); poll(f, (nfds_t)n, 0); pads_dispatch(f, n, T); }
static void connect_android(int small) {
    int p[2];
    if (peer >= 0) close(peer);
    CHECK(!socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK, 0, p));
    if (small) { int v = 4096; setsockopt(p[0], SOL_SOCKET, SO_SNDBUF, &v, sizeof v); }
    peer = p[1];
    android_forget();
    pads_test_link(p[0]);
}

#define L ((KEY_CNT) / (sizeof(unsigned long) * CHAR_BIT) + 1)
static unsigned long keys[L], ab[4];
static struct input_absinfo ai[ABS_CNT];
static void set(unsigned long *b, int n) { b[n / (sizeof(unsigned long) * CHAR_BIT)] |= 1UL << (n % (sizeof(unsigned long) * CHAR_BIT)); }
static void axis(int c, int lo, int hi) { set(ab, c); ai[c].minimum = lo; ai[c].maximum = hi; }
static int dualsense(void) {
    static const int k[] = { BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR, BTN_TL2, BTN_TR2, BTN_SELECT, BTN_START, BTN_MODE, BTN_THUMBL, BTN_THUMBR };
    memset(keys, 0, sizeof keys); memset(ab, 0, sizeof ab); memset(ai, 0, sizeof ai);
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) set(keys, k[i]);
    for (int c = ABS_X; c <= ABS_RZ; c++) axis(c, 0, 255);
    axis(ABS_HAT0X, -1, 1); axis(ABS_HAT0Y, -1, 1);
    struct input_id id = { 3, 0x054c, 0x0ce6, 0x8111 };
    return pads_test_add(ai, keys, ab, &id, 1);
}
static void ev(int s, int t, int c, int v) { pads_test_event(s, t, c, v); }
static void press(int s, int c, int v) { ev(s, EV_KEY, c, v); ev(s, EV_SYN, SYN_REPORT, 0); }
static void move(int s, int c, int v) { ev(s, EV_ABS, c, v); ev(s, EV_SYN, SYN_REPORT, 0); }

int main(void) {
    static const PadsHost h = { ask, active, no };
    pads_init(&h);

    /* the switch: off until the desktop says it is on, and nothing is asked for */
    connect_android(0);
    turn(1, 1); CHECK(asked == -1 && !pads_enabled());
    pads_enable(1);
    connect_android(0);
    /* no Android window: nothing is asked for; one: lord-sessiond is asked, once */
    turn(0, 0); CHECK(asked == -1);
    turn(1, 0); turn(1, 0); CHECK(asked == 1 && asks == 1);
    CHECK(dualsense() == 0);
    android_read(); CHECK(hello == 1 && a[0].here);
    /* a name of LordOS's own, and no serial anywhere in the message */
    CHECK(!strcmp(a[0].d.name, "DualSense Wireless Controller") && a[0].d.vendor == 0x054c && a[0].d.rumble);
    CHECK(!strcmp(pads_model(0x1234, 0x5678), "Game controller") && !strcmp(pads_model(0x057e, 0x2009), "Pro Controller"));

    /* where axes rest: sticks in the middle, triggers at their start */
    CHECK(pads_neutral(&a[0].d, ABS_X) == 128 && pads_neutral(&a[0].d, ABS_Z) == 0 && pads_neutral(&a[0].d, ABS_RZ) == 0);
    PadAdd g = a[0].d; g.axes &= ~(1u << ABS_RX | 1u << ABS_RY);
    CHECK(pads_neutral(&g, ABS_Z) == 128);              /* an old joystick: Z and RZ are its right stick */
    g.axis[ABS_X] = (PadAxis){ -32767, 32767, 0, 0, 0 }; CHECK(pads_neutral(&g, ABS_X) == 0);

    /* gate closed (LordOS's window in front, a menu, a prompt, locked): nothing is said, and it is no activity */
    press(0, BTN_SOUTH, 1); press(0, BTN_SOUTH, 0); move(0, ABS_X, 255); move(0, ABS_X, 128); turn(1, 0);
    CHECK(at_rest(0) && frames == 0 && used == 0);

    /* open: a press once down and once up, a stick, a trigger by degrees, an old repeat ignored */
    turn(1, 1);
    press(0, BTN_SOUTH, 1); CHECK(KEY(0, BTN_SOUTH) == 1 && used == 1);
    ev(0, EV_KEY, BTN_SOUTH, 2); ev(0, EV_SYN, SYN_REPORT, 0); CHECK(PRESSES(0, BTN_SOUTH) == 1);
    press(0, BTN_SOUTH, 0); CHECK(KEY(0, BTN_SOUTH) == 0 && PRESSES(0, BTN_SOUTH) == 1);
    move(0, ABS_X, 255); move(0, ABS_Z, 100); CHECK(AX(0, ABS_X) == 255 && AX(0, ABS_Z) == 100);
    /* what isn't a gamepad's never goes, whatever the device sends */
    int was = frames;
    ev(0, EV_KEY, KEY_A, 1); ev(0, EV_KEY, KEY_VOLUMEUP, 1); ev(0, EV_KEY, BTN_LEFT, 1); ev(0, EV_KEY, BTN_TOUCH, 1); ev(0, EV_REL, REL_X, 5); ev(0, EV_MSC, MSC_SCAN, 1);
    ev(0, EV_ABS, ABS_MT_POSITION_X, 9); ev(0, EV_FF, 0, 1); ev(0, EV_KEY, BTN_DPAD_UP, 1); ev(0, EV_SYN, SYN_REPORT, 0);
    android_read(); CHECK(frames == was && !bad);
    /* a value out of its range is brought back to it */
    move(0, ABS_X, 9999); CHECK(AX(0, ABS_X) == 255); android_read(); CHECK(!bad);
    /* a stick that trembles keeps no screen on and pauses no agent; one that is moved does */
    move(0, ABS_X, 128); used = 0;
    for (int i = 0; i < 50; i++) move(0, ABS_X, 128 + i % 4);
    CHECK(used == 0); move(0, ABS_X, 240); CHECK(used == 1);

    /* A/B and X/Y swapped for its model, and only for it */
    uint32_t sw[] = { 0x057e2009u, 0x054c0ce6u };
    pads_swap(sw, 1); press(0, BTN_SOUTH, 1); CHECK(KEY(0, BTN_SOUTH) == 1); press(0, BTN_SOUTH, 0);
    pads_swap(sw, 2);
    press(0, BTN_SOUTH, 1); CHECK(KEY(0, BTN_EAST) == 1 && KEY(0, BTN_SOUTH) == 0); press(0, BTN_SOUTH, 0);
    press(0, BTN_WEST, 1); CHECK(KEY(0, BTN_NORTH) == 1 && KEY(0, BTN_WEST) == 0);
    pads_swap(NULL, 0); press(0, BTN_TL, 1); CHECK(KEY(0, BTN_NORTH) == 0 && KEY(0, BTN_WEST) == 1);   /* changed with one held: none stays down */
    press(0, BTN_WEST, 0); press(0, BTN_TL, 0); CHECK(at_rest(0) || AX(0, ABS_X) == 240); move(0, ABS_X, 128);

    /* closing: everything up and centred, the rumble stops */
    press(0, BTN_EAST, 1); move(0, ABS_RZ, 200); move(0, ABS_HAT0X, -1);
    ask_rumble(0, 40000, 20000, 3000); deliver(); CHECK(pads_test_strong == 40000 && pads_test_weak == 20000 && pads_test_ms == 3000);
    CHECK(!at_rest(0));
    turn(1, 0); CHECK(at_rest(0) && pads_test_strong == 0 && pads_test_ms == 0);
    /* and a rumble asked with the gate closed isn't given */
    int rb = pads_test_rumbles;
    ask_rumble(0, 1, 1, 100); deliver(); CHECK(pads_test_rumbles == rb);
    /* opening with a button held: it doesn't count until pressed again; a stick counts where it is */
    turn(1, 1); CHECK(KEY(0, BTN_EAST) == 0 && AX(0, ABS_RZ) == 200);
    move(0, ABS_X, 200); CHECK(KEY(0, BTN_EAST) == 0);
    press(0, BTN_EAST, 0); int n0 = PRESSES(0, BTN_EAST); press(0, BTN_EAST, 1); CHECK(KEY(0, BTN_EAST) == 1 && PRESSES(0, BTN_EAST) == n0 + 1);
    press(0, BTN_EAST, 0);

    /* the kernel lost events: read again, no button stays down */
    press(0, BTN_WEST, 1);
    ev(0, EV_SYN, SYN_DROPPED, 0); ev(0, EV_KEY, BTN_NORTH, 1); pads_test_state(0, BTN_WEST, 0, ABS_Y, 7); pads_test_state(0, BTN_NORTH, 0, -1, 0);
    ev(0, EV_SYN, SYN_REPORT, 0); CHECK(KEY(0, BTN_WEST) == 0 && KEY(0, BTN_NORTH) == 0 && AX(0, ABS_Y) == 7);

    /* rumble: its end, one longer than 5 s refused, 50 a second, a stop that came over the rate is only late */
    T += 2000;
    ask_rumble(0, 100, 0, 500); deliver(); CHECK(pads_test_strong == 100); T += 501; pads_tick(T, 1, 1); CHECK(pads_test_strong == 0);
    rb = pads_test_rumbles; ask_rumble(0, 100, 0, 5001); ask_rumble(3, 100, 0, 50); deliver(); CHECK(pads_test_rumbles == rb);
    unsigned char junk[40] = { PAD_FRAME, 0 }; CHECK(send(peer, junk, sizeof junk, 0) > 0); CHECK(send(peer, junk, 1, 0) > 0); deliver(); CHECK(pads_test_rumbles == rb);
    T += 2000; rb = pads_test_rumbles;
    for (int i = 0; i < 120; i++) { ask_rumble(0, 1000 + i, 0, 4000); if (i % 40 == 39) deliver(); }
    deliver(); deliver(); CHECK(pads_test_rumbles - rb == PADS_RATE);
    ask_rumble(0, 0, 0, 0); deliver(); CHECK(pads_test_strong != 0); T += 1001; pads_tick(T, 1, 1); CHECK(pads_test_strong == 0);
    /* a flood closes the line, and everything is let go */
    press(0, BTN_SOUTH, 1); T += 2000;
    for (int i = 0; i < PADS_FLOOD + 200 && send(peer, junk, 8, MSG_DONTWAIT | MSG_NOSIGNAL) > 0; i++) if (i % 30 == 29) deliver();
    char c; int closed = 0; for (int i = 0; i < 2000; i++) { ssize_t r = recv(peer, &c, 1, MSG_DONTWAIT); if (r == 0 || (r < 0 && errno != EAGAIN)) { closed = 1; break; } if (r < 0) break; }
    CHECK(closed);
    turn(1, 1); CHECK(asked == 0 && pads_count() == 0);

    /* Android's reader comes back: asked again; four controllers at most */
    connect_android(0); turn(1, 1); CHECK(asked == 1);
    for (int i = 0; i < PAD_MAX; i++) CHECK(dualsense() == i);
    CHECK(dualsense() == -1);
    /* each its own */
    press(2, BTN_START, 1); CHECK(KEY(2, BTN_START) == 1 && KEY(0, BTN_START) == 0 && KEY(3, BTN_START) == 0);
    /* the session leaves the monitor (locked, another user, a text console): released, then gone */
    turn(1, 1); android_read(); int fr = frames; pads_gone(); android_read();
    CHECK(frames == fr + 1 && gone == 4 && pads_count() == 0 && a[2].key[pad_key_index(BTN_START)] == 0);

    /* the last Android window closes: given back; the switch goes off: the line too */
    turn(1, 1); CHECK(asked == 1); CHECK(dualsense() == 0);
    turn(0, 0); CHECK(asked == 0 && pads_count() == 0);
    turn(1, 1); CHECK(dualsense() == 0); pads_enable(0); turn(1, 1);
    CHECK(asked == 0 && pads_count() == 0); android_read(); CHECK(recv(peer, &c, 1, MSG_DONTWAIT) == 0);
    pads_enable(1);

    /* Android doesn't read: nothing waits, and when it reads again it has what is true now, not a button left down */
    connect_android(1); turn(1, 1); CHECK(dualsense() == 0); turn(1, 1);
    for (int i = 0; i < 4000; i++) { press(0, BTN_SOUTH, i % 2 == 0); move(0, ABS_X, i % 256); }
    press(0, BTN_SOUTH, 0); move(0, ABS_X, 77);
    for (int i = 0; i < 3; i++) { android_read(); turn(1, 1); }
    CHECK(KEY(0, BTN_SOUTH) == 0 && AX(0, ABS_X) == 77 && !bad);

    /* descriptors handed over must be controllers: a file, a pipe and /dev/null are closed */
    pads_gone(); connect_android(0); turn(1, 1);
    int p[2]; CHECK(!pipe(p)); int nul = open("/dev/null", O_RDWR), fds[3] = { p[0], p[1], nul };
    pads_add_fds(fds, 3); CHECK(pads_count() == 0 && fcntl(p[0], F_GETFD) < 0 && fcntl(nul, F_GETFD) < 0);

    /* what Settings lists: read from sysfs, with nothing opened; a touchpad, motion sensors, a keyboard and one made with uinput aren't
     * listed, two of a model are one line, and the device's own name isn't used */
    CHECK(!system("rm -rf build/padsys; mkdir -p build/padsys/class/input; cd build/padsys/class/input; "
        "mk() { t=../../devices/$2/input/$1; mkdir -p $t/id $t/capabilities; ln -s $t $1; echo $3 >$t/capabilities/ev; echo $4 >$t/capabilities/key; echo $5 >$t/capabilities/abs; echo $6 >$t/properties; echo $7 >$t/id/vendor; echo $8 >$t/id/product; echo \"Ana's\" >$t/name; }; "
        "mk input5 usb1/a 20000b '7fdb000000000000 0 0 0 0' 3003f 0 054c 0ce6; mk input6 usb1/a 19 0 3f 40 054c 0ce6; mk input7 usb1/a b '2420 10000 0 0 0 0' 260800000000003 5 054c 0ce6; "
        "mk input8 virtual/misc/uhid/b 20000b '7fff000000000000 0 0 0 0' 3001b 0 057e 2009; mk input9 virtual/misc/uhid/c 20000b '7fff000000000000 0 0 0 0' 3001b 0 057e 2009; "
        "mk input10 virtual 20000b '7fdb000000000000 0 0 0 0' 3003f 0 045e 028e; mk input0 platform/i8042 120013 '402000000 3803078f800d001 feffffdfffefffff fffffffffffffffe' 0 0 1 1"));
    PadSeen ps[8]; int np = pads_present("build/padsys", ps, 8), sony = 0, nin = 0;
    for (int i = 0; i < np; i++) { sony += ps[i].vendor == 0x054c && !strcmp(ps[i].name, "DualSense Wireless Controller"); nin += ps[i].product == 0x2009 && !strcmp(ps[i].name, "Pro Controller"); }
    CHECK(np == 2 && sony == 1 && nin == 1);
    CHECK(pads_present("build/nothing", ps, 8) == 0);

    /* lord-droid's listener: only a listening SOCK_SEQPACKET Unix socket; and only Android's `system` user is let in */
    struct sockaddr_un u = { .sun_family = AF_UNIX }; snprintf(u.sun_path, sizeof u.sun_path, "build/pads-test.sock"); unlink(u.sun_path);
    int st = socket(AF_UNIX, SOCK_STREAM, 0), l = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK, 0), in = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(pads_test_listener(st) < 0 && pads_test_listener(l) < 0 && pads_test_listener(in) < 0 && pads_test_listener(0) < 0);
    struct sockaddr_un v = u; snprintf(v.sun_path, sizeof v.sun_path, "build/pads-test2.sock"); unlink(v.sun_path);
    CHECK(!bind(st, (struct sockaddr *)&v, sizeof v) && !listen(st, 4) && pads_test_listener(st) < 0); unlink(v.sun_path);
    CHECK(!bind(l, (struct sockaddr *)&u, sizeof u) && !listen(l, 4) && !pads_test_listener(l));
    pads_test_link(-1);
    int me = socket(AF_UNIX, SOCK_SEQPACKET, 0); CHECK(!connect(me, (struct sockaddr *)&u, sizeof u));
    CHECK(pads_test_accept(getuid() + 1) == 0 && recv(me, &c, 1, 0) == 0);      /* another uid: closed unread */
    close(me); me = socket(AF_UNIX, SOCK_SEQPACKET, 0); CHECK(!connect(me, (struct sockaddr *)&u, sizeof u));
    CHECK(pads_test_accept(getuid()) == 1);
    int two = socket(AF_UNIX, SOCK_SEQPACKET, 0); CHECK(!connect(two, (struct sockaddr *)&u, sizeof u));
    pads_test_accept(getuid()); CHECK(recv(two, &c, 1, 0) == 0);                 /* one reader at a time */
    unlink(u.sun_path);
    CHECK(pads_android_uid(1000) == 0x400003e8u && pads_android_uid(1001) == 0x401003e8u && pads_android_uid(0) == (uid_t)-1 && pads_android_uid(5000) == (uid_t)-1);

    printf("pads-test: %s\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
