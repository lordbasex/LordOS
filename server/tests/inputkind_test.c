/* inputkind_test.c — an absolute device is a pointer only with a button or a touch (src/inputkind.h, issue #2); a
 * tablet's volume buttons are a device of system keys that passes on only those keys (issue #131); a mouse's back
 * and forward buttons are DOM buttons 3 and 4 and reach a Wayland app as BTN_SIDE and BTN_EXTRA (issue #159); a
 * laptop's Video Bus brings the brightness keys unless the kernel steps them itself (issue #298). */
#include "../src/inputkind.h"
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>
#define L ((KEY_MAX + 1) / (sizeof(unsigned long) * CHAR_BIT) + 1)
static unsigned long ev[4], ab[8], keys[L], props[4];
static void set(unsigned long *b, int n) { b[n / (sizeof(unsigned long) * CHAR_BIT)] |= 1UL << (n % (sizeof(unsigned long) * CHAR_BIT)); }
static void reset(void) { memset(ev, 0, sizeof ev); memset(ab, 0, sizeof ab); memset(keys, 0, sizeof keys); memset(props, 0, sizeof props); set(ev, EV_ABS); set(ab, ABS_X); set(ab, ABS_Y); }
static int fails;
#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s\n", __LINE__, #x); fails++; } } while (0)
#define IS() input_is_abs_pointer(ev, ab, keys, props)
int main(void) {
    reset();                                   CHECK(!IS());   /* applesmc: X and Y, nothing else */
    reset(); set(ev, EV_KEY); set(keys, BTN_LEFT);  CHECK(IS());    /* a virtual machine's tablet */
    reset(); set(ev, EV_KEY); set(keys, BTN_TOUCH); CHECK(IS());    /* a touch panel with no multitouch */
    reset(); set(ev, EV_KEY); set(keys, BTN_TOOL_PEN); CHECK(IS()); /* a pen */
    reset(); set(ev, EV_KEY); set(keys, BTN_TRIGGER); CHECK(!IS()); /* a joystick */
    reset(); set(ev, EV_KEY); set(keys, BTN_LEFT); set(props, INPUT_PROP_ACCELEROMETER); CHECK(!IS());
    memset(ab, 0, sizeof ab); set(ev, EV_KEY); set(keys, BTN_LEFT); memset(props, 0, sizeof props); CHECK(!IS());

    /* game controllers (docs/ANDROID-CONTROLLERS.md) */
#define GP() input_is_gamepad(ev, ab, keys, props)
#define PAD() do { reset(); set(ev, EV_KEY); set(keys, BTN_SOUTH); } while (0)
    PAD();                                     CHECK(GP() && !IS());
    reset(); set(ev, EV_KEY); set(keys, BTN_JOYSTICK); CHECK(GP());            /* an old joystick */
    memset(ab, 0, sizeof ab); set(ab, ABS_HAT0X); set(ab, ABS_HAT0Y); CHECK(GP());   /* a d-pad alone */
    memset(ab, 0, sizeof ab);                  CHECK(!GP());                   /* buttons alone: a remote */
    PAD(); set(keys, KEY_A);                   CHECK(!GP());
    PAD(); set(keys, KEY_ENTER);               CHECK(!GP());
    PAD(); set(keys, BTN_LEFT);                CHECK(!GP());
    PAD(); set(keys, BTN_TOUCH);               CHECK(!GP());
    PAD(); set(keys, BTN_TOOL_PEN);            CHECK(!GP());
    PAD(); set(props, INPUT_PROP_ACCELEROMETER); CHECK(!GP());                 /* motion sensors */
    reset(); set(ev, EV_KEY); set(keys, BTN_LEFT); set(keys, BTN_TOUCH); set(keys, BTN_TOOL_FINGER); CHECK(!GP());   /* a DualSense's touchpad */
    /* one a program made with uinput isn't a controller; a USB or a Bluetooth one is; one nobody can place isn't */
    if (system("rm -rf build/ikind && mkdir -p build/ikind/dev/char") == 0) {
        CHECK(!symlink("../../devices/virtual/input/input9/event9", "build/ikind/dev/char/13:73"));
        CHECK(!symlink("../../devices/pci0000:00/0000:00:14.0/usb1/1-2/1-2:1.3/0003:054C:0CE6.0001/input/input5/event4", "build/ikind/dev/char/13:68"));
        CHECK(!symlink("../../devices/virtual/misc/uhid/0005:057E:2009.0002/input/input8/event5", "build/ikind/dev/char/13:69"));
        CHECK(input_is_made_up("build/ikind", 13, 73) && !input_is_made_up("build/ikind", 13, 68) && !input_is_made_up("build/ikind", 13, 69));
        CHECK(input_is_made_up("build/ikind", 13, 99));
    }

    /* system keys (issue #131) */
#define SK() input_is_system_keys(ev, keys)
    memset(ev, 0, sizeof ev); memset(keys, 0, sizeof keys);
    set(ev, EV_KEY); set(keys, KEY_VOLUMEUP); set(keys, KEY_VOLUMEDOWN); set(keys, KEY_POWER); set(keys, KEY_LEFTMETA);
    CHECK(SK());                                              /* gpio-keys on a Chuwi Hi12 */
    memset(keys, 0, sizeof keys); set(keys, KEY_POWER);       CHECK(!SK());   /* an ACPI "Power Button" */
    memset(keys, 0, sizeof keys); set(keys, KEY_BRIGHTNESSUP); set(keys, KEY_BRIGHTNESSDOWN); set(keys, KEY_SWITCHVIDEOMODE);
    CHECK(SK() && input_is_brightness_only(ev, keys));        /* a "Video Bus" (issue #298) */
    memset(keys, 0, sizeof keys); set(keys, KEY_MUTE); set(keys, KEY_PLAYPAUSE); set(keys, KEY_CALC);
    CHECK(SK() && !input_is_brightness_only(ev, keys));       /* a keyboard's "Consumer Control" node */
    set(keys, KEY_BRIGHTNESSUP); CHECK(!input_is_brightness_only(ev, keys));   /* "Intel HID events": more than that */
    memset(keys, 0, sizeof keys); set(keys, KEY_BRIGHTNESSDOWN); CHECK(SK() && input_is_brightness_only(ev, keys));
    set(keys, KEY_A); set(keys, KEY_ENTER); set(keys, KEY_BRIGHTNESSUP); CHECK(!SK());   /* a laptop keyboard stays one */
    set(keys, KEY_A); set(keys, KEY_ENTER);                   CHECK(!SK());   /* a full keyboard stays a keyboard */
    memset(keys, 0, sizeof keys); set(keys, BTN_LEFT); set(keys, KEY_VOLUMEUP); CHECK(!SK());   /* a mouse stays a mouse */
    memset(keys, 0, sizeof keys); set(keys, BTN_TOUCH); set(keys, KEY_VOLUMEUP); CHECK(!SK());  /* a touch panel too */
    memset(ev, 0, sizeof ev); memset(keys, 0, sizeof keys); set(keys, KEY_VOLUMEUP); CHECK(!SK());   /* no EV_KEY */
    CHECK(input_syskeys_event(EV_KEY, KEY_VOLUMEUP) && input_syskeys_event(EV_KEY, KEY_VOLUMEDOWN) && input_syskeys_event(EV_KEY, KEY_MUTE));
    CHECK(input_syskeys_event(EV_SYN, SYN_REPORT));
    CHECK(!input_syskeys_event(EV_KEY, KEY_POWER));           /* logind's: never handled twice */
    CHECK(!input_syskeys_event(EV_KEY, KEY_LEFTMETA) && !input_syskeys_event(EV_KEY, KEY_A) && !input_syskeys_event(EV_MSC, MSC_SCAN));
    CHECK(input_system_key(KEY_BRIGHTNESSUP) && input_system_key(KEY_SYSRQ) && !input_system_key(KEY_SLEEP));

    /* issue #298: the kernel steps the brightness itself only with its switch on and an acpi_video backlight */
    {
        char root[] = "/tmp/inputkind-XXXXXX", p[512];
        CHECK(mkdtemp(root) != NULL);
        CHECK(!input_kernel_steps_brightness(root));                        /* no ACPI video module */
        snprintf(p, sizeof p, "mkdir -p %s/module/video/parameters %s/class/backlight/intel_backlight", root, root);
        CHECK(system(p) == 0);
        snprintf(p, sizeof p, "%s/module/video/parameters/brightness_switch_enabled", root);
        FILE *f = fopen(p, "w"); fputs("Y\n", f); fclose(f);
        CHECK(!input_kernel_steps_brightness(root));                        /* the panel's own backlight: ours to step */
        snprintf(p, sizeof p, "%s/class/backlight/acpi_video0", root);
        CHECK(mkdir(p, 0755) == 0);
        CHECK(input_kernel_steps_brightness(root));                         /* acpi_video0 + switch on: the kernel's */
        snprintf(p, sizeof p, "%s/module/video/parameters/brightness_switch_enabled", root);
        f = fopen(p, "w"); fputs("N\n", f); fclose(f);
        CHECK(!input_kernel_steps_brightness(root));                        /* video.brightness_switch_enabled=0 */
        snprintf(p, sizeof p, "rm -rf %s", root);
        CHECK(system(p) == 0);
    }
    /* issue #298: one press reported by the keyboard and the Video Bus is taken once */
    {
        int lc = 0, ld = -1; long long lm = 0;
        CHECK(!input_brightness_echo(KEY_BRIGHTNESSUP, 5, 1000, &lc, &ld, &lm));    /* the keyboard's */
        CHECK(input_brightness_echo(KEY_BRIGHTNESSUP, 9, 1030, &lc, &ld, &lm));     /* the Video Bus's echo */
        CHECK(!input_brightness_echo(KEY_BRIGHTNESSUP, 5, 1060, &lc, &ld, &lm));    /* the same device, fast: a press */
        CHECK(!input_brightness_echo(KEY_BRIGHTNESSUP, 9, 1200, &lc, &ld, &lm));    /* other device, later: a press */
        CHECK(!input_brightness_echo(KEY_BRIGHTNESSDOWN, 5, 1210, &lc, &ld, &lm));  /* another key */
        CHECK(!input_brightness_echo(KEY_VOLUMEUP, 9, 1211, &lc, &ld, &lm));        /* not a brightness key */
        CHECK(input_brightness_echo(KEY_BRIGHTNESSDOWN, 9, 1250, &lc, &ld, &lm));
        CHECK(!input_brightness_echo(KEY_BRIGHTNESSDOWN, 9, 1500, &lc, &ld, &lm));
    }

    /* pointer buttons (issue #159) */
    CHECK(input_dom_button(BTN_LEFT) == 0 && input_dom_button(BTN_MIDDLE) == 1 && input_dom_button(BTN_RIGHT) == 2);
    CHECK(input_dom_button(BTN_SIDE) == 3 && input_dom_button(BTN_BACK) == 3);
    CHECK(input_dom_button(BTN_EXTRA) == 4 && input_dom_button(BTN_FORWARD) == 4);
    CHECK(input_dom_button(BTN_TASK) == -1 && input_dom_button(KEY_A) == -1 && input_dom_button(BTN_TOUCH) == -1);
    CHECK(input_evdev_button(0) == BTN_LEFT && input_evdev_button(1) == BTN_MIDDLE && input_evdev_button(2) == BTN_RIGHT);
    CHECK(input_evdev_button(3) == BTN_SIDE && input_evdev_button(4) == BTN_EXTRA);
    for (int b = 0; b < 5; b++) CHECK(input_dom_button((int)input_evdev_button(b)) == b);

    /* Ctrl+Alt+F1…F12: text consoles 1 to 12; nothing else is one */
    CHECK(input_vt_key(KEY_F1) == 1 && input_vt_key(KEY_F2) == 2 && input_vt_key(KEY_F10) == 10);
    CHECK(input_vt_key(KEY_F11) == 11 && input_vt_key(KEY_F12) == 12);
    CHECK(input_vt_key(KEY_F13) == 0 && input_vt_key(KEY_A) == 0 && input_vt_key(KEY_ESC) == 0 && input_vt_key(KEY_NUMLOCK) == 0);

    /* SYN_DROPPED (the main loop away and the kernel's queue full): every key we delivered down that is up now gets its
     * release, once; a key still down keeps going; a key pressed meanwhile gets nothing */
    {
        unsigned long held[IK_HELD_LONGS] = {0}, now[IK_HELD_LONGS] = {0};
        int codes[8], n;
        input_held_note(held, KEY_LEFTSHIFT, 1); input_held_note(held, KEY_O, 1); input_held_note(held, KEY_O, 0);
        input_held_note(held, KEY_R, 1); input_held_note(held, KEY_R, 2);       /* down, then its repeat */
        input_held_note(held, BTN_LEFT, 1);                                      /* a drag going */
        set(now, KEY_LEFTSHIFT); set(now, KEY_G);                                /* Shift still held, G pressed meanwhile */
        n = input_resync_releases(held, now, codes, 8);
        CHECK(n == 2 && codes[0] == KEY_R && codes[1] == BTN_LEFT);
        CHECK(IK_BIT(held, KEY_LEFTSHIFT) && !IK_BIT(held, KEY_R) && !IK_BIT(held, BTN_LEFT) && !IK_BIT(held, KEY_G));
        CHECK(input_resync_releases(held, now, codes, 8) == 0);                 /* once */
        memset(now, 0, sizeof now);
        n = input_resync_releases(held, now, codes, 8);                          /* nothing known (the ioctl failed) */
        CHECK(n == 1 && codes[0] == KEY_LEFTSHIFT);
        for (int c = 0; c < 20; c++) input_held_note(held, KEY_1 + c, 1);
        n = input_resync_releases(held, now, codes, 8);                          /* more than fit: the rest next time */
        CHECK(n == 8 && input_resync_releases(held, now, codes, 8) == 8 && input_resync_releases(held, now, codes, 8) == 4);
        /* after a resync: A held and still down, B down in the kernel but never delivered (its press was dropped),
         * C up everywhere. B's release and repeat go no further; A and C as ever; once B is settled, nothing is left */
        memset(held, 0, sizeof held); memset(now, 0, sizeof now);
        unsigned long und[IK_HELD_LONGS];
        int left = -1;
        input_held_note(held, KEY_A, 1);
        set(now, KEY_A); set(now, KEY_B);
        CHECK(input_resync_undelivered(und, now, held) == 1 && IK_BIT(und, KEY_B) && !IK_BIT(und, KEY_A));
        CHECK(input_held_pass(held, und, KEY_A, 2, &left) && left == -1);   /* held: its repeat goes on */
        CHECK(input_held_pass(held, und, KEY_C, 1, &left) && left == -1);   /* a new press goes on */
        input_held_note(held, KEY_C, 1);
        CHECK(input_held_pass(held, und, KEY_C, 0, &left) && left == -1);   /* and its release */
        input_held_note(held, KEY_C, 0);
        CHECK(!input_held_pass(held, und, KEY_E, 0, &left));                /* never down for us: no further */
        CHECK(!input_held_pass(held, und, KEY_B, 2, &left) && left == -1);  /* a pending repeat: dropped, still pending */
        CHECK(!input_held_pass(held, und, KEY_B, 0, &left) && left == 0);   /* its release: dropped, and settled */
        /* a press of a pending key (it went up in what was dropped) goes on and settles it */
        set(now, KEY_D); left = -1;
        CHECK(input_resync_undelivered(und, now, held) == 1);
        CHECK(input_held_pass(held, und, KEY_B, 1, &left) && left == 1 && input_held_pass(held, und, KEY_D, 1, &left) && left == 0);
        /* nothing pending: consistent at once; unknown state (the ioctl failed): every key pending, for good */
        memset(now, 0, sizeof now); set(now, KEY_A);
        CHECK(input_resync_undelivered(und, now, held) == 0);
        CHECK(input_resync_undelivered(und, NULL, held) == 1 && IK_BIT(und, KEY_A) && IK_BIT(und, KEY_Z));
        CHECK(input_held_pass(held, und, -1, 0, &left) && input_held_pass(held, und, KEY_CNT, 0, &left));   /* out of range: on */
        input_held_note(held, KEY_A, 0);
        input_held_note(held, -1, 1); input_held_note(held, KEY_CNT, 1);         /* out of range: ignored */
        CHECK(input_resync_releases(held, now, codes, 8) == 0);
    }

    puts(fails ? "inputkind: FAILED" : "inputkind: ok");
    return fails != 0;
}
