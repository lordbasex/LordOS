/* input.c — evdev device detection and event reading. */
#include "input.h"
#include "osk.h"
#include "tp/tp.h"
#include "tablet.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define LONG_BITS (8 * sizeof(long))
#define NLONGS(n) (((n) + LONG_BITS - 1) / LONG_BITS)
#include "inputkind.h"
_Static_assert(sizeof(((InputDevice *)0)->held) == IK_HELD_LONGS * sizeof(unsigned long), "held is KEY_CNT bits");
_Static_assert(sizeof(((InputDevice *)0)->undelivered) == IK_HELD_LONGS * sizeof(unsigned long), "undelivered is KEY_CNT bits");
#define HAS(bits, n) (((bits)[(n) / LONG_BITS] >> ((n) % LONG_BITS)) & 1UL)

/* Adds the device if it is a keyboard, mouse or tablet (and grabs it), or a device of system keys (not grabbed,
 * inputkind.h); otherwise closes it. */
static void add_device(Input *in, int fd, const char *path) {
    unsigned long ev[NLONGS(EV_MAX + 1)] = {0};
    unsigned long keys[NLONGS(KEY_MAX + 1)] = {0};
    unsigned long abs[NLONGS(ABS_MAX + 1)] = {0};
    ioctl(fd, EVIOCGBIT(0, sizeof ev), ev);
    ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys);
    ioctl(fd, EVIOCGBIT(EV_ABS, sizeof abs), abs);
    unsigned long props[NLONGS(INPUT_PROP_MAX + 1)] = {0};
    ioctl(fd, EVIOCGPROP(sizeof props), props);
    unsigned long rel[NLONGS(REL_MAX + 1)] = {0};
    ioctl(fd, EVIOCGBIT(EV_REL, sizeof rel), rel);

    int keyboard = HAS(ev, EV_KEY) && HAS(keys, KEY_A) && HAS(keys, KEY_ENTER);
    int mouse    = HAS(ev, EV_REL) && HAS(keys, BTN_LEFT);
    /* a graphics tablet's pen or pad (tablet.c): a pad is no pointer, even with the X and Y an old Wacom one has */
    int tabkind  = tablet_kind(ev, abs, keys, props, rel);
    int tablet   = tabkind != TAB_KIND_PAD && input_is_abs_pointer(ev, abs, keys, props);
    int syskeys  = !keyboard && !mouse && !tablet && !tabkind && input_is_system_keys(ev, keys);
    if ((!keyboard && !mouse && !tablet && !tabkind && !syskeys) || in->count >= INPUT_MAX_DEVICES) { close(fd); return; }
    /* a Video Bus where the kernel's ACPI video driver steps the brightness itself: one notch per press (issue #298) */
    if (syskeys && input_is_brightness_only(ev, keys) && input_kernel_steps_brightness("/sys")) {
        fprintf(stderr, "input: %s left to the kernel (it steps acpi_video's brightness itself)\n", path);
        close(fd);
        return;
    }

    InputDevice *d = &in->dev[in->count++];
    memset(d, 0, sizeof *d);                /* the slot may have belonged to one that was unplugged */
    d->fd = fd;
    ioctl(fd, EVIOCGNAME(sizeof d->name), d->name);
    struct input_id id = {0};
    ioctl(fd, EVIOCGID, &id);
    d->bus = id.bustype;
    if (syskeys) {
        /* Not grabbed: logind reads the power key from the same gpio-keys node (issue #131). Not a keyboard either, so
         * a tablet still gets the on-screen one. */
        d->syskeys = 1;
        d->led_state = -1;
        fprintf(stderr, "input: %s -> %s [system keys]\n", path, d->name);
        return;
    }
    d->keyboard = keyboard && osk_full_keyboard(keys, NLONGS(KEY_MAX + 1), d->name);
    d->wheel_hires = HAS(rel, REL_WHEEL_HI_RES);
    d->hwheel_hires = HAS(rel, REL_HWHEEL_HI_RES);
    unsigned long led[NLONGS(LED_MAX + 1)] = {0};
    if (HAS(ev, EV_LED)) ioctl(fd, EVIOCGBIT(EV_LED, sizeof led), led);
    for (int l = LED_NUML; l <= LED_SCROLLL; l++) if (HAS(led, l)) d->leds |= 1 << l;
    d->led_state = -1;
    /* touchpad or touchscreen (multitouch): handled by our own driver (tp/tp.c) */
    d->tp = tp_open(fd, d->name);
    if (d->tp) tablet = 0;
    if (tablet) {
        d->has_abs = 1;
        ioctl(fd, EVIOCGABS(ABS_X), &d->ax);
        ioctl(fd, EVIOCGABS(ABS_Y), &d->ay);
    }
    /* a pen or pad: tablet-v2 for the apps, and a pen is still a pointer where none takes it (main.c) */
    if (!d->tp && tabkind) d->tab = tablet_open(fd, d->name);
    /* Exclusive: keys do not reach the text console underneath. */
    if (ioctl(fd, EVIOCGRAB, 1))
        fprintf(stderr, "input: could not grab %s: %s\n", d->name, strerror(errno));
    fprintf(stderr, "input: %s -> %s%s%s\n", path, d->name,
            keyboard ? " [keyboard]" : "", d->tp ? (tp_kind(d->tp) == TP_KIND_TOUCHSCREEN ? " [touchscreen]" : " [touchpad]")
            : mouse ? " [mouse]" : d->tab ? (tabkind == TAB_KIND_PAD ? " [tablet pad]" : " [tablet pen]") : (tablet ? " [tablet]" : ""));
}

