/* runlines_test.c — a child's output read until the child exits, not until the pipe closes (src/pkg/runlines.h,
 * GitHub #287: a process a maintainer script leaves behind must not keep the Store's job open). */
#include "../src/pkg/runlines.h"

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

typedef struct { char lines[16][RUNLINES_MAX]; int n; pid_t bg; } Got;

static void got_line(const char *s, void *ud) {
    Got *g = ud;
    if (!strncmp(s, "bg ", 3)) { g->bg = (pid_t)atoi(s + 3); return; }
    if (g->n < 16) snprintf(g->lines[g->n++], RUNLINES_MAX, "%s", s);
}

/* /bin/sh -c script, its stdout and stderr on one pipe, as run_dpkg does */
static int run(const char *script, Got *g, int grace, int *lingered, long long *ms) {
    memset(g, 0, sizeof *g);
    int p[2];
    if (pipe2(p, O_CLOEXEC)) return -1;
    pid_t pid = fork();
    if (pid == 0) {
        dup2(p[1], 1);
        dup2(p[1], 2);
        execl("/bin/sh", "sh", "-c", script, (char *)NULL);
        _exit(127);
    }
    close(p[1]);
    long long t0 = runlines_now_ms();
    int rc = runlines_wait(pid, p[0], got_line, g, grace, lingered);
    *ms = runlines_now_ms() - t0;
    return rc;
}

int main(void) {
    Got g;
    int lingered = -1;
    long long ms = 0;

    /* the plain case: every line, the exit code, nothing lingering */
    int rc = run("echo one; echo; echo two >&2; printf 'three'; exit 3", &g, 2000, &lingered, &ms);
    CHECK(rc == 3);
    CHECK(g.n == 3 && !strcmp(g.lines[0], "one") && !strcmp(g.lines[1], "two") && !strcmp(g.lines[2], "three"));
    CHECK(lingered == 0);

    /* #287: a background process keeps the pipe; the reading ends soon after the shell exits */
    rc = run("echo before; sleep 30 & echo \"bg $!\"; echo after", &g, 500, &lingered, &ms);
    CHECK(rc == 0);
    CHECK(g.n == 2 && !strcmp(g.lines[0], "before") && !strcmp(g.lines[1], "after"));
    CHECK(lingered == 1);
    CHECK(ms < 5000);
    if (g.bg > 1) { kill(g.bg, SIGTERM); waitpid(g.bg, NULL, WNOHANG); }

    /* what the child wrote just before exiting is still read in the grace */
    rc = run("i=0; while [ $i -lt 200 ]; do echo line$i; i=$((i+1)); done", &g, 2000, &lingered, &ms);
    CHECK(rc == 0 && lingered == 0);
    CHECK(g.n == 16 && !strcmp(g.lines[15], "line15"));

    /* a line longer than the buffer comes in pieces, none lost */
    char script[2000];
    char longl[1300];
    memset(longl, 'x', sizeof longl - 1);
    longl[sizeof longl - 1] = 0;
    snprintf(script, sizeof script, "echo %s", longl);
    rc = run(script, &g, 2000, &lingered, &ms);
    CHECK(rc == 0);
    CHECK(g.n == 3 && strlen(g.lines[0]) == RUNLINES_MAX - 1 && strlen(g.lines[1]) == RUNLINES_MAX - 1 &&
          strlen(g.lines[2]) == sizeof longl - 1 - 2 * (RUNLINES_MAX - 1));

    /* a signal: 128, as before */
    rc = run("kill -TERM $$", &g, 2000, &lingered, &ms);
    CHECK(rc == 128);

    if (fails) { fprintf(stderr, "runlines-test: %d failed\n", fails); return 1; }
    printf("runlines-test: ok\n");
    return 0;
}
