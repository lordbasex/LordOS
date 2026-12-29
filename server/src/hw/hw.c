/* hw.c — main-loop glue for Settings' hardware modules (see hw.h). */
#include "hidppsvc.h"
#include "batthist.h"
#include "../ui/js_sys.h"
#include "hw.h"
#include "bt.h"
#include "jbuf.h"
#include "mpris.h"
#include "gtkact.h"
#include "notifyd.h"
#include "../sec/alsacap.h"
#include "../sec/pwguard.h"
#include "../sec/memguard.h"
#include "../media/mstudio.h"
#include "../media/mdroidcam.h"
#include "camuse.h"
#include "ppd.h"
#include "sysbus.h"
#include "pkagent.h"
#include "sleeplock.h"
#include "resumewatch.h"
#include "logindlock.h"
#include "lid.h"
#include "uevent.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "../fpak.h"
#include "../fpspawn.h"
#include "../fplend.h"
#include "../fplent.h"
#include "../apps.h"

static const DisplayHost *host;
static PowerState power;

void hw_emit(const char *kind, const char *json) { if (host && host->event) host->event(kind, json); }
const PowerState *hw_power(void) { return &power; }

/* Many batteries send a uevent only when they start or stop charging, not as the charge goes down, so
 * the percentage is also read again every POWER_POLL_MS while there is a battery, and sent only when it
 * changed (issue #25: the menu bar stayed at 81 % while the battery said 74 %, and the low-battery
 * notices never came). */
#define POWER_POLL_MS 30000.0
static double power_next;               /* CLOCK_MONOTONIC ms of the next read, 0 = none */
static char power_last[8192];

static double hw_now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static void power_changed(void) {
    power_read("/sys/class/power_supply", &power);
    batthist_tick(&power, !js_sys_unseen);          /* Settings → Battery's history (docs/BATTERY.md) */
    char j[8192];
    power_json(&power, j, sizeof j);
    power_next = power.has_battery ? hw_now_ms() + POWER_POLL_MS : 0;
    if (!strcmp(j, power_last)) return;
    snprintf(power_last, sizeof power_last, "%s", j);
    hw_emit("power", j);
}

double hw_timeout(double now) {
    double best = sleeplock_timeout(now), c = camuse_timeout(now), lt = fplent_timeout(now), pg = pwguard_timeout(now);
    if (c >= 0 && (best < 0 || c < best)) best = c;
    if (lt >= 0 && (best < 0 || lt < best)) best = lt;
    if (pg >= 0 && (best < 0 || pg < best)) best = pg;
    if (power_next <= 0) return best;
    double p = power_next > now ? power_next - now : 0;
    return best < 0 || p < best ? p : best;
}

static void td_signal(const DMsg *m) {
    if (m->path && !strcmp(m->path, "/org/freedesktop/timedate1") && m->member && !strcmp(m->member, "PropertiesChanged")) hw_timedate_refresh();
}

/* Flatpak's Spawn portal (fpspawn.c) only while flatpak is installed: nothing on the bus, no fd and no work when the
 * person never turned Flathub on. Checked again every 30 s, so turning it on in the Store needs no restart. */
static int fpspawn_bus;
static double fpspawn_next;
static void fpspawn_try(void) {
    if (!fpspawn_bus || hw_now_ms() < fpspawn_next) return;
    fpspawn_next = hw_now_ms() + 30000;
    int has = access(FPAK_FLATPAK, X_OK) == 0;
    if (fpspawn_fd() >= 0) { if (!has) fpspawn_stop(); return; }     /* removed (Settings → Flatpak): nothing left on the bus */
    if (has && fpspawn_start()) fprintf(stderr, "hw: no Flatpak Spawn portal (sub-sandboxes of Flatpak apps)\n");
}

