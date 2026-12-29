/* test_home.h — a new folder for a test's pretend home: in $LORD_TEST_DIR, or /var/tmp (not /tmp: a vault isn't taken in memory). */
#ifndef LORD_TEST_HOME_H
#define LORD_TEST_HOME_H
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
static inline char *test_home(const char *name) {
    static char h[PATH_MAX];
    const char *d = getenv("LORD_TEST_DIR");
    snprintf(h, sizeof h, "%s/%s-XXXXXX", d && d[0] == '/' ? d : "/var/tmp", name);
    return mkdtemp(h);
}
#endif
