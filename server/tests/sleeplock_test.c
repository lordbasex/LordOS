/* sleeplock_test.c — the lock before sleep (src/hw/sleeplock.c, issue #36), with the system bus, the
 * display and the theme replaced by this file:
 *   - the delay inhibitor is asked for once logind has an owner, and kept (its fd) from the reply;
 *   - PrepareForSleep(true) from logind tells the theme "suspend"; a lock asked for keeps the inhibitor
 *     until the monitor is taken, or at most 4 s; no lock lets it go at once;
 *   - a session that is not on the screen is not told and does not delay the sleep;
 *   - PrepareForSleep(false) tells "resume" with the seconds asleep, turns the screen back on (GitHub #214) and asks
 *     for a new inhibitor;
 *   - the signal from anyone but logind's own connection, or with the wrong signature, is ignored;
 *   - while the theme hears "resume" the display says it is waking, so a lock then is not handed on dark (GitHub #534);
 *   - without the bus (the login screen), a wake is seen from CLOCK_BOOTTIME growing over CLOCK_MONOTONIC
 *     (src/hw/resumewatch.c, GitHub #534): the rule, whole boots with the clocks replaced (the first sleep of a boot
 *     whose clocks are 95 ns apart the wrong way, and the second), lord-sessiond's mark, and the kernel's count of
 *     sleeps where the clocks go on; the timerfd that wakes the loop is made and armed. */
#include "hw/sleeplock.h"
#include "hw/sysbus.h"
#include "hw/display.h"
#include "hw/hw.h"
#include "hw/resumewatch.h"

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int fails, total;
static void check(int ok, const char *what) { total++; if (!ok) { fails++; printf("FAIL: %s\n", what); } }

/* ---- the system bus, replaced ---- */
static SbSignal sig_fn;
static SbOwner owner_fn;
static SbReply reply_fn;
static int inhibit_calls, matches;
static char inhibit_args[160];

int sysbus_up(void) { return 1; }
void sysbus_on_signal(SbSignal fn) { sig_fn = fn; }
void sysbus_add_match(const char *rule) { if (strstr(rule, "member='PrepareForSleep'") && strstr(rule, "sender='org.freedesktop.login1'")) matches++; }
void sysbus_watch_name(const char *name, SbOwner fn) { if (!strcmp(name, "org.freedesktop.login1")) owner_fn = fn; }
uint32_t sysbus_call(const char *dest, const char *path, const char *iface, const char *member,
                     const char *sig, const DBuf *body, SbReply cb, void *ctx) {
    (void)ctx;
    if (strcmp(dest, "org.freedesktop.login1") || strcmp(path, "/org/freedesktop/login1") ||
        strcmp(iface, "org.freedesktop.login1.Manager") || strcmp(member, "Inhibit") || strcmp(sig, "ssss")) return 0;
    inhibit_calls++;
    reply_fn = cb;
    /* the four strings, for the check below */
    DMsg m = { .sig = "ssss", .body = body->p, .body_len = (uint32_t)body->n };
    DRd r;
    dr_init(&r, &m);
    const char *what = dr_str(&r, NULL), *who = dr_str(&r, NULL), *why = dr_str(&r, NULL), *mode = dr_str(&r, NULL);
    snprintf(inhibit_args, sizeof inhibit_args, "%s|%s|%s|%s", what ? what : "", who ? who : "", why ? why : "", mode ? mode : "");
    return (uint32_t)inhibit_calls;
}

/* ---- the display and the theme, replaced ---- */
static int on_monitor = 1, theme_locks = 1;
static char last_idle[96];
static int idle_events;
int display_on_monitor(void) { return on_monitor; }
double display_dark_ms(double now) { (void)now; return 2000; }
/* display_activity: the screen turned back on (the real one calls display_wake when it was off) */
static int activity_calls, idle_at_activity;
static double activity_at;
void display_activity(double now) { activity_calls++; activity_at = now; idle_at_activity = idle_events; }
/* display_resumed: the monitors are probed again (one may have been plugged in or out while asleep) */
static int resumed_calls, idle_at_resumed;
void display_resumed(void) { resumed_calls++; idle_at_resumed = idle_events; }
/* display_waking: set around the theme's "resume" only */
static int waking, waking_at_resume = -1, waking_calls;
void display_waking(int on) { waking = on; waking_calls++; }
void hw_emit(const char *kind, const char *json) {
    if (strcmp(kind, "idle")) return;
    idle_events++;
    snprintf(last_idle, sizeof last_idle, "%s", json);
    if (strstr(json, "\"resume\"")) waking_at_resume = waking;
    if (strstr(json, "\"suspend\"") && theme_locks) sleeplock_lock_sent();   /* lord.session.lock() */
}

