/* softfido_pair.c — the software security key (../tests/fido-soft/softfido.c, unchanged) at the other end of a socket instead of
 * /dev/uhid, so a test without root can hand it to lord-vault: 64-byte reports both ways, as a hidraw device's.
 *   const char *softfido_how      more of softfido.c's options, with a space between them
 *   int softfido_pull             the ones made from now on are pulled out after so many reports, either way (0: never)
 *   int softfido_pair(const char *pin, const char *seed, pid_t pid[2])   the client's end, or -1 */
#include <errno.h>
#include <fcntl.h>
#include <linux/uhid.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

static int uhid_end = -1;
static int soft_open(const char *path, int flags) { (void)path; (void)flags; return uhid_end; }
#define open soft_open
#define main softfido_main
#include "../../tests/fido-soft/softfido.c"
#undef main
#undef open

/* nothing of the test's stays open in these processes, which exec nothing: a pipe's writing end here and whoever reads it never sees its end */
static void only(int a, int b) {
    int lo = a < b ? a : b, hi = a < b ? b : a;
    if (lo > 3) syscall(SYS_close_range, 3u, (unsigned)lo - 1, 0);
    if (hi > lo + 1) syscall(SYS_close_range, (unsigned)lo + 1, (unsigned)hi - 1, 0);
    syscall(SYS_close_range, (unsigned)hi + 1, ~0u, 0);
}
static pid_t the_key;
int softfido_pull;
static void unplugged(void) { kill(the_key, SIGKILL); _exit(0); }      /* softfido.c only ends by a signal: it would read an end of file for ever */

/* what the kernel's uhid does: events on one side, reports on the other */
static void relay(int uhid, int hid) {
    for (int went = 0;; went++) {
        if (softfido_pull && went >= softfido_pull) unplugged();
        struct pollfd p[2] = { { uhid, POLLIN, 0 }, { hid, POLLIN, 0 } };
        if (poll(p, 2, -1) < 0) continue;
        if (p[1].revents) {
            struct uhid_event ev;
            memset(&ev, 0, sizeof ev);
            ssize_t r = read(hid, ev.u.output.data, 65);
            if (r <= 0) unplugged();                    /* the client let go of it: unplugged */
            ev.type = UHID_OUTPUT;
            ev.u.output.size = (uint16_t)r;
            if (write(uhid, &ev, sizeof ev) < 0) unplugged();
        }
        if (p[0].revents) {
            struct uhid_event ev;
            ssize_t r = read(uhid, &ev, sizeof ev);
            if (r <= 0) unplugged();
            if (ev.type == UHID_INPUT2 && write(hid, ev.u.input2.data, 64) < 0) unplugged();
        }
    }
}

const char *softfido_how = "";
int softfido_pair(const char *pin_, const char *seed, pid_t pid[2]) {
    int u[2], h[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, u) || socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, h)) return -1;
    fflush(NULL);
    if (!(pid[0] = fork())) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        only(u[0], u[0]);
        uhid_end = u[0];
        char *a[16] = { (char *)"softfido", (char *)"--touches", (char *)"1" };
        int n = 3;
        if (pin_) { a[n++] = (char *)"--pin"; a[n++] = (char *)(uintptr_t)pin_; }
        if (seed) { a[n++] = (char *)"--seed"; a[n++] = (char *)(uintptr_t)seed; }
        /* what kind of key it is, for the ones made from now on: "--always-uv", "--cred-len 255"… */
        static char how[128];
        snprintf(how, sizeof how, "%s", softfido_how);
        for (char *w = strtok(how, " "); w && n < 15; w = strtok(NULL, " ")) a[n++] = w;
        if (!freopen("/dev/null", "w", stderr)) _exit(1);
        _exit(softfido_main(n, a));
    }
    if (!(pid[1] = fork())) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        the_key = pid[0];
        only(u[1], h[1]);
        relay(u[1], h[1]);
    }
    close(u[0]); close(u[1]); close(h[1]);
    fcntl(h[0], F_SETFL, O_NONBLOCK);
    return h[0];
}