int input_open(Input *in) {
    memset(in, 0, sizeof *in);
    for (int i = 0; i < 64 && in->count < INPUT_MAX_DEVICES; i++) {
        char path[32];
        snprintf(path, sizeof path, "/dev/input/event%d", i);
        int fd = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);      /* writable: the lock lights (input_set_leds) */
        if (fd < 0) fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd >= 0) add_device(in, fd, path);
    }
    return in->count > 0 ? 0 : -1;
}

int input_open_fds(Input *in, const int *fds, int n) {
    memset(in, 0, sizeof *in);
    for (int i = 0; i < n; i++) {
        fcntl(fds[i], F_SETFL, fcntl(fds[i], F_GETFL) | O_NONBLOCK);
        add_device(in, fds[i], "(lord-sessiond)");
    }
    return in->count > 0 ? 0 : -1;
}

int input_add_fds(Input *in, const int *fds, int n) {
    int before = in->count;
    for (int i = 0; i < n; i++) {
        fcntl(fds[i], F_SETFL, fcntl(fds[i], F_GETFL) | O_NONBLOCK);
        add_device(in, fds[i], "(enchufado)");
    }
    return in->count - before;
}

void input_remove(Input *in, int idx) {
    if (idx < 0 || idx >= in->count) return;
    InputDevice *d = &in->dev[idx];
    fprintf(stderr, "input: %s is gone; closing it\n", d->name);
    close(d->fd);
    tp_free(d->tp);
    tablet_free(d->tab);
    memmove(&in->dev[idx], &in->dev[idx + 1], sizeof in->dev[0] * (size_t)(in->count - idx - 1));
    in->count--;
}

void input_close(Input *in) {
    for (int i = 0; i < in->count; i++) {
        ioctl(in->dev[i].fd, EVIOCGRAB, 0);
        close(in->dev[i].fd);
        tp_free(in->dev[i].tp);
        in->dev[i].tp = NULL;
        tablet_free(in->dev[i].tab);
        in->dev[i].tab = NULL;
    }
    in->count = 0;
}

/* after SYN_DROPPED: a release for every key or button we delivered down that the kernel says is up now, each with its
 * SYN (a touchpad's or a tablet's driver turns them into a button up, a tip lifted, a tool out of proximity); then the
 * keys the kernel has down that we never delivered are noted, so their release goes no further */
static void resync_keys(InputDevice *d, InputHandler cb, void *ud) {
    unsigned long now[sizeof d->held / sizeof d->held[0]];
    memset(now, 0, sizeof now);
    int known = ioctl(d->fd, EVIOCGKEY(sizeof now), now) >= 0;
    if (!known) memset(now, 0, sizeof now);                /* unknown (the device is going away): everything goes up */
    int codes[64], n;
    while ((n = input_resync_releases(d->held, now, codes, 64)) > 0)
        for (int k = 0; k < n; k++) {
            struct input_event up = { .type = EV_KEY, .code = (unsigned short)codes[k], .value = 0 };
            gettimeofday(&up.time, NULL);                  /* keylag.c measures from it */
            struct input_event syn = { .type = EV_SYN, .code = SYN_REPORT, .time = up.time };
            cb(ud, d, &up);
            cb(ud, d, &syn);
        }
    d->resynced = input_resync_undelivered(d->undelivered, known ? now : NULL, d->held);
}

