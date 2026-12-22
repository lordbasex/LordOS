/* resumewatch.h — the computer woke up, noticed without the system bus (GitHub #534).
 *
 * The login screen (`lord-server --greeter`) has no system bus, so it never hears logind's PrepareForSleep(false)
 * (hw/sleeplock.c, a session's). When a session locked because its screen had turned off, the login screen took
 * the monitor dark (lord.display.blank) and the sleep that followed was the login screen's own. On waking, nothing
 * turned the screen on: it stayed black until a key or the trackpad, as the power button that woke the computer
 * never arrives as input.
 *
 * Waking is seen from the clocks: CLOCK_BOOTTIME keeps counting while the computer sleeps, CLOCK_MONOTONIC stands
 * still, so the gap between them grows by the time asleep (the same as lord-netd, net/actions.c). A CLOCK_REALTIME
 * timerfd armed with TFD_TIMER_CANCEL_ON_SET wakes the main loop right after resume (the kernel cancels those timers
 * on resume, timerfd_resume) and on a clock change; only a grown gap counts as a wake, so setting the time does not.
 *
 * Only where sleeplock does not run (hw.c): the session on the screen hears logind and turns its screen on after
 * the theme had its "resume" (a lock it asks for is what shows). No root, no bus, no new process. */
#ifndef LORD_HW_RESUMEWATCH_H
#define LORD_HW_RESUMEWATCH_H

/* Less than this growth of the gap is not a sleep (clock reading jitter, a VM's paused vCPU for a moment). */
#define RESUME_MIN_MS 1500.0

int    resumewatch_start(void);         /* 0 on success; the gap is measured from now */
int    resumewatch_fd(void);            /* the timerfd for poll, or -1 */
void   resumewatch_read(void);          /* the fd was readable: drained and armed again */
double resumewatch_check(void);         /* ms asleep since the last check (0: no wake); cheap, every loop turn */
void   resumewatch_stop(void);

/* CLOCK_BOOTTIME - CLOCK_MONOTONIC now, in ms: the time this computer has slept since it started. lord-sessiond
 * compares it too: a lock's "dark" is stale once the computer slept after the lock (sessiond.c work_greeter). */
double resume_gap_ms(void);

/* The rule, without clocks (tests): `gap` = BOOTTIME - MONOTONIC now, `*last` the gap last seen (updated).
 * Returns the ms slept when the gap grew by at least `min`, else 0. A gap that shrinks is taken as the new base. */
double resume_slept_ms(double *last, double gap, double min);

#endif