void hw_start(const DisplayHost *h, int with_bus) {
    host = h;
    display_init(h);
    power_read("/sys/class/power_supply", &power);
    power_json(&power, power_last, sizeof power_last);
    if (power.has_battery) power_next = hw_now_ms() + POWER_POLL_MS;
    if (uevent_open()) fprintf(stderr, "hw: no kernel uevents (hotplugged displays and batteries are not followed)\n");
    if (with_bus && notifyd_start(hw_emit)) fprintf(stderr, "hw: no notification server for Linux apps\n");
    if (with_bus && mpris_start(hw_emit)) fprintf(stderr, "hw: no session bus for the Linux players (Now Playing)\n");
    fpspawn_bus = with_bus;
    apps_set_spawn_hook(fpspawn_add_view);         /* each Flatpak app's Spawn helper (fpspawner.h) */
    apps_set_lend_hook(fplend_add_view);           /* each Flatpak view's lending socket (fplend.h) */
    /* "Open with" through a lent copy, put back atomically (fplend.h); also the copies an earlier run left */
    static const AppsLentHooks lent = { fplent_prepare, fplent_started, fplent_abort };
    fplent_on_event(hw_emit);
    if (!with_bus) {}                              /* not on the login screen */
    else if (fplent_start()) fprintf(stderr, "hw: no lent copies for Flatpak apps' \"Open with\" (files open as before)\n");
    else apps_set_lent_hooks(&lent);
    fpspawn_try();
    pwguard_on_use(hw_emit);                       /* the capture indicator: what Linux apps capture (sdk/capturestatus.jsx) */
    mstudio_on_use(hw_emit);                       /* the same, for the apps reading LordOS Studio's camera (media/mstudio.c) */
    mdroidcam_on_change(hw_emit);                  /* and for Android's apps (media/mdroidcam.c, docs/ANDROID-CAMERA.md) */
    camuse_start(hw_emit);                         /* and for what opens a camera itself: a web app's web process (camuse.h) */
    if (with_bus && alsacap_start()) fprintf(stderr, "hw: no inotify (a program that opens the sound card itself isn't shown in the capture indicator)\n");
    if (with_bus && pwguard_start()) fprintf(stderr, "hw: PipeWire not reachable yet (the microphone and camera restrictions of Linux apps apply once it is)\n");
    if (with_bus && sysbus_start() == 0) {
        bt_start(hw_emit);
        ppd_start(hw_emit);
        pkagent_start(hw_emit);
        sysbus_on_signal(td_signal);
        sysbus_add_match("type='signal',sender='org.freedesktop.timedate1',interface='org.freedesktop.DBus.Properties',path='/org/freedesktop/timedate1'");
        /* the lid closed on an external display turns the built-in panel off (#97) */
        lid_start();
        /* a session lord-sessiond shows can be locked: it locks before the computer sleeps (#36) */
        if (getenv("LORDOS_SESSIOND")) sleeplock_start();
        /* and locks when logind is asked to (loginctl lock-session, lock-sessions) */
        if (getenv("LORDOS_SESSIOND")) logindlock_start();
    }
    /* without logind's word (the login screen has no system bus): the wake is seen from the clocks (GitHub #534) */
    if (!sleeplock_running() && resumewatch_start()) fprintf(stderr, "hw: no timer for the wake from sleep (it is seen on the next loop turn)\n");
}

int hw_pollfds(struct pollfd *p, int max) {
    int n = 0;
    if (n < max && uevent_fd() >= 0) p[n++] = (struct pollfd){ uevent_fd(), POLLIN, 0 };
    if (n < max && notifyd_fd() >= 0) p[n++] = (struct pollfd){ notifyd_fd(), (short)(POLLIN | (notifyd_wants_write() ? POLLOUT : 0)), 0 };
    if (n < max && mpris_fd() >= 0) p[n++] = (struct pollfd){ mpris_fd(), (short)(POLLIN | (mpris_wants_write() ? POLLOUT : 0)), 0 };
    if (n < max && gtkact_fd() >= 0) p[n++] = (struct pollfd){ gtkact_fd(), (short)(POLLIN | (gtkact_wants_write() ? POLLOUT : 0)), 0 };
    if (n < max && sysbus_fd() >= 0) p[n++] = (struct pollfd){ sysbus_fd(), (short)(POLLIN | (sysbus_wants_write() ? POLLOUT : 0)), 0 };
    if (n < max && fpspawn_fd() >= 0) p[n++] = (struct pollfd){ fpspawn_fd(), (short)(POLLIN | (fpspawn_wants_write() ? POLLOUT : 0)), 0 };
    if (n < max && camuse_fd() >= 0) p[n++] = (struct pollfd){ camuse_fd(), POLLIN, 0 };
    if (n < max && alsacap_fd() >= 0) p[n++] = (struct pollfd){ alsacap_fd(), POLLIN, 0 };
    if (n < max && fplent_fd() >= 0) p[n++] = (struct pollfd){ fplent_fd(), POLLIN, 0 };
    if (n < max && resumewatch_fd() >= 0) p[n++] = (struct pollfd){ resumewatch_fd(), POLLIN, 0 };
    /* the security-critical fds first: pwguard enforces each app's microphone, camera and screen restrictions and the
     * polkit agent answers admin prompts, so a growing list (one Spawn helper per running Flatpak app) must never push
     * them out of the poll set (a restriction would fail open). The helpers come last; those that don't fit are
     * drained by fpspawn_tick */
    if (n < max && pwguard_fd() >= 0) p[n++] = (struct pollfd){ pwguard_fd(), (short)(POLLIN | (pwguard_wants_write() ? POLLOUT : 0)), 0 };
    n += pkagent_pollfds(p + n, max - n);
    n += fpspawn_pollfds(p + n, max - n);
    return n;
}

