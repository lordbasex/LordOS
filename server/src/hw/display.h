/* display.h — Settings → Displays on the lord-server side (docs/SETTINGS.md, "Displays", and
 * docs/DISPLAYS.md for several displays and HiDPI).
 *
 *   - lists the card's outputs with their EDID name, modes, scale and place in the arrangement;
 *   - decides the configuration of every connected display (display_plan): mode, rotation, scale
 *     (100–300 % in 25 % steps), position in the global logical space, extend or mirror, and the
 *     main display (menu bar and Dock). main.c applies it between frames (display_take_resync);
 *   - live changes are kept per display (EDID identity) and saved on "Keep" in
 *     ~/.config/lordos/displays.json;
 *   - Night Light: a color temperature on every CRTC's gamma LUT, or a software LUT applied while
 *     copying frames when a card has no gamma (virtio-gpu, some ARM boards);
 *   - idle: screen off (DPMS on every display) after N seconds without input, plus "lock" and
 *     "sleep" notices for the theme. Deadlines go into the main loop's poll timeout: no polling;
 *   - hotplug: hw/uevent.c calls display_hotplug() on a DRM "change" uevent;
 *   - automatic rotation of the built-in panel from the accelerometer (hw/accel.h): its orientation is
 *     added to the chosen rotation, is never saved, and is read only while the screen is on;
 *   - the lid (hw/lid.h): closed with another display connected, the built-in panel is left out;
 *   - a display the person turned off (display_set_off) is left out too, never the last one. */
#ifndef LORD_HW_DISPLAY_H
#define LORD_HW_DISPLAY_H

#include <stddef.h>
#include <stdint.h>
#include "../kms.h"
#include "../canvas.h"
#include "../outputs.h"

typedef struct {
    Kms *(*kms)(void);                  /* the main card head while the session is on the monitor, else NULL */
    void (*redraw)(void);               /* full damage (the software tint changed, screen back on) */
    void (*event)(const char *kind, const char *json);   /* → __lordHw(kind, data) */
    int (*heads)(Kms **out, int max);   /* every display head in use (gamma, DPMS); NULL = only kms() */
} DisplayHost;

/* One display of the plan. */
typedef struct {
    uint32_t conn;
    char id[96], name[64], connector[32];
    struct drm_mode_modeinfo mode;
    int rot;                            /* 0..3: ×90° clockwise, by software (the chosen one + auto_rot) */
    int auto_rot;                       /* what automatic rotation added (built-in panel, accel.h) */
    int builtin;                        /* eDP, LVDS or DSI: the panel of a laptop or a tablet */
    int scale;                          /* percent: 100, 125, 150, 175, 200 */
    int recommended;
    int mm_w, mm_h;
    int chroma[8];                      /* its EDID's chromaticities ×1,000,000 (edid.h), all 0 if unknown */
    OutView v;                          /* its place in the global logical space */
} DisplayOut;

typedef struct {
    int n, main, mirror;                /* main: index of the display with the menu bar and the Dock */
    int bw, bh;                         /* size of the global logical space */
    DisplayOut o[OUT_MAX];
} DisplayPlan;

void display_init(const DisplayHost *h);                /* after dropping root (needs $HOME) */
/* lord-server --greeter (#242): the display on LORD_MAIN_SCALE's connector opens at that scale when it has none saved */
void display_set_greeter(int on);
int  display_is_greeter(void);
/* For kms_set_picker: the display the session opens first (the main one), and its mode. */
int  display_pick(const KmsOutput *o, int n, int *index, struct drm_mode_modeinfo *mode);
/* The configuration for the connected outputs (o from kms_outputs). Returns plan->n. */
int  display_plan(const KmsOutput *o, int n, DisplayPlan *plan);
/* main.c: the configuration changed (Settings, hotplug): build a plan and apply it now (no flip
 * pending). 1 if there is something to do. */
int  display_take_resync(void);
/* main.c after applying: ok = 0 → the previous configuration is restored (and applied again). */
void display_resync_done(int ok, const DisplayPlan *applied);
void display_attached(void);            /* the session got the monitor (or started on it) */
void display_detached(void);
void display_hotplug(void);             /* DRM uevent: connectors may have changed */
void display_resumed(void);             /* the computer woke up (hw/sleeplock.c): the same, no uevent may have come */
void display_backlight_changed(void);   /* backlight uevent: the list again, without probing the monitors */
/* Counts DRM uevents, also without a monitor: main.c retries a lent card that had nothing connected
 * (a board booted headless, the monitor plugged in later). */
unsigned display_hotplug_seq(void);

/* JSON for lord.display.list(). Returns a malloc'd string. */
char *display_list_json(void);
/* Apply live (not saved): output id, w×h, refresh in mHz (0 = best), rotation 0..3 (×90°), scale in
 * percent (100–300, 25 % steps; 1 and 2 are read as 100 and 200). 0 if accepted. */
int  display_request(uint32_t conn, int w, int h, int refresh_mhz, int rotation, int scale);
/* Arrangement (extend): drop display conn at logical (x, y) relative to the main display's top-left
 * corner; it snaps next to the others (outputs.c). apply = 0 only computes. Returns 0 and the
 * snapped position. */