/* logind answers Inhibit with the read end of a pipe; the test keeps the write end to see it closed */
static int give_inhibitor(int *wr) {
    int pp[2];
    if (pipe(pp)) return -1;
    uint8_t body[4] = { 0, 0, 0, 0 };
    DMsg m = { .type = DBUS_RETURN, .sig = "h", .body = body, .body_len = 4, .n_fds = 1 };
    m.fds[0] = pp[0];
    reply_fn(&m, NULL);
    close(pp[0]);                       /* as dbus_msg_free does */
    *wr = pp[1];
    return 0;
}

/* closed by sleeplock: the pipe's last read end is gone, so writing fails with EPIPE */
static int closed(int wr) { return write(wr, "x", 1) < 0; }

static void prepare(const char *sender, int sleeping, const char *sig) {
    DBuf b;
    dw_init(&b);
    if (!strcmp(sig, "b")) dw_bool(&b, sleeping);
    else dw_str(&b, "x");
    DHdr h = { .type = DBUS_SIGNAL, .serial = 9, .path = "/org/freedesktop/login1", .iface = "org.freedesktop.login1.Manager",
               .member = "PrepareForSleep", .sig = sig, .sender = sender };
    DBuf raw;
    DMsg m;
    if (!dbus_build(&h, &b, &raw) && !dbus_msg_parse(raw.p, raw.n, &m)) { sig_fn(&m); dbus_msg_free(&m); }
    else check(0, "building PrepareForSleep");
    dw_free(&raw);
    dw_free(&b);
}

/* ---- the wake without the bus (src/hw/resumewatch.c, GitHub #534): the real functions on clocks and a count of the
 * test's own ---- */
static int fake;                        /* the clocks are the test's */
static long long mono_ns, gap_ns;       /* CLOCK_MONOTONIC, and how far CLOCK_BOOTTIME is ahead of it (or behind) */
int __real_clock_gettime(clockid_t id, struct timespec *t);
int __wrap_clock_gettime(clockid_t id, struct timespec *t);
int __wrap_clock_gettime(clockid_t id, struct timespec *t) {
    if (!fake || (id != CLOCK_MONOTONIC && id != CLOCK_BOOTTIME)) return __real_clock_gettime(id, t);
    long long v = mono_ns + (id == CLOCK_BOOTTIME ? gap_ns : 0);
    t->tv_sec = (time_t)(v / 1000000000);
    t->tv_nsec = (long)(v % 1000000000);
    return 0;
}
#define MS 1000000LL
static char count_path[] = "/tmp/sleeplock-count-XXXXXX";
static void set_count(long n) {
    FILE *f = fopen(count_path, "w");
    if (!f) { check(0, "writing the count"); return; }
    fprintf(f, "%ld\n", n);
    fclose(f);
}
static int woke_now(double *slept) { mono_ns += 1000 * MS; return resumewatch_check(slept); }   /* a loop turn, 1 s later */

