/* fsfar_here.c — for a test program that has its own stand-ins of fsops.c's functions: the calls on what may be on another
 * computer (src/fsops.h, fsfar_*), made in place, as fsops.c does with this computer's own disks. */
#include "../src/fsops.h"

#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

char *fsfar_realpath(const char *path, char *out) { return realpath(path, out); }
int fsfar_stat(const char *path, struct stat *st) { return stat(path, st); }
int fsfar_fstat(int fd, struct stat *st) { return fstat(fd, st); }
void fsfar_close(int fd) { if (fd >= 0) close(fd); }
int fsfar_down(const char *path) { (void)path; return 0; }
int fsfar_open(const char *path, int flags, ...) {
    va_list ap;
    va_start(ap, flags);
    int mode = flags & O_CREAT ? va_arg(ap, int) : 0;
    va_end(ap);
    return open(path, flags, (mode_t)mode);
}
