/* pads.h — game controllers for Android games (docs/ANDROID-CONTROLLERS.md; AGENTS.md "Game controllers for Android").
 *
 * lord-server reads the controllers itself, lent by lord-sessiond while the session on the monitor has an Android window
 * open, and tells Android's input reader what they do, over the socket lord-droid makes for Android's `system` user
 * (padproto.h). Nothing is sent unless the gate is open: main.c computes it at every turn of its loop (the window with
 * the keyboard is Android's, the session is on the monitor and unlocked, no prompt or menu of LordOS's is up, the
 * person's switch is on). When it closes, every button goes up, every stick to its centre and the rumble stops; when it
 * opens, a button already held doesn't count until it is pressed again.
 *
 * Controllers are never grabbed (Linux games go on reading them), and nothing of theirs reaches JavaScript, an app, Hands or the
 * remote desktop; none of those has a way to press one either. A press is activity (an agent waits, the screen stays on),
 * never proof that a person is there. Everything runs on lord-server's main thread and nothing here waits. */
#ifndef LORD_PADS_H
#define LORD_PADS_H
#include "padproto.h"
#include <linux/input.h>
#include <poll.h>
#include <sys/types.h>

#define PADS_POLL     (PAD_MAX + 3)
#define PADS_RATE     50            /* rumble messages a second, all controllers together */
#define PADS_FLOOD    1000          /* messages of any kind in a second that close the line */
#define PADS_RETRY_MS 2000
#define PADS_ACCEPT_MS 500          /* between two connections from Android */

typedef struct {
    void (*ask)(int on);            /* lend the controllers (1) or take them back (0) */
    void (*active)(void);           /* a controller was used: activity, never proof of a person */
    int  (*supported)(void);        /* the installed lord-droid knows the `pads` verb */
} PadsHost;

void   pads_init(const PadsHost *h);
void   pads_enable(int on);         /* the person's switch */
int    pads_enabled(void);
/* the models whose A/B and X/Y are exchanged ("Swap A/B and X/Y"): vendor << 16 | product, at most PADS_SWAPS */
#define PADS_SWAPS 16
void   pads_swap(const uint32_t *ids, int n);
/* the controllers plugged in now, for Settings: read from <sys>/class/input, no device is opened; the model and LordOS's own
 * name for it, never the device's own name or its serial. One line a model; how many */
typedef struct { uint16_t vendor, product; const char *name; } PadSeen;
int    pads_present(const char *sys, PadSeen *out, int max);
/* controllers lent (the fds are ours from here); each checked again, at most PAD_MAX, the rest closed */
void   pads_add_fds(const int *fds, int n);
/* the session left the monitor: every controller is closed, whatever lord-sessiond revoked */
void   pads_gone(void);
/* once a turn. want: an Android window is open and the session is on the monitor. gate: what it does may be sent now.
 * Returns the milliseconds until it must be called again, or -1 */
double pads_tick(double now, int want, int gate);
int    pads_pollfds(struct pollfd *p, int max);
void   pads_dispatch(const struct pollfd *p, int n, double now);
int    pads_count(void);
void   pads_stop(void);

/* pure, for the tests too */
int    pads_describe(const unsigned long *keys, const unsigned long *abs, const struct input_absinfo *ai, const struct input_id *id, int rumble, int slot, PadAdd *a);
int    pads_neutral(const PadAdd *a, int axis);         /* where that axis rests */
const char *pads_model(unsigned vendor, unsigned product);
uid_t  pads_android_uid(uid_t person);                  /* Android's `system`, as this computer sees it; (uid_t)-1 none */

#ifdef PADS_TEST
/* a controller with no device behind it, and a line with no Android */
int    pads_test_add(const struct input_absinfo *ai, const unsigned long *keys, const unsigned long *abs, const struct input_id *id, int rumble);
void   pads_test_event(int slot, int type, int code, int value);
void   pads_test_state(int slot, int code, int down, int axis, int value);   /* the device's own state, not reported */
void   pads_test_link(int fd);
int    pads_test_listener(int fd);                      /* what a descriptor from lord-droid must be: 0 taken */
int    pads_test_accept(uid_t android);                 /* accepts from the listener as if Android's system were that uid */
extern int pads_test_rumbles, pads_test_strong, pads_test_weak, pads_test_ms;
#endif
#endif
