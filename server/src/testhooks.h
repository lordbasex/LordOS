/* testhooks.h — what the Wayland conformance tool needs from a headless lord-server that a real session never has
 * (tools/wl-conformance.mjs, docs/WAYLAND.md "Conformance").
 *
 * Compiled only into build/lord-server-test (the same sources with -DLORD_TEST_HOOKS, `make -C server
 * build/lord-server-test`): the installed lord-server has no `--test-hooks` flag, no socket and none of this code.
 * Even there, only with `--headless WxH --test-hooks` (refused otherwise, and on the login screen). It makes
 * one socket, $XDG_RUNTIME_DIR/lordos-test-hooks.sock (0600, SOCK_SEQPACKET, the same user only: SO_PEERCRED), and
 * takes one short text command per message:
 *
 *   ptr X Y             the pointer moves to (X, Y), logical pixels: the remote desktop's injection (main.c)
 *   btn B 1|0           button B (0 left, 1 middle, 2 right) pressed or released, the same way, as the person at the computer
 *   vbtn B 1|0          the same by a remote viewer (sec/viewerinput.h)
 *   wheel N             N wheel steps (+ up)
 *   key C 1|0           key C (an evdev code, 1 to 0x2ff) pressed or released, as the remote desktop types it (main.c's
 *                       remote_key): the window drag modifier's test (tests/moddrag_headless.sh) and the Machines harness
 *                       (tools/vm/e2e/machines), whose text goes in this way (remote.sock takes only root's connections)
 *   own T C V           one evdev event (type, code, value) of a keyboard and mouse of this computer's own, through main.c's
 *                       on_input as a real device's: what only the person at the computer may do, and a remote viewer's
 *                       ptr, btn and key above may not (tests/mac_wifi_scene)
 *   watched 1|0         as if somebody were connected from another computer (remote.sock takes only root's connections): what
 *                       is refused then, a secret field and Broadcom's driver (tests/mac_wifi_scene)
 *   tablet add|remove   a fake graphics tablet's pen and pad appear or go away (tablet.c's own tablet_new)
 *   pen|pad T C V       one evdev event (type, code, value) of that pen or pad, through tablet.c and wl_tablet.c as a
 *                       real device's
 *   xwl                 a Wayland connection lord-server makes itself and treats as Xwayland's (the only client that
 *                       may bind xwayland_shell_v1), its socket's other end handed back (SCM_RIGHTS); refused while
 *                       Xwayland runs
 *   lease plug|unplug   a fake card with a desktop display and a non-desktop one (a VR headset): drm-lease-v1's global,
 *                       its connectors and leases (memfds, never a real card) with the real permission prompt
 *   frame W [N]         one picture written as $XDG_RUNTIME_DIR/lordos-test-frame-W.ppm (binary PPM): W output, what the
 *                       headless display shows; screenshot, media_screenshot of the whole screen; mirror, what
 *                       media_composed hands the remote desktop, the screen-sharing API and the recording; portal, the
 *                       Screenshot portal's still of the screen (cast_still); window N, a window (node N) shared alone.
 *                       The protected windows' test (tests/protected_headless.sh, docs/PRIVACY.md)
 *   press PID           "ok MS": when the person's last press went to a window of that process (wl_press_ms), "ok 0": it was
 *                       another's
 *   agent 1|0           the presses and keys from here on are an AI agent's, as wl.c tells them (hands_injecting), until 0
 *                       (both: tests/lastpress_headless.py)
 *   touch X Y 1|0       a finger down on, or up from, the touchscreen there (wl_input.c); from the first
 *                       one on, the seat has a touchscreen
 *   alone               "ok 1" while a program with the whole screen without asking would go on with no chooser
 *                       (portal_cast_alone), else "ok 0"
 *   say WHAT N          what portal_cast_alone asks is N, for "alone" only: screens (lit, 0 as it is), mirror,
 *                       viewers, holder, agent-on (connected), agent-input (tests/alone_headless.py)
 *   where               "ok X Y": where the person's pointer image is drawn (Hands: an agent's input never moves it,
 *                       tests/hands_e2e.py)
 *   displays N          the headless frame split into N (1 to 4) displays side by side, as N monitors: one wl_output
 *                       each and lord.screen.displays (one frame is still painted). Full screen on one display and the
 *                       keyboard on another (tests/fskbd_headless.sh)
 *   droid               "ok OWN PKG": the Android window as an agent's input is judged (wl_hands_droid_win): OWN 1 all its
 *                       layers are PKG's, -1 another app's is among them, 0 not known (tests/droidlayers_headless.sh)
 *   painted             "ok N": the pixels of the UI repainted (its damage, summed over every frame) since the last
 *                       time it was asked. A fullscreen window's subsurface repaints its own box, not the window's
 *                       place (tests/fsub_headless.sh, GitHub #232)
 *   stall AT MS sleep|spin  the main loop is blocked from now until AT (CLOCK_MONOTONIC, ns; at most a second ahead) and MS
 *                       (1 to 1000) milliseconds more, those asleep or using the processor: a frame due at AT is MS late
 *                       (tests/wltiming_headless.sh "canfail": the check of late frames must find it)
 *   theme PATH          the desktop style switches to the theme bundle at PATH (an absolute path to a readable file), as
 *                       lord.themes.use asks it: the same switch_theme in main.c's loop, Linux windows remapped into the
 *                       new theme (tests/wlburst_headless.sh)
 *
 * The answer is "ok" or "err <why>". Nothing here reaches a real device, card or another session. */
#ifndef LORD_TESTHOOKS_H
#define LORD_TESTHOOKS_H

#include <poll.h>

typedef struct {
    void (*pointer)(int x, int y);
    void (*button)(int button, int down);
    void (*wheel)(int steps);
    int  (*tablet)(int add);                                     /* 0 on success */
    int  (*tablet_event)(int pad, unsigned type, unsigned code, int value);
    int  (*xwl)(void);                                           /* the client's end, or -1 */
    int  (*lease)(int plugged);                                  /* 0 on success */
    void (*key)(int code, int down);                             /* a key (testhooks.c checks the code's range) */
    int  (*frame)(const char *which, long node);                 /* 0 when the picture was written */
    long long (*painted)(void);                                  /* UI pixels repainted since the last call */
    void (*where)(int *x, int *y);                               /* where the person's pointer image is */
    int  (*displays)(int n);                                     /* 0 when the frame was split into n displays */
    int  (*theme)(const char *bundle);                           /* 0 when the switch to that bundle was asked for */
    int  (*droid)(char *pkg, int n);                             /* the first Android window's `own` and package; -9: none */
    void (*own)(unsigned type, unsigned code, int value);        /* an evdev event of this computer's own keyboard or mouse */
    void (*watched)(int on);                                     /* a remote viewer, made up */
    void (*viewer_button)(int button, int down);
    double (*press)(unsigned pid);                               /* wl_press_ms */
    void (*agent)(int on);
    void (*touch)(int x, int y, int down);
    int  (*alone)(void);
    int  (*say)(const char *what, int n);                        /* 0, or -1: no such thing */
} TestHooks;

int  testhooks_start(const TestHooks *h);   /* after dropping privileges; 0 when the socket listens */
int  testhooks_pollfds(struct pollfd *p, int max);
void testhooks_dispatch(const struct pollfd *p, int n);
void testhooks_stop(void);

#endif
