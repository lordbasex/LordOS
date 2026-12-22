/* resumewatch.c — the computer woke up, noticed without the system bus (see resumewatch.h). */
#include "resumewatch.h"

#include <errno.h>
#include <stdint.h>
#include <string.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>

static int tfd = -1;
static double last_gap = -1;

double resume_slept_ms(double *last, double gap, double min) {
    if (*last < 0 || gap < *last) { *last = gap; return 0; }
    double grew = gap - *last;
    if (grew < min) return 0;           /* small growth is kept counting toward the next check */
    *last = gap;
    return grew;
}

static double gap_now(void) {
    struct timespec b, m;
    clock_gettime(CLOCK_BOOTTIME, &b);
    clock_gettime(CLOCK_MONOTONIC, &m);
    return (double)(b.tv_sec - m.tv_sec) * 1e3 + (double)(b.tv_nsec - m.tv_nsec) / 1e6;
}

/* a far deadline that never comes: only the cancel (resume, a clock change) makes the fd readable */
static int arm(void) {
    struct itimerspec its;
    memset(&its, 0, sizeof its);
    its.it_value.tv_sec = (time_t)INT32_MAX;
    return timerfd_settime(tfd, TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET, &its, NULL);
}

int resumewatch_start(void) {
    last_gap = gap_now();
    if (tfd >= 0) return 0;
    tfd = timerfd_create(CLOCK_REALTIME, TFD_NONBLOCK | TFD_CLOEXEC);
    if (tfd < 0) return -1;
    if (arm()) { close(tfd); tfd = -1; return -1; }
    return 0;
}

int resumewatch_fd(void) { return tfd; }

void resumewatch_read(void) {
    if (tfd < 0) return;
    uint64_t n;
    while (read(tfd, &n, sizeof n) == (ssize_t)sizeof n) {}  /* ECANCELED after a cancel; EAGAIN once drained */
    if (arm()) { close(tfd); tfd = -1; }                     /* the clock check still runs on every loop turn */
}

double resumewatch_check(void) {
    if (last_gap < 0) return 0;
    return resume_slept_ms(&last_gap, gap_now(), RESUME_MIN_MS);
}

void resumewatch_stop(void) {
    if (tfd >= 0) close(tfd);
    tfd = -1;
    last_gap = -1;
}
