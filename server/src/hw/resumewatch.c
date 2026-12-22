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

double resume_gap_ms(void) {
    struct timespec b, m;
    clock_gettime(CLOCK_BOOTTIME, &b);
    clock_gettime(CLOCK_MONOTONIC, &m);
    return (double)(b.tv_sec - m.tv_sec) * 1e3 + (double)(b.tv_nsec - m.tv_nsec) / 1e6;
}

/* a far deadline that never comes (100 years from now): only the cancel (resume, a clock change) makes it readable */
static int arm(void) {
    struct itimerspec its;
    struct timespec now;
    memset(&its, 0, sizeof its);
    clock_gettime(CLOCK_REALTIME, &now);
    its.it_value.tv_sec = now.tv_sec + (time_t)100 * 365 * 86400;
    return timerfd_settime(tfd, TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET, &its, NULL);
}

int resumewatch_start(void) {
    last_gap = resume_gap_ms();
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
    return resume_slept_ms(&last_gap, resume_gap_ms(), RESUME_MIN_MS);
}

void resumewatch_stop(void) {
    if (tfd >= 0) close(tfd);
    tfd = -1;
    last_gap = -1;
}
