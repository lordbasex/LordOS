/* resumewatch.c — the computer woke up, noticed without the system bus (see resumewatch.h). */
#include "resumewatch.h"

#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>

#define COUNT_FILE "/sys/power/suspend_stats/success"

static int tfd = -1;
static ResumeMark mark;
static double count_next;               /* CLOCK_MONOTONIC ms: the kernel's count is not looked at before */
static const char *count_file = COUNT_FILE;

int resume_seen(ResumeMark *m, double gap, long count, double now, double *slept_ms) {
    *slept_ms = 0;
    if (!m->set) {
        *m = (ResumeMark){ .set = 1, .gap = gap, .count = count };
        return 0;
    }
    int counted = count >= 0 && m->count >= 0 && count > m->count;
    if (count >= 0) m->count = count;
    if (gap < m->gap) m->gap = gap;
    double grew = gap - m->gap;
    if (grew >= RESUME_MIN_MS) {        /* less is kept counting toward the next check */
        m->gap = gap;
        m->clock_told = !counted;       /* its count may still come */
        m->clock_at = now;
        *slept_ms = grew;
        return 1;
    }
    if (!counted) return 0;
    int same = m->clock_told && now - m->clock_at < RESUME_SAME_MS;
    m->clock_told = 0;
    return !same;
}

static double mono_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

double resume_gap_ms(void) {
    struct timespec b, m;
    clock_gettime(CLOCK_BOOTTIME, &b);
    clock_gettime(CLOCK_MONOTONIC, &m);
    double gap = (double)(b.tv_sec - m.tv_sec) * 1e3 + (double)(b.tv_nsec - m.tv_nsec) / 1e6;
    return gap > 0 ? gap : 0;           /* never slept: read second, CLOCK_MONOTONIC is some ns ahead */
}

long resume_count(void) {
    char b[32], *end;
    int fd = open(count_file, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    ssize_t n = read(fd, b, sizeof b - 1);
    close(fd);
    if (n <= 0) return -1;
    b[n] = 0;
    long v = strtol(b, &end, 10);
    return end == b || v < 0 ? -1 : v;
}

void resumewatch_count_file(const char *path) { count_file = path ? path : COUNT_FILE; }

int resume_since(ResumeMark *m, double *slept_ms) { return resume_seen(m, resume_gap_ms(), resume_count(), mono_ms(), slept_ms); }

void resume_mark(ResumeMark *m) {
    double slept;
    m->set = 0;
    resume_since(m, &slept);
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
    resume_mark(&mark);
    count_next = 0;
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

int resumewatch_check(double *slept_ms) {
    *slept_ms = 0;
    if (!mark.set) return 0;
    double now = mono_ms();
    long count = -1;
    if (now >= count_next) { count_next = now + RESUME_COUNT_MS; count = resume_count(); }
    return resume_seen(&mark, resume_gap_ms(), count, now, slept_ms);
}

void resumewatch_stop(void) {
    if (tfd >= 0) close(tfd);
    tfd = -1;
    mark.set = 0;
}
