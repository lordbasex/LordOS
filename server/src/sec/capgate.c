/* capgate.c — see capgate.h */
#include "capgate.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>

static int closed;

void capgate_close(void) { closed = 1; }
int capgate_closed(void) { return closed; }

int capgate_video_open(const char *dev, int flags) {
    if (!dev || strncmp(dev, "/dev/video", 10)) { errno = EINVAL; return -1; }
    size_t n = strlen(dev + 10);
    if (n < 1 || n > 2) { errno = EINVAL; return -1; }
    for (size_t i = 0; i < n; i++) if (dev[10 + i] < '0' || dev[10 + i] > '9') { errno = EINVAL; return -1; }
    if (closed) { errno = ENODEV; return -1; }
    return open(dev, flags | O_CLOEXEC);
}