void input_dispatch(Input *in, int idx, InputHandler cb, void *ud) {
    InputDevice *d = &in->dev[idx];
    struct input_event evs[64];
    /* at most 4 reads per call: a device that floods (a uinput one) must not hold the loop while the real keyboard's
     * queue overflows; poll() brings the rest at once. The handler must never close or reopen input (d stays valid). */
    for (int reads = 0; reads < 4; reads++) {
        ssize_t n = read(d->fd, evs, sizeof evs);
        if (n <= 0) break;
        int before_snapshot = 0;            /* a resync in this batch: its later key events are older than EVIOCGKEY */
        for (size_t i = 0; i < (size_t)n / sizeof evs[0]; i++) {
            /* the kernel's queue overflowed (the main loop was away): the events up to the next SYN_REPORT are half
             * of what happened, then every key and button is resynced (inputkind.h). A touchpad's and a tablet's own
             * drivers see the drop and its SYN_REPORT too: they skip to it (the touchpad rereads its contacts there;
             * the tablet only waits for its next axis values). */
            if (evs[i].type == EV_SYN && evs[i].code == SYN_DROPPED) {
                if (!d->dropped) fprintf(stderr, "input: %s: the kernel's event queue overflowed; keys resynced\n", d->name);
                d->dropped = 1;
                if (d->tp || d->tab) cb(ud, d, &evs[i]);
                continue;
            }
            if (d->dropped) {
                if (evs[i].type != EV_SYN || evs[i].code != SYN_REPORT) continue;
                if (d->tp || d->tab) cb(ud, d, &evs[i]);
                d->dropped = 0;
                resync_keys(d, cb, ud);
                before_snapshot = 1;
                continue;
            }
            /* read before the kernel's answer, which already counts them (and EVIOCGKEY flushed the key events
             * still queued in the kernel): a press here could have its release flushed, so none of them is used */
            if (before_snapshot && evs[i].type == EV_KEY) continue;
            if (d->syskeys && !input_syskeys_event(evs[i].type, evs[i].code)) continue;
            if (evs[i].type == EV_KEY && (evs[i].code == KEY_BRIGHTNESSUP || evs[i].code == KEY_BRIGHTNESSDOWN)) {
                /* the keyboard and the Video Bus both reporting one press: the second is dropped, with its release */
                unsigned bit = evs[i].code == KEY_BRIGHTNESSUP ? 1u : 2u;
                if (evs[i].value == 1) {
                    struct timespec ts;
                    clock_gettime(CLOCK_MONOTONIC, &ts);
                    long long now = (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
                    if (input_brightness_echo(evs[i].code, d->fd, now, &in->echo_code, &in->echo_fd, &in->echo_ms)) {
                        d->echoed |= bit;
                        continue;
                    }
                    d->echoed &= ~bit;
                } else if (d->echoed & bit) {
                    if (evs[i].value == 0) d->echoed &= ~bit;
                    continue;
                }
            }
            if (d->keyboard && evs[i].type == EV_KEY && evs[i].value == 1 && evs[i].code >= KEY_Q && evs[i].code <= KEY_M) d->typed = 1;
            if (evs[i].type == EV_KEY) {
                /* after a resync, a release or repeat of a key never delivered down goes no further; once every key
                 * the kernel had down for itself is settled, the device is consistent again and nothing is filtered.
                 * A key dropped above for good (a system-keys device's other codes, a brightness echo) never settles
                 * here: the filter then stays on, which only keeps dropping unmatched releases. */
                if (d->resynced && !input_held_pass(d->held, d->undelivered, evs[i].code, evs[i].value, &d->resynced)) continue;
                input_held_note(d->held, evs[i].code, evs[i].value);
            }
            cb(ud, d, &evs[i]);
        }
    }
}

void input_set_leds(Input *in, int mask) {
    for (int i = 0; i < in->count; i++) {
        InputDevice *d = &in->dev[i];
        int want = mask & d->leds;
        if (!d->leds || want == d->led_state) continue;
        struct input_event ev[4];
        int n = 0;
        memset(ev, 0, sizeof ev);
        for (int l = LED_NUML; l <= LED_SCROLLL; l++)
            if (d->leds & 1 << l) { ev[n].type = EV_LED; ev[n].code = (unsigned short)l; ev[n].value = (want >> l) & 1; n++; }
        ev[n].type = EV_SYN;
        ev[n].code = SYN_REPORT;
        n++;
        /* a device opened read-only or already revoked doesn't take it: not tried again until the lights change */
        if (write(d->fd, ev, sizeof ev[0] * (size_t)n) < 0 && d->led_state == -1)
            fprintf(stderr, "input: %s: could not set the lock lights: %s\n", d->name, strerror(errno));
        d->led_state = want;
    }
}

/* Read once: the kind of computer doesn't change while it runs. No DMI (a Raspberry Pi): 0. */
int input_portable_computer(void) {
    static int known = -1;
    if (known < 0) {
        int type = 0;
        FILE *f = fopen("/sys/class/dmi/id/chassis_type", "r");
        if (f) { if (fscanf(f, "%d", &type) != 1) type = 0; fclose(f); }
        known = osk_chassis_portable(type);
    }
    return known;
}

int input_has_keyboard(const Input *in) {
    for (int i = 0; i < in->count; i++) {
        const InputDevice *d = &in->dev[i];
        if (d->keyboard && osk_keyboard_counts(d->bus, input_portable_computer(), d->typed)) return 1;
    }
    return 0;
}
