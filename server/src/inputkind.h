/* inputkind.h — what makes an absolute device a pointer. X and Y alone don't: a laptop's motion sensor (applesmc, on
 * Intel MacBooks) and a joystick report them too, and read as a tablet they pull the pointer to the middle of the screen
 * at every sample. A pointer has a button or a touch, and isn't marked as an accelerometer. */
#ifndef LORD_INPUTKIND_H
#define LORD_INPUTKIND_H
#include <linux/input-event-codes.h>
#include <limits.h>
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define IK_BIT(bits, n) (((bits)[(n) / (sizeof(unsigned long) * CHAR_BIT)] >> ((n) % (sizeof(unsigned long) * CHAR_BIT))) & 1UL)

static inline int input_is_abs_pointer(const unsigned long *ev, const unsigned long *abs, const unsigned long *keys, const unsigned long *props) {
    if (!IK_BIT(ev, EV_ABS) || !IK_BIT(abs, ABS_X) || !IK_BIT(abs, ABS_Y)) return 0;
    if (IK_BIT(props, INPUT_PROP_ACCELEROMETER)) return 0;
    return IK_BIT(ev, EV_KEY) && (IK_BIT(keys, BTN_LEFT) || IK_BIT(keys, BTN_TOUCH) || IK_BIT(keys, BTN_STYLUS) || IK_BIT(keys, BTN_TOOL_PEN) || IK_BIT(keys, BTN_TOOL_FINGER));
}

/* Player, sound, screen and keyboard light, and Print Screen: the keys the desktop acts on even with an app in front
 * (keygrab_system_key in wl/keygrab.c), and the only ones a system-keys device passes on. */
static inline int input_system_key(int code) {
    switch (code) {
    case KEY_PLAYPAUSE: case KEY_NEXTSONG: case KEY_PREVIOUSSONG: case KEY_STOPCD: case KEY_PLAYCD: case KEY_PAUSECD:
    case KEY_MUTE: case KEY_VOLUMEDOWN: case KEY_VOLUMEUP:
    case KEY_BRIGHTNESSDOWN: case KEY_BRIGHTNESSUP: case KEY_KBDILLUMDOWN: case KEY_KBDILLUMUP:
    case KEY_SYSRQ:
        return 1;
    default:
        return 0;
    }
}

/* A device with sound or player keys and no letters or pointer buttons (issue #131): a tablet's volume buttons
 * (gpio-keys from soc_button_array, on a Chuwi Hi12 or a Teclast X98 Pro) or a keyboard's separate "Consumer
 * Control" node. It is NOT grabbed: the same gpio-keys node often carries KEY_POWER, which logind must keep
 * reading; and only input_system_key codes are passed on, so the power key never reaches the desktop twice. A
 * "Power Button" (KEY_POWER only) isn't one. A laptop's ACPI "Video Bus" (brightness keys only) is one (issue #298):
 * with the panel's own backlight (intel_backlight, amdgpu_bl0) the kernel registers no acpi_video backlight and only
 * reports the keys, and on many laptops (a Dell Inspiron 15 3511, Acer netbooks) that node is the only one that
 * sends them; input.c leaves it closed where the kernel steps the brightness itself (input_kernel_steps_brightness).
 * Keyboards, mice and tablets are checked first: a device that is one of them stays one. */
static inline int input_is_system_keys(const unsigned long *ev, const unsigned long *keys) {
    if (!IK_BIT(ev, EV_KEY) || IK_BIT(keys, KEY_A) || IK_BIT(keys, BTN_LEFT) || IK_BIT(keys, BTN_TOUCH)) return 0;
    return IK_BIT(keys, KEY_VOLUMEUP) || IK_BIT(keys, KEY_VOLUMEDOWN) || IK_BIT(keys, KEY_MUTE) ||
           IK_BIT(keys, KEY_PLAYPAUSE) || IK_BIT(keys, KEY_NEXTSONG) || IK_BIT(keys, KEY_PREVIOUSSONG) ||
           IK_BIT(keys, KEY_BRIGHTNESSUP) || IK_BIT(keys, KEY_BRIGHTNESSDOWN);
}

/* A game controller (docs/ANDROID-CONTROLLERS.md): the first gamepad or joystick button with a stick or a hat, and no
 * letters, pointer buttons or touch. A DualSense's touchpad and motion sensors are devices of their own and aren't one. */
