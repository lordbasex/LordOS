/* stuck_guard.h — the tests that write to, empty and delete files of /media/$USER/NAME do it only on tests/stuckfs.c's made-up
 * share, in its namespace, and with a home folder that isn't the person's: anywhere else they stop before the first call. */
#ifndef STUCK_GUARD_H
#define STUCK_GUARD_H
#include <limits.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void stuck_only(const char *name) {
    char at[PATH_MAX], line[8192], want[PATH_MAX], a[PATH_MAX], b[PATH_MAX];
    const char *user = getenv("USER"), *h = getenv("HOME");
    struct passwd *pw = getpwuid(getuid());
    int ours = 0;
    snprintf(at, sizeof at, "/media/%s/%s", user ? user : "", name);
    size_t n = 0;                       /* mountinfo writes a space as \040 */
    for (const char *p = at; *p && n + 5 < sizeof want; p++) { if (*p == ' ') { memcpy(want + n, "\\040", 4); n += 4; } else want[n++] = *p; }
    want[n] = 0;
    FILE *f = fopen("/proc/self/mountinfo", "re");
    while (f && fgets(line, sizeof line, f)) {
        char mnt[PATH_MAX];
        if (sscanf(line, "%*s %*s %*s %*s %4095s", mnt) == 1 && !strcmp(mnt, want)) ours = strstr(line, " - fuse.rclone stuck: ") != NULL;
    }
    if (f) fclose(f);
    if (!ours) { fprintf(stderr, "stopped: %s isn't tests/stuckfs.c's (run tests/fsfar.sh)\n", at); exit(2); }
    if (!h || !realpath(h, a) || (pw && realpath(pw->pw_dir, b) && !strcmp(a, b))) { fprintf(stderr, "stopped: HOME has to be one made for the test\n"); exit(2); }
}
#endif