static void (*hidraw_changed[4])(void);
void hw_on_hidraw(void (*fn)(void)) { for (int i = 0; i < 4; i++) if (!hidraw_changed[i] || hidraw_changed[i] == fn) { hidraw_changed[i] = fn; return; } }

void hw_dispatch(const struct pollfd *p, int n) {
    for (int i = 0; i < n; i++) {
        if (!p[i].revents) continue;
        if (p[i].fd == uevent_fd()) {
            int m = uevent_dispatch();
            /* a monitor may have come or gone: probe and arrange. A backlight change alone only sends the list again
             * (it carries the backlight; display_hotplug sends it too) */
            int disp = uevent_displays(m);
            if (disp == UEV_DISPLAYS_PROBE) display_hotplug();
            else if (disp == UEV_DISPLAYS_LIST) display_backlight_changed();
            if (m & UEV_POWER) { power_changed(); hidpp_kick(); }   /* a Logitech device woke up: ask lord-hidpp again */
            for (int k = 0; k < 4 && (m & UEV_HIDRAW) && hidraw_changed[k]; k++) hidraw_changed[k]();       /* a security key, perhaps */
            if (m & UEV_VIDEO) { hw_emit("cameras", "{}"); camuse_rewatch(); }   /* a camera came or went: sdk/cameras.js lists them again */
        } else if (p[i].fd == sysbus_fd()) sysbus_dispatch();
        else if (p[i].fd == notifyd_fd()) notifyd_dispatch();
        else if (p[i].fd == mpris_fd()) mpris_dispatch();
        else if (p[i].fd == gtkact_fd()) gtkact_dispatch();
        else if (p[i].fd == pwguard_fd()) pwguard_dispatch();
        else if (p[i].fd == fpspawn_fd()) fpspawn_dispatch();
        else if (p[i].fd == camuse_fd()) camuse_dispatch();
        else if (p[i].fd == alsacap_fd()) alsacap_dispatch();
        else if (p[i].fd == fplent_fd()) fplent_dispatch();
        else if (p[i].fd == resumewatch_fd()) resumewatch_read();
    }
    pkagent_dispatch(p, n);
    fpspawn_dispatch_views();
}

/* The memory pressure guard's notes for this session (sec/memguard.h): lord-sessiond appends a line to MG_DIR/<uid>
 * for each app it ended; each new line becomes the hw event "memory-guard" ({ app, proc, mb }), which the theme shows
 * as a notification. Checked once a second; the file is root's, read only. */
static void memguard_tick(double now_ms) {
    static double next;
    static long long off = -1;
    if (now_ms < next) return;
    next = now_ms + 1000;
    char p[64];
    snprintf(p, sizeof p, MG_DIR "/%u", (unsigned)getuid());
    int fd = open(p, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || st.st_uid != 0 || !S_ISREG(st.st_mode)) { if (fd >= 0) close(fd); if (off < 0) off = 0; return; }
    if (off < 0 || st.st_size < off) off = off < 0 ? st.st_size : 0;     /* at start: only what comes next; started again: all */
    if (st.st_size == off) { close(fd); return; }
    char buf[4096];
    ssize_t n = pread(fd, buf, sizeof buf - 1, off);
    close(fd);
    if (n <= 0) return;
    buf[n] = 0;
    char *end = strrchr(buf, '\n');
    if (!end) return;
    off += end - buf + 1;
    *end = 0;
    for (char *line = strtok(buf, "\n"); line; line = strtok(NULL, "\n")) {
        long epoch, mb;
        char app[96], comm[20], j[256];
        if (mg_parse_record(line, &epoch, app, sizeof app, comm, sizeof comm, &mb)) continue;
        snprintf(j, sizeof j, "{\"app\":\"%s\",\"proc\":\"%s\",\"mb\":%ld}", app, comm, mb);
        hw_emit("memory-guard", j);
    }
}

