/* lordpads_test.cpp — both real ends of the controllers' line together: lord-server's (src/droid/pads.c) and the one in
 * Android's EventHub (src/droid/android/LordPads.h, the image's own file), over a real socket. What is read here is what
 * Android's own code reads. */
#include "../src/droid/android/LordPads.h"
#include <poll.h>
#include <stdio.h>
#include <map>
extern "C" {
#include "../src/droid/pads.h"
}
using android::LordPads;
static int fails;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s\n", __LINE__, #x); fails++; } } while (0)
static const char* SOCK = "build/lordpads-test.sock";
static double T = 100000;
static int asked;
static void ask(int on) { asked = on; }
static void used() {}
static void turn(int gate, int want = 1) { T += 1; pads_tick(T, want, gate); }
static void deliver() { struct pollfd f[PADS_POLL]; int n = pads_pollfds(f, PADS_POLL); poll(f, (nfds_t)n, 0); pads_dispatch(f, n, T); }

/* a device as EventHub keeps it */
struct Dev { int fd = -1; PadAdd d = {}; std::map<int, int> key, abs; int reports = 0, undeclared = 0; };
static Dev dev[PAD_MAX];
static void close_dev(int s) { if (dev[s].fd >= 0) close(dev[s].fd); dev[s] = Dev(); }
static void open_dev(LordPads& l, int s) {
    close_dev(s);
    dev[s].d = l.description(s);
    for (int i = 0; i < PAD_AXES; i++) if (dev[s].d.axes >> i & 1) dev[s].abs[pad_axis_code(i)] = pad_neutral(&dev[s].d, i);
    dev[s].fd = l.open(s);
}
static bool pump(LordPads& l) {
    std::vector<LordPads::Change> c;
    bool up = l.linkFd() < 0 || l.read(&c);
    for (auto& x : c) { close_dev(x.slot); if (x.here && l.here(x.slot)) open_dev(l, x.slot); }
    struct input_event ev[256];
    for (auto& d : dev) {
        ssize_t n;
        while (d.fd >= 0 && (n = read(d.fd, ev, sizeof ev)) > 0) {
            CHECK(n % (ssize_t)sizeof ev[0] == 0);
            for (size_t i = 0; i < (size_t)n / sizeof ev[0]; i++) {
                int k = pad_key_index(ev[i].code), a = pad_axis_index(ev[i].code);
                CHECK(ev[i].input_event_sec > 0);
                if (ev[i].type == EV_SYN) d.reports++;
                /* EventHub ends system_server on one of these */
                else if (ev[i].type == EV_KEY) { d.undeclared += k < 0 || !pad_bit(d.d.keys, k); d.key[ev[i].code] = ev[i].value; }
                else if (ev[i].type == EV_ABS) { d.undeclared += a < 0 || !(d.d.axes >> a & 1); d.abs[ev[i].code] = ev[i].value; }
                else d.undeclared++;
            }
        }
    }
    return up;
}
static unsigned long keys[KEY_CNT / 64 + 1], ab[2];
static struct input_absinfo ai[ABS_CNT];
static int pad(unsigned vendor, unsigned product) {
    memset(keys, 0, sizeof keys); memset(ab, 0, sizeof ab); memset(ai, 0, sizeof ai);
    for (int c = BTN_SOUTH; c <= BTN_THUMBR; c++) keys[c / 64] |= 1UL << (c % 64);
    for (int c = 0; c < 6; c++) { ab[0] |= 1UL << c; ai[c].minimum = 0; ai[c].maximum = 255; }
    struct input_id id = { 5, (unsigned short)vendor, (unsigned short)product, 0x8111 };
    return pads_test_add(ai, keys, ab, &id, 1);
}
static void press(int s, int c, int v) { pads_test_event(s, EV_KEY, c, v); pads_test_event(s, EV_SYN, SYN_REPORT, 0); }
static void move(int s, int c, int v) { pads_test_event(s, EV_ABS, c, v); pads_test_event(s, EV_SYN, SYN_REPORT, 0); }
static bool wait_timer(LordPads& l) { struct pollfd p = { l.timerFd(), POLLIN, 0 }; return poll(&p, 1, 3000) == 1; }

