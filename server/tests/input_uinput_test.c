/* input_uinput_test.c — input_dispatch after a real overflow of the kernel's evdev queue, on a uinput keyboard: the
 * path where EVIOCGKEY answers (input_resync_test covers a pipe, where it fails). F13 is held and released inside
 * what the kernel drops, F14 stays held through it, F17 is pressed inside it and still down. Expected:
 *   - a release made up for F13, none for F14 (the kernel says it is still down), no press for F17 or anything else;
 *   - F17's real release later goes no further, and that settles the device (resynced back to 0);
 *   - afterwards every key goes through as before, F14's release included.
 * Needs a writable /dev/uinput (root or a uinput group): otherwise "skipped: needs /dev/uinput". Its own device is
 * grabbed (EVIOCGRAB) as soon as it appears, and only F13–F24 are used, which nothing on a desktop acts on. */
#include "../src/input.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/uinput.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

static struct input_event got[1024];
static int ngot;
static void cb(void *ud, const InputDevice *d, const struct input_event *ev) { (void)ud; (void)d; if (ngot < 1024) got[ngot++] = *ev; }
static int fails;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s\n", __LINE__, #x); fails++; } } while (0)
static int keys_got(int code, int value) { int n = 0; for (int i = 0; i < ngot; i++) n += got[i].type == EV_KEY && got[i].code == code && got[i].value == value; return n; }
static int presses(void) { int n = 0; for (int i = 0; i < ngot; i++) n += got[i].type == EV_KEY && got[i].value == 1; return n; }

static int ufd;
static void emit(int type, int code, int value) {
    struct input_event e;
    memset(&e, 0, sizeof e);
    e.type = (unsigned short)type; e.code = (unsigned short)code; e.value = value;
    if (write(ufd, &e, sizeof e) != (ssize_t)sizeof e) { perror("uinput write"); fails++; }
}
static void key(int code, int value) { emit(EV_KEY, code, value); emit(EV_SYN, SYN_REPORT, 0); }
static void nap(int ms) { struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000L }; nanosleep(&t, NULL); }

static Input in;
static void drain(void) { ngot = 0; for (int i = 0; i < 64; i++) input_dispatch(&in, 0, cb, NULL); }

int main(void) {
    ufd = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (ufd < 0) { printf("input-uinput-test: skipped: needs /dev/uinput (%s)\n", strerror(errno)); return 0; }
    ioctl(ufd, UI_SET_EVBIT, EV_KEY);
    for (int c = KEY_F13; c <= KEY_F24; c++) ioctl(ufd, UI_SET_KEYBIT, c);
    struct uinput_setup us;
    memset(&us, 0, sizeof us);
    us.id.bustype = BUS_VIRTUAL;
    snprintf(us.name, sizeof us.name, "lordos input-uinput-test");
    if (ioctl(ufd, UI_DEV_SETUP, &us) < 0 || ioctl(ufd, UI_DEV_CREATE) < 0) {
        printf("input-uinput-test: skipped: needs /dev/uinput (could not create a device: %s)\n", strerror(errno));
        return 0;
    }
    char sys[64] = "", path[300];
    int efd = -1, denied = 0;
    if (ioctl(ufd, UI_GET_SYSNAME(sizeof sys), sys) >= 0) {
        char dir[128];
        snprintf(dir, sizeof dir, "/sys/devices/virtual/input/%s", sys);
        for (int tries = 0; tries < 100 && efd < 0 && !denied; tries++) {
            DIR *dd = opendir(dir);
            struct dirent *de;
            while (dd && efd < 0 && (de = readdir(dd)))
                if (!strncmp(de->d_name, "event", 5)) {
                    snprintf(path, sizeof path, "/dev/input/%s", de->d_name);
                    efd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
                    if (efd < 0 && errno == EACCES) denied = 1;
                }
            if (dd) closedir(dd);
            if (efd < 0 && !denied) nap(20);
        }
    }
    if (denied) {
        printf("input-uinput-test: skipped: needs /dev/uinput and its event node readable (%s: permission denied)\n", path);
        ioctl(ufd, UI_DEV_DESTROY);
        return 0;
    }
    if (efd < 0) { printf("FAIL: the uinput device's event node did not appear\n"); ioctl(ufd, UI_DEV_DESTROY); return 1; }
    if (ioctl(efd, EVIOCGRAB, 1) < 0) printf("note: could not grab the test device (%s); going on\n", strerror(errno));
    in.count = 1;
    in.dev[0].fd = efd;
    in.dev[0].keyboard = 1;
    snprintf(in.dev[0].name, sizeof in.dev[0].name, "uinput test keyboard");

    key(KEY_F13, 1); key(KEY_F14, 1);
    nap(50); drain();
    CHECK(keys_got(KEY_F13, 1) == 1 && keys_got(KEY_F14, 1) == 1 && !in.dev[0].resynced);

    /* the overflow: F13 released, a flood of taps, F17 pressed last; nothing read meanwhile */
    key(KEY_F13, 0);
    for (int i = 0; i < 1500; i++) { key(KEY_F15 + (i & 1), 1); key(KEY_F15 + (i & 1), 0); }
    key(KEY_F17, 1);
    nap(50); drain();
    CHECK(presses() == 0);                                     /* never a made-up or stale press */
    CHECK(keys_got(KEY_F13, 0) == 1);                          /* its release, made up from the kernel's answer */
    CHECK(keys_got(KEY_F14, 0) == 0);                          /* the kernel says it is still down: no release */
    CHECK(keys_got(KEY_F15, 0) == 0 && keys_got(KEY_F16, 0) == 0);
    CHECK(in.dev[0].resynced);                                 /* F17 is down in the kernel and was never delivered */

    /* F17's real release: no further, and the device is consistent again */
    key(KEY_F17, 0);
    nap(50); drain();
    CHECK(keys_got(KEY_F17, 0) == 0 && !in.dev[0].resynced);

    /* as before: a new key, and the release of the key held through the drop */
    key(KEY_F18, 1); key(KEY_F18, 0); key(KEY_F14, 0);
    nap(50); drain();
    CHECK(keys_got(KEY_F18, 1) == 1 && keys_got(KEY_F18, 0) == 1 && keys_got(KEY_F14, 0) == 1);

    ioctl(ufd, UI_DEV_DESTROY);
    close(efd);
    close(ufd);
    puts(fails ? "input-uinput-test: FAILED" : "input-uinput-test: ok");
    return fails != 0;
}