int  display_arrange(uint32_t conn, int x, int y, int apply, int *sx, int *sy);
int  display_set_mirror(int on);        /* mirror every display to the main one, or extend */
/* Turn one display off or back on (GitHub #406), by connector. Off: like an unplug (its head closes, its windows move to
 * the others), kept by display_save; -1 for the only one on. On: at once and saved. Ignored in a plan that would have
 * nothing left on (display_plan), so whatever is unplugged later, something is lit. */
int  display_set_off(uint32_t conn, int off);
int  display_set_main(uint32_t conn);   /* the display with the menu bar and the Dock */
/* Screenshots, recording and the remote desktop see the main display (0) or every one (1). */
void display_set_capture_all(int all);
int  display_capture_all(void);
/* Save the current configuration (modes, scales, arrangement, mirror, main display). 0 if written. */
int  display_save(uint32_t conn);
int  display_cpu_only(void);            /* a rotated display: composed by the CPU, no GPU path */
/* Settings → Displays, "Rotate automatically" (hw/accel.h): the built-in panel follows the
 * accelerometer. Saved in displays.json at once; unset, it is on for a tablet or convertible chassis. */
void display_set_auto_rotate(int on);
int  display_auto_rotate(void);         /* on, and there is an accelerometer */
/* The rotation a touchscreen's positions go through: the built-in panel's, or the only display's. */
int  display_touch_rotation(void);
/* The lid (hw/lid.c, issue #97): while it is closed and another display is connected, the built-in
 * panel leaves the plan (its windows move to the others, as on an unplug) and comes back when it opens.
 * With only the panel connected it is kept. Never saved. */
void display_set_lid(int closed);
int  display_lid_closed(void);
const DisplayPlan *display_current(void);   /* the plan main.c applied last (n = 0 before any) */

/* Software rotation (CPU path): rect r of the upright frame (lw×lh) in physical coordinates of the
 * card's buffer, and the copy of that rect into it. rot 1 = 90° clockwise. */
Rect display_rotate_rect(Rect r, int lw, int lh, int rot);
void display_rotate_copy(const Canvas *src, Rect r, Canvas *dst, int rot);
/* Same, from a buffer whose first pixel is (ox, oy) of the upright frame (a cursor composited apart). */
void display_rotate_copy_at(const uint32_t *px, int stride, int ox, int oy, Rect r, int lw, int lh, Canvas *dst, int rot);
/* Physical normalized position (0..1, as a tablet reports it) → upright normalized position. */
void display_unrotate_point(int rot, double px, double py, double *lx, double *ly);

/* Night Light: kelvin (6500 = off). Hardware gamma when the CRTC has one, else software. */
void display_set_temperature(int kelvin);
int  display_temperature(void);
const uint8_t *display_soft_lut(void);  /* 3×256 (r, g, b) when the software tint is on, else NULL */
void display_tint(Canvas *c, Rect r);   /* apply the software LUT in place */
/* Sunrise/sunset for a date at the time zone's coordinates (zone1970.tab), minutes UTC. */
int  display_sun(const char *zone, int y, int m, int d, double *rise, double *set);

/* Idle (seconds; 0 = never): screen off, lock notice, sleep notice. sleep_first_s (0 = sleep_s) is the
 * first sleep deadline, until the next input: a locked session's time left, kept by the login screen. */
void display_set_idle(int off_s, int lock_s, int sleep_s, int sleep_first_s);
void display_activity(double now_ms);   /* any activity (input, a video keeping the screen on, remote input) */
/* Around the theme's idle "resume" (hw/sleeplock.c): the screen comes on right after it, so a lock asked for
 * meanwhile is not reported dark (display_idle_state), and the login screen it hands to is not left blank (#534). */
void display_waking(int on);
/* The computer woke and this process noticed it itself (hw/resumewatch.c, the login screen): display_activity, and a
 * display_blank (a stale "stay dark" for a lock sent before the sleep) is ignored for 10 s after it (#534). */
void display_woke(double now_ms);
double display_last_activity(void);      /* when the last one was (ms, now_ms's clock): ext-idle-notify (wl.c) */
void display_input(double now_ms);      /* local input: a lock already due goes first (issue #36) */
double display_timeout(double now_ms);  /* ms to the next idle deadline, or -1 */
void display_tick(double now_ms);
int  display_is_off(void);              /* DPMS off: main.c does not render */
int  display_on_monitor(void);          /* this session has the card (it is the one on the screen) */
double display_dark_ms(double now_ms);  /* how long the screen has been off after idle (0 if it is on) */
void display_left(void);                /* RP_UNDISPLAY (for LORD_IDLE_HEADLESS, development only) */
void display_wake(void);                /* turn the screen back on now */
/* Turn the screen off as soon as this process has the card (now, or when it is lent), until the next
 * input: the login screen shown by an idle lock stays dark (docs/SETTINGS.md). */
void display_blank(void);
/* For a lock: is the screen off after idle, the display-off and sleep timeouts (s, 0 = never) and the
 * seconds left until the sleep deadline (0 = none, or due now). */
void display_idle_state(int *dark, int *off_s, int *sleep_s, int *sleep_left_s);

#endif