static inline int input_is_gamepad(const unsigned long *ev, const unsigned long *abs, const unsigned long *keys, const unsigned long *props) {
    if (!IK_BIT(ev, EV_KEY) || !IK_BIT(ev, EV_ABS) || IK_BIT(props, INPUT_PROP_ACCELEROMETER)) return 0;
    if (!IK_BIT(keys, BTN_SOUTH) && !IK_BIT(keys, BTN_JOYSTICK)) return 0;
    if (!(IK_BIT(abs, ABS_X) && IK_BIT(abs, ABS_Y)) && !(IK_BIT(abs, ABS_HAT0X) && IK_BIT(abs, ABS_HAT0Y))) return 0;
    for (int k = 1; k < BTN_MISC; k++) if (IK_BIT(keys, k) && ((k >= KEY_1 && k <= KEY_SPACE) || k == KEY_ENTER)) return 0;
    for (int k = BTN_MOUSE; k < BTN_JOYSTICK; k++) if (IK_BIT(keys, k)) return 0;
    for (int k = BTN_DIGI; k < BTN_GEAR_UP; k++) if (IK_BIT(keys, k)) return 0;
    return 1;
}
/* A device a program made with /dev/uinput, told by where the kernel puts it; dev is the node's device number and sys "/sys"
 * (or a test's tree). Bluetooth's controllers are made through uhid, elsewhere: they are real. Unknown counts as made up. */
static inline int input_is_made_up(const char *sys, unsigned maj, unsigned min) {
    char p[256], to[512];
    snprintf(p, sizeof p, "%s/dev/char/%u:%u", sys, maj, min);
    ssize_t n = readlink(p, to, sizeof to - 1);
    if (n <= 0) return 1;
    to[n] = 0;
    return !strstr(to, "/devices/") || strstr(to, "/devices/virtual/input/") != NULL;
}

/* A system-keys device whose only desktop keys are the brightness ones: an ACPI "Video Bus". */
static inline int input_is_brightness_only(const unsigned long *ev, const unsigned long *keys) {
    return input_is_system_keys(ev, keys) && !IK_BIT(keys, KEY_VOLUMEUP) && !IK_BIT(keys, KEY_VOLUMEDOWN) &&
           !IK_BIT(keys, KEY_MUTE) && !IK_BIT(keys, KEY_PLAYPAUSE) && !IK_BIT(keys, KEY_NEXTSONG) &&
           !IK_BIT(keys, KEY_PREVIOUSSONG);
}

/* Does the kernel step the brightness itself on a Video Bus key? Only when its ACPI video driver switches on hotkeys
 * (video.brightness_switch_enabled=Y, Debian's default) AND it owns a backlight (an acpi_video* in
 * <sys>/class/backlight); then the desktop stepping it too would move two notches per press, so input.c leaves that
 * node closed, as before #298. <sys> is "/sys", or a test's fake tree. */
static inline int input_kernel_steps_brightness(const char *sys) {
    char p[256];
    snprintf(p, sizeof p, "%s/module/video/parameters/brightness_switch_enabled", sys);
    FILE *f = fopen(p, "re");
    if (!f) return 0;
    int c = fgetc(f);
    fclose(f);
    if (c != 'Y' && c != 'y' && c != '1') return 0;
    snprintf(p, sizeof p, "%s/class/backlight", sys);
    DIR *d = opendir(p);
    if (!d) return 0;
    int found = 0;
    for (struct dirent *e; !found && (e = readdir(d));) found = strncmp(e->d_name, "acpi_video", 10) == 0;
    closedir(d);
    return found;
}

/* The same brightness key pressed on two devices within 100 ms is one press: a laptop whose keyboard and Video Bus
 * both report it (issue #298). Returns 1 when this press (value 1) is the echo to drop; *last_* remember the last
 * one taken. Repeats and releases are left to the caller. */
#define INPUT_DUP_MS 100
static inline int input_brightness_echo(int code, int dev, long long now_ms, int *last_code, int *last_dev, long long *last_ms) {
    if (code != KEY_BRIGHTNESSUP && code != KEY_BRIGHTNESSDOWN) return 0;
    if (*last_code == code && *last_dev != dev && now_ms - *last_ms >= 0 && now_ms - *last_ms < INPUT_DUP_MS) return 1;
    *last_code = code;
    *last_dev = dev;
    *last_ms = now_ms;
    return 0;
}

/* What a system-keys device passes on: reports and input_system_key keys, never KEY_POWER (logind's) or a tablet's
 * Windows button. */
static inline int input_syskeys_event(int type, int code) {
    return type == EV_SYN || (type == EV_KEY && input_system_key(code));
}