int main() {
    static const PadsHost h = { ask, used, nullptr };
    pads_init(&h); pads_enable(1);

    { LordPads none("build/no-such.sock"); CHECK(!none.start() && none.timerFd() < 0 && none.linkFd() < 0); }   /* an older LordOS */

    unlink(SOCK);
    struct sockaddr_un u = {}; u.sun_family = AF_UNIX; strcpy(u.sun_path, SOCK);
    int l = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK, 0);
    CHECK(!bind(l, (struct sockaddr*)&u, sizeof u) && !listen(l, 2));
    LordPads a(SOCK);
    CHECK(a.start() && a.linkFd() >= 0);                    /* before lord-server is there: it waits in the queue */
    CHECK(!pads_test_listener(dup(l)) && pads_test_accept(getuid()));
    turn(1); CHECK(asked == 1);
    CHECK(pad(0x054c, 0x0ce6) == 0 && pad(0x057e, 0x2009) == 1 && pad(0x057e, 0x2009) == 2);
    turn(1); CHECK(pump(a));
    CHECK(a.here(0) && a.here(1) && a.here(2) && !a.here(3) && dev[0].fd >= 0);
    CHECK(!strcmp(dev[0].d.name, "DualSense Wireless Controller") && dev[0].d.bus == 5 && dev[0].d.version == 0x8111);
    CHECK(a.uniqueId(0) == "lordos-pad-1" && a.uniqueId(1) == "lordos-pad-1" && a.uniqueId(2) == "lordos-pad-2");
    CHECK(a.slotOf(LordPads::path(2)) == 2 && a.slotOf("/dev/input/event4") < 0 && a.slotOf(LordPads::path(3)) < 0);

    press(0, BTN_SOUTH, 1); move(0, ABS_Z, 90); press(1, BTN_START, 1); pump(a);
    CHECK(dev[0].key[BTN_SOUTH] == 1 && dev[0].abs[ABS_Z] == 90 && dev[1].key[BTN_START] == 1 && dev[1].key[BTN_SOUTH] == 0);
    /* Android opens every device again (a change of its settings): how each is now comes with it */
    open_dev(a, 0); pump(a); CHECK(dev[0].key[BTN_SOUTH] == 1 && dev[0].abs[ABS_Z] == 90 && dev[0].reports == 1);
    /* another window in front: all released */
    turn(0); pump(a); CHECK(dev[0].key[BTN_SOUTH] == 0 && dev[0].abs[ABS_Z] == 0 && dev[1].key[BTN_START] == 0);
    turn(1); pump(a); CHECK(dev[0].key[BTN_SOUTH] == 0 && dev[0].abs[ABS_Z] == 90);
    /* rumble, one longer than LordOS takes cut to it, a stop */
    a.rumble(0, 30000, 10000, 200); deliver(); CHECK(pads_test_strong == 30000 && pads_test_weak == 10000 && pads_test_ms == 200);
    a.rumble(0, 1, 2, 60000); deliver(); CHECK(pads_test_ms == PAD_RUMBLE_MS_MAX);
    a.rumble(0, 0, 0, 0); deliver(); CHECK(pads_test_strong == 0);
    a.rumble(3, 1, 1, 1); a.rumble(-1, 1, 1, 1); a.rumble(99, 1, 1, 1);
    /* Android closed (disabled) one device: the line and the others go on */
    close(dev[1].fd); dev[1].fd = -1; press(1, BTN_START, 0); press(1, BTN_START, 1); press(2, BTN_EAST, 1);
    CHECK(pump(a) && dev[2].key[BTN_EAST] == 1); open_dev(a, 1); pump(a); CHECK(dev[1].key[BTN_START] == 1);
    /* a long game: 20,000 reports, none lost, late or undeclared */
    int r0 = dev[2].reports;
    for (int i = 0; i < 20000; i++) { move(2, ABS_X, i % 2 ? 10 : 200); if (i % 20 == 19) pump(a); }
    CHECK(dev[2].reports == r0 + 20000 && dev[2].abs[ABS_X] == 10);

    /* locked: gone; and back */
    pads_gone(); pump(a); CHECK(!a.here(0) && !a.here(1) && !a.here(2) && dev[0].fd < 0 && a.linkFd() >= 0);
    turn(1); CHECK(asked == 1 && pad(0x054c, 0x0ce6) == 0); pump(a); CHECK(a.here(0));
    /* lord-server ends the line (the switch off, or it is started again): everything goes, and it is tried again a second later */
    pads_test_link(-1); CHECK(!pump(a) && a.linkFd() < 0 && !a.here(0) && dev[0].fd < 0);
    CHECK(wait_timer(a) && a.connect() && a.linkFd() >= 0 && pads_test_accept(getuid()));
    turn(1); turn(1); pump(a); CHECK(a.here(0) && pads_count() == 1);       /* told again, the same controller */
    press(0, BTN_WEST, 1); pump(a); CHECK(dev[0].key[BTN_WEST] == 1);

    for (auto& d : dev) CHECK(d.undeclared == 0);

    /* something else at the other end: whatever isn't a message of LordOS's ends the line, and nothing of it is passed on */
    pads_test_link(-1); pump(a);
    int p = -1;
    auto fresh = [&] { if (p >= 0) close(p); if (a.linkFd() >= 0) pump(a); if (a.linkFd() < 0) { a.connect(); } while ((p = accept(l, nullptr, nullptr)) < 0) usleep(1000); };
    PadHello hi = { PAD_HELLO, PAD_VERSION, { 0, 0 } };
    PadAdd d; memset(&d, 0, sizeof d);
    d.type = PAD_ADD; strcpy(d.name, "x"); d.keys[pad_key_index(BTN_SOUTH) / 8] = 1u << (pad_key_index(BTN_SOUTH) % 8); d.axes = 1; d.axis[0] = { 0, 255, 0, 0, 0 };
    auto frame = [](int kind, int index, int value) { PadFrame f; memset(&f, 0, sizeof f); f.type = PAD_FRAME; f.n = 1; f.c[0] = { (uint8_t)kind, (uint8_t)index, 0, value }; return f; };
    struct { const char* what; int kind, index, value; bool good; } t[] = {
        { "a button it has", EV_KEY, pad_key_index(BTN_SOUTH), 1, true }, { "a button it hasn't", EV_KEY, pad_key_index(BTN_EAST), 1, false },
        { "an axis it hasn't", EV_ABS, 5, 1, false }, { "out of range", EV_ABS, 0, 300, false }, { "no such axis", EV_ABS, 200, 1, false }, { "a movement", EV_REL, 0, 1, false } };
    for (auto& x : t) {
        fresh();
        PadFrame f = frame(x.kind, x.index, x.value);
        CHECK(send(p, &hi, sizeof hi, 0) > 0 && send(p, &d, sizeof d, 0) > 0 && send(p, &f, PAD_FRAME_SIZE(1), 0) > 0);
        bool up = pump(a);
        if (up != x.good) { printf("FAIL: %s\n", x.what); fails++; }
        CHECK(up == a.here(0) && dev[0].undeclared == 0);
    }
    fresh(); CHECK(send(p, &d, sizeof d, 0) > 0 && !pump(a));                 /* no hello first */
    fresh(); hi.version = 9; CHECK(send(p, &hi, sizeof hi, 0) > 0 && !pump(a)); hi.version = PAD_VERSION;   /* another version */
    srand(3);
    for (int i = 0; i < 3000; i++) {                                          /* random bytes after a good start */
        fresh();
        send(p, &hi, sizeof hi, 0); send(p, &d, sizeof d, 0);
        unsigned char b[600]; size_t n = 1 + (size_t)rand() % sizeof b;
        PadFrame f = frame(EV_KEY, pad_key_index(BTN_SOUTH), 1); memset(b, 0, sizeof b); memcpy(b, i & 1 ? (void*)&f : (void*)&d, i & 1 ? PAD_FRAME_SIZE(1) : sizeof d);
        for (int j = rand() % 6; j >= 0; j--) b[(size_t)rand() % (i & 1 ? PAD_FRAME_SIZE(1) : sizeof d)] = (unsigned char)rand();
        if (i % 3) n = i & 1 ? PAD_FRAME_SIZE(1) : sizeof d;
        send(p, b, n, 0);
        pump(a);
        for (auto& x : dev) CHECK(x.undeclared == 0);
    }
    unlink(SOCK);
    printf("lordpads-test: %s\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