/* a boot whose clocks start `base` ns apart: the first sleep must be seen like the second one */
static void first_and_second_sleep(long long base, const char *name) {
    char what[120];
    double s;
    ResumeMark lock;
#define SAY(t) (snprintf(what, sizeof what, "%s: %s", name, t), what)
    mono_ns = 40000 * MS;
    gap_ns = base;
    resumewatch_count_file("/nonexistent");         /* the clocks alone */
    check(resume_gap_ms() >= 0, SAY("the gap is never negative"));
    check(resumewatch_start() == 0 && !woke_now(&s), SAY("nothing slept yet"));
    resume_mark(&lock);                             /* lord-sessiond, at the lock */
    check(!resume_since(&lock, &s), SAY("nor since the lock"));
    gap_ns += 35120 * MS;
    check(resume_since(&lock, &s) && s > 35000 && s < 35200, SAY("lord-sessiond: slept since the lock, the first time"));
    check(woke_now(&s) && s > 35000 && s < 35200, SAY("the first sleep is seen"));
    check(!woke_now(&s), SAY("once"));
    resume_mark(&lock);
    gap_ns += 36030 * MS;
    check(resume_since(&lock, &s) && s > 36000 && s < 36100, SAY("lord-sessiond: and the second time"));
    check(woke_now(&s) && s > 36000 && s < 36100, SAY("the second sleep is seen"));
    check(!woke_now(&s), SAY("once too"));
    resumewatch_stop();
#undef SAY
}

static void wake_tests(void) {
    double s = 0;
    /* the rule */
    ResumeMark m = { 0 };
    check(!resume_seen(&m, 1000, -1, 0, &s) && m.set && m.gap == 1000, "the first gap is the base");
    check(!resume_seen(&m, 1001, -1, 0, &s) && m.gap == 1000, "a millisecond of jitter is no sleep");
    check(!resume_seen(&m, 1000 + RESUME_MIN_MS - 1, -1, 0, &s), "less than the minimum is no sleep");
    check(resume_seen(&m, 61000, -1, 0, &s) && s == 60000 && m.gap == 61000, "the gap grew a minute: a minute asleep");
    check(!resume_seen(&m, 61000, -1, 0, &s), "seen once");
    check(!resume_seen(&m, 500, -1, 0, &s) && m.gap == 500, "a smaller gap is taken as the base");
    check(resume_seen(&m, 500 + RESUME_MIN_MS, -1, 0, &s) && s == RESUME_MIN_MS, "exactly the minimum counts");
    m.set = 0;
    check(!resume_seen(&m, -0.000095, -1, 0, &s) && resume_seen(&m, 35120, -1, 0, &s), "a base below 0 is a base like any other");

    /* whole boots, on the real functions */
    fake = 1;
    first_and_second_sleep(-95, "clocks 95 ns behind (a boot that never slept)");
    first_and_second_sleep(0, "clocks equal");
    first_and_second_sleep(90000 * MS, "a boot that slept before");

    /* clocks that go on during the sleep (s2idle with no cpuidle driver): only the kernel's count tells */
    int fd = mkstemp(count_path);
    if (fd >= 0) close(fd);
    resumewatch_count_file(count_path);
    gap_ns = -95;
    set_count(0);
    check(resume_count() == 0, "the kernel's count is read");
    check(resumewatch_start() == 0 && !woke_now(&s), "no sleep counted yet");
    ResumeMark lock;
    resume_mark(&lock);
    mono_ns += 90000 * MS;
    set_count(1);
    check(resume_since(&lock, &s) && s == 0, "lord-sessiond: slept since the lock, by the count");
    check(woke_now(&s) && s == 0, "the first counted sleep is seen, with no time asleep");
    check(!woke_now(&s), "once");
    set_count(2);
    check(woke_now(&s), "and the second");
    /* clocks that stop: the count comes a moment after the clocks, for the same wake */
    gap_ns += 20000 * MS;
    check(woke_now(&s) && s > 19000, "the clocks tell first");
    set_count(3);
    check(!woke_now(&s), "the count of that same wake is not a second one");
    gap_ns += 20000 * MS;
    set_count(4);
    check(woke_now(&s) && s > 19000 && !woke_now(&s), "both at once: one wake");
    mono_ns += 60000 * MS;
    set_count(5);
    check(woke_now(&s) && s == 0, "a later one the clocks missed is seen");
    set_count(6);
    (void)resumewatch_check(&s);        /* less than RESUME_COUNT_MS after the last look */
    check(woke_now(&s), "a count that came between two looks is seen at the next");
    FILE *f = fopen(count_path, "w");
    if (f) { fputs("junk\n", f); fclose(f); }
    check(resume_count() == -1 && !woke_now(&s), "a file that is no number tells nothing");
    set_count(6);
    check(!woke_now(&s), "and the count it had goes on from there");
    unlink(count_path);
    resumewatch_stop();
    resumewatch_count_file(NULL);
    fake = 0;

    /* the timer, on the real clocks */
    check(resumewatch_start() == 0 && resumewatch_fd() >= 0, "the wake timer is made (CLOCK_REALTIME, cancel on set)");
    check(!resumewatch_check(&s), "no sleep right after it starts");
    resumewatch_read();                 /* nothing to read: drained and armed again, still there */
    check(resumewatch_fd() >= 0, "read with nothing pending keeps the timer");
    resumewatch_stop();
    check(resumewatch_fd() < 0 && !resumewatch_check(&s), "stopped");
}

