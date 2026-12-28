/* rconnect_cli.c — Connect to Server's real mount (lan/rconnect.c) from a terminal, for tests/rconnect_cross_e2e.py:
 *   rconnect-cli KIND HOST PORT USER PASSWORD PATH     mounts it under $HOME, prints the state, and stays with it
 * A tool, not part of make test. Any fingerprint is accepted: test servers only. */
#include "../src/lan/rconnect.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

const char *fsops_home(void) { return getenv("HOME"); }

int main(int argc, char **argv) {
    if (argc != 7 || !rconnect_start(argv[1], argv[2], atoi(argv[3]), argv[4], "", argv[5], argv[6])) { puts("refused"); return 2; }
    for (;;) {
        struct timespec ts = { 0, 100 * 1000 * 1000 };
        nanosleep(&ts, NULL);
        char *s = rconnect_poll(), *p = s ? strstr(s, "\"print\":\"") : NULL;
        if (!s) return 1;
        if (strstr(s, "\"confirm\"") && p) { p += 9; p[strcspn(p, "\"")] = 0; rconnect_trust(p, 1); }
        else if (!strstr(s, "\"running\"")) { puts(s); fflush(stdout); if (!strstr(s, "\"done\"")) return 1; free(s); break; }
        free(s);
    }
    getchar();      /* until its input ends */
    return 0;
}