/* Pointer buttons in the DOM's numbering, the one the desktop's events use: 0 left, 1 middle, 2 right, 3 back, 4
 * forward; -1 for any other code. Mice send back and forward as BTN_SIDE and BTN_EXTRA (an MX Master's thumb
 * buttons, issue #159), a few as BTN_BACK and BTN_FORWARD. */
static inline int input_dom_button(int code) {
    switch (code) {
    case BTN_LEFT: return 0;
    case BTN_MIDDLE: return 1;
    case BTN_RIGHT: return 2;
    case BTN_SIDE: case BTN_BACK: return 3;
    case BTN_EXTRA: case BTN_FORWARD: return 4;
    default: return -1;
    }
}

/* Ctrl+Alt+F1…F12: the text console it asks for (1…12), or 0 for any other key (docs/SESSIONS.md, "Text consoles"). */
static inline int input_vt_key(int code) {
    if (code >= KEY_F1 && code <= KEY_F10) return code - KEY_F1 + 1;
    if (code == KEY_F11) return 11;
    if (code == KEY_F12) return 12;
    return 0;
}

/* What a Wayland app gets for a DOM button: BTN_SIDE and BTN_EXTRA for back and forward, as libinput sends them
 * (GTK, Qt and the browsers go back and forward on them; Xwayland makes them X buttons 8 and 9). */
static inline unsigned input_evdev_button(int dom) {
    static const unsigned code[5] = { BTN_LEFT, BTN_MIDDLE, BTN_RIGHT, BTN_SIDE, BTN_EXTRA };
    return dom >= 0 && dom < 5 ? code[dom] : BTN_LEFT;
}
/* A key queue that overflowed (SYN_DROPPED: the main loop was away too long and the kernel dropped events): the events
 * up to the next SYN_REPORT are skipped, then every key or button this device has down for us that the kernel says is
 * up now gets its release (a lost key-up would leave a key repeating, a modifier held or a drag going). A key pressed
 * meanwhile gets no press: a key that is lost is better than one typed twice or one never asked for.
 *   held: the keys down on this device as far as we delivered them (KEY_CNT bits); input_held_note after each EV_KEY */
#define IK_HELD_LONGS ((KEY_CNT + sizeof(unsigned long) * CHAR_BIT - 1) / (sizeof(unsigned long) * CHAR_BIT))
static inline void input_held_note(unsigned long *held, int code, int value) {
    if (code < 0 || code >= KEY_CNT) return;
    unsigned long bit = 1UL << (code % (sizeof(unsigned long) * CHAR_BIT));
    if (value) held[code / (sizeof(unsigned long) * CHAR_BIT)] |= bit;
    else held[code / (sizeof(unsigned long) * CHAR_BIT)] &= ~bit;
}
/* the keys the kernel had down at a resync that we never delivered down (their press was in what it dropped):
 * undelivered = now & ~held, or every key when the kernel's answer is unknown (the device is going away); whether any */
static inline int input_resync_undelivered(unsigned long *undelivered, const unsigned long *now, const unsigned long *held) {
    int any = 0;
    for (size_t i = 0; i < IK_HELD_LONGS; i++) {
        undelivered[i] = now ? now[i] & ~held[i] : ~0UL;
        any |= undelivered[i] != 0;
    }
    return any;
}
/* whether an EV_KEY goes on while a device is resynced (some key the kernel had down at the resync was never
 * delivered down): a press always; a release or a repeat only of a key held (one never delivered down would reach the
 * app or the desktop unmatched). A pending key's press or release settles it (it went up in what was dropped, or
 * goes up now). *left: whether pending keys remain; 0: the device is consistent again and nothing is filtered. */
static inline int input_held_pass(const unsigned long *held, unsigned long *undelivered, int code, int value, int *left) {
    if (code < 0 || code >= KEY_CNT) return 1;
    if (IK_BIT(undelivered, code) && value != 2) {
        undelivered[code / (sizeof(unsigned long) * CHAR_BIT)] &= ~(1UL << (code % (sizeof(unsigned long) * CHAR_BIT)));
        int any = 0;
        for (size_t i = 0; i < IK_HELD_LONGS; i++) any |= undelivered[i] != 0;
        *left = any;
    }
    return value == 1 || IK_BIT(held, code);
}
/* the keys to release after a resync (held but not down in now, EVIOCGKEY's answer), at most max of them into codes,
 * each cleared from held; their count */
static inline int input_resync_releases(unsigned long *held, const unsigned long *now, int *codes, int max) {
    int n = 0;
    for (int c = 0; c < KEY_CNT && n < max; c++)
        if (IK_BIT(held, c) && !IK_BIT(now, c)) { codes[n++] = c; input_held_note(held, c, 0); }
    return n;
}
#endif
