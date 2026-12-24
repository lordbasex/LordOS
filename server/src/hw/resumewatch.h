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
 * Not every computer's clocks tell: where CLOCK_MONOTONIC goes on during s2idle (seen on a VM with no cpuidle driver)
 * the gap never grows and the timer is not cancelled. So the kernel's count of finished sleeps is looked at too
 * (/sys/power/suspend_stats/success, readable by anyone), at most every RESUME_COUNT_MS, on the turns the loop makes
 * anyway: the login screen's own clock ticks once a second, also in the dark.
 *
 * Only where sleeplock does not run (hw.c): the session on the screen hears logind and turns its screen on after
 * the theme had its "resume" (a lock it asks for is what shows). No root, no bus, no new process. */
#ifndef LORD_HW_RESUMEWATCH_H
#define LORD_HW_RESUMEWATCH_H

/* Less than this growth of the gap is not a sleep (clock reading jitter, a VM's paused vCPU for a moment). */
#define RESUME_MIN_MS 1500.0
#define RESUME_COUNT_MS 500.0           /* between two looks at the kernel's count */
/* The count grows only after the processes run again, so a wake the clocks told may come a second time through it. */
#define RESUME_SAME_MS 5000.0

/* What was measured last. `set` alone says whether there is a measure: every value of the gap is a valid one, and on a
 * boot that never slept it is about 0, or a hair below it (the two clocks are read one after the other). */
typedef struct {
    int set;
    double gap;                         /* resume_gap_ms() */
    long count;                         /* resume_count(), -1 while unknown */
    double clock_at;                    /* CLOCK_MONOTONIC ms of the last wake the clocks told */
    int clock_told;
} ResumeMark;

int    resumewatch_start(void);         /* 0 on success; measured from now */
int    resumewatch_fd(void);            /* the timerfd for poll, or -1 */
void   resumewatch_read(void);          /* the fd was readable: drained and armed again */
int    resumewatch_check(double *slept_ms);   /* 1: woke since the last check; cheap, every loop turn */
void   resumewatch_stop(void);

/* CLOCK_BOOTTIME - CLOCK_MONOTONIC now, in ms, never below 0: the time this computer has slept since it started. */
double resume_gap_ms(void);
/* The sleeps the kernel finished since it started, or -1 (no such file). */
long   resume_count(void);

/* A mark of now, and whether the computer slept since one (the mark moves on to now). lord-sessiond uses them too: a
 * lock's "dark" is stale once the computer slept after the lock (sessiond.c work_greeter). */
void   resume_mark(ResumeMark *m);
int    resume_since(ResumeMark *m, double *slept_ms);

/* The rule, without clocks (tests): 1 when the gap grew by at least RESUME_MIN_MS or the count grew; *slept_ms is then
 * the time asleep, 0 when only the count told. The first measure is only the base; a smaller gap is taken as the new
 * one; count -1: not looked at this time. */
int    resume_seen(ResumeMark *m, double gap, long count, double now_ms, double *slept_ms);

/* For tests: another file instead of the kernel's count (NULL: the kernel's). */
void   resumewatch_count_file(const char *path);

#endif