/* The computer woke up and nobody here heard logind say so (the login screen; resumewatch.h, GitHub #534): the
 * monitors are probed again and the screen comes on, as a key would turn it on. The wake from the power button or
 * the lid is no input, so a login screen kept dark for a lock (lord.display.blank) stayed black until the trackpad. */
static void resume_tick(void) {
    double slept;
    if (!resumewatch_check(&slept)) return;
    if (slept > 0) fprintf(stderr, "sleep: the computer woke up (%.0f s asleep): the screen comes on\n", slept / 1000.0);
    else fprintf(stderr, "sleep: the computer woke up (the kernel counted a sleep its clocks don't show): the screen comes on\n");
    display_resumed();
    display_woke(hw_now_ms());          /* also without the card yet: it may come with a stale "stay dark" (#534) */
}

void hw_events(void) {
    resume_tick();
    memguard_tick(hw_now_ms());
    if (power_next > 0 && hw_now_ms() >= power_next) power_changed();
    sleeplock_tick(hw_now_ms());
    bt_flush_events();
    notifyd_tick();
    mpris_tick();
    gtkact_tick();
    pwguard_tick();
    camuse_tick(hw_now_ms());
    fplent_tick(hw_now_ms());
    fpspawn_try();
    fpspawn_tick();
    pkagent_tick();
    if (sysbus_up() && sysbus_wants_write()) dbus_flush(sysbus_conn());
}

/* ---- timedated (read-only: NTP, synchronized, can NTP) ---- */

static void got_timedate(const DMsg *m, void *ctx) {
    (void)ctx;
    int ntp = 0, synced = 0, can = 0, rtc = 0;
    char zone[96] = "";
    if (m && m->type == DBUS_RETURN && m->sig && !strcmp(m->sig, "a{sv}")) {
        DRd r;
        dr_init(&r, m);
        size_t end = dr_arr(&r, 8);
        while (!r.err && dr_more(&r, end)) {
            dr_struct(&r);
            const char *k = dr_str(&r, NULL), *sig = dr_variant(&r);
            if (r.err || !k || !sig) break;
            if (!strcmp(sig, "b")) {
                int v = dr_bool(&r);
                if (!strcmp(k, "NTP")) ntp = v;
                else if (!strcmp(k, "NTPSynchronized")) synced = v;
                else if (!strcmp(k, "CanNTP")) can = v;
                else if (!strcmp(k, "LocalRTC")) rtc = v;
            } else if (!strcmp(sig, "s") && !strcmp(k, "Timezone")) {
                const char *z = dr_str(&r, NULL);
                snprintf(zone, sizeof zone, "%s", z ? z : "");
            } else dr_skip(&r, sig);
        }
    }
    HBuf b = { 0 };
    hb_printf(&b, "{\"available\":%s,\"ntp\":%s,\"synced\":%s,\"canNTP\":%s,\"localRTC\":%s,\"zone\":",
              m && m->type == DBUS_RETURN ? "true" : "false", ntp ? "true" : "false", synced ? "true" : "false",
              can ? "true" : "false", rtc ? "true" : "false");
    hb_str(&b, zone);
    hb_printf(&b, "}");
    char *j = hb_take(&b);
    if (j) hw_emit("timedate", j);
    free(j);
}

void hw_timedate_refresh(void) {
    if (!sysbus_up()) { got_timedate(NULL, NULL); return; }
    DBuf b;
    dw_init(&b);
    dw_str(&b, "org.freedesktop.timedate1");
    if (!sysbus_call("org.freedesktop.timedate1", "/org/freedesktop/timedate1", "org.freedesktop.DBus.Properties", "GetAll", "s", &b, got_timedate, NULL))
        got_timedate(NULL, NULL);
    dw_free(&b);
}
