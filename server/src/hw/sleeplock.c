/* sleeplock.c — the screen locks before the computer sleeps (see sleeplock.h). */
#include "sleeplock.h"
#include "display.h"
#include "hw.h"
#include "sysbus.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define LOGIN1      "org.freedesktop.login1"
#define LOGIN1_PATH "/org/freedesktop/login1"
#define LOGIN1_MGR  "org.freedesktop.login1.Manager"
/* logind waits for a delay inhibitor at most InhibitDelayMaxSec (5 s by default): ours is let go before */
#define HOLD_MS 4000.0

static int inhibit_fd = -1, asking, lock_sent, holding, started;
static char owner[128];                 /* logind's unique name; "" while it has none */
static double hold_until;               /* CLOCK_MONOTONIC ms */
static double lock_sent_at;             /* CLOCK_MONOTONIC ms of the last lord.session.lock(); 0 none */
static double asleep_at, dark_before;   /* CLOCK_BOOTTIME ms at PrepareForSleep(true); ms dark before it */

static double clock_ms(clockid_t id) {
    struct timespec t;
    clock_gettime(id, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

int sleeplock_inhibitor(void) { return inhibit_fd; }

static void (*wait_start)(void);
static int (*wait_busy)(void);
static int waiting;                     /* what release() was asked for waits for wait_busy() */
static char wait_why[96];
void sleeplock_set_wait(void (*start)(void), int (*busy)(void)) { wait_start = start; wait_busy = busy; }

static void release(const char *why) {
    if (inhibit_fd >= 0) {
        close(inhibit_fd);
        if (why) fprintf(stderr, "sleep: %s\n", why);
    }
    inhibit_fd = -1;
    holding = waiting = 0;
}

/* before a sleep: what is being closed goes first, within the time logind gives */
static void release_when_idle(const char *why) {
    if (inhibit_fd >= 0 && wait_busy && wait_busy()) {
        if (!holding) hold_until = clock_ms(CLOCK_MONOTONIC) + HOLD_MS;
        holding = waiting = 1;
        snprintf(wait_why, sizeof wait_why, "%s", why ? why : "");
        return;
    }
    release(why);
}

static void got_inhibit(const DMsg *m, void *ctx) {
    (void)ctx;
    asking = 0;
    if (!m || m->type != DBUS_RETURN || !m->sig || strcmp(m->sig, "h") || m->n_fds != 1) {
        fprintf(stderr, "sleep: logind did not give a sleep delay (%s): the lock before sleep is not waited for\n",
                m && m->error ? m->error : "no answer");
        return;
    }
    DRd r;
    dr_init(&r, m);
    uint32_t idx = dr_u32(&r);
    if (r.err || idx != 0) return;
    if (inhibit_fd >= 0) close(inhibit_fd);
    inhibit_fd = fcntl(m->fds[0], F_DUPFD_CLOEXEC, 3);     /* the message's own is closed after this */
}

static void take(void) {
    if (asking || inhibit_fd >= 0 || !owner[0]) return;
    DBuf b;
    dw_init(&b);
    dw_str(&b, "sleep");
    dw_str(&b, "LordOS");
    dw_str(&b, "Locking the screen before sleep");
    dw_str(&b, "delay");
    if (sysbus_call(LOGIN1, LOGIN1_PATH, LOGIN1_MGR, "Inhibit", "ssss", &b, got_inhibit, NULL)) asking = 1;
    dw_free(&b);
}

static void on_owner(const char *name, const char *o) {
    (void)name;
    snprintf(owner, sizeof owner, "%s", o ? o : "");
    if (owner[0]) take();
}

static void going_to_sleep(void) {
    double mono = clock_ms(CLOCK_MONOTONIC);
    asleep_at = clock_ms(CLOCK_BOOTTIME);
    dark_before = display_dark_ms(mono);
    /* a lock sent just before (the theme's idle sleep locks first, then asks for the sleep: hardware.jsx) counts too:
     * the sleep waits for the login screen to take the monitor, so it is on the screen when the computer wakes and
     * sees the wake itself (hw/resumewatch.c). Without this the hand-off spanned the sleep and the login screen took
     * the monitor after the wake, dark, and stayed black until input (GitHub #534). */
    lock_sent = lock_sent_at > 0 && mono - lock_sent_at < HOLD_MS;
    lock_sent_at = 0;                   /* one sleep each */
    if (wait_start) wait_start();
    if (!display_on_monitor()) { release_when_idle(NULL); return; }  /* not on the screen: nothing to hide */
    hw_emit("idle", "{\"stage\":\"suspend\"}");             /* the theme locks if the settings say so */
    if (lock_sent && display_on_monitor() && inhibit_fd >= 0) {
        holding = 1;
        hold_until = mono + HOLD_MS;
        fprintf(stderr, "sleep: locking the screen before the computer sleeps\n");
    } else release_when_idle(lock_sent ? NULL : "the computer sleeps (no lock asked for)");
}

static void woke(void) {
    double slept = asleep_at > 0 ? clock_ms(CLOCK_BOOTTIME) - asleep_at + dark_before : 0;
    asleep_at = dark_before = 0;
    lock_sent_at = 0;
    release(NULL);
    /* a monitor plugged in or out while asleep may send no uevent: the connectors are probed again. Before the
     * theme hears "resume", so what it does then is on the displays that are there. */
    display_resumed();
    if (display_on_monitor()) {
        char j[64];
        snprintf(j, sizeof j, "{\"stage\":\"resume\",\"slept\":%.0f}", slept > 0 ? slept / 1000.0 : 0.0);
        /* a lock the theme asks for now hands the login screen a screen that is lit, not dark (GitHub #534): it
         * would stay dark until input (lord.display.blank), as the wake itself is no input */
        display_waking(1);
        hw_emit("idle", j);
        display_waking(0);
        /* the screen comes back on by itself (GitHub #214): opening the lid or the power button is the person
         * returning, as a key would be. The theme heard "resume" first, so a lock it asks for (lockAfterWake) is
         * what the screen shows, and the idle timers start again from now. */
        display_activity(clock_ms(CLOCK_MONOTONIC));
    }
    take();                             /* for the next sleep */
}

static void on_signal(const DMsg *m) {
    if (m->type != DBUS_SIGNAL || !m->member || strcmp(m->member, "PrepareForSleep") || !m->iface ||
        strcmp(m->iface, LOGIN1_MGR) || !m->path || strcmp(m->path, LOGIN1_PATH) || !m->sig || strcmp(m->sig, "b") ||
        !m->sender || !owner[0] || strcmp(m->sender, owner))
        return;                         /* only logind itself (the bus sets the sender) */
    DRd r;
    dr_init(&r, m);
    int sleeping = dr_bool(&r);
    if (r.err) return;
    if (sleeping) going_to_sleep();
    else woke();
}

void sleeplock_start(void) {
    if (!sysbus_up()) return;
    started = 1;
    sysbus_on_signal(on_signal);
    sysbus_add_match("type='signal',sender='" LOGIN1 "',path='" LOGIN1_PATH "',interface='" LOGIN1_MGR "',member='PrepareForSleep'");
    sysbus_watch_name(LOGIN1, on_owner);
}

int sleeplock_running(void) { return started; }

void sleeplock_lock_sent(void) { lock_sent = 1; lock_sent_at = clock_ms(CLOCK_MONOTONIC); }

void sleeplock_monitor_taken(void) {
    lock_sent_at = 0;                   /* that lock is done: it no longer holds a sleep that comes later */
    if (holding && !waiting) release_when_idle("the screen is locked; the computer may sleep");
}

double sleeplock_timeout(double now) {
    if (!holding) return -1;
    if (waiting && hold_until > now) return hold_until - now < 50 ? hold_until - now : 50;
    return hold_until > now ? hold_until - now : 0;
}

void sleeplock_tick(double now) {
    if (holding && waiting && !wait_busy()) { release(wait_why[0] ? wait_why : NULL); return; }
    if (holding && now >= hold_until) release("the monitor was not taken in time; letting the computer sleep");
}