static int waits, wait_starts;
static void wait_start(void) { wait_starts++; }
static int wait_busy(void) { return waits; }
static double clock_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    sleeplock_start();
    check(sig_fn && owner_fn && matches == 1, "subscribed to logind's PrepareForSleep and its owner");
    check(inhibit_calls == 0, "no inhibitor before logind has an owner");
    owner_fn("org.freedesktop.login1", ":1.4");
    check(inhibit_calls == 1 && !strcmp(inhibit_args, "sleep|LordOS|Locking the screen before sleep|delay"),
          "a delay sleep inhibitor is asked for");
    int wr = -1;
    check(give_inhibitor(&wr) == 0 && sleeplock_inhibitor() >= 0 && !closed(wr), "the inhibitor's fd is kept");

    /* not logind: ignored */
    prepare(":1.99", 1, "b");
    check(idle_events == 0 && sleeplock_inhibitor() >= 0, "PrepareForSleep from another connection is ignored");
    prepare(":1.4", 1, "s");
    check(idle_events == 0, "PrepareForSleep with the wrong signature is ignored");

    /* going to sleep, the theme locks: the inhibitor holds until the monitor is taken */
    prepare(":1.4", 1, "b");
    check(idle_events == 1 && strstr(last_idle, "\"suspend\""), "the theme hears suspend");
    check(sleeplock_inhibitor() >= 0 && !closed(wr), "a lock was asked for: the sleep waits");
    check(sleeplock_timeout(0) > 0, "with a deadline");
    sleeplock_monitor_taken();
    check(sleeplock_inhibitor() < 0 && closed(wr), "the monitor taken: the inhibitor is let go");
    close(wr);

    /* waking: resume with the seconds asleep (+ 2 s dark before), and a new inhibitor */
    prepare(":1.4", 0, "b");
    check(idle_events == 2 && strstr(last_idle, "\"resume\"") && strstr(last_idle, "\"slept\":2"), "the theme hears resume and how long");
    check(inhibit_calls == 2, "a new inhibitor for the next sleep");
    /* GitHub #214: the screen is turned back on by the wake itself, after the theme heard resume (its lock first) */
    check(activity_calls == 1 && activity_at > 0, "waking turns the screen back on (display_activity)");
    check(idle_at_activity == 2, "after the theme heard resume, so a lock on waking is what shows");
    /* a monitor plugged in or out while asleep may send no uevent: the wake asks for the connectors to be probed */
    check(resumed_calls == 1, "waking has the monitors probed again (display_resumed), once");
    check(idle_at_resumed == 1, "before the theme hears resume");
    /* GitHub #534: a lock asked for on waking is not reported dark, or the login screen would stay off until input */
    check(waking_at_resume == 1 && waking == 0 && waking_calls == 2, "the display is waking while the theme hears resume, and only then");
    check(give_inhibitor(&wr) == 0 && sleeplock_inhibitor() >= 0, "kept again");

    /* the monitor is never taken: let go after at most 4 s */
    prepare(":1.4", 1, "b");
    double left = sleeplock_timeout(0);
    check(left > 0 && sleeplock_inhibitor() >= 0, "holding");
    sleeplock_tick(left + 1e9);
    check(sleeplock_inhibitor() < 0 && closed(wr), "let go at the deadline (logind's 5 s maximum is never reached)");
    close(wr);
    prepare(":1.4", 0, "b");
    give_inhibitor(&wr);

    /* no lock wanted ("Never"): the sleep is not delayed */
    theme_locks = 0;
    prepare(":1.4", 1, "b");
    check(sleeplock_inhibitor() < 0 && closed(wr) && sleeplock_timeout(0) < 0, "no lock: the inhibitor goes at once");
    close(wr);
    prepare(":1.4", 0, "b");
    give_inhibitor(&wr);

    /* GitHub #534: the theme's idle sleep locks first and then asks for the sleep; the theme says nothing more at
     * "suspend" (a longer lock delay), yet the lock just sent holds the sleep until the monitor is taken, so the login
     * screen is on the screen when the computer wakes */
    theme_locks = 0;
    sleeplock_lock_sent();
    prepare(":1.4", 1, "b");
    check(sleeplock_inhibitor() >= 0 && !closed(wr) && sleeplock_timeout(0) > 0, "a lock sent just before the sleep holds it");
    sleeplock_monitor_taken();
    check(sleeplock_inhibitor() < 0 && closed(wr), "until the monitor is taken");
    close(wr);
    prepare(":1.4", 0, "b");
    give_inhibitor(&wr);
    prepare(":1.4", 1, "b");
    check(sleeplock_inhibitor() < 0 && closed(wr), "that lock holds no later sleep");
    close(wr);
    prepare(":1.4", 0, "b");
    give_inhibitor(&wr);

    /* safes being closed (safe/safe.c): the sleep waits for them, with no lock wanted and with one, and no longer than ever */
    sleeplock_set_wait(wait_start, wait_busy);
    theme_locks = 0;
    waits = 2;
    prepare(":1.4", 1, "b");
    check(wait_starts == 1 && sleeplock_inhibitor() >= 0 && !closed(wr), "something is being closed: the sleep waits");
    check(sleeplock_timeout(clock_now()) <= 50 && sleeplock_timeout(clock_now()) >= 0, "and is looked at again soon");
    sleeplock_tick(clock_now());
    check(sleeplock_inhibitor() >= 0, "still");
    waits = 0;
    sleeplock_tick(clock_now());
    check(sleeplock_inhibitor() < 0 && closed(wr), "closed: the computer may sleep");
    close(wr);
    prepare(":1.4", 0, "b");
    give_inhibitor(&wr);
    waits = 1;
    prepare(":1.4", 1, "b");
    sleeplock_tick(clock_now() + 4100);
    check(sleeplock_inhibitor() < 0 && closed(wr), "at the deadline it goes all the same");
    close(wr);
    prepare(":1.4", 0, "b");
    give_inhibitor(&wr);
    theme_locks = 1;
    waits = 1;
    prepare(":1.4", 1, "b");
    sleeplock_monitor_taken();
    check(sleeplock_inhibitor() >= 0 && !closed(wr), "the monitor taken, but a safe is still closing");
    waits = 0;
    sleeplock_tick(clock_now());
    check(sleeplock_inhibitor() < 0 && closed(wr), "both done");
    close(wr);
    prepare(":1.4", 0, "b");
    give_inhibitor(&wr);
    sleeplock_set_wait(NULL, NULL);

    /* a session that is not on the screen is not told and does not delay the sleep */
    theme_locks = 1;
    on_monitor = 0;
    int before = idle_events;
    prepare(":1.4", 1, "b");
    check(idle_events == before && sleeplock_inhibitor() < 0 && closed(wr), "not on the screen: nothing to lock, no delay");
    close(wr);
    prepare(":1.4", 0, "b");
    check(idle_events == before, "not on the screen: no resume either");
    check(activity_calls == 8, "not on the screen: its screen is not turned on (another session has the monitor)");
    check(resumed_calls == 9, "every wake asks for the probe (without the card it waits for the next look at it)");

    /* logind restarts: a new owner, a new inhibitor */
    int calls = inhibit_calls;
    reply_fn(NULL, NULL);               /* the pending one: the bus went away */
    owner_fn("org.freedesktop.login1", ":1.50");
    check(inhibit_calls == calls + 1, "logind's new owner: asked again");
    on_monitor = 1;
    prepare(":1.4", 1, "b");
    check(idle_events == before, "the old owner's signal is ignored");

    check(sleeplock_running(), "running on the bus: the clock watch is not needed (hw.c)");

    wake_tests();

    printf("sleeplock-test: %d/%d\n", total - fails, total);
    return fails ? 1 : 0;
}
